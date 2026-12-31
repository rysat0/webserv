#include "config/ConfigParser.hpp"

#include <cassert>

int main()
{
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
