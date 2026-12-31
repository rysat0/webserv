#include "http/Router.hpp"

namespace
{
    bool hasCgiExtension(const std::string& name, const std::string& extension)
    {
        if (name.size() < extension.size())
            return false;
        const std::size_t start = name.size() - extension.size();
        return name.compare(start, extension.size(), extension) == 0;
    }

    // Return errno immediately so both checks use the same CGI-90 mapping.
    int inspectCgiPath(const std::string& path, bool matchesExtension, struct stat& info)
    {
        if (stat(path.c_str(), &info) == -1)
            return errno;
        if (matchesExtension && S_ISREG(info.st_mode) && access(path.c_str(), R_OK) == -1)
            return errno;
        return 0;
    }
}

int Router::findCgiScript(const std::string& urlPath, const LocationConfig& location, CgiTarget& target, bool& found) const
{
    found = false;
    target.scriptPath.clear();
    target.scriptName.clear();
    target.pathInfo.clear();

    const std::string& extension = location.getCgiExtension();
    if (extension.empty())
        return 0;

    std::size_t pos = 1;
    if (location.getPathMode() == LocationConfig::ALIAS)
        pos = location.getPath().size();

    while (pos < urlPath.size())
    {
        std::size_t end = urlPath.find('/', pos);
        if (end == std::string::npos)
            end = urlPath.size();

        const std::string scriptName = urlPath.substr(0, end);
        const std::string scriptPath = this->resolvePath(scriptName, location);
        const bool matchesExtension = hasCgiExtension(scriptName, extension);
        struct stat info;
        const int errorCode = inspectCgiPath(scriptPath, matchesExtension, info);
        if (errorCode != 0)
        {
            // CGI-90 lists only EACCES as 403. HTTP-21 also includes EPERM.
            if (errorCode == EPERM)
                return 500;
            return Router::fileErrorStatus(errorCode);
        }

        if (S_ISDIR(info.st_mode))
        {
            pos = end + 1;
            continue;
        }
        if (!S_ISREG(info.st_mode))
            return 403;
        if (!matchesExtension)
        {
            if (end < urlPath.size())
                return 404;
            return 0;
        }

        // The suffix belongs to the script and needs no filesystem checks.
        target.scriptPath = scriptPath;
        target.scriptName = scriptName;
        target.pathInfo = urlPath.substr(end);
        found = true;
        return 0;
    }
    return 0;
}

std::string Router::buildCgiHeaderName(const std::string& name)
{
    if (name.empty())
        return "";

    std::string result = "HTTP_";
    std::size_t i = 0;

    while (i < name.size())
    {
        const char c = name[i];
        if (c >= 'a' && c <= 'z')
            result += static_cast<char>(c - 'a' + 'A');
        else if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))
            result += c;
        else if (c == '-')
            result += '_';
        else
            return "";

        ++i;
    }

    return result;
}

bool Router::isExcludedCgiHeader(const std::string& name)
{
    const std::string lower = Router::toLowerAscii(name);

    if (lower == "content-type" || lower == "content-length")
        return true;
    if (lower == "transfer-encoding" || lower == "trailer" || lower == "expect")
        return true;
    if (lower == "connection" || lower == "keep-alive" || lower == "te")
        return true;
    if (lower == "upgrade" || lower == "proxy-connection" || lower == "proxy")
        return true;
    return lower == "authorization" || lower == "proxy-authorization";
}

void Router::collectConnectionHeaders(const HttpRequest& request, std::set<std::string>& connectionHeaders)
{
    connectionHeaders.clear();
    const std::vector<std::pair<std::string, std::string> >& headers = request.getHeaders();
    std::size_t i = 0;
    while (i < headers.size())
    {
        const std::pair<std::string, std::string>& header = headers[i];
        ++i;
        if (header.first != "connection")
            continue;

        std::istringstream stream(header.second);
        std::string token;
        while (std::getline(stream, token, ','))
        {
            const std::size_t first = token.find_first_not_of(" \t");
            if (first == std::string::npos)
                continue;
            const std::size_t last = token.find_last_not_of(" \t");
            const std::string name = token.substr(first, last - first + 1);
            connectionHeaders.insert(Router::toLowerAscii(name));
        }
    }
}

