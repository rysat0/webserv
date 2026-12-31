#include "TestDirectory.hpp"
#include "cgi/CgiTypes.hpp"
#include "config/ConfigParser.hpp"
#include "http/Router.hpp"

#include <cassert>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

struct Result
{
    RouteResult kind;
    HttpResponse response;
    FileReadRequest file;
    AutoindexRequest listing;
    FileWriteRequest write;
    CgiRequest cgi;
};

static Result runRaw(Router& router, const ServerConfig& server, const std::string& raw)
{
    HttpRequest request(server.getClientMaxBodySize());

    request.appendData(raw.data(), raw.size());
    assert(request.getState() == HttpRequest::COMPLETE);

    ConnectionInfo connection = {
        "192.0.2.1", "127.0.0.1", 8080
    };

    Result result;

    result.response.setHeader("X-Old", "stale");

    result.kind = router.route(
        request, server, connection, result.response,
        result.cgi, result.file, result.write, result.listing);

    return result;
}

static Result run(Router& router, const ServerConfig& server, const std::string& method, const std::string& target)
{
    const std::string raw = method + " " + target + " HTTP/1.1\r\n"
        "Host: localhost:8080\r\nContent-Length: 0\r\n\r\n";

    return runRaw(router, server, raw);
}

static Result post(Router& router, const ServerConfig& server, const std::string& headers, const std::string& body, bool chunked = false)
{
    std::ostringstream raw;

    raw << "POST /upload HTTP/1.1\r\n"
        << "Host: localhost:8080\r\n"
        << headers;

    if (chunked)
    {
        raw << "Transfer-Encoding: chunked\r\n\r\n"
            << std::hex << body.size() << "\r\n"
            << body << "\r\n0\r\n\r\n";
    }
    else
    {
        raw << "Content-Length: " << body.size()
            << "\r\n\r\n" << body;
    }

    return runRaw(router, server, raw.str());
}

static std::string checkResponse(Result result, const ServerConfig& server, const std::string& status)
{
    assert(result.kind == RESPONSE_READY);
    assert(result.response.getBody().empty());
    FileReadRequest errorPage;
    const bool needsRead = result.response.prepareErrorPage(server, errorPage);
    assert(!needsRead);
    const std::string headers = result.response.serializeHeaders();
    assert(headers.find("HTTP/1.0 " + status + "\r\n") == 0);
    assert(headers.find("\r\nx-old:") == std::string::npos);
    return headers;
}

static void checkRedirect(Result result, const ServerConfig& server, const std::string& status, const std::string& url)
{
    const std::string headers = checkResponse(result, server, status);
    assert(headers.find("\r\nlocation: " + url + "\r\n") != std::string::npos);
    assert(headers.find("\r\ncontent-length: 0\r\n") != std::string::npos);
}

static void testFiles(Router& router, const ServerConfig& server)
{
    Result plain = run(router, server, "GET", "/docs/index.html");
    assert(plain.kind == FILE_READ_REQUIRED);
    assert(plain.file.contentType == "text/html");
    const std::vector<LocationConfig>& locations = server.getLocations();
    std::size_t i = 0;
    while (i < locations.size() && locations[i].getPath() != "/docs")
        ++i;
    assert(i < locations.size());
    const std::string& root = locations[i].getBasePath();
    assert(plain.file.path == root + "/docs/index.html");
    assert(plain.file.path[0] == '/');
    const std::string base = root.substr(0, root.rfind('/'));

    Result index = run(router, server, "GET", "/docs/");
    assert(index.kind == FILE_READ_REQUIRED);
    assert(index.file.path == plain.file.path);
    assert(index.file.contentType == "text/html");

    Result css = run(router, server, "GET", "/docs/assets/theme.CSS?v=1");
    assert(css.kind == FILE_READ_REQUIRED);
    assert(css.file.path == base + "/assets/theme.CSS");
    assert(css.file.contentType == "text/css");

    Result empty = run(router, server, "GET", "/docs/assets/empty.bin");
    assert(empty.kind == FILE_READ_REQUIRED);
    assert(empty.file.path == base + "/assets/empty.bin");
    assert(empty.file.contentType == "application/octet-stream");

    Result listing = run(router, server, "GET", "/docs/assets/?sort=name");
    assert(listing.kind == AUTOINDEX_REQUIRED);
    assert(listing.listing.path == base + "/assets/");
    assert(listing.listing.urlPath == "/docs/assets/");
}

