#include "config/ConfigParser.hpp"
#include "tasks/FileTaskRequests.hpp"
#include <sstream>
#include "http/HttpResponse.hpp"

#include <cassert>
#include <string>

static void testOkResponse()
{
    HttpResponse response;
    const std::string body("a\0b", 3);

    response.setStatus(200);
    response.setBody(body, "text/plain");

    const std::string headers = response.serializeHeaders();

    assert(headers.find("HTTP/1.0 200 OK\r\n") == 0);
    assert(headers.find("content-type: text/plain\r\n") != std::string::npos);
    assert(headers.find("content-length: 3\r\n") != std::string::npos);
    assert(headers.find("connection: close\r\n") != std::string::npos);
    assert(headers.find("\r\n\r\n") == headers.size() - 4);

    assert(response.getBody() == body);
}

static void testNoContentResponse()
{
    HttpResponse response;

    response.setBody("abc", "text/plain");
    response.setStatus(204);

    const std::string headers = response.serializeHeaders();

    assert(headers.find("HTTP/1.0 204 No Content\r\n") == 0);
    assert(headers.find("\r\ncontent-length:") == std::string::npos);
    assert(response.getBody().empty());
}

static void testResetContentResponse()
{
    HttpResponse response;

    response.setBody("abc", "text/plain");
    response.setStatus(205);

    const std::string headers = response.serializeHeaders();

    assert(headers.find("HTTP/1.0 205 Reset Content\r\n") == 0);
    assert(headers.find("\r\ncontent-length: 0\r\n") != std::string::npos);
    assert(response.getBody().empty());
}

static void testNotModifiedResponse()
{
    HttpResponse response;

    response.setBody("abc", "text/plain");
    response.setStatus(304);

    const std::string headers = response.serializeHeaders();

    assert(headers.find("HTTP/1.0 304 Not Modified\r\n") == 0);
    assert(headers.find("\r\ncontent-length:") == std::string::npos);
    assert(response.getBody().empty());
}

static void testBodyBySwap()
{
    HttpResponse response;

    response.setBody("old body", "text/plain");

    std::string body = "<h1>Hello</h1>";

    response.setBodyBySwap(body, "text/html");

    const std::string headers = response.serializeHeaders();

    assert(body.empty());
    assert(response.getBody() == "<h1>Hello</h1>");
    assert(headers.find("content-type: text/html\r\n") != std::string::npos);
    assert(headers.find("content-length: 14\r\n") != std::string::npos);
    assert(headers.find("text/plain") == std::string::npos);
}

static void assertOnce(const std::string& headers, const std::string& line)
{
    const std::size_t pos = headers.find(line);
    assert(pos != std::string::npos);
    assert(headers.find(line, pos + 1) == std::string::npos);
}

static void assertHtml(const HttpResponse& response)
{
    const std::string headers = response.serializeHeaders();
    std::ostringstream length;
    length << "\r\ncontent-length: " << response.getBody().size() << "\r\n";

    assertOnce(headers, "\r\ncontent-type: text/html\r\n");
    assertOnce(headers, "\r\ncontent-type:");
    assertOnce(headers, length.str());
    assertOnce(headers, "\r\ncontent-length:");
    assert(headers.find("\r\n\r\n") == headers.size() - 4);
}

static void testLargeBodyBySwap()
{
    HttpResponse response;
    std::string body(8 * 1024 * 1024, 'x');
    response.setBody("old", "text/plain");
    response.setBodyBySwap(body, "text/html");

    assert(body.empty());
    assert(response.getBody().size() == 8388608);
    assert(response.getBody().find_first_not_of('x') == std::string::npos);
    assertHtml(response);
}

static void testReset()
{
    HttpResponse response;
    response.setStatus(405, "Custom");
    response.setHeader("Allow", "GET");
    response.setBody("old", "text/plain");
    response.reset();

    const std::string headers = response.serializeHeaders();
    assert(headers.find("HTTP/1.0 200 OK\r\n") == 0);
    assert(headers.find("\r\nallow:") == std::string::npos);
    assert(headers.find("\r\ncontent-type:") == std::string::npos);
    assertOnce(headers, "\r\ncontent-length: 0\r\n");
    assert(response.getBody().empty());
}

