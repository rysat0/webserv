#include "common/IpAddress.hpp"
#include "config/ConfigParser.hpp"

#include <cassert>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

static void testAddresses()
{
    const std::string valid[] = {
        "::", "::1", "2001:db8::", "2001:DB8::1",
        "1:2:3:4:5:6:7:8", "1:2:3:4:5:6:7::",
        "::ffff:192.0.2.1", "1:2:3:4:5:6:192.0.2.1"
    };
    const std::string invalid[] = {
        "", "bad", "[::1]", ":", ":::", "1::2::3", "12345::1", "g::1",
        "1:2:3:4:5:6:7", "1:2:3:4:5:6:7:8:9", "1:2:3:4:5:6:7:8::",
        "::ffff:256.0.0.1", "::ffff:01.0.0.1", "::ffff:192.0.2",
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

static void checkRedirect(const std::string& path, const std::string& url,
                          const std::string& expectedError)
{
    std::ofstream file(path.c_str());
    file << "server { location / { return 302 " << url << "; } }\n";
    file.close();
    assert(file.good());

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

static void testRedirects(const std::string& path)
{
    checkRedirect(path, "http://[::1]:8080/", "");
    checkRedirect(path, "https://[2001:db8::1]/", "");
    checkRedirect(path, "http://[::ffff:192.0.2.1]/", "");
    checkRedirect(path, "http://[::1]:65535/", "");
    checkRedirect(path, "http://example.com/", "");
    checkRedirect(path, "http://[bad]/", "Invalid redirect host");
    checkRedirect(path, "http://[1::2::3]/", "Invalid redirect host");
    checkRedirect(path, "http://[12345::1]/", "Invalid redirect host");
    checkRedirect(path, "http://[::ffff:256.0.0.1]/", "Invalid redirect host");
    checkRedirect(path, "http://[]/", "Invalid redirect host");
    checkRedirect(path, "http://[::1/", "Invalid redirect host");
    checkRedirect(path, "http://[::1]extra/", "Invalid redirect host");
    checkRedirect(path, "http://[::1]:0/", "redirect port");
    checkRedirect(path, "http://[::1]:65536/", "redirect port");
    // Valid brackets in IPv6 host
    checkRedirect(path, "http://user@[::1]/", "");

    // Percent-encoded brackets
    checkRedirect(path, "https://example.com/a%5Bb%5D", "");

    // Invalid brackets in path
    checkRedirect(path, "https://example.com/a[b]",
                "Invalid redirect URL");

    // Invalid brackets in query
    checkRedirect(path, "https://example.com/?q=[x]",
                "Invalid redirect URL");

    // Invalid brackets in userinfo
    checkRedirect(path, "http://u[x]@example.com/",
                "Invalid redirect URL");
}

int main()
{
    testAddresses();
    const std::string path = "redirect.conf";
    std::ifstream existing(path.c_str());
    if (existing.good())
    {
        std::cerr << "Run in an empty temporary directory" << std::endl;
        return 1;
    }
    testRedirects(path);
    std::cout << "IPv6 tests passed" << std::endl;
    return 0;
}
