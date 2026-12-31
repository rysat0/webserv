#include "http/HttpRequest.hpp"

#include <cassert>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>

static const std::string getLine = "GET / HTTP/1.1\r\n";
static const std::string host = "Host: localhost\r\n";
static const std::string post = "POST / HTTP/1.1\r\n" + host;
static const std::string chunked = post + "Transfer-Encoding: chunked\r\n\r\n";
static const int complete = 0;
static const int incomplete = -1;
static std::size_t cases = 0;

static void verify(const HttpRequest& request, int expected, const std::string& body)
{
    if (expected == complete || expected == incomplete)
        assert(request.getErrorCode() == 0);
    if (expected == complete)
    {
        assert(request.getState() == HttpRequest::COMPLETE);
        assert(request.getBody() == body);
    }
    else if (expected == incomplete)
        assert(request.getState() == HttpRequest::INCOMPLETE);
    else
    {
        assert(request.getState() == HttpRequest::ERROR);
        assert(request.getErrorCode() == expected);
    }
}

// Check both a single read and byte-at-a-time delivery.
static void check(const std::string& raw, int expected, const std::string& body = "", std::size_t limit = 1024)
{
    HttpRequest whole(limit);
    whole.appendData(raw.data(), raw.size());
    verify(whole, expected, body);

    HttpRequest fragmented(limit);
    std::size_t i = 0;
    while (i < raw.size())
    {
        fragmented.appendData(raw.data() + i, 1);
        ++i;
    }
    verify(fragmented, expected, body);
    ++cases;
}

static void testRequestLine()
{
    const std::string suffix = "\r\n" + host + "\r\n";
    check("GET / HTTP/1.0\r\n\r\n", complete);
    check("DELETE / HTTP/1.9" + suffix, complete);
    check("GET / HTTP/2.0" + suffix, 505);
    check("get / HTTP/1.1" + suffix, 501);
    check("PUT / HTTP/1.1" + suffix, 501);
    const std::string bad[] = {
        "", "GET", " GET / HTTP/1.1", "GET  / HTTP/1.1", "GET /  HTTP/1.1",
        "GET / HTTP/1.1 ", "GET\t/ HTTP/1.1", "G@T / HTTP/1.1", "GET / HTTP/1.10",
        "GET / http/1.1", "GET / HTTP/1.x", "GET * HTTP/1.1", "GET http://a/ HTTP/1.1"
    };
    std::size_t i = 0;
    while (i < sizeof(bad) / sizeof(bad[0]))
    {
        check(bad[i] + suffix, 400);
        ++i;
    }
    check("GET / HTTP/1.1\n", 400);
    check("GET / HTTP/1.1\rX", 400);
    check("GET / HTTP/1.1\r", incomplete);
}

static void testTargets()
{
    struct Target { std::string raw, path, query; };
    const Target targets[] = {
        {"/", "/", ""}, {"/a//b/./c/../", "/a/b/", ""},
        {"/a/%2e%2e/b", "/b", ""}, {"/a%2fb", "/a/b", ""},
        {"/%252F", "/%2F", ""}, {"/a+b", "/a+b", ""},
        {"/a%3Fb?q=a%20b?x", "/a?b", "q=a%20b?x"}, {"/?x=%00", "/", "x=%00"},
        {"/.hidden/file..txt", "/.hidden/file..txt", ""},
        {"/a/.", "/a/", ""}, {"/a/b/..", "/a/", ""}
    };
    std::size_t i = 0;
    while (i < sizeof(targets) / sizeof(targets[0]))
    {
        const std::string raw = "GET " + targets[i].raw + " HTTP/1.1\r\n" + host + "\r\n";
        HttpRequest request(1024);
        request.appendData(raw.data(), raw.size());
        verify(request, complete, "");
        assert(request.getPath() == targets[i].path);
        assert(request.getQueryString() == targets[i].query);
        ++i;
        ++cases;
    }
    const std::string bad[] = {
        "/%00", "/%", "/%0", "/%GZ", "/?bad=%x0", "/../x", "/%2e%2e/x",
        "/#x", "/?a=#", "/\x7f", "/\xff", "/a[b]"
    };
    i = 0;
    while (i < sizeof(bad) / sizeof(bad[0]))
    {
        check("GET " + bad[i] + " HTTP/1.1\r\n" + host + "\r\n", 400);
        ++i;
    }
}

