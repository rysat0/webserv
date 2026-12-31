#include "config/ConfigParser.hpp"
#include "http/Router.hpp"

#include <cassert>
#include <iostream>
#include <sstream>
#include <string>

static const std::string type = "Content-Type: text/plain\n";
static const std::string location = "Location: https://example.org/a%20b?q=1#part\n";

static std::string acceptOutput(const std::string& raw, const std::string& status, const std::string& body)
{
    Router router;
    HttpResponse response;
    response.setHeader("X-Old", "stale");
    response.setBody("old", "old/type");
    int result = router.parseCgiOutput(raw, response);
    assert(result == 0);
    assert(response.getBody() == body);
    const std::string h = response.serializeHeaders();
    assert(h.find("HTTP/1.0 " + status + "\r\n") == 0);
    assert(h.find("\r\nstatus:") == std::string::npos);
    assert(h.find("\r\nx-old:") == std::string::npos);
    assert(h.find("\r\nconnection: close\r\n") != std::string::npos);
    assert(h.find("\r\n\r\n") == h.size() - 4);
    const std::size_t pos = h.find("\r\ncontent-length:");
    if (status.substr(0, 3) == "204" || status.substr(0, 3) == "304")
        assert(pos == std::string::npos);
    else
    {
        std::ostringstream expected;
        expected << "\r\ncontent-length: " << body.size() << "\r\n";
        assert(pos != std::string::npos);
        assert(h.find(expected.str()) == pos);
        assert(h.find("\r\ncontent-length:", pos + 1) == std::string::npos);
    }
    return h;
}

static void rejectOutput(const std::string& raw)
{
    Router router;
    HttpResponse response;
    int result = router.parseCgiOutput(raw, response);
    assert(result == 502);
}

static void testDocuments()
{
    const std::string body("a\0b\r\n ", 6);
    std::string h = acceptOutput(type + "Content-Length: 006\r\n\n" + body, "200 OK", body);
    assert(h.find("\r\ncontent-type: text/plain\r\n") != std::string::npos);
    acceptOutput("Content-Type: x-new/data; p=\"a;b\"\r\n\r\n", "200 OK", "");
    acceptOutput(type + "Status: 200 \n\n", "200 ", "");
    acceptOutput(type + "Status: 404 Custom\n\nlost", "404 Custom", "lost");
    acceptOutput(type + "Status: 599 End\n\n", "599 End", "");
    acceptOutput(type + "Status: \t\nContent-Length:\nTransfer-Encoding:\n\n", "200 OK", "");
    h = acceptOutput(type + "Connection: keep-alive, X-Hide\nX-Hide: secret\n"
        "Keep-Alive: timeout=5\nTE: trailers\nUpgrade: h2c\nProxy-Connection: keep-alive\n"
        "X-Empty: \t\nSet-Cookie: id=A\nX-Test: \tAa:\tB\377 \n\n", "200 OK", "");
    assert(h.find("\r\nset-cookie: id=A\r\n") != std::string::npos);
    assert(h.find("\r\nx-test: Aa:\tB\377\r\n") != std::string::npos);
    assert(h.find("\r\nx-empty:") == std::string::npos);
    assert(h.find("\r\nx-hide:") == std::string::npos);
    assert(h.find("\r\nkeep-alive:") == std::string::npos);
    assert(h.find("\r\nte:") == std::string::npos);
    assert(h.find("\r\nupgrade:") == std::string::npos);
    assert(h.find("\r\nproxy-connection:") == std::string::npos);
    assert(h.find("keep-alive") == std::string::npos);
}

static void testInvalidHeaders()
{
    rejectOutput("");
    rejectOutput("\n");
    rejectOutput(type);
    rejectOutput("Content-Type: \t\n\n");
    rejectOutput("Content-Type: text\n\n");
    rejectOutput("Content-Type: text/plain; p=\"open\n\n");
    rejectOutput(type + "X: " + std::string(1, '\0') + "\n\n");
    rejectOutput(type + "Content-Length: " + std::string(100, '9') + "\n\n");
    const std::string bad[] = {
        " X: a", "\tX: a", " ", "X : a", "X\t: a", ": a", "X@Y: v", "X",
        "X: a\rb", "X: \001", "X: \177", "X:\nx: a", "Set-Cookie: a\nset-cookie: b",
        "content-TYPE: text/plain", "Status: 200 OK\nStatus: 200 OK",
        "Status: 200", "Status: 200\tOK", "Status: 2a0 X", "Status: 099 X",
        "Status: 100 Continue", "Status: 199 X", "Status: 600 X",
        "Content-Length: +0", "Content-Length: -0", "Content-Length: 0,0",
        "Content-Length: 0 0", "Content-Length: 1", "Content-Length: 0\ncontent-length: 0",
        "Connection: Status", "Connection: content-Type", "Connection: Location",
        "Connection: Content-Length", "Connection: bad name", "Transfer-Encoding: chunked"
    };
    std::size_t i = 0;
    while (i < sizeof(bad) / sizeof(bad[0]))
    {
        rejectOutput(type + bad[i] + "\n\n");
        ++i;
    }
}

