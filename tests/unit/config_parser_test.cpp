#include "TestDirectory.hpp"
#include "config/ConfigParser.hpp"

#include <cassert>
#include <cstdlib>
#include <stdexcept>
#include <string>

static void expectFailure(ConfigParser& parser, const std::string& path, const std::string& message)
{
    try
    {
        parser.parse(path);
    }
    catch (const std::runtime_error& error)
    {
        assert(std::string(error.what()).find(message) != std::string::npos);
        return;
    }
    assert(false);
}

static void testDefaultsAndReuse()
{
    TestDirectory dir;
    const std::string path = dir.write("servers.conf",
        "# Defaults and explicit values\r\n"
        "server { location / { root .; } }\r\n"
        "server { listen 127.000.0.1:08123; client_max_body_size 17;"
        " error_page 404 missing.html; location /app { root .; } }");
    ConfigParser parser;
    expectFailure(parser, path + '\0' + ".bak", "NUL byte");
    expectFailure(parser, dir.write("broken.conf", "server {"), "Expected");
    const Config config = parser.parse(path);
    assert(config.getServers().size() == 2);
    const ServerConfig& first = config.getServers()[0];
    const ServerConfig& second = config.getServers()[1];
    assert(first.getHost() == "0.0.0.0" && first.getPort() == 8000);
    assert(first.getClientMaxBodySize() == 1048576);
    assert(first.getErrorPages().empty());
    assert(first.getLocations().at(0).getIndex() == "index.html");
    assert(first.getLocations().at(0).getAllowedMethods().count("GET") == 1);
    assert(second.getHost() == "127.0.0.1" && second.getPort() == 8123);
    assert(second.getClientMaxBodySize() == 17);
    const std::string base = path.substr(0, path.rfind('/') + 1);
    assert(second.getErrorPages().count(404) == 1);
    assert(second.getErrorPages().find(404)->second == base + "missing.html");
    assert(second.getLocations().at(0).getBasePath() == base + ".");

    // Absolute paths must work even when the relative path base is unavailable.
    const char* pwd = std::getenv("PWD");
    assert(pwd != NULL);
    const std::string original(pwd);
    const char* invalid[] = {NULL, "", "relative", "/", path.c_str()};
    std::size_t i = 0;
    while (i < sizeof(invalid) / sizeof(invalid[0]))
    {
        int status;
        if (invalid[i] == NULL)
            status = ::unsetenv("PWD");
        else
            status = ::setenv("PWD", invalid[i], 1);
        assert(status == 0);
        expectFailure(parser, "./conf/default.conf", "absolute config path");
        const Config parsed = parser.parse(path);
        assert(parsed.getServers().size() == 2);
        ++i;
    }
    const int restored = ::setenv("PWD", original.c_str(), 1);
    assert(restored == 0);
    assert(first.getPort() == 8000);
}

int main()
{
    testDefaultsAndReuse();
    ConfigParser parser;
    const Config config = parser.parse("./conf/default.conf");

    assert(config.getServers().size() == 1);

    const ServerConfig& server = config.getServers()[0];

    assert(server.getHost() == "127.0.0.1");
    assert(server.getPort() == 8080);
    assert(server.getClientMaxBodySize() == 1048576);
    assert(server.getLocations().size() == 2);

    const LocationConfig& location = server.getLocations()[0];

    assert(location.getPath() == "/");
    assert(location.getIndex() == "index.html");
    assert(location.getAllowedMethods().count("GET") == 1);
    assert(location.getAutoindex() == false);

    const LocationConfig& cgi = server.getLocations()[1];

    assert(cgi.getPath() == "/cgi/");
    assert(cgi.getKind() == LocationConfig::SERVE);
    assert(cgi.getPathMode() == LocationConfig::ALIAS);

    assert(cgi.getAllowedMethods().size() == 2);
    assert(cgi.getAllowedMethods().count("GET") == 1);
    assert(cgi.getAllowedMethods().count("POST") == 1);

    assert(cgi.getCgiExtension() == ".py");
    assert(cgi.getCgiInterpreter() == "/usr/bin/python3");
    assert(cgi.getAutoindex() == false);
}