static void testErrors(Router& router, const ServerConfig& server)
{
    checkResponse(run(router, server, "GET", "/unmatched"), server, "404 Not Found");
    checkResponse(run(router, server, "GET", "/docs/missing"), server, "404 Not Found");
    checkResponse(run(router, server, "GET", "/closed/"), server, "403 Forbidden");
    checkResponse(run(router, server, "POST", "/upload"), server, "415 Unsupported Media Type");

    std::string headers = checkResponse(run(router, server, "POST", "/docs/missing"),
                                        server, "405 Method Not Allowed");
    assert(headers.find("\r\nallow: GET, DELETE\r\n") != std::string::npos);

    headers = checkResponse(run(router, server, "DELETE", "/old"),
                            server, "405 Method Not Allowed");
    assert(headers.find("\r\nallow: GET\r\n") != std::string::npos);
    assert(headers.find("\r\nlocation:") == std::string::npos);
}

static void testDelete(Router& router)
{
    TestDirectory dir;
    const std::string path = dir.write("delete.conf",
        "server { location / { root .; allow_methods GET DELETE; } }");
    const std::string target = dir.write("item.txt", "temporary");
    ConfigParser parser;
    const Config config = parser.parse(path);
    const ServerConfig& server = config.getServers().at(0);

    checkResponse(run(router, server, "DELETE", "/"), server, "403 Forbidden");
    const Result before = run(router, server, "GET", "/item.txt");
    assert(before.kind == FILE_READ_REQUIRED);
    const std::string headers = checkResponse(run(router, server, "DELETE", "/item.txt"),
                                              server, "204 No Content");
    assert(headers.find("\r\ncontent-length:") == std::string::npos);
    std::ifstream removed(target.c_str());
    assert(!removed.is_open());
    checkResponse(run(router, server, "GET", "/item.txt"), server, "404 Not Found");
    checkResponse(run(router, server, "DELETE", "/item.txt"), server, "404 Not Found");
}

static void testRedirects(Router& router, const ServerConfig& server)
{
    checkRedirect(run(router, server, "GET", "/old?x=1"), server,
                  "301 Moved Permanently", "https://example.com/new");
    checkRedirect(run(router, server, "GET", "/temp"), server,
                  "302 Found", "http://example.com/next");
    checkRedirect(run(router, server, "GET", "/docs?lang=ja"), server,
                  "301 Moved Permanently", "http://localhost:8080/docs/?lang=ja");
}

