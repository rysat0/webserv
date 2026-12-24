#ifndef ROUTER_HPP
#define ROUTER_HPP

#include "http/HttpRequest.hpp"
#include "http/HttpResponse.hpp"
#include "net/ConnectionInfo.hpp"
#include "tasks/FileTaskRequests.hpp"

#include <sstream>
#include <locale>
#include <string>
#include <cerrno>
#include <cstddef>
#include <vector>
#include <set>
#include <sys/stat.h>
#include <unistd.h>
#include <cstdio>

class ServerConfig;
class LocationConfig;

struct CgiRequest;

// RouterとClientの両方で利用するのでクラス外
enum RouteResult
{
    RESPONSE_READY,
    CGI_REQUIRED,
    FILE_READ_REQUIRED,
    FILE_WRITE_REQUIRED,
    AUTOINDEX_REQUIRED
};

class Router
{
    public:
        RouteResult route(const HttpRequest& request,
                        const ServerConfig& config,
                        const ConnectionInfo& connection,
                        HttpResponse& response,
                        CgiRequest& cgi,
                        FileReadRequest& file,
                        FileWriteRequest& write,
                        AutoindexRequest& autoindex);

        int parseCgiOutput(const std::string& output,
                        HttpResponse& response);

    private:
        struct CgiTarget
        {
            std::string scriptPath;
            std::string scriptName;
            std::string pathInfo;
        };

        // Common routing
        const LocationConfig* findLocation(const std::string& urlPath, const ServerConfig& config) const;
        bool isMethodAllowed(const std::string& method, const LocationConfig& location) const;
        std::string buildAllow(const LocationConfig& location) const;
        std::string resolvePath(const std::string& urlPath, const LocationConfig& location) const;
        static std::string getMimeType(const std::string& path);
        static int fileErrorStatus(int errorCode);
        static int checkStaticTarget(const std::string& path, bool& isDirectory);
        static std::string encodeUrlPath(const std::string& path);
        static HttpResponse makeDirectoryRedirect(const HttpRequest& request, const ConnectionInfo& connection);
        static int findIndexFile(const std::string& directoryPath, const LocationConfig& location, std::string& indexPath, bool& found);
        static RouteResult handleMissingIndex(const std::string& directoryPath, const std::string& urlPath, const LocationConfig& location, HttpResponse& response, AutoindexRequest& autoindex);

        // HTTP method handlers
        RouteResult handleGet(const HttpRequest& request, const LocationConfig& location, const ConnectionInfo& connection,
            HttpResponse& response, CgiRequest& cgi, FileReadRequest& file, AutoindexRequest& autoindex) const;
        RouteResult handlePost(const HttpRequest& request, const LocationConfig& location, const ConnectionInfo& connection,
            HttpResponse& response, CgiRequest& cgi, FileWriteRequest& write) const;
        RouteResult handleDelete(const HttpRequest& request, const LocationConfig& location, HttpResponse& response) const;

        // CGI
        int findCgiScript(const std::string& urlPath, const LocationConfig& location, CgiTarget& target, bool& found) const;
        int prepareCgiRequest(const HttpRequest& request, const LocationConfig& location, const ConnectionInfo& connection, const CgiTarget& target, CgiRequest& cgi) const;
};

#endif