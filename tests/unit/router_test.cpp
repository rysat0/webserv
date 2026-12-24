#include "http/Router.hpp"
#include "config/ConfigParser.hpp"
#include "cgi/CgiTypes.hpp"

#include <cassert>
#include <iostream>
#include <string>
#include <vector>

struct Result
{
    RouteResult kind;
    HttpResponse response;
    FileReadRequest file;
    AutoindexRequest listing;
};

static Result run(Router& router, const ServerConfig& server,
                  const std::string& method, const std::string& target)
{
    const std::string raw = method + " " + target + " HTTP/1.1\r\n"
        "Host: localhost:8080\r\nContent-Length: 0\r\n\r\n";

    HttpRequest request(1024);
    request.appendData(raw.data(), raw.size());
    assert(request.getState() == HttpRequest::COMPLETE);

    ConnectionInfo connection = {"127.0.0.1", "127.0.0.1", 8080};
    CgiRequest cgi;
    FileWriteRequest write;
    Result result;
    result.response.setHeader("X-Old", "stale");
    result.kind = router.route(request, server, connection, result.response,
                               cgi, result.file, write, result.listing);
    return result;
}

static std::string checkResponse(Result result, const ServerConfig& server,
                                 const std::string& status)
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

static void checkRedirect(Result result, const ServerConfig& server,
                          const std::string& status, const std::string& url)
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

    std::string headers = checkResponse(run(router, server, "POST", "/docs/missing"),
                                        server, "405 Method Not Allowed");
    assert(headers.find("\r\nallow: GET, DELETE\r\n") != std::string::npos);

    headers = checkResponse(run(router, server, "DELETE", "/old"),
                            server, "405 Method Not Allowed");
    assert(headers.find("\r\nallow: GET\r\n") != std::string::npos);
    assert(headers.find("\r\nlocation:") == std::string::npos);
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

// Replace these expectations when implementing POST and DELETE.
static void testPendingMethods(Router& router, const ServerConfig& server)
{
    checkResponse(run(router, server, "POST", "/upload"), server, "501 Not Implemented");
    checkResponse(run(router, server, "DELETE", "/docs/missing"), server, "501 Not Implemented");
}

int main()
{
    ConfigParser parser;
    const Config config = parser.parse("tests/fixtures/router/router.conf");
    assert(config.getServers().size() == 1);
    const ServerConfig& server = config.getServers()[0];
    Router router;
    testFiles(router, server);
    testErrors(router, server);
    testRedirects(router, server);
    testPendingMethods(router, server);
    std::cout << "Router tests passed" << std::endl;
    return 0;
}
