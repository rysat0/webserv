#include "http/Router.hpp"

int Router::findCgiScript(const std::string& urlPath, const LocationConfig& location, CgiTarget& target, bool& found) const
{
    // Initialize output
    found = false;
    target.scriptPath.clear();
    target.scriptName.clear();
    target.pathInfo.clear();

    const std::string& extension = location.getCgiExtension();

    // CGI disabled
    if (extension.empty())
        return 0;

    // Start searching
    std::size_t pos = 1;

    if (location.getPathMode() == LocationConfig::ALIAS)
        pos = location.getPath().size();

    while (pos < urlPath.size())
    {
        // Find next path separator
        std::size_t end = urlPath.find('/', pos);

        if (end == std::string::npos)
            end = urlPath.size();

        const std::string scriptName = urlPath.substr(0, end);
        const std::string scriptPath =
            this->resolvePath(scriptName, location);

        // Check file type
        struct stat info;

        if (stat(scriptPath.c_str(), &info) == -1)
        {
            const int errorCode = errno;

            if (errorCode == EPERM)
                return 500;

            return Router::fileErrorStatus(errorCode);
        }

        // Continue searching directories
        if (S_ISDIR(info.st_mode))
        {
            pos = end + 1;
            continue;
        }

        // Reject special files
        if (S_ISREG(info.st_mode) == false)
            return 403;

        // Check CGI extension
        if (scriptName.size() < extension.size()
            || scriptName.compare(
                scriptName.size() - extension.size(),
                extension.size(), extension) != 0)
        {
            if (end < urlPath.size())
                return 404;

            return 0;
        }

        // Check read permission
        if (access(scriptPath.c_str(), R_OK) == -1)
        {
            const int errorCode = errno;

            if (errorCode == EPERM)
                return 500;

            return Router::fileErrorStatus(errorCode);
        }

        // Set CGI target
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

        // Lowercase
        if (c >= 'a' && c <= 'z')
            result += static_cast<char>(c - 'a' + 'A');

        // Uppercase or digit
        else if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))
            result += c;

        // Hyphen
        else if (c == '-')
            result += '_';

        // Unsupported character
        else
            return "";

        ++i;
    }

    return result;
}

bool Router::isExcludedCgiHeader(const std::string& name)
{
    const std::string lower = Router::toLowerAscii(name);

    // Dedicated CGI variables
    if (lower == "content-type" || lower == "content-length")
        return true;

    // Transfer encoding
    if (lower == "transfer-encoding")
        return true;

    // Connection management
    if (lower == "connection" || lower == "keep-alive" || lower == "te" || lower == "upgrade" || lower == "proxy-connection")
        return true;

    // Proxy
    if (lower == "proxy")
        return true;

    // Authentication
    if (lower == "authorization" || lower == "proxy-authorization")
        return true;

    // Trailer and Expect
    if (lower == "trailer" || lower == "expect")
        return true;

    return false;
}

void Router::collectConnectionHeaders(const HttpRequest& request, std::set<std::string>& connectionHeaders)
{
    connectionHeaders.clear();

    const std::vector<std::pair<std::string, std::string> >& headers =
        request.getHeaders();

    std::size_t i = 0;

    while (i < headers.size())
    {
        if (headers[i].first == "connection")
        {
            std::istringstream stream(headers[i].second);
            std::string token;

            while (std::getline(stream, token, ','))
            {
                // Remove leading whitespace
                const std::size_t first =
                    token.find_first_not_of(" \t");

                if (first == std::string::npos)
                    continue;

                // Remove trailing whitespace
                const std::size_t last =
                    token.find_last_not_of(" \t");

                const std::string name =
                    token.substr(first, last - first + 1);

                // Store normalized header name
                connectionHeaders.insert(
                    Router::toLowerAscii(name));
            }
        }

        ++i;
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

        // Reject duplicate headers
        if (seen.count(envName) != 0)
            return 400;

        seen.insert(envName);

        // Skip empty values
        if (value.empty())
            continue;

        // Append environment variable
        environment.push_back(envName + "=" + value);
    }

    return 0;
}

int Router::appendCgiContentType(const HttpRequest& request, std::vector<std::string>& environment)
{
    const std::vector<std::pair<std::string, std::string> >& headers =
        request.getHeaders();

    bool found = false;
    std::string contentType;

    std::size_t i = 0;

    while (i < headers.size())
    {
        if (headers[i].first == "content-type")
        {
            // Reject duplicate Content-Type
            if (found)
                return 400;

            found = true;
            contentType = headers[i].second;
        }

        ++i;
    }

    // Append only when Content-Type exists
    if (found)
        environment.push_back("CONTENT_TYPE=" + contentType);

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

void Router::appendCgiBaseEnvironment(const HttpRequest& request, const ConnectionInfo& connection, const CgiTarget& target,  std::vector<std::string>& environment)
{
    // Request information
    environment.push_back(
        "REQUEST_METHOD=" + request.getMethod());

    environment.push_back(
        "SCRIPT_NAME=" + target.scriptName);

    environment.push_back(
        "PATH_INFO=" + target.pathInfo);

    environment.push_back(
        "QUERY_STRING=" + request.getQueryString());

    // Content length
    std::ostringstream length;
    length.imbue(std::locale::classic());

    if (request.getBody().empty() == false)
        length << request.getBody().size();

    environment.push_back(
        "CONTENT_LENGTH=" + length.str());

    // Protocol information
    environment.push_back(
        "SERVER_PROTOCOL=" + request.getVersion());

    environment.push_back(
        "GATEWAY_INTERFACE=CGI/1.1");

    // Server information
    environment.push_back(
        "SERVER_NAME=" + Router::buildCgiServerName(
            request, connection));

    std::ostringstream port;
    port.imbue(std::locale::classic());
    port << connection.serverPort;

    environment.push_back(
        "SERVER_PORT=" + port.str());

    // Client information
    environment.push_back(
        "REMOTE_ADDR=" + connection.remoteAddr);
}

int Router::prepareCgiRequest(const HttpRequest& request, const LocationConfig& location,
    const ConnectionInfo& connection, const CgiTarget& target, CgiRequest& cgi) const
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