#ifndef ROUTER_HPP
#define ROUTER_HPP

#include "cgi/CgiTypes.hpp"
#include "common/IpAddress.hpp"
#include "config/LocationConfig.hpp"
#include "http/HttpRequest.hpp"
#include "http/HttpResponse.hpp"
#include "net/ConnectionInfo.hpp"
#include "tasks/FileTaskRequests.hpp"

#include <cerrno>
#include <cstddef>
#include <cstdio>
#include <limits>
#include <locale>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <sys/stat.h>
#include <unistd.h>

class ServerConfig;

// route() の戻り値に対応する出力引数だけが有効。
enum RouteResult
{
    RESPONSE_READY,      // response
    CGI_REQUIRED,        // cgi
    FILE_READ_REQUIRED,  // file
    FILE_WRITE_REQUIRED, // write
    AUTOINDEX_REQUIRED   // autoindex
};

class Router
{
public:
    RouteResult route(const HttpRequest& request, const ServerConfig& config, const ConnectionInfo& connection, HttpResponse& response, CgiRequest& cgi, FileReadRequest& file, FileWriteRequest& write, AutoindexRequest& autoindex);

    // 成功時は 0 を返す、不正なCGI出力なら502を返し呼び出し側でエラー応答作成
    int parseCgiOutput(const std::string& output, HttpResponse& response);

private:
    struct CgiTarget
    {
        std::string scriptPath;
        std::string scriptName;
        std::string pathInfo;
    };

    struct CgiOutputHeaders
    {
        std::map<std::string, std::string> fields;
        std::size_t bodyStart;
    };

    // Location and method selection
    const LocationConfig* findLocation(const std::string& urlPath, const ServerConfig& config) const;
    bool isMethodAllowed(const std::string& method, const LocationConfig& location) const;
    std::string buildAllow(const LocationConfig& location) const;
    std::string resolvePath(const std::string& urlPath, const LocationConfig& location) const;

    // Static files and directories
    static std::string getMimeType(const std::string& path);
    static int fileErrorStatus(int errorCode);
    static int checkStaticTarget(const std::string& path, bool& isDirectory);
    static std::string encodeUrlPath(const std::string& path);
    static HttpResponse makeDirectoryRedirect(const HttpRequest& request, const ConnectionInfo& connection);
    static int findIndexFile(const std::string& directoryPath, const LocationConfig& location, std::string& indexPath, bool& found);
    static RouteResult handleMissingIndex(const std::string& directoryPath, const std::string& urlPath, const LocationConfig& location, HttpResponse& response, AutoindexRequest& autoindex);

    // HTTP method handlers
    RouteResult handleGet(const HttpRequest& request, const LocationConfig& location, const ConnectionInfo& connection, HttpResponse& response, CgiRequest& cgi, FileReadRequest& file, AutoindexRequest& autoindex) const;
    RouteResult handlePost(const HttpRequest& request, const LocationConfig& location, const ConnectionInfo& connection, HttpResponse& response, CgiRequest& cgi, FileWriteRequest& write) const;
    RouteResult handleDelete(const HttpRequest& request, const LocationConfig& location, HttpResponse& response) const;

    // Header parsing shared by uploads and CGI
    static std::string toLowerAscii(const std::string& value);
    static void skipWhitespace(const std::string& text, std::size_t& pos);
    static bool readUploadToken(const std::string& text, std::size_t& pos, std::string& token);
    static bool readParameterValue(const std::string& text, std::size_t& pos, std::string& value, bool isFilename);
    static bool parseParameter(const std::string& text, std::size_t& pos, std::string& name, std::string& value);

    // Multipart uploads
    static int extractUploadFilename(const std::string& rawFilename, std::string& filename);
    static bool isValidBoundary(const std::string& boundary);
    static int extractBoundary(const std::string& contentType, std::string& boundary);
    static int parseContentDisposition(const std::string& text, std::string& fieldName, std::string& filename);
    static int parsePartHeaders(const std::string& body, std::size_t& pos, std::string& fieldName, std::string& filename);
    static bool findMultipartBoundary(const std::string& body, const std::string& boundary, std::size_t& pos, std::size_t& contentEnd, bool& isFinal);
    static int parseMultipart(const std::string& body, const std::string& boundary, std::string& filename, std::string& fileBody);
    static int prepareUpload(const HttpRequest& request, const LocationConfig& location, FileWriteRequest& write);

    // CGI script and request
    int findCgiScript(const std::string& urlPath, const LocationConfig& location, CgiTarget& target, bool& found) const;
    int prepareCgiRequest(const HttpRequest& request, const LocationConfig& location, const ConnectionInfo& connection, const CgiTarget& target, CgiRequest& cgi) const;

    // CGI environment
    static std::string buildCgiHeaderName(const std::string& name);
    static bool isExcludedCgiHeader(const std::string& name);
    static void collectConnectionHeaders(const HttpRequest& request, std::set<std::string>& connectionHeaders);
    static int appendCgiHttpHeaders(const HttpRequest& request, std::vector<std::string>& environment);
    static int appendCgiContentType(const HttpRequest& request, std::vector<std::string>& environment);
    static std::string buildCgiServerName(const HttpRequest& request, const ConnectionInfo& connection);
    static void appendCgiBaseEnvironment(const HttpRequest& request, const ConnectionInfo& connection, const CgiTarget& target, std::vector<std::string>& environment);

    // CGI output headers
    static int readCgiHeaderLine(const std::string& output, std::size_t& pos, std::string& line);
    static int parseCgiHeaderLine(const std::string& line, std::string& name, std::string& value);
    static int parseCgiHeaders(const std::string& output, CgiOutputHeaders& headers);
    static int parseCgiStatus(const std::string& value, int& code, std::string& reason);
    static bool isValidCgiContentType(const std::string& value);
    static int parseCgiContentLength(const std::string& value, std::size_t& length);

    // CGI Location URI
    static bool isValidUriScheme(const std::string& scheme);
    static bool isUriUnreserved(unsigned char c);
    static bool isUriSubDelimiter(unsigned char c);
    static bool isValidPercentEncoding(const std::string& value, std::size_t pos);
    static bool isValidUriComponent(const std::string& value, const std::string& extraAllowed);
    static bool splitUriAuthority(const std::string& authority, std::string& host);
    static bool isValidIpvFuture(const std::string& value);
    static bool isValidIpLiteral(const std::string& host);
    static bool isValidUriAuthority(const std::string& authority);
    static bool isValidCgiLocation(const std::string& value);

    // CGI response validation and header forwarding
    static int collectCgiOutputExclusions(const CgiOutputHeaders& headers, std::set<std::string>& excluded);
    static int validateCgiSpecialHeaders(const CgiOutputHeaders& headers, std::size_t bodySize, int& code, std::string& reason);
    static int validateCgiResponseForm(const CgiOutputHeaders& headers, std::size_t bodySize, int& code);
    static void applyCgiHeaders(const CgiOutputHeaders& headers, const std::set<std::string>& excluded, HttpResponse& response);
};

#endif