static void testHeaders()
{
    const std::string raw = getLine + host + "X-TeST: \tAa:\tB \t\r\nx-test: two\r\n\r\n";
    HttpRequest request(1024);
    request.appendData(raw.data(), raw.size());
    verify(request, complete, "");
    assert(request.getHeaders().size() == 3);
    assert(request.getHeaders()[1].first == "x-test");
    assert(request.getHeaders()[2].second == "two");
    assert(request.getHeader("X-TEST") == "Aa:\tB");
    assert(request.getHeader("missing").empty());
    ++cases;
    check(getLine + host + "X:\t \r\n\r\n", complete);
    const std::string bad[] = {
        "X : a", "X\t: b", ": a", "X@Y: a", "X", " X: a", "\tX: a",
        "X: \177", "X: \001", std::string("X: ") + char(0), "X: a\r\n\tb",
        "Content-Type:\r\ncontent-type: text/plain"
    };
    std::size_t i = 0;
    while (i < sizeof(bad) / sizeof(bad[0]))
    {
        check(getLine + host + bad[i] + "\r\n\r\n", 400);
        ++i;
    }
}

static void testHost()
{
    const std::string valid[] = {
        "localhost", "Ex-Ample.com.", "a.b:1", "localhost:65535", "0.0.0.0",
        "255.255.255.255:80", "\t test-host. \t", "999.example.com"
    };
    const std::string invalid[] = {
        "", ":80", "localhost:", "a:0", "a:65536", "a:-1", "a:1:2", "a:abc",
        "a..b", "a..", ".a", ".", "-ab", "ab-", "ab_.com", "x y", "x\ty",
        "[::1]", "::1", "x%20y", "x/y", "x@y", "http://x", "256.0.0.1", "1.2.3.999"
    };
    std::size_t i = 0;
    while (i < sizeof(valid) / sizeof(valid[0]))
    {
        check(getLine + "Host: " + valid[i] + "\r\n\r\n", complete);
        ++i;
    }
    i = 0;
    while (i < sizeof(invalid) / sizeof(invalid[0]))
    {
        check(getLine + "Host: " + invalid[i] + "\r\n\r\n", 400);
        ++i;
    }
    check(getLine + "\r\n", 400);
    check("GET / HTTP/1.9\r\n\r\n", 400);
    check("GET / HTTP/1.0\r\nHost:\r\n\r\n", 400);
    check(getLine + host + "hOsT: localhost\r\n\r\n", 400);
}

static void testContentLength()
{
    const std::string prefix = post + "Content-Length: ";
    const std::string bad[] = {"", "-1", "+1", "1,1", "1 0", "1.0", std::string(100, '9')};
    std::size_t i = 0;
    while (i < sizeof(bad) / sizeof(bad[0]))
    {
        check(prefix + bad[i] + "\r\n\r\n", 400);
        ++i;
    }
    check(prefix + "0\r\n\r\nextra", complete);
    check(prefix + "003\r\n\r\nabc", complete, "abc", 3);
    check(prefix + "3\r\n\r\nab", incomplete);
    check(prefix + "4\r\n\r\n", 413, "", 3);
    check(prefix + "0\r\ncontent-length: 0\r\n\r\n", 400);
}

static void testConnectionAndExpect()
{
    const std::string valid[] = {"", "close", "keep-alive", ",,,", " ,\t, ", ",a,, b,",
        "a\t,\tb", "X-Thing, close", "a\r\nConnection: b"};
    const std::string invalid[] = {"a b", "a;b", "a=b", "a, @x",
        "a\r\nConnection: bad name", "bad name\r\nConnection: close", "\"a\""};
    std::size_t i = 0;
    while (i < sizeof(valid) / sizeof(valid[0]))
    {
        check(post + "Connection: " + valid[i] + "\r\n\r\n", complete);
        ++i;
    }
    i = 0;
    while (i < sizeof(invalid) / sizeof(invalid[0]))
    {
        check(post + "Connection: " + invalid[i] + "\r\n\r\n", 400);
        ++i;
    }
    const std::string expect = "Expect: 100-continue\r\n";
    check("POST / HTTP/1.0\r\n" + expect + "\r\n", complete);
    check("POST / HTTP/1.9\r\n" + host + expect + "\r\n", 417);
    check(getLine + expect + "\r\n", 400);
    check(post + "Expect:\r\n" + expect + "\r\n", 417);
    check(post + expect + "Content-Length: 4\r\n\r\n", 413, "", 3);
    check(post + "Content-Length: 4\r\nConnection: a b\r\n" + expect + "\r\n", 400, "", 3);
}