static void testUploads(Router& router, const ServerConfig& server)
{
    // Multipart components
    const std::string type = "Content-Type: multipart/form-data";
    const std::string headers = type + "; boundary=abc\r\n";

    const std::string field =
        "--abc\r\nContent-Disposition: form-data; name=\"file\"";

    const std::string part =
        field + "; filename=\"sample.txt\"\r\n\r\n";

    const std::string end = "\r\n--abc--\r\n";
    const std::string body = part + "hello" + end;

    // Find upload directory
    const std::vector<LocationConfig>& locations =
        server.getLocations();

    std::size_t i = 0;

    while (i < locations.size()
        && locations[i].getPath() != "/upload")
        ++i;

    assert(i < locations.size());

    const std::string dir = locations[i].getUploadPath();

    // Normal upload
    Result r = post(router, server, headers, body);

    assert(r.kind == FILE_WRITE_REQUIRED);
    assert(r.write.path == dir + "/sample.txt");
    assert(r.write.filename == "sample.txt");
    assert(r.write.body == "hello");

    // Empty file
    r = post(router, server, headers, part + end);

    assert(r.kind == FILE_WRITE_REQUIRED);
    assert(r.write.body.empty());

    // Binary file
    const std::string binary("A\0B\r\nC", 6);

    r = post(router, server, headers, part + binary + end);

    assert(r.kind == FILE_WRITE_REQUIRED);
    assert(r.write.body == binary);

    // Remove directory components
    r = post(router, server, headers,
             field + "; filename=\"../x.txt\"\r\n\r\nX" + end);

    assert(r.kind == FILE_WRITE_REQUIRED);
    assert(r.write.filename == "x.txt");
    assert(r.write.path == dir + "/x.txt");

    // Chunked upload
    r = post(router, server, headers, body, true);

    assert(r.kind == FILE_WRITE_REQUIRED);
    assert(r.write.body == "hello");

    // Error responses
    const std::string bad = "400 Bad Request";
    const std::string unsupported = "415 Unsupported Media Type";

    // Missing boundary
    checkResponse(
        post(router, server, type + "\r\n", body),
        server, bad);

    // Invalid boundary
    checkResponse(
        post(router, server, type + "; boundary=\"a@b\"\r\n", body),
        server, bad);

    // Missing closing boundary
    checkResponse(
        post(router, server, headers, part + "hello"),
        server, bad);

    // Missing filename
    checkResponse(
        post(router, server, headers, field + "\r\n\r\nX" + end),
        server, bad);

    // Multiple files
    checkResponse(
        post(router, server, headers,
             part + "A\r\n" + part + "B" + end),
        server, bad);

    // Unsupported Content-Type
    checkResponse(
        post(router, server, "Content-Type: text/plain\r\n", body),
        server, unsupported);

    // Unsupported Content-Encoding
    checkResponse(
        post(router, server,
             headers + "Content-Encoding: gzip\r\n", body),
        server, unsupported);
}

static void testMultipartBoundaries(Router& router, const ServerConfig& server)
{
    const std::string type = "Content-Type: multipart/form-data; boundary=";
    const std::string headers = type + "\"abc\"\r\n";
    const std::string field = "Content-Disposition: form-data; name=\"other\"";
    const std::string file = field + "; filename=\"C:\\fakepath\\image%20name.bin\"\r\n";
    const std::string end = "\r\n--abc--\r\n";
    const std::string data = "one\r\n--abc-extra\r\ntwo";
    const std::string body = "preamble\r\n--abc\r\n" + field + "\r\n\r\nvalue\r\n--abc\r\n"
        + field + "; filename=\"\"\r\n\r\n\r\n--abc \t\r\n" + file
        + "Content-Transfer-Encoding: BiNaRy\r\n\r\n" + data + end + "epilogue";
    const Result result = post(router, server, headers, body);
    assert(result.kind == FILE_WRITE_REQUIRED);
    assert(result.write.filename == "image%20name.bin");
    assert(result.write.body == data);

    const std::string bad = "400 Bad Request";
    const std::string prefix = "--abc\r\n" + file;
    checkResponse(post(router, server, type + "abc; boundary=abc\r\n", body), server, bad);
    checkResponse(post(router, server, type + "ABC\r\n", body), server, bad);
    checkResponse(post(router, server, headers, prefix + "Content-Transfer-Encoding: base64\r\n\r\nx" + end),
                  server, "415 Unsupported Media Type");
    checkResponse(post(router, server, headers, "--abc\r\n" + field + "; filename=\"..\"\r\n\r\nx" + end),
                  server, bad);

    const std::string boundary(70, 'b');
    const std::string exact = "--" + boundary + "\r\n" + file + "\r\nx\r\n--" + boundary + "--\r\n";
    assert(post(router, server, type + boundary + "\r\n", exact).kind == FILE_WRITE_REQUIRED);
    const std::string longer = "--" + boundary + "b\r\n" + file + "\r\nx\r\n--" + boundary + "b--\r\n";
    checkResponse(post(router, server, type + boundary + "b\r\n", longer), server, bad);

    // The 8 KiB limit includes the empty line after the part headers.
    const std::string start = file + "X: ";
    const std::string padded = start + std::string(8192 - start.size() - 4, 'x');
    const std::string tail = "\r\n\r\nx" + end;
    assert(post(router, server, headers, "--abc\r\n" + padded + tail).kind == FILE_WRITE_REQUIRED);
    checkResponse(post(router, server, headers, "--abc\r\n" + padded + "x" + tail), server, bad);
}

