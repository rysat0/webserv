#ifndef SERVER_CONFIG_HPP
#define SERVER_CONFIG_HPP

#include "config/LocationConfig.hpp"

#include <cstddef>
#include <map>
#include <string>
#include <vector>

class ConfigParser;

class ServerConfig
{
public:
    const std::string& getHost() const;
    int getPort() const;
    std::size_t getClientMaxBodySize() const;
    const std::map<int, std::string>& getErrorPages() const;
    const std::vector<LocationConfig>& getLocations() const;

private:
    friend class ConfigParser;
    ServerConfig();

    std::string host_;
    int port_;
    std::size_t clientMaxBodySize_;
    std::map<int, std::string> errorPages_;
    std::vector<LocationConfig> locations_;
};

#endif