static void testTransferEncoding()
{
    struct Encoding { std::string value; int expected; };
    const Encoding tests[] = {
        {"chunked", complete}, {"CHUNKED", complete}, {"ChUnKeD", complete},
        {", chunked , ,", complete}, {"\t,\tchunked\t", complete},
        {"gzip, chunked", 501}, {"GZip, CHUNKED", 501}, {"gzip; a=b, chunked", 501},
        {"foo ; key = \"x,y\" , chunked", 501}, {"x;a=\"a\\\"b\";b=c,chunked", 501},
        {"gzip,,deflate,chunked", 501}, {"", 400}, {", ,", 400}, {"gzip", 400},
        {"chunked, gzip", 400}, {"chunked, chunked", 400}, {"chunked; a=b", 400},
        {"gzip;foo, chunked", 400}, {"gzip; =bar, chunked", 400}, {"gzip; a=, chunked", 400},
        {"gzip; a=\"oops, chunked", 400}, {"gzip chunked", 400}, {"@,chunked", 400},
        {"gzip, chunked; foo=bar", 400}, {"chunked\r\nTransfer-Encoding: chunked", 400},
        {"chunked\r\nContent-Length: 0", 400}, {"gzip, chunked\r\nConnection: a b", 400},
        {"gzip, chunked\r\nExpect: 100-continue", 501}
    };
    std::size_t i = 0;
    while (i < sizeof(tests) / sizeof(tests[0]))
    {
        check(post + "Transfer-Encoding: " + tests[i].value + "\r\n\r\n3\r\nabc\r\n0\r\n\r\n",
              tests[i].expected, "abc");
        ++i;
    }
    check("POST / HTTP/1.0\r\nTransfer-Encoding: chunked\r\n\r\n", 400);
}

static void testAllSplits(const std::string& raw, const std::string& body)
{
    std::size_t i = 0;
    while (i <= raw.size())
    {
        HttpRequest request(body.size());
        request.appendData(raw.data(), i);
        if (i < raw.size())
            assert(request.getState() == HttpRequest::INCOMPLETE);
        const std::string tail = raw.substr(i) + "extra";
        request.appendData(tail.data(), tail.size());
        verify(request, complete, body);
        ++i;
    }
    ++cases;
}

static void checkErrorAtEverySplit(const std::string& raw, int code)
{
    std::size_t split = 0;
    while (split <= raw.size())
    {
        HttpRequest request(4);
        request.appendData(raw.data(), split);
        request.appendData(raw.data() + split, raw.size() - split);
        verify(request, code, "");
        const std::string body = request.getBody();
        request.appendData(getLine.data(), getLine.size());
        verify(request, code, "");
        assert(request.getBody() == body);
        ++split;
    }
    ++cases;
}

static void testErrorPriority()
{
    const std::string expect = "Expect: 100-continue\r\n\r\n";
    const std::string large = "Content-Length: 5\r\n";
    const std::string unsupported = "Transfer-Encoding: gzip, chunked\r\n";
    checkErrorAtEverySplit(post + large + "Connection: bad name\r\n" + expect, 400);
    checkErrorAtEverySplit(post + large + expect, 413);
    checkErrorAtEverySplit(post + unsupported + "Connection: bad name\r\n" + expect, 400);
    checkErrorAtEverySplit(post + unsupported + expect, 501);
    checkErrorAtEverySplit(post + "Transfer-Encoding: chunked\r\n" + expect + "X\r\n", 417);
    checkErrorAtEverySplit(chunked + "2\r\nab\r\n3\r\n", 413);
    checkErrorAtEverySplit(chunked + "2\r\nab\r\n0\r\nBad : x\r\n\r\n", 400);
}

