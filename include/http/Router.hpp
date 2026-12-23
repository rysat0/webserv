#ifndef ROUTER_HPP
#define ROUTER_HPP

#include <string>

class HttpRequest;
class HttpResponse;
class ServerConfig;
class LocationConfig;

struct ConnectionInfo;
struct CgiRequest;
struct FileReadRequest;
struct FileWriteRequest;
struct AutoindexRequest;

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
        const LocationConfig* findLocation(
            const std::string& urlPath,
            const ServerConfig& config) const;

        bool isMethodAllowed(
            const std::string& method,
            const LocationConfig& location) const;

        std::string buildAllow(
            const LocationConfig& location) const;

        std::string resolvePath(
            const std::string& urlPath,
            const LocationConfig& location) const;

        // HTTP method handlers
        RouteResult handleGet(
            const HttpRequest& request,
            const LocationConfig& location,
            const ConnectionInfo& connection,
            HttpResponse& response,
            CgiRequest& cgi,
            FileReadRequest& file,
            AutoindexRequest& autoindex) const;

        RouteResult handlePost(
            const HttpRequest& request,
            const LocationConfig& location,
            const ConnectionInfo& connection,
            HttpResponse& response,
            CgiRequest& cgi,
            FileWriteRequest& write) const;

        RouteResult handleDelete(
            const HttpRequest& request,
            const LocationConfig& location,
            HttpResponse& response) const;

        // CGI
        int findCgiScript(
            const std::string& urlPath,
            const LocationConfig& location,
            CgiTarget& target,
            bool& found) const;

        int prepareCgiRequest(
            const HttpRequest& request,
            const LocationConfig& location,
            const ConnectionInfo& connection,
            const CgiTarget& target,
            CgiRequest& cgi) const;
};

#endif