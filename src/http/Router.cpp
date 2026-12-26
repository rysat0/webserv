#include "http/Router.hpp"
#include "config/ServerConfig.hpp"
#include "config/LocationConfig.hpp"



const LocationConfig* Router::findLocation(const std::string& urlPath, const ServerConfig& config) const
{
    // Location lists
    const std::vector<LocationConfig>& locations = config.getLocations();
    // store 最長一致
    const LocationConfig* best = NULL;
    std::size_t i = 0;

    // actual search
    while (i < locations.size())
    {
        // Get Location Path
        const std::string& prefix = locations[i].getPath();

        if (urlPath.compare(0, prefix.size(), prefix) == 0)
        {
            if (best == NULL || prefix.size() > best->getPath().size())
                best = &locations[i];
        }
        ++i;
    }

    return best;
}

bool Router::isMethodAllowed(const std::string& method, const LocationConfig& location) const
{
    // 許可メソッド一覧取得
    const std::set<std::string>& allowedMethods = location.getAllowedMethods();

    if (allowedMethods.count(method) != 0)
        return true;
    return false;
}


std::string Router::buildAllow(const LocationConfig& location) const
{
    const std::string methods[] = {"GET", "POST", "DELETE"};
    std::string allow;
    std::size_t i = 0;

    while (i < sizeof(methods) / sizeof(methods[0]))
    {
        if (this->isMethodAllowed(methods[i], location) == true)
        {
            if (allow.empty() == false)
                allow += ", ";
            allow += methods[i];
        }
        ++i;
    }

    return allow;
}

std::string Router::resolvePath(const std::string& urlPath, const LocationConfig& location) const
{
    // get absolute path
    const std::string& basePath = location.getBasePath();

    // alias
    if (location.getPathMode() == LocationConfig::ALIAS)
    {
        const std::string& prefix = location.getPath();

        return (basePath + urlPath.substr(prefix.size()));
    }

    // root
    std::string path = basePath;

    while (path.empty() == false && path[path.size() - 1] == '/')
        path.erase(path.size() - 1);

    path += urlPath;

    return path;
}

std::string Router::getMimeType(const std::string& path)
{
    //最後の拡張子を採用したいのでrfindで最後から検索
    const std::size_t dot = path.rfind('.');
    const std::size_t slash = path.rfind('/');

    if (dot == std::string::npos)
        return "application/octet-stream";

    if (slash != std::string::npos && dot < slash)
        return "application/octet-stream";

    //extension
    std::string extension = path.substr(dot + 1);
    std::size_t i = 0;

    while (i < extension.size())
    {
        if (extension[i] >= 'A' && extension[i] <= 'Z')
            extension[i] = static_cast<char>(extension[i] - 'A' + 'a');
        ++i;
    }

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
    // not found
    // ENOENT file isnt exsisting, ENOTDIR some part of path isnt dir
    if (errorCode == ENOENT || errorCode == ENOTDIR)
        return 404;

    // forbidden
    // EACCES access denied, EPERM operation is not allowed
    if (errorCode == EACCES || errorCode == EPERM)
        return 403;

    // URI too long
    if (errorCode == ENAMETOOLONG)
        return 414;

    // internal server error
    // error cant define
    return 500;
}

int Router::checkStaticTarget(const std::string& path, bool& isDirectory)
{
    // store file info
    struct stat info;
    isDirectory = false;

    if (stat(path.c_str(), &info) == -1)
    {
        const int errorCode = errno;
        return Router::fileErrorStatus(errorCode);
    }

    if (S_ISDIR(info.st_mode))
    {
        isDirectory = true;
        return 0;
    }

    // normal file or not
    if (S_ISREG(info.st_mode) == false)
        return 403;

    // readable or not
    if (access(path.c_str(), R_OK) == -1)
    {
        const int errorCode = errno;
        return Router::fileErrorStatus(errorCode);
    }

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

        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')
            || c == '-' || c == '.' || c == '_' || c == '~' || c == '/')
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

    if (host.empty() == false)
    {
        url << host;
    }
    else
    {
        url << connection.serverAddr;
        url << ":";
        url << connection.serverPort;
    }

    url << Router::encodeUrlPath(request.getPath());
    // dir なので最後に'/'追加
    url << "/";

    const std::string& query = request.getQueryString();

    if (query.empty() == false)
    {
        url << "?";
        url << query;
    }

    response.setStatus(301);
    response.setHeader("Location", url.str());
    response.setBody("", "");

    // 301 Moved Permanently

    return response;
}

int Router::findIndexFile(const std::string& directoryPath, const LocationConfig& location, std::string& indexPath, bool& found)
{
    found = false;

    std::string path = directoryPath;

    // generate index file path
    if (path.empty() == false && path[path.size() - 1] != '/')
        path += '/';

    path += location.getIndex();

    struct stat info;

    if (stat(path.c_str(), &info) == -1)
    {
        const int errorCode = errno;

        if (errorCode == ENOENT)
            return 0;

        return Router::fileErrorStatus(errorCode);
    }

    // normal file
    if (S_ISREG(info.st_mode) == false)
        return 403;

    // readable
    if (access(path.c_str(), R_OK) == -1)
    {
        const int errorCode = errno;
        return Router::fileErrorStatus(errorCode);
    }

    indexPath = path;
    found = true;

    return 0;
}

