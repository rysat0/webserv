#include "config/ConfigParser.hpp"

#include <fstream>
#include <stdexcept>

ConfigParser::ConfigParser()
    : pos_(0)
{
}

std::string ConfigParser::readFile(const std::string& configPath) const
{
    std::ifstream file(configPath.c_str(), std::ios::binary);
    if (!file.is_open())
        throw std::runtime_error("Cannot open config file: " + configPath);

    std::string text;
    char buffer[4096];

    while (file.read(buffer, sizeof(buffer)) || file.gcount() > 0)
    {
        text.append(buffer, static_cast<std::size_t>(file.gcount()));
    }

    if (file.bad() || !file.eof())
        throw std::runtime_error("Cannot read config file: " + configPath);

    if (text.find('\0') != std::string::npos)
        throw std::runtime_error("NUL byte in config file: " + configPath);

    return text;
}

void ConfigParser::tokenize(const std::string& text)
{
    const std::string separators = " \t\r\n;{}#\"'\\$";
    std::size_t i = 0;

    this->tokens_.clear();
    this->pos_ = 0;

    while (i < text.size())
    {
        const char byte = text[i];
        if (byte == ' ' || byte == '\t' || byte == '\r' || byte == '\n')
        {
            ++i;
            continue;
        }

        if (byte == '#')
        {
            while (i < text.size() && text[i] != '\n')
                ++i;
            continue;
        }

        if (byte == ';' || byte == '{' || byte == '}')
        {
            this->tokens_.push_back(std::string(1, byte));
            ++i;
            continue;
        }

        if (byte == '"' || byte == '\'' || byte == '\\' || byte == '$')
            throw std::runtime_error("Unsupported character in config");

        std::size_t end = text.find_first_of(separators, i);
        if (end == std::string::npos)
            end = text.size();

        this->tokens_.push_back(text.substr(i, end - i));
        i = end;
    }
}

bool ConfigParser::atEnd() const
{
	if(this->pos_ >= this->tokens_.size())
		return(true);
    return (false);
}

const std::string& ConfigParser::peek() const
{
    if (this->atEnd())
        throw std::runtime_error("Unexpected end of config");

    return this->tokens_[this->pos_];
}

std::string ConfigParser::take()
{
    const std::string token = this->peek();
    ++this->pos_;
    return token;
}

void ConfigParser::expect(const std::string& token)
{
    if (this->atEnd())
        throw std::runtime_error("Expected '" + token + "' before end of config");

    const std::string& actual = this->peek();
    if (actual != token)
        throw std::runtime_error("Expected '" + token + "', got '" + actual + "'");

    ++this->pos_;
}

std::vector<std::string> ConfigParser::readArguments(const std::string& name)
{
    std::vector<std::string> args;

    while (!this->atEnd())
    {
        const std::string& token = this->peek();

        if (token == ";")
        {
            this->expect(";");
            return args;
        }

        if (token == "{" || token == "}")
            break;

        args.push_back(this->take());
    }

    throw std::runtime_error("Missing ';' after '" + name + "'");
}

ServerConfig ConfigParser::parseServer()
{
    this->expect("server");
    this->expect("{");

    ServerConfig server;
    std::set<std::string> seen;

    while (!this->atEnd() && this->peek() != "}")
    {
        if (this->peek() == "location")
        {
            const LocationConfig location = this->parseLocation();

            for (std::size_t i = 0; i < server.locations_.size(); ++i)
            {
                if (server.locations_[i].getPath() == location.getPath())
                    throw std::runtime_error(
                        "Duplicate location: " + location.getPath());
            }

            server.locations_.push_back(location);
        }
        else
            this->parseServerDirective(server, seen);
    }

    this->expect("}");
    this->finishServer(server, seen);
    return server;
}

LocationConfig ConfigParser::parseLocation()
{
    this->expect("location");

    LocationConfig location;
    location.path_ = this->take();
    this->expect("{");

    std::set<std::string> seen;

    while (!this->atEnd() && this->peek() != "}")
        this->parseLocationDirective(location, seen);

    this->expect("}");
    this->finishLocation(location, seen);
    return location;
}
