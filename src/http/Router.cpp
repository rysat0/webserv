#include "http/Router.hpp"
#include "config/ServerConfig.hpp"
#include "config/LocationConfig.hpp"

namespace
{
    RouteResult respondWithError(HttpResponse& response, int status)
    {
        response = HttpResponse::makeError(status);
        return RESPONSE_READY;
    }
}

const LocationConfig* Router::findLocation(const std::string& urlPath, const ServerConfig& config) const
{
    const std::vector<LocationConfig>& locations = config.getLocations();
    const LocationConfig* best = NULL;
    std::size_t i = 0;

    // Match the longest literal prefix, independent of configuration order.
    while (i < locations.size())
    {
        const std::string& prefix = locations[i].getPath();
        if ((best == NULL || prefix.size() > best->getPath().size()) && urlPath.compare(0, prefix.size(), prefix) == 0)
            best = &locations[i];
        ++i;
    }
    return best;
}

bool Router::isMethodAllowed(const std::string& method, const LocationConfig& location) const
{
    const std::set<std::string>& allowedMethods = location.getAllowedMethods();
    return allowedMethods.count(method) != 0;
}

std::string Router::buildAllow(const LocationConfig& location) const
{
    static const std::string methods[] = {"GET", "POST", "DELETE"};
    std::string allow;
    std::size_t i = 0;

    while (i < sizeof(methods) / sizeof(methods[0]))
    {
        if (this->isMethodAllowed(methods[i], location))
        {
            if (!allow.empty())
                allow += ", ";
            allow += methods[i];
        }
        ++i;
    }

    return allow;
}

std::string Router::resolvePath(const std::string& urlPath, const LocationConfig& location) const
{
    const std::string& basePath = location.getBasePath();

    // ConfigParser requires a trailing slash on both alias and location.
    if (location.getPathMode() == LocationConfig::ALIAS)
        return basePath + urlPath.substr(location.getPath().size());

    // The normalized URL already starts with a slash.
    std::string path = basePath;
    while (!path.empty() && path[path.size() - 1] == '/')
        path.erase(path.size() - 1);
    path += urlPath;
    return path;
}

std::string Router::getMimeType(const std::string& path)
{
    const std::size_t dot = path.rfind('.');
    const std::size_t slash = path.rfind('/');

    if (dot == std::string::npos || (slash != std::string::npos && dot < slash))
        return "application/octet-stream";

    const std::string extension = Router::toLowerAscii(path.substr(dot + 1));

    if (extension == "html" || extension == "htm")
        return "text/html";
    if (extension == "css")
        return "text/css";
    if (extension == "js" || extension == "mjs")
        return "text/javascript";
    if (extension == "json")
        return "application/json";
    if (extension == "txt")
        return "text/plain";
    if (extension == "xml")
        return "application/xml";
    if (extension == "png")
        return "image/png";
    if (extension == "jpg" || extension == "jpeg")
        return "image/jpeg";
    if (extension == "gif")
        return "image/gif";
    if (extension == "svg")
        return "image/svg+xml";
    if (extension == "ico")
        return "image/vnd.microsoft.icon";
    if (extension == "pdf")
        return "application/pdf";

    return "application/octet-stream";
}

int Router::fileErrorStatus(int errorCode)
{
    if (errorCode == ENOENT || errorCode == ENOTDIR)
        return 404;
    if (errorCode == EACCES || errorCode == EPERM)
        return 403;
    if (errorCode == ENAMETOOLONG)
        return 414;
    return 500;
}

int Router::checkStaticTarget(const std::string& path, bool& isDirectory)
{
    struct stat info;
    isDirectory = false;

    if (::stat(path.c_str(), &info) == -1)
        return Router::fileErrorStatus(errno);

    if (S_ISDIR(info.st_mode))
    {
        isDirectory = true;
        return 0;
    }

    if (!S_ISREG(info.st_mode))
        return 403;
    if (::access(path.c_str(), R_OK) == -1)
        return Router::fileErrorStatus(errno);

    return 0;
}

std::string Router::encodeUrlPath(const std::string& path)
{
    const char hex[] = "0123456789ABCDEF";
    std::string encoded;
    std::size_t i = 0;

    while (i < path.size())
    {
        const unsigned char c = static_cast<unsigned char>(path[i]);

        if (c == '/' || Router::isUriUnreserved(c))
        {
            encoded += static_cast<char>(c);
        }
        else
        {
            encoded += '%';
            encoded += hex[c / 16];
            encoded += hex[c % 16];
        }
        ++i;
    }

    return encoded;
}

HttpResponse Router::makeDirectoryRedirect(const HttpRequest& request, const ConnectionInfo& connection)
{
    HttpResponse response;
    std::ostringstream url;

    url.imbue(std::locale::classic());

    const std::string host = request.getHeader("Host");

    url << "http://";

    if (!host.empty())
        url << host;
    else
        url << connection.serverAddr << ":" << connection.serverPort;

    // Only the path was decoded by HttpRequest. Keep the original query.
    url << Router::encodeUrlPath(request.getPath()) << "/";
    if (!request.getQueryString().empty())
        url << "?" << request.getQueryString();

    response.setStatus(301);
    response.setHeader("Location", url.str());
    response.setBody("", "");

    return response;
}

