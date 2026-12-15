#include "config/LocationConfig.hpp"

LocationConfig::LocationConfig()
    : kind_(SERVE), pathMode_(ROOT), autoindex_(false), redirectCode_(0)
{
}

const std::string& LocationConfig::getPath() const
{
    return this->path_;
}

LocationConfig::Kind LocationConfig::getKind() const
{
    return this->kind_;
}

bool LocationConfig::getAutoindex() const
{
    return this->autoindex_;
}