static void testLimits()
{
    // Include CRLF in the request line and the final empty line in headers.
    const std::string line = "GET /" + std::string(8192 - 16, 'a') + " HTTP/1.1\r\n";
    const std::string fields = host + "X:" + std::string(32768 - host.size() - 6, 'b') + "\r\n\r\n";
    assert(line.size() == 8192);
    assert(fields.size() == 32768);
    check(line + fields, complete);
    check("GET /a" + line.substr(5) + fields, 414);
    check("GET /" + std::string(8192 - 5, 'a'), incomplete);
    check("GET /" + std::string(8192 - 4, 'a'), 414);
    check(getLine + "X:" + std::string(32766, 'b'), incomplete);
    check(getLine + "X:" + std::string(32767, 'b'), 431);
}

static void testReleaseBody()
{
    HttpRequest request(3);
    const std::string first = "POST /x?q=1 HTTP/1.9\r\n" + host + "Content-Length: 3\r\n\r\na";
    request.appendData(first.data(), first.size());
    request.releaseBody();
    assert(request.getState() == HttpRequest::INCOMPLETE);
    assert(request.getBody() == "a");
    request.appendData("\0bx", 3);
    verify(request, complete, std::string("a\0b", 3));
    request.releaseBody();
    request.releaseBody();
    request.appendData("ignored", 7);
    verify(request, complete, "");
    assert(request.getMethod() == "POST");
    assert(request.getPath() == "/x");
    assert(request.getQueryString() == "q=1");
    assert(request.getVersion() == "HTTP/1.9");
    assert(request.getHeader("hOsT") == "localhost");
    assert(request.getHeader("Content-Length") == "3");
    ++cases;

    HttpRequest failed(3);
    const std::string bad = chunked + "1\r\naX";
    failed.appendData(bad.data(), bad.size());
    verify(failed, 400, "");
    const std::string before = failed.getBody();
    failed.releaseBody();
    failed.appendData("ignored", 7);
    verify(failed, 400, "");
    assert(failed.getBody() == before);
    ++cases;
}

static void checkChunk(const std::string& data, int code, const std::string& body = "", std::size_t limit = 10)
{
    check(chunked + data, code, body, limit);
}

static void testChunks()
{
    checkChunk("0\r\n\r\n", complete);
    checkChunk("00\r\n\r\n", complete);
    checkChunk("0A\r\n0123456789\r\n0\r\n\r\n", complete, "0123456789");
    checkChunk("a\r\n0123456789\r\n0\r\n\r\n", complete, "0123456789");
    checkChunk("1;flag;foo=bar\r\nx\r\n0;end\r\n\r\n", complete, "x");
    checkChunk("1 \t; foo = \"a;b\\\"c\"\r\nx\r\n0\r\n\r\n", complete, "x");
    const std::string bad[] = {"", "-1", "+1", "0x1", "g", " 1", "1 ", "1;", "1;=b",
        "1;a=", "1;a=\"open", "1;a=@","1;foo;","1;foo=bar baz","B;="};
    std::size_t i = 0;
    while (i < sizeof(bad) / sizeof(bad[0]))
    {
        checkChunk(bad[i] + "\r\n", 400);
        ++i;
    }
    std::ostringstream hex;
    hex << std::hex << std::numeric_limits<std::size_t>::max();
    checkChunk(hex.str() + "\r\n", 413);
    checkChunk(hex.str() + "0\r\n", 400);
    checkChunk("B\r\n", 413);
    checkChunk("2\r\nab\r\n2\r\n", 413, "", 3);
    checkChunk("2\r\nab\r\n1\r\nc\r\n0\r\n\r\n", complete, "abc", 3);
    checkChunk("1\r\na\r", incomplete);
    checkChunk("1\r\na\n", 400);
    checkChunk("1\r\na\rx", 400);
    checkChunk("0\r\n", incomplete);
    checkChunk("0\r\nHost: changed\r\nHost: other\r\nContent-Length: abc\r\n\r\n", complete);
    checkChunk("0\r\nX : a\r\n\r\n", 400);
    checkChunk("0\r\n X: a\r\n\r\n", 400);
    checkChunk("0;" + std::string(8188, 'a') + "\r\n\r\n", complete);
    checkChunk("0;" + std::string(8189, 'a') + "\r\n\r\n", 400);
    std::string prefix;
    // Four extensions of 8000 bytes leave 768 bytes for the last one.
    i = 0;
    while (i < 4)
    {
        prefix += "1;" + std::string(7999, 'a') + "\r\nx\r\n";
        ++i;
    }
    checkChunk(prefix + "0;" + std::string(767, 'b') + "\r\n\r\n", complete, "xxxx");
    checkChunk(prefix + "0;" + std::string(768, 'b') + "\r\n\r\n", 400);
    checkChunk("0\r\nX:" + std::string(32762, 'a') + "\r\n\r\n", complete);
    checkChunk("0\r\nX:" + std::string(32763, 'a') + "\r\n\r\n", 431);

    HttpRequest request(10);
    const std::string raw = chunked + "0\r\nHost: other\r\nX-Trailer: a\r\n\r\n";
    request.appendData(raw.data(), raw.size());
    verify(request, complete, "");
    assert(request.getHeader("Host") == "localhost");
    assert(request.getHeaders().size() == 2);
    ++cases;
}

