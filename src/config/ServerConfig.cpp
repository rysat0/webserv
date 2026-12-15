#include "config/ServerConfig.hpp"

ServerConfig::ServerConfig()
    : port_(0), clientMaxBodySize_(0)
{
}

const std::string& ServerConfig::getHost() const
{
    return this->host_;
}

int ServerConfig::getPort() const
{
    return this->port_;
}

std::size_t ServerConfig::getClientMaxBodySize() const
{
    return this->clientMaxBodySize_;
}

const std::map<int, std::string>& ServerConfig::getErrorPages() const
{
    return this->errorPages_;
}

const std::vector<LocationConfig>& ServerConfig::getLocations() const
{
    return this->locations_;
}
