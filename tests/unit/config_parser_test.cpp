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
    assert(server.getLocations().size() == 1);

    const LocationConfig& location = server.getLocations()[0];

    assert(location.getPath() == "/");
    assert(location.getIndex() == "index.html");
    assert(location.getAllowedMethods().count("GET") == 1);
    assert(location.getAutoindex() == false);
}
