#ifndef CONFIG_HPP
#define CONFIG_HPP

#include "config/ServerConfig.hpp"

#include <vector>

class ConfigParser;

class Config
{
public:
    // 取得した参照を使い終えるまで呼び出し元でconst Configを保持
    const std::vector<ServerConfig>& getServers() const;

private:
    friend class ConfigParser;
    Config();

    std::vector<ServerConfig> servers_;
};

#endif