static void testRedirects()
{
    std::string h = acceptOutput(location + "\n", "302 Found", "");
    assert(h.find("\r\nlocation: https://example.org/a%20b?q=1#part\r\n") != std::string::npos);
    assert(h.find("\r\ncontent-type:") == std::string::npos);
    acceptOutput("Location: mailto:a@example.org\n\n", "302 Found", "");
    acceptOutput("Location: http://[::ffff:192.0.2.1]:80/\n\n", "302 Found", "");
    acceptOutput("Location: http://[v1.a:b]/\n\n", "302 Found", "");
    const std::string codes[] = {"301", "302", "303", "307", "308"};
    std::size_t i = 0;
    while (i < sizeof(codes) / sizeof(codes[0]))
    {
        const std::string status = codes[i] + " Move";
        h = acceptOutput(location + type + "Status: " + status + "\n\nabc", status, "abc");
        assert(h.find("\r\nlocation: https://example.org/a%20b?q=1#part\r\n") != std::string::npos);
        ++i;
    }
    acceptOutput(location + type + "Status: 307 Move\n\n", "307 Move", "");
    rejectOutput(location + "\nx");
    rejectOutput(location + location + "\n");
    rejectOutput(location + "Content-Length: 0\n\n");
    rejectOutput(location + "Connection: close\n\n");
    rejectOutput(location + type + "\n");
    rejectOutput(location + "Status: 302 Found\n\n");
    rejectOutput(location + type + "Status: 200 OK\n\n");
    const std::string bad[] = {
        "/local", "other", "//host", "1bad:x", "http://[bad]/", "http://[1::2::3]/",
        "http://[::ffff:256.0.0.1]/", "http://host:abc/", "http://a/%xz",
        "http://a/%", "http://a/a b", "http://a/#a#b"
    };
    i = 0;
    while (i < sizeof(bad) / sizeof(bad[0]))
    {
        rejectOutput("Location: " + bad[i] + "\n\n");
        ++i;
    }
}

static void testBodyless()
{
    const std::string codes[] = {"204", "205", "304"};
    std::size_t i = 0;
    while (i < sizeof(codes) / sizeof(codes[0]))
    {
        const std::string status = codes[i] + " Empty";
        const std::string prefix = type + "Status: " + status + "\n";
        acceptOutput(prefix + "Content-Length: 0\n\n", status, "");
        rejectOutput(prefix + "Content-Length: 1\n\n");
        rejectOutput(prefix + "Content-Length: 1\n\nx");
        ++i;
    }
}

static void testLimits()
{
    const std::string prefix = type + "X-Pad: ";
    const std::string padded = prefix + std::string(8192 - prefix.size() - 2, 'a');
    acceptOutput(padded + "\n\n", "200 OK", "");
    rejectOutput(padded + "a\n\n");
    const std::string crlf = padded.substr(0, padded.size() - 2);
    acceptOutput(crlf + "\r\n\r\n", "200 OK", "");
    rejectOutput(crlf + "a\r\n\r\n");
    rejectOutput(crlf + "\r\n\r");
    const std::string header = type + "\n";
    const std::string body(8 * 1024 * 1024 - header.size(), 'b');
    acceptOutput(header + body, "200 OK", body);
    rejectOutput(header + body + "b");
}

static void testCgiErrorPages()
{
    ConfigParser parser;
    const Config config = parser.parse("tests/fixtures/response.conf");
    const ServerConfig& server = config.getServers().at(0);
    Router router;
    HttpResponse response;
    FileReadRequest file;
    const std::string fields = type + "Status: 405 \r\nAllow: GET\nContent-Encoding: gzip\nETag: old\n\n";
    int status = router.parseCgiOutput(fields + "old", response);
    assert(status == 0);
    bool needsRead = response.prepareErrorPage(server, file);
    assert(needsRead && file.contentType == "text/html");
    assert(response.getBody() == "old");
    response.finishErrorPage(true, "");
    const std::string headers = response.serializeHeaders();
    assert(headers.find("HTTP/1.0 405 \r\n") == 0);
    assert(headers.find("\r\nallow: GET\r\n") != std::string::npos);
    assert(headers.find("content-encoding:") == std::string::npos);
    assert(headers.find("etag:") == std::string::npos);
    assert(headers.find("\r\ncontent-length: 0\r\n") != std::string::npos);
    assert(response.getBody().empty());

    status = router.parseCgiOutput(type + "Status: 599 Custom\n\noriginal", response);
    assert(status == 0);
    needsRead = response.prepareErrorPage(server, file);
    assert(!needsRead);
    assert(response.serializeHeaders().find("HTTP/1.0 599 Custom\r\n") == 0);
    assert(response.getBody().find("599") != std::string::npos);
    assert(response.getBody().find("original") == std::string::npos);
    rejectOutput(type + "Status: 404 Not Found\nContent-Length: 10\n\nshort");
}

int main()
{
    testDocuments();
    testInvalidHeaders();
    testRedirects();
    testBodyless();
    testLimits();
    testCgiErrorPages();
    std::cout << "router_cgi_output_test passed" << std::endl;
    return 0;
}