int Router::findIndexFile(const std::string& directoryPath, const LocationConfig& location, std::string& indexPath, bool& found)
{
    found = false;
    std::string path = directoryPath;
    if (!path.empty() && path[path.size() - 1] != '/')
        path += '/';
    path += location.getIndex();

    struct stat info;
    if (::stat(path.c_str(), &info) == -1)
    {
        // Only a missing index permits the caller to consider autoindex.
        const int errorCode = errno;
        if (errorCode == ENOENT)
            return 0;
        return Router::fileErrorStatus(errorCode);
    }
    if (!S_ISREG(info.st_mode))
        return 403;
    if (::access(path.c_str(), R_OK) == -1)
        return Router::fileErrorStatus(errno);

    indexPath.swap(path);
    found = true;
    return 0;
}

RouteResult Router::handleMissingIndex(const std::string& directoryPath, const std::string& urlPath, const LocationConfig& location, HttpResponse& response, AutoindexRequest& autoindex)
{
    if (!location.getAutoindex())
        return respondWithError(response, 403);

    autoindex.path = directoryPath;
    autoindex.urlPath = urlPath;
    return AUTOINDEX_REQUIRED;
}

RouteResult Router::handleGet(const HttpRequest& request, const LocationConfig& location, const ConnectionInfo& connection, HttpResponse& response, CgiRequest& cgi, FileReadRequest& file, AutoindexRequest& autoindex) const
{
    const std::string& urlPath = request.getPath();
    CgiTarget target;
    bool cgiFound = false;

    // A script may have PATH_INFO, so resolve it before checking the full path.
    int status = this->findCgiScript(urlPath, location, target, cgiFound);
    if (status != 0)
        return respondWithError(response, status);

    std::string path;
    bool isDirectory = false;
    if (!cgiFound)
    {
        path = this->resolvePath(urlPath, location);
        status = Router::checkStaticTarget(path, isDirectory);
        if (status != 0)
            return respondWithError(response, status);
    }

    if (isDirectory)
    {
        if (urlPath[urlPath.size() - 1] != '/')
        {
            response = Router::makeDirectoryRedirect(request, connection);
            return RESPONSE_READY;
        }

        std::string indexPath;
        bool indexFound = false;
        status = Router::findIndexFile(path, location, indexPath, indexFound);
        if (status != 0)
            return respondWithError(response, status);
        if (!indexFound)
            return Router::handleMissingIndex(path, urlPath, location, response, autoindex);

        // The selected index uses the same location, even if its URL matches another one.
        path.swap(indexPath);
        status = this->findCgiScript(urlPath + location.getIndex(), location, target, cgiFound);
        if (status != 0)
            return respondWithError(response, status);
    }

    if (!cgiFound)
    {
        file.contentType = Router::getMimeType(path);
        file.path.swap(path);
        return FILE_READ_REQUIRED;
    }

    status = this->prepareCgiRequest(request, location, connection, target, cgi);
    if (status != 0)
        return respondWithError(response, status);
    return CGI_REQUIRED;
}

RouteResult Router::route(const HttpRequest& request, const ServerConfig& config, const ConnectionInfo& connection, HttpResponse& response, CgiRequest& cgi, FileReadRequest& file, FileWriteRequest& write, AutoindexRequest& autoindex)
{
    const LocationConfig* location = this->findLocation(request.getPath(), config);
    if (location == NULL)
        return respondWithError(response, 404);

    // Method restrictions also apply to configured redirects.
    const std::string& method = request.getMethod();
    if (!this->isMethodAllowed(method, *location))
    {
        response = HttpResponse::makeError(405);
        response.setHeader("Allow", this->buildAllow(*location));
        return RESPONSE_READY;
    }

    if (location->getKind() == LocationConfig::REDIRECT)
    {
        response.reset();
        response.setStatus(location->getRedirectCode());
        response.setHeader("Location", location->getRedirectUrl());
        response.setBody("", "");
        return RESPONSE_READY;
    }

    if (method == "GET")
        return this->handleGet(request, *location, connection, response, cgi, file, autoindex);
    if (method == "POST")
        return this->handlePost(request, *location, connection, response, cgi, write);
    if (method == "DELETE")
        return this->handleDelete(request, *location, response);

    return respondWithError(response, 501);
}

RouteResult Router::handleDelete(const HttpRequest& request, const LocationConfig& location, HttpResponse& response) const
{
    const std::string path = this->resolvePath(request.getPath(), location);
    struct stat info;

    // DELETE depends on directory permissions, not the file's read permission.
    if (::stat(path.c_str(), &info) == -1)
        return respondWithError(response, Router::fileErrorStatus(errno));
    if (!S_ISREG(info.st_mode))
        return respondWithError(response, 403);

    if (std::remove(path.c_str()) != 0)
    {
        const int errorCode = errno;
        if (errorCode == EROFS)
            return respondWithError(response, 403);
        return respondWithError(response, Router::fileErrorStatus(errorCode));
    }

    response.reset();
    response.setStatus(204);
    return RESPONSE_READY;
}
