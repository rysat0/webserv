#include "config/ConfigParser.hpp"

#include <fstream>
#include <stdexcept>
#include <limits>
#include <utility>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>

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
    return this->pos_ >= this->tokens_.size();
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
    std::set<std::string> locationPaths;

    while (!this->atEnd() && this->peek() != "}")
    {
        if (this->peek() == "location")
        {
            const LocationConfig location = this->parseLocation();

            // Reject duplicate location paths
            if (!locationPaths.insert(location.getPath()).second)
                throw std::runtime_error("Duplicate location: " + location.getPath());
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
    this->validateLocationPrefix(location.path_);
    this->expect("{");

    std::set<std::string> seen;

    while (!this->atEnd() && this->peek() != "}")
        this->parseLocationDirective(location, seen);

    this->expect("}");
    this->finishLocation(location, seen);
    return location;
}

void ConfigParser::parseServerDirective(ServerConfig& server, std::set<std::string>& seen)
{
    const std::string name = this->take();

    if (name != "listen" && name != "client_max_body_size" && name != "error_page")
        throw std::runtime_error("Unknown server directive: " + name);

    const std::vector<std::string> args = this->readArguments(name);

    if (name != "error_page")
    {
        if (!seen.insert(name).second)
            throw std::runtime_error("Duplicate directive: " + name);
    }

    if (name == "listen")
    {
        this->requireArgumentCount(args, 1, 1, name);
        this->parseListen(args[0], server.host_, server.port_);
    }
    else if (name == "client_max_body_size")
    {
        this->requireArgumentCount(args, 1, 1, name);

        server.clientMaxBodySize_ = this->parseDecimal(
            args[0], 1, std::numeric_limits<std::size_t>::max(), name);
    }
    else if (name == "error_page")
    {
        this->requireArgumentCount(args, 2, 2, name);

        if (args[0].size() != 3)
            throw std::runtime_error("Invalid error_page status code");

        const int code = static_cast<int>(
            this->parseDecimal(args[0], 100, 599, name));

        if (!server.errorPages_.insert(
                std::make_pair(code, args[1])).second)
            throw std::runtime_error("Duplicate error_page status code");
    }
}

void ConfigParser::requireArgumentCount(const std::vector<std::string>& args, std::size_t minCount, std::size_t maxCount, const std::string& name) const
{
    if ((args.size() < minCount) || (args.size() > maxCount))
        throw std::runtime_error("Invalid argument count: " + name);
}

// char string to base10 nums
std::size_t ConfigParser::parseDecimal(const std::string& text, std::size_t minValue, std::size_t maxValue, const std::string& context) const
{
    if (text.empty())
        throw std::runtime_error("Empty numeric value: " + context);

    std::size_t number = 0;
    std::size_t i = 0;

    while (i < text.size())
    {
        if (text[i] < '0' || text[i] > '9')
            throw std::runtime_error("Invalid numeric value: " + context);

        const std::size_t digit = text[i] - '0';

        if (number > (maxValue / 10) || (number == maxValue / 10 && digit > maxValue % 10))
            throw std::runtime_error("Numeric value too large: " + context);

        number = number * 10 + digit;
        ++i;
    }

    if (number < minValue)
        throw std::runtime_error("Numeric value too small: " + context);

    return number;
}

// parse IP address
void ConfigParser::parseListen(const std::string& text, std::string& host, int& port) const
{
    const std::size_t colon = text.find(':');

    if (colon == std::string::npos)
        throw std::runtime_error("Invalid listen format: " + text);

    // divide by :(address and port num)
    const std::string ipv4 = text.substr(0, colon);
    const std::string portText = text.substr(colon + 1);

    // port limit
    const int parsedPort = static_cast<int>(this->parseDecimal(portText, 1, 65535, "listen port"));

    std::ostringstream normalizedHost;
    std::size_t start = 0;
    std::size_t i = 0;

    while (i < 4)
    {
        std::size_t end = ipv4.find('.', start);

        // Require exactly four IPv4 octets
        if ((i < 3 && end == std::string::npos) || (i == 3 && end != std::string::npos))
            throw std::runtime_error("Invalid IPv4 address: " + ipv4);

        // digits
        if (end == std::string::npos)
            end = ipv4.size();

        const std::size_t octet = this->parseDecimal(ipv4.substr(start, end - start), 0, 255, "listen IPv4");

        if (i != 0)
            normalizedHost << '.';
        normalizedHost << octet;

        start = end + 1;
        ++i;
    }

    host = normalizedHost.str();
    port = parsedPort;
}

// validate config name, vars, duplicates, root and alias coexist
void ConfigParser::parseLocationDirective(LocationConfig& location, std::set<std::string>& seen)
{
    const std::string name = this->take();
    const std::string context = name + " in location " + location.path_;

    if (name != "allow_methods" && name != "root" && name != "alias" && name != "index"
        && name != "autoindex" && name != "upload_store" && name != "cgi_extension" && name != "return")
        throw std::runtime_error("Unknown directive: " + context);

    // duplicate
    if (!seen.insert(name).second)
        throw std::runtime_error("Duplicate directive: " + context);

    // coexist
    if (seen.count("root") && seen.count("alias"))
        throw std::runtime_error("root and alias cannot coexist: " + context);

    const std::vector<std::string> args = this->readArguments(name);

    if (name == "allow_methods")
    {
        // validate location allow_methods numbers at least 1 up to 3
        this->requireArgumentCount(args, 1, 3, context);

        std::size_t i = 0;
        while (i < args.size())
        {
            // these three are allowed method in this assignment
            if (args[i] != "GET" && args[i] != "POST" && args[i] != "DELETE")
                throw std::runtime_error("Invalid method: " + context);

            if (!location.allowedMethods_.insert(args[i]).second)
                throw std::runtime_error("Duplicate method: " + context);

            ++i;
        }
    }
    else if (name == "root" || name == "alias")
    {
        this->requireArgumentCount(args, 1, 1, context);

        if (name == "root")
            location.pathMode_ = LocationConfig::ROOT;
        else
            location.pathMode_ = LocationConfig::ALIAS;

        location.basePath_ = args[0];
    }
    else if (name == "index")
    {
        this->requireArgumentCount(args, 1, 1, context);

        if (args[0] == "." || args[0] == ".." || args[0].find('/') != std::string::npos)
            throw std::runtime_error("Invalid index filename: " + context);

        location.index_ = args[0];
    }
    else if (name == "autoindex")
    {
        this->requireArgumentCount(args, 1, 1, context);

        if (args[0] != "on" && args[0] != "off")
            throw std::runtime_error("Invalid autoindex value: " + context);

        location.autoindex_ = (args[0] == "on");
    }
    else if (name == "upload_store")
    {
        this->requireArgumentCount(args, 1, 1, context);

        if (args[0] != "off")
            location.uploadPath_ = args[0];
    }
    else if (name == "cgi_extension")
    {
        // Accept "off" or a CGI extension and interpreter path
        this->requireArgumentCount(args, 1, 2, context);

        if (args.size() == 1)
        {
            if (args[0] != "off")
                throw std::runtime_error("Invalid CGI setting: " + context);
        }
        else
        {
            const std::string allowed =
                "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789";

            // Validate the extension and absolute interpreter path
            if (args[0].size() < 2 || args[0][0] != '.' || args[0].find_first_not_of(allowed, 1) != std::string::npos || args[1].empty() || args[1][0] != '/')
                throw std::runtime_error("Invalid CGI setting: " + context);

            location.cgiExtension_ = args[0];
            location.cgiInterpreter_ = args[1];
        }
    }
    else if (name == "return")
    {
        // Require a redirect status code and an absolute HTTP(S) URL
        this->requireArgumentCount(args, 2, 2, context);

        if (args[0].size() != 3)
            throw std::runtime_error("Invalid redirect code: " + context);

        // 301 Moved Permanently
        // 302 Found(temporarily)
        location.redirectCode_ = static_cast<int>(this->parseDecimal(args[0], 301, 302, context));

        this->validateRedirectUrl(args[1]);
        location.redirectUrl_ = args[1];
        location.kind_ = LocationConfig::REDIRECT;
    }
}

void ConfigParser::validateLocationPrefix(const std::string& prefix) const
{
    const std::string allowed =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789/-._~";

    if (prefix.empty() || prefix[0] != '/')
        throw std::runtime_error("Invalid location prefix: " + prefix);

    if (prefix.find_first_not_of(allowed) != std::string::npos)
        throw std::runtime_error("Invalid character in location: " + prefix);

    if (prefix.find("//") != std::string::npos)
        throw std::runtime_error("Duplicate slash in location: " + prefix);

    // after '/'
    std::size_t start = 1;

    while (start < prefix.size())
    {
        std::size_t end = prefix.find('/', start);
        if (end == std::string::npos)
            end = prefix.size();

        const std::string part = prefix.substr(start, end - start);

        if (part == "." || part == "..")
            throw std::runtime_error("Invalid path component: " + prefix);

        start = end + 1;
    }
}

void ConfigParser::validateRedirectUrl(const std::string& url) const
{
    // example:  https://user@example.com:8080/path?q=1
    std::size_t hostStart = 0;

    if (url.compare(0, 7, "http://") == 0)
        hostStart = 7;
    else if (url.compare(0, 8, "https://") == 0)
        hostStart = 8;
    else
        throw std::runtime_error("Invalid redirect scheme: " + url);

    const std::size_t hostEnd = url.find_first_of("/?#", hostStart);
    const std::string authority = url.substr(hostStart, hostEnd - hostStart);

    if (authority.empty())
        throw std::runtime_error("Missing redirect host: " + url);

    // in this example, authority/hostport is user@example.com:8080
    std::string hostPort = authority;

    // Reject brackets outside the authority
    if (hostEnd != std::string::npos
        && url.find_first_of("[]", hostEnd) != std::string::npos)
        throw std::runtime_error("Invalid redirect URL: " + url);

    const std::size_t at = authority.find('@');

    if (at != std::string::npos)
    {
        // Reject brackets in userinfo
        if (authority.substr(0, at).find_first_of("[]")
            != std::string::npos)
            throw std::runtime_error("Invalid redirect URL: " + url);

        hostPort = authority.substr(at + 1);
    }

    if (hostPort.empty() || hostPort[0] == ':')
        throw std::runtime_error("Missing redirect host: " + url);

    const std::string allowed =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-._~:/?#[]@!$&'()*+,;=%";

    if (url.find_first_not_of(allowed) != std::string::npos)
        throw std::runtime_error("Invalid character in redirect URL: " + url);

    const std::string hexChars = "0123456789ABCDEFabcdef";

    std::size_t i = 0;

    while (i < url.size())
    {
        if (url[i] == '%')
        {
            if (url.size() - i < 3 || hexChars.find(url[i + 1]) == std::string::npos || hexChars.find(url[i + 2]) == std::string::npos)
                throw std::runtime_error("Invalid percent encoding in redirect URL: " + url);
            i = i + 3;
        }
        else
            ++i;
    }
    this->validateRedirectHostPort(hostPort);
}

// fill out all the configs regarding to validations
void ConfigParser::finishLocation(LocationConfig& location, const std::set<std::string>& seen) const
{
    const std::string context = "location " + location.path_;

    // default method as GET
    if (seen.count("allow_methods") == 0)
        location.allowedMethods_.insert("GET");

    if (location.kind_ == LocationConfig::REDIRECT)
    {
        if (seen.count("root") || seen.count("alias") || seen.count("index") || seen.count("autoindex")
            || seen.count("upload_store") || seen.count("cgi_extension"))
            throw std::runtime_error("Invalid directive in redirect: " + context);

        return;
    }

    if (seen.count("root") == 0 && seen.count("alias") == 0)
        location.basePath_ = "html";

    if (seen.count("index") == 0)
        location.index_ = "index.html";

    if (location.pathMode_ == LocationConfig::ALIAS)
    {
        if (location.path_[location.path_.size() - 1] != '/' || location.basePath_[location.basePath_.size() - 1] != '/')
            throw std::runtime_error("Alias requires trailing slash: " + context);
    }

    const bool uploadEnabled = !location.uploadPath_.empty();
    const bool cgiEnabled = !location.cgiExtension_.empty();
    const bool postAllowed = location.allowedMethods_.count("POST") != 0;
    const bool deleteAllowed = location.allowedMethods_.count("DELETE") != 0;

    if (uploadEnabled && cgiEnabled)
        throw std::runtime_error("Upload and CGI cannot coexist: " + context);

    if (postAllowed && !uploadEnabled && !cgiEnabled)
        throw std::runtime_error("POST requires upload or CGI: " + context);

    if (cgiEnabled && deleteAllowed)
        throw std::runtime_error("DELETE cannot be allowed with CGI: " + context);

    location.basePath_ = this->resolveConfigPath(location.basePath_);
    this->requireDirectory(location.basePath_, context);

    if (uploadEnabled)
    {
        location.uploadPath_ = this->resolveConfigPath(location.uploadPath_);
        this->requireDirectory(location.uploadPath_, context);
    }

    if (cgiEnabled)
        this->requireExecutableFile(location.cgiInterpreter_, context);
}


std::string ConfigParser::resolveConfigPath(const std::string& path) const
{
    if (path.empty())
        throw std::runtime_error("Empty config path");

    if (path[0] == '/')
        return path;

    return this->configDir_ + path;
}

void ConfigParser::requireDirectory(const std::string& path, const std::string& context) const
{
    struct stat info;

    // 指定したパスのファイル情報をstruct statに書き込む（system call）
    // '::' means global namespace
    if (::stat(path.c_str(), &info) != 0)
        throw std::runtime_error("Cannot access directory: " + path + " in " + context);

    // S_ISDIR() -> validate dir or not
    if (!S_ISDIR(info.st_mode))
        throw std::runtime_error("Not a directory: " + path + " in " + context);
}

void ConfigParser::requireExecutableFile(const std::string& path, const std::string& context) const
{
    struct stat info;

    if (::stat(path.c_str(), &info) != 0)
        throw std::runtime_error("Cannot access file: " + path + " in " + context);

    // Require a regular file
    if (!S_ISREG(info.st_mode))
        throw std::runtime_error("Not a regular file: " + path + " in " + context);

    if (::access(path.c_str(), X_OK) != 0)
        throw std::runtime_error("File is not executable: " + path + " in " + context);
}

void ConfigParser::finishServer(ServerConfig& server, const std::set<std::string>& seen) const
{
    // default
    if (seen.count("listen") == 0)
    {
        server.host_ = "0.0.0.0";
        server.port_ = 8000;
    }

    if (seen.count("client_max_body_size") == 0)
        server.clientMaxBodySize_ = 1024 * 1024;

    if (server.locations_.empty())
        throw std::runtime_error("Server must contain at least one location");

    std::map<int, std::string>::iterator it = server.errorPages_.begin();

    while (it != server.errorPages_.end())
    {
        it->second = this->resolveConfigPath(it->second);
        ++it;
    }
}

// search Address:port conflict by double loop
void ConfigParser::validateListenConflicts(const Config& config) const
{
    const std::vector<ServerConfig>& servers = config.getServers();
    std::size_t i = 0;

    while (i < servers.size())
    {
        const ServerConfig& first = servers[i];
        std::size_t j = i + 1;

        while (j < servers.size())
        {
            const ServerConfig& second = servers[j];
            const bool samePort = first.getPort() == second.getPort();
            const bool sameHost = first.getHost() == second.getHost();
            const bool hasWildcard = first.getHost() == "0.0.0.0" || second.getHost() == "0.0.0.0";

            if (samePort && (sameHost || hasWildcard))
            {
                std::ostringstream message;

                message << "Conflicting listen addresses: "
                        << first.getHost() << ":" << first.getPort()
                        << " and "
                        << second.getHost() << ":" << second.getPort();

                throw std::runtime_error(message.str());
            }
            ++j;
        }
        ++i;
    }
}


std::string ConfigParser::makeAbsoluteConfigPath(const std::string& path) const
{
    if (path.empty())
        throw std::runtime_error("Empty config file path");

    // already absolute path
    if (path[0] == '/')
        return path;

    const char* pwdValue = std::getenv("PWD");

    if (pwdValue == NULL)
        throw std::runtime_error("PWD unavailable. Use an absolute config path");

    const std::string pwd = pwdValue;

    if (pwd.empty() || pwd[0] != '/')
        throw std::runtime_error("Invalid PWD. Use an absolute config path");

    struct stat pwdInfo;
    struct stat currentInfo;

    if (::stat(pwd.c_str(), &pwdInfo) != 0 || ::stat(".", &currentInfo) != 0)
        throw std::runtime_error("Cannot verify current directory. Use an absolute config path");

    const bool bothDirectories = S_ISDIR(pwdInfo.st_mode) && S_ISDIR(currentInfo.st_mode);
    const bool sameDevice = pwdInfo.st_dev == currentInfo.st_dev;
    const bool sameInode = pwdInfo.st_ino == currentInfo.st_ino;

    if (!bothDirectories || !sameDevice || !sameInode)
        throw std::runtime_error("PWD does not match current directory. Use an absolute config path");

    if (pwd[pwd.size() - 1] == '/')
        return pwd + path;

    return pwd + "/" + path;
}

// Parse and validate the configuration file
Config ConfigParser::parse(const std::string& configPath)
{
    this->tokens_.clear();
    this->pos_ = 0;
    this->configDir_.clear();

    const std::string absolutePath = this->makeAbsoluteConfigPath(configPath);

    const std::size_t lastSlash = absolutePath.rfind('/');
    this->configDir_ = absolutePath.substr(0, lastSlash + 1);

    const std::string text = this->readFile(absolutePath);
    this->tokenize(text);

    Config config;

    while (!this->atEnd())
        config.servers_.push_back(this->parseServer());

    if (config.servers_.empty())
        throw std::runtime_error("Config must contain at least one server");

    this->validateListenConflicts(config);

    return config;
}

void ConfigParser::validateRedirectHostPort(const std::string& hostPort) const
{
    std::size_t portPos = std::string::npos;

    if (hostPort.empty())
        throw std::runtime_error("Missing redirect host");

    // IPv6
    if (hostPort[0] == '[')
    {
        const std::size_t closing = hostPort.find(']');

        if (closing == std::string::npos || closing == 1)
            throw std::runtime_error("Invalid redirect host: " + hostPort);

        // Validate IPv6 address
        const std::string address = hostPort.substr(1, closing - 1);

        if (IpAddress::isValidIpv6Address(address) == false)
            throw std::runtime_error("Invalid redirect host: " + hostPort);

        if (closing + 1 < hostPort.size())
        {
            if (hostPort[closing + 1] != ':')
                throw std::runtime_error("Invalid redirect host: " + hostPort);

            portPos = closing + 1;
        }
    }
    // IPv4 address or registered name
    else
    {
        portPos = hostPort.find(':');

        const std::string host = hostPort.substr(0, portPos);
        const std::string allowed =
            "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-._~!$&'()*+,;=%";

        if (host.empty() || host.find_first_not_of(allowed) != std::string::npos)
            throw std::runtime_error("Invalid redirect host: " + hostPort);
    }

    if (portPos != std::string::npos)
    {
        this->parseDecimal(hostPort.substr(portPos + 1), 1, 65535, "redirect port");
    }
}
