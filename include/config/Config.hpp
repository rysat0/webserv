#ifndef CONFIG_HPP
#define CONFIG_HPP

#include "config/ServerConfig.hpp"

#include <vector>

class ConfigParser;

class Config
{
public:
    const std::vector<ServerConfig>& getServers() const;

private:
    friend class ConfigParser;
    Config();

    std::vector<ServerConfig> servers_;
};

#endif
