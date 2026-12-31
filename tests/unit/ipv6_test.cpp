#include "TestDirectory.hpp"
#include "common/IpAddress.hpp"
#include "config/ConfigParser.hpp"

#include <cassert>
#include <iostream>
#include <stdexcept>
#include <string>

static void testAddresses()
{
    const std::string valid[] = {
        "::", "::1", "2001:db8::", "2001:DB8::1",
        "1:2:3:4:5:6:7:8", "1:2:3:4:5:6:7::",
        "ffff:ffff:ffff:ffff:ffff:ffff:255.255.255.255",
        "1:2:3:4:5::0.0.0.0", "::255.255.255.255",
        "::ffff:192.0.2.1", "1:2:3:4:5:6:192.0.2.1"
    };
    const std::string invalid[] = {
        "", "bad", "[::1]", ":", ":::", "1::2::3", "12345::1", "g::1",
        "1:2:3:4:5:6:7", "1:2:3:4:5:6:7:8:9", "1:2:3:4:5:6:7:8::",
        "::ffff:256.0.0.1", "::ffff:01.0.0.1", "::ffff:192.0.2",
        "1:2:3:4:5:6::192.0.2.1", "1:2:3:4:5:192.0.2.1",
        "::ffff:192.0.2.1.", "::ffff:192..2.1", "::ffff:192.0.2.0001",
        "ffff:ffff:ffff:ffff:ffff:ffff:255.255.255.2550", std::string("::1\0", 4),
        "192.0.2.1::", "::192.0.2.1:1"
    };

    std::size_t i = 0;
    while (i < sizeof(valid) / sizeof(valid[0]))
    {
        assert(IpAddress::isValidIpv6Address(valid[i]));
        ++i;
    }

    i = 0;
    while (i < sizeof(invalid) / sizeof(invalid[0]))
    {
        assert(IpAddress::isValidIpv6Address(invalid[i]) == false);
        ++i;
    }
}

static void checkRedirect(TestDirectory& dir, const std::string& url, const std::string& expectedError)
{
    const std::string path = dir.write("redirect.conf", "server { location / { return 302 " + url + "; } }\n");
    ConfigParser parser;
    try
    {
        const Config config = parser.parse(path);
        assert(expectedError.empty());
        assert(config.getServers().size() == 1);
        const ServerConfig& server = config.getServers()[0];
        assert(server.getLocations().size() == 1);
        const LocationConfig& location = server.getLocations()[0];
        assert(location.getKind() == LocationConfig::REDIRECT);
        assert(location.getRedirectCode() == 302);
        assert(location.getRedirectUrl() == url);
    }
    catch (const std::runtime_error& error)
    {
        assert(expectedError.empty() == false);
        assert(std::string(error.what()).find(expectedError) != std::string::npos);
    }
}

static void testRedirects(TestDirectory& dir)
{
    checkRedirect(dir, "http://[::1]:8080/", "");
    checkRedirect(dir, "https://[2001:db8::1]/", "");
    checkRedirect(dir, "http://[::ffff:192.0.2.1]/", "");
    checkRedirect(dir, "http://[::1]:65535/", "");
    checkRedirect(dir, "http://example.com/", "");
    checkRedirect(dir, "http://[bad]/", "Invalid redirect host");
    checkRedirect(dir, "http://[1::2::3]/", "Invalid redirect host");
    checkRedirect(dir, "http://[12345::1]/", "Invalid redirect host");
    checkRedirect(dir, "http://[::ffff:256.0.0.1]/", "Invalid redirect host");
    checkRedirect(dir, "http://[]/", "Invalid redirect host");
    checkRedirect(dir, "http://[::1/", "Invalid redirect host");
    checkRedirect(dir, "http://[::1]extra/", "Invalid redirect host");
    checkRedirect(dir, "http://[::1]:0/", "redirect port");
    checkRedirect(dir, "http://[::1]:65536/", "redirect port");
    // Valid brackets in IPv6 host
    checkRedirect(dir, "http://user@[::1]/", "");

    // Percent-encoded brackets
    checkRedirect(dir, "https://example.com/a%5Bb%5D", "");

    // Invalid brackets in path
    checkRedirect(dir, "https://example.com/a[b]",
                "Invalid redirect URL");

    // Invalid brackets in query
    checkRedirect(dir, "https://example.com/?q=[x]",
                "Invalid redirect URL");

    // Invalid brackets in userinfo
    checkRedirect(dir, "http://u[x]@example.com/",
                "Invalid redirect URL");
}

int main()
{
    testAddresses();
    TestDirectory dir;
    testRedirects(dir);
    std::cout << "IPv6 tests passed" << std::endl;
    return 0;
}
