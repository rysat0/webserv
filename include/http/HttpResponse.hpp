#ifndef HTTP_RESPONSE_HPP
#define HTTP_RESPONSE_HPP

#include <map>
#include <string>
#include <sstream>
#include <locale>

class ServerConfig;
struct FileReadRequest;

class HttpResponse
{
public:
    HttpResponse();
    void reset();

    void setStatus(int code);
    void setStatus(int code, const std::string& reason);
    void setHeader(const std::string& key, const std::string& value);

    void setBody(const std::string& body, const std::string& contentType);
    void setBodyBySwap(std::string& body, const std::string& contentType);

    std::string serializeHeaders() const;
    const std::string& getBody() const;

    bool prepareErrorPage(const ServerConfig& config, FileReadRequest& file);
    void finishErrorPage(bool readSucceeded, const std::string& body);

    static HttpResponse makeError(int code);
    static HttpResponse makeUploadSuccess(const std::string& filename);

private:
    int statusCode_;
    std::string reasonPhrase_;
    std::map<std::string, std::string> headers_;
    std::string body_;

    static const char* defaultReasonPhrase(int code);
    static std::string buildDefaultErrorBody(int code);
    static bool shouldSendBody(int code);
    static bool shouldSendContentLength(int code);

    void removeBodyHeaders();
    void appendHeaders(std::string& output) const;
    void updateBodyHeaders(const std::string& contentType);
};

#endif