static void testOriginalFragments()
{
    HttpRequest postRequest(1024);

    const char first[] =
        "POST / HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Content-Length: 3\r\n"
        "\r\n"
        "a";
    postRequest.appendData(first, sizeof(first) - 1);
    assert(postRequest.getState() == HttpRequest::INCOMPLETE);

    const char second[] = { '\0', 'b', 'x' };
    postRequest.appendData(second, sizeof(second));
    assert(postRequest.getState() == HttpRequest::COMPLETE);
    assert(postRequest.getBody() == std::string("a\0b", 3));

    HttpRequest chunkedRequest(1024);

    const char chunkedHeaders[] =
        "POST / HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Transfer-Encoding: chunked\r\n"
        "\r\n";
    chunkedRequest.appendData(chunkedHeaders, sizeof(chunkedHeaders) - 1);
    assert(chunkedRequest.getState() == HttpRequest::INCOMPLETE);

    const char firstChunk[] = "3\r\nabc\r";
    chunkedRequest.appendData(firstChunk, sizeof(firstChunk) - 1);
    assert(chunkedRequest.getState() == HttpRequest::INCOMPLETE);

    const char lastChunk[] = "\n0\r\n";
    chunkedRequest.appendData(lastChunk, sizeof(lastChunk) - 1);
    assert(chunkedRequest.getState() == HttpRequest::INCOMPLETE);

    const char end[] = "\r\n";
    chunkedRequest.appendData(end, sizeof(end) - 1);
    assert(chunkedRequest.getState() == HttpRequest::COMPLETE);
    assert(chunkedRequest.getBody() == "abc");

    assert(postRequest.getMethod() == "POST");
    assert(postRequest.getPath() == "/");
    assert(postRequest.getHeader("hOsT") == "localhost");

    postRequest.releaseBody();
    assert(postRequest.getBody().empty());
    assert(postRequest.getState() == HttpRequest::COMPLETE);
    assert(postRequest.getHeader("Host") == "localhost");
    cases += 2;
}

int main()
{
    testOriginalFragments();
    testRequestLine();
    testTargets();
    testHeaders();
    testHost();
    testContentLength();
    testConnectionAndExpect();
    testTransferEncoding();
    testLimits();
    testErrorPriority();
    testAllSplits(chunked + "3;key=\"a;b\"\r\nabc\r\n0;done\r\nX-End: yes\r\n\r\n", "abc");
    testReleaseBody();
    testChunks();

    const std::string body("a\0b\r\n", 5);
    testAllSplits(post + "Content-Length: 5\r\n\r\n" + body, body);
    testAllSplits(chunked + "2\r\n" + body.substr(0, 2) + "\r\n3\r\n"
                  + body.substr(2) + "\r\n0\r\n\r\n", body);
    std::cout << "HttpRequest: " << cases << " cases passed" << std::endl;
    return 0;
}