RouteResult Router::handleMissingIndex(const std::string& directoryPath, const std::string& urlPath, const LocationConfig& location, HttpResponse& response, AutoindexRequest& autoindex)
{
    if (location.getAutoindex() == false)
    {
        response = HttpResponse::makeError(403);
        return RESPONSE_READY;
    }

    autoindex.path = directoryPath;
    autoindex.urlPath = urlPath;

    return AUTOINDEX_REQUIRED;
}

RouteResult Router::handleGet(const HttpRequest& request, const LocationConfig& location, const ConnectionInfo& connection,
    HttpResponse& response, CgiRequest& cgi, FileReadRequest& file, AutoindexRequest& autoindex) const
{
    const std::string& urlPath = request.getPath();

    CgiTarget target;
    bool cgiFound = false;

    // Find CGI script
    int status = this->findCgiScript(urlPath, location, target, cgiFound);

    if (status != 0)
    {
        response = HttpResponse::makeError(status);
        return RESPONSE_READY;
    }

    // Static file or directory
    if (cgiFound == false)
    {
        std::string path = this->resolvePath(urlPath, location);

        bool isDirectory = false;
        status = Router::checkStaticTarget(path, isDirectory);

        if (status != 0)
        {
            response = HttpResponse::makeError(status);
            return RESPONSE_READY;
        }

        // Directory handling
        if (isDirectory)
        {
            // Redirect to trailing slash
            if (urlPath[urlPath.size() - 1] != '/')
            {
                response = Router::makeDirectoryRedirect(request, connection);
                return RESPONSE_READY;
            }

            // Find index file
            std::string indexPath;
            bool indexFound = false;

            status = Router::findIndexFile(path, location, indexPath, indexFound);

            if (status != 0)
            {
                response = HttpResponse::makeError(status);
                return RESPONSE_READY;
            }

            // Missing index
            if (indexFound == false)
            {
                return Router::handleMissingIndex(path, urlPath, location, response, autoindex);
            }

            path = indexPath;

            // Check whether index is CGI
            status = this->findCgiScript(urlPath + location.getIndex(), location, target, cgiFound);

            if (status != 0)
            {
                response = HttpResponse::makeError(status);
                return RESPONSE_READY;
            }
        }

        // Prepare static file read request
        if (cgiFound == false)
        {
            file.path = path;
            file.contentType = Router::getMimeType(path);

            return FILE_READ_REQUIRED;
        }
    }

    // Prepare CGI request
    status = this->prepareCgiRequest(request, location, connection, target, cgi);

    if (status != 0)
    {
        response = HttpResponse::makeError(status);
        return RESPONSE_READY;
    }

    return CGI_REQUIRED;
}

RouteResult Router::route(const HttpRequest& request, const ServerConfig& config, const ConnectionInfo& connection,
    HttpResponse& response, CgiRequest& cgi, FileReadRequest& file, FileWriteRequest& write, AutoindexRequest& autoindex)
{

    // Find location
    const LocationConfig* location = this->findLocation(request.getPath(), config);

    if (location == NULL)
    {
        response = HttpResponse::makeError(404);
        return RESPONSE_READY;
    }

    // Check allowed methods
    const std::string& method = request.getMethod();

    if (this->isMethodAllowed(method, *location) == false)
    {
        response = HttpResponse::makeError(405);
        response.setHeader("Allow", this->buildAllow(*location));

        return RESPONSE_READY;
    }

    // Config redirect
    if (location->getKind() == LocationConfig::REDIRECT)
    {
        response.reset();
        response.setStatus(location->getRedirectCode());
        response.setHeader("Location", location->getRedirectUrl());
        response.setBody("", "");

        return RESPONSE_READY;
    }

    // GET
    if (method == "GET")
    {
        return this->handleGet(request, *location, connection, response, cgi, file, autoindex);
    }

    // POST
    if (method == "POST")
    {
        return this->handlePost(
            request, *location, connection, response, cgi, write);
    }

    // DELETE
    if (method == "DELETE")
    {
        return this->handleDelete(request, *location, response);
    }

    response = HttpResponse::makeError(501);

    return RESPONSE_READY;
}

RouteResult Router::handleDelete(const HttpRequest& request, const LocationConfig& location, HttpResponse& response) const
{
    const std::string path = this->resolvePath(request.getPath(), location);

    struct stat info;

    // Check target
    if (stat(path.c_str(), &info) == -1)
    {
        const int errorCode = errno;

        response = HttpResponse::makeError(
            Router::fileErrorStatus(errorCode));

        return RESPONSE_READY;
    }

    // Only regular files can be deleted
    if (S_ISREG(info.st_mode) == false)
    {
        response = HttpResponse::makeError(403);
        return RESPONSE_READY;
    }

    // Delete file
    if (std::remove(path.c_str()) != 0)
    {
        const int errorCode = errno;
        int errorStatus = Router::fileErrorStatus(errorCode);

        // Read-only File System
        if (errorCode == EROFS)
            errorStatus = 403;

        response = HttpResponse::makeError(errorStatus);
        return RESPONSE_READY;
    }

    // Delete success
    response.reset();
    response.setStatus(204);

    return RESPONSE_READY;
}