int Router::appendCgiHttpHeaders(const HttpRequest& request, std::vector<std::string>& environment)
{
    // Collect connection-specific headers
    std::set<std::string> connectionHeaders;
    Router::collectConnectionHeaders(request, connectionHeaders);

    // Track duplicate headers
    std::set<std::string> seen;

    const std::vector<std::pair<std::string, std::string> >& headers =
        request.getHeaders();

    std::size_t i = 0;

    while (i < headers.size())
    {
        const std::string& name = headers[i].first;
        const std::string& value = headers[i].second;

        ++i;

        // Skip excluded headers
        if (Router::isExcludedCgiHeader(name))
            continue;

        // Skip connection-specific headers
        if (connectionHeaders.count(name) != 0)
            continue;

        // Convert header name
        const std::string envName =
            Router::buildCgiHeaderName(name);

        if (envName.empty())
            continue;

        // Empty values still count when checking for duplicate fields.
        if (!seen.insert(envName).second)
            return 400;
        if (!value.empty())
            environment.push_back(envName + "=" + value);
    }
    return 0;
}

int Router::appendCgiContentType(const HttpRequest& request, std::vector<std::string>& environment)
{
    const std::vector<std::pair<std::string, std::string> >& headers = request.getHeaders();
    const std::string* contentType = NULL;
    std::size_t i = 0;
    while (i < headers.size())
    {
        if (headers[i].first == "content-type")
        {
            if (contentType != NULL)
                return 400;
            contentType = &headers[i].second;
        }
        ++i;
    }

    // CGI-80 distinguishes a missing field from an explicitly empty value.
    if (contentType != NULL)
        environment.push_back("CONTENT_TYPE=" + *contentType);
    return 0;
}

std::string Router::buildCgiServerName(const HttpRequest& request, const ConnectionInfo& connection)
{
    const std::string host = request.getHeader("Host");

    // HTTP/1.0 without Host
    if (host.empty())
        return connection.serverAddr;

    // Remove port number
    const std::size_t colon = host.find(':');

    if (colon != std::string::npos)
        return host.substr(0, colon);

    return host;
}

void Router::appendCgiBaseEnvironment(const HttpRequest& request, const ConnectionInfo& connection, const CgiTarget& target, std::vector<std::string>& environment)
{
    // CGI-31 requires an empty string for a zero-byte decoded body.
    std::ostringstream length;
    length.imbue(std::locale::classic());
    if (!request.getBody().empty())
        length << request.getBody().size();

    std::ostringstream port;
    port.imbue(std::locale::classic());
    port << connection.serverPort;

    environment.push_back("REQUEST_METHOD=" + request.getMethod());
    environment.push_back("SCRIPT_NAME=" + target.scriptName);
    environment.push_back("PATH_INFO=" + target.pathInfo);
    environment.push_back("QUERY_STRING=" + request.getQueryString());
    environment.push_back("CONTENT_LENGTH=" + length.str());
    environment.push_back("SERVER_PROTOCOL=" + request.getVersion());
    environment.push_back("GATEWAY_INTERFACE=CGI/1.1");
    environment.push_back("SERVER_NAME=" + Router::buildCgiServerName(request, connection));
    environment.push_back("SERVER_PORT=" + port.str());
    environment.push_back("REMOTE_ADDR=" + connection.remoteAddr);
}

int Router::prepareCgiRequest(const HttpRequest& request, const LocationConfig& location, const ConnectionInfo& connection, const CgiTarget& target, CgiRequest& cgi) const
{
    // Find working directory
    const std::size_t slash = target.scriptPath.rfind('/');

    if (slash == std::string::npos)
        return 500;

    std::string workingDirectory;

    if (slash == 0)
        workingDirectory = "/";
    else
        workingDirectory = target.scriptPath.substr(0, slash);

    // Build environment
    std::vector<std::string> environment;

    Router::appendCgiBaseEnvironment(request, connection, target, environment);

    // Content-Type
    int status = Router::appendCgiContentType(request, environment);

    if (status != 0)
        return status;

    // HTTP headers
    status = Router::appendCgiHttpHeaders(request, environment);

    if (status != 0)
        return status;

    // Reject embedded NUL bytes
    std::size_t i = 0;

    while (i < environment.size())
    {
        if (environment[i].find('\0') != std::string::npos)
            return 400;

        ++i;
    }

    // Complete CGI request
    cgi.interpreterPath = location.getCgiInterpreter();
    cgi.scriptPath = target.scriptPath;
    cgi.workingDirectory = workingDirectory;
    cgi.environment.swap(environment);
    cgi.body = request.getBody();

    return 0;
}
