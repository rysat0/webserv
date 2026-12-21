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

const std::set<std::string>& LocationConfig::getAllowedMethods() const
{
    return this->allowedMethods_;
}

LocationConfig::PathMode LocationConfig::getPathMode() const
{
    return this->pathMode_;
}

const std::string& LocationConfig::getBasePath() const
{
    return this->basePath_;
}

const std::string& LocationConfig::getIndex() const
{
    return this->index_;
}

const std::string& LocationConfig::getUploadPath() const
{
    return this->uploadPath_;
}

const std::string& LocationConfig::getCgiExtension() const
{
    return this->cgiExtension_;
}

const std::string& LocationConfig::getCgiInterpreter() const
{
    return this->cgiInterpreter_;
}

int LocationConfig::getRedirectCode() const
{
    return this->redirectCode_;
}

const std::string& LocationConfig::getRedirectUrl() const
{
    return this->redirectUrl_;
}