static void testHeaderReplacement()
{
    HttpResponse response;
    response.setBody("old", "text/plain");
    response.setBody("abc", "");
    response.setHeader("X-Test", "old");
    response.setHeader("x-TEST", "new");
    response.setHeader("Content-Length", "999");
    response.setHeader("Connection", "keep-alive");
    response.setHeader("Transfer-Encoding", "chunked");

    const std::string headers = response.serializeHeaders();
    assertOnce(headers, "\r\nx-test: new\r\n");
    assertOnce(headers, "\r\nx-test:");
    assertOnce(headers, "\r\ncontent-length: 3\r\n");
    assertOnce(headers, "\r\ncontent-length:");
    assertOnce(headers, "\r\nconnection: close\r\n");
    assertOnce(headers, "\r\nconnection:");
    assert(headers.find("\r\ntransfer-encoding:") == std::string::npos);
    assert(headers.find("\r\ncontent-type:") == std::string::npos);
}

static void testMakeError(const ServerConfig& server)
{
    HttpResponse response = HttpResponse::makeError(404);
    assert(response.getBody().empty());

    FileReadRequest file;
    const bool needsRead = response.prepareErrorPage(server, file);
    assert(!needsRead);
    assert(response.serializeHeaders().find("HTTP/1.0 404 Not Found\r\n") == 0);
    assert(response.getBody().find("404 Not Found") != std::string::npos);
    assertHtml(response);
}

static void testPrepareErrorPage(const ServerConfig& server)
{
    HttpResponse response;
    response.setBody("abc", "text/plain");
    const std::string before = response.serializeHeaders();
    FileReadRequest file;
    const bool needsRead = response.prepareErrorPage(server, file);

    assert(!needsRead);
    assert(response.serializeHeaders() == before);
    assert(response.getBody() == "abc");
}

static void testFinishErrorPage(const ServerConfig& server,
                                bool success, const std::string& body)
{
    HttpResponse response;
    response.setStatus(405, "Custom");
    response.setBody("old", "application/json");
    response.setHeader("Allow", "GET");
    response.setHeader("WWW-Authenticate", "Basic");
    response.setHeader("Set-Cookie", "id=1");
    response.setHeader("Content-Encoding", "gzip");
    response.setHeader("Content-X", "old");
    response.setHeader("ETag", "old");
    response.setHeader("Last-Modified", "old");
    response.setHeader("Digest", "old");
    response.setHeader("Repr-Digest", "old");

    FileReadRequest file;
    const bool needsRead = response.prepareErrorPage(server, file);
    assert(needsRead);
    assert(server.getErrorPages().count(405) == 1);
    assert(file.path == server.getErrorPages().find(405)->second);
    assert(file.contentType == "text/html");
    assert(response.getBody() == "old");

    response.finishErrorPage(success, body);
    if (success)
        assert(response.getBody() == body);
    else
    {
        assert(response.getBody().find("405 Method Not Allowed") != std::string::npos);
        assert(response.getBody().find("partial") == std::string::npos);
    }

    const std::string headers = response.serializeHeaders();
    assert(headers.find("HTTP/1.0 405 Custom\r\n") == 0);
    assertOnce(headers, "\r\nallow: GET\r\n");
    assertOnce(headers, "\r\nwww-authenticate: Basic\r\n");
    assertOnce(headers, "\r\nset-cookie: id=1\r\n");
    assert(headers.find("\r\ncontent-encoding:") == std::string::npos);
    assert(headers.find("\r\ncontent-x:") == std::string::npos);
    assert(headers.find("\r\netag:") == std::string::npos);
    assert(headers.find("\r\nlast-modified:") == std::string::npos);
    assert(headers.find("\r\ndigest:") == std::string::npos);
    assert(headers.find("\r\nrepr-digest:") == std::string::npos);
    assertHtml(response);
}

static void testUploadSuccess()
{
    const std::string filename = "資料 A&B<test>\"'.txt";
    const HttpResponse response = HttpResponse::makeUploadSuccess(filename);
    const std::string headers = response.serializeHeaders();
    const std::string escaped = "資料 A&amp;B&lt;test&gt;&quot;&#39;.txt";

    assert(headers.find("HTTP/1.0 200 OK\r\n") == 0);
    assert(headers.find("\r\nlocation:") == std::string::npos);
    assert(response.getBody().find(escaped) != std::string::npos);
    assert(response.getBody().find(filename) == std::string::npos);
    assertHtml(response);
}

int main()
{
    testOkResponse();
    testNoContentResponse();
    testResetContentResponse();
    testNotModifiedResponse();
    testBodyBySwap();
    testLargeBodyBySwap();
    testReset();
    testHeaderReplacement();
    testUploadSuccess();

    ConfigParser parser;
    const Config config = parser.parse("tests/fixtures/response.conf");
    assert(config.getServers().size() == 1);
    const ServerConfig& server = config.getServers()[0];

    testMakeError(server);
    testPrepareErrorPage(server);
    testFinishErrorPage(server, true, "<h1>Custom error</h1>");
    testFinishErrorPage(server, true, "");
    testFinishErrorPage(server, false, "partial");
    return 0;
}