static std::set<std::string> envSet(const Result& r)
{
    return std::set<std::string>(
        r.cgi.environment.begin(),
        r.cgi.environment.end());
}

static void testCgi(Router& router, const ServerConfig& server)
{
    const std::string app = "/cgi/docs/app.py";
    const std::string binary("A\0B", 3);

    // Chunked POST with CGI headers
    Result r = runRaw(router, server,
        "POST /cgi/docs/app.py/extra?q=a%20b HTTP/1.1\r\n"
        "Host: Example.COM:9999\r\n"
        "Transfer-Encoding: chunked\r\n"
        "Content-Type: text/plain; charset=UTF-8\r\n"
        "X-Test: AbC\r\n"
        "X-Test2: skip\r\n"
        "X_Debug: skip\r\n"
        "Connection: X-Test2\r\n"
        "Connection: X-Other\r\n"
        "X-Other: skip\r\n"
        "X-Empty:\r\n"
        "Authorization: skip\r\n"
        "Proxy: skip\r\n"
        "Content-Encoding: identity\r\n\r\n"
        "3\r\n" + binary + "\r\n0\r\n\r\n");

    assert(r.kind == CGI_REQUIRED);
    assert(r.cgi.interpreterPath == "/usr/bin/python3");
    assert(r.cgi.body == binary);

    // Check absolute script path and working directory
    const Result page =
        run(router, server, "GET", "/docs/index.html");

    assert(page.kind == FILE_READ_REQUIRED);

    const std::string dir =
        page.file.path.substr(0, page.file.path.rfind('/'));

    assert(r.cgi.workingDirectory == dir);
    assert(r.cgi.scriptPath == dir + "/app.py");

    // Check all environment variables
    const std::string expected[] = {
        "REQUEST_METHOD=POST",
        "SCRIPT_NAME=" + app,
        "PATH_INFO=/extra",
        "QUERY_STRING=q=a%20b",
        "CONTENT_LENGTH=3",
        "CONTENT_TYPE=text/plain; charset=UTF-8",
        "SERVER_PROTOCOL=HTTP/1.1",
        "GATEWAY_INTERFACE=CGI/1.1",
        "SERVER_NAME=Example.COM",
        "SERVER_PORT=8080",
        "REMOTE_ADDR=192.0.2.1",
        "HTTP_HOST=Example.COM:9999",
        "HTTP_X_TEST=AbC",
        "HTTP_CONTENT_ENCODING=identity"
    };

    const std::size_t count =
        sizeof(expected) / sizeof(expected[0]);

    assert(r.cgi.environment.size() == count);

    assert(envSet(r) ==
        std::set<std::string>(expected, expected + count));

    // HTTP/1.0 without Host
    r = runRaw(router, server,
        "GET /cgi/docs/app.py HTTP/1.0\r\n\r\n");

    assert(r.kind == CGI_REQUIRED);
    assert(r.cgi.environment.size() == 10);
    assert(envSet(r).count("SERVER_NAME=127.0.0.1"));
    assert(envSet(r).count("SERVER_PROTOCOL=HTTP/1.0"));
    assert(envSet(r).count("PATH_INFO="));
    assert(envSet(r).count("QUERY_STRING="));
    assert(envSet(r).count("CONTENT_LENGTH="));

    // Directory POST without trailing slash
    r = runRaw(router, server,
        "POST /cgi/docs HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Content-Type:\r\n"
        "Content-Length: 5\r\n\r\n"
        "hello");

    assert(r.kind == CGI_REQUIRED);
    assert(r.cgi.body == "hello");
    assert(envSet(r).count("SCRIPT_NAME=" + app));
    assert(envSet(r).count("CONTENT_TYPE="));

    // Directory GET with CGI index
    r = run(router, server, "GET", "/cgi/docs/");

    assert(r.kind == CGI_REQUIRED);
    assert(envSet(r).count("SCRIPT_NAME=" + app));

    // Directory POST with CGI index
    r = run(router, server, "POST", "/cgi/docs/");

    assert(r.kind == CGI_REQUIRED);
    assert(envSet(r).count("SCRIPT_NAME=" + app));

    // Root mapping and excluded duplicate headers
    r = runRaw(router, server,
        "GET /site/docs/app.py/?q=%00 HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "X-Skip: A\r\n"
        "X-Skip: B\r\n"
        "Connection: X-Skip\r\n\r\n");

    assert(r.kind == CGI_REQUIRED);
    assert(envSet(r).count("SCRIPT_NAME=/site/docs/app.py"));
    assert(envSet(r).count("PATH_INFO=/"));
    assert(envSet(r).count("QUERY_STRING=q=%00"));
    assert(r.cgi.environment.size() == 11);

    // PATH_INFO is not a filesystem path. Connection affects only HTTP_* variables.
    r = runRaw(router, server,
        "POST /cgi/docs/app.py/missing.py/foo/?q=%00 HTTP/1.9\r\n"
        "Host: Example.org:80\r\nConnection: , X-First ,\tX-SECOND, ,\r\n"
        "Connection: Content-Type, X-Third\r\nX-First: a\r\nx-first: b\r\n"
        "X-Second: c\r\nX-Third: d\r\nContent-Type:\t\r\n"
        "Transfer-Encoding: chunked\r\n\r\n0\r\n\r\n");
    assert(r.kind == CGI_REQUIRED);
    assert(envSet(r).count("PATH_INFO=/missing.py/foo/"));
    assert(envSet(r).count("QUERY_STRING=q=%00"));
    assert(envSet(r).count("SERVER_PROTOCOL=HTTP/1.9"));
    assert(envSet(r).count("CONTENT_LENGTH="));
    assert(envSet(r).count("CONTENT_TYPE="));
    assert(r.cgi.environment.size() == 12);
    checkResponse(runRaw(router, server,
        "GET /cgi/docs/app.py HTTP/1.1\r\nHost: localhost\r\nX-Foo:\r\nx-foo: b\r\n\r\n"),
        server, "400 Bad Request");
    checkResponse(run(router, server, "GET", "/cgi/docs/index.html/extra"), server, "404 Not Found");

    // Directory GET redirect
    checkRedirect(
        run(router, server, "GET", "/cgi/docs"),
        server,
        "301 Moved Permanently",
        "http://localhost:8080/cgi/docs/");

    // Missing index with autoindex enabled
    assert(run(router, server, "GET", "/cgi/").kind
        == AUTOINDEX_REQUIRED);

    // Static file in CGI location
    assert(run(router, server, "GET", "/cgi/docs/index.html").kind
        == FILE_READ_REQUIRED);

    // Directory POST without index
    checkResponse(
        run(router, server, "POST", "/cgi/"),
        server, "403 Forbidden");

    // Missing CGI script
    checkResponse(
        run(router, server, "POST", "/cgi/missing.py"),
        server, "404 Not Found");

    // POST to non-CGI file
    std::string h = checkResponse(
        run(router, server, "POST", "/cgi/docs/index.html"),
        server, "405 Method Not Allowed");

    assert(h.find("\r\nallow: GET\r\n") != std::string::npos);

    // POST-only location with non-CGI index
    h = checkResponse(
        run(router, server, "POST", "/only/"),
        server, "405 Method Not Allowed");

    assert(h.find("\r\nallow: \r\n") != std::string::npos);

    // Duplicate forwarded headers
    checkResponse(
        runRaw(router, server,
            "GET /cgi/docs/app.py HTTP/1.1\r\n"
            "Host: localhost\r\n"
            "X-Test: A\r\n"
            "x-test: A\r\n\r\n"),
        server, "400 Bad Request");
}

int main()
{
    ConfigParser parser;
    const Config config =
        parser.parse("tests/fixtures/router/router.conf");

    assert(config.getServers().size() == 1);

    const ServerConfig& server = config.getServers()[0];

    Router router;

    testFiles(router, server);
    testErrors(router, server);
    testRedirects(router, server);
    testDelete(router);
    testUploads(router, server);
    testMultipartBoundaries(router, server);
    testCgi(router, server);

    std::cout << "Router tests passed" << std::endl;

    return 0;
}
