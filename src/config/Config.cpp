#include "config/Config.hpp"

Config::Config()
{
}

const std::vector<ServerConfig>& Config::getServers() const
{
    return this->servers_;
}
