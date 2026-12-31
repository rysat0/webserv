#ifndef HTTP_RESPONSE_HPP
#define HTTP_RESPONSE_HPP

#include <cstddef>
#include <locale>
#include <map>
#include <sstream>
#include <string>

class ServerConfig;
struct FileReadRequest;

class HttpResponse
{
public:
    HttpResponse();
    void reset();

    // Status and headers
    void setStatus(int code);
    void setStatus(int code, const std::string& reason);
    void setHeader(const std::string& key, const std::string& value);

    void setBody(const std::string& body, const std::string& contentType);
    // 本文を引き取り、呼び出し元のbodyを空にする
    void setBodyBySwap(std::string& body, const std::string& contentType);

    // Response output
    std::string serializeHeaders() const;
    const std::string& getBody() const;

    // trueの場合だけfileの読み取りを依頼し成否をfinishErrorPageに渡す
    bool prepareErrorPage(const ServerConfig& config, FileReadRequest& file);
    void finishErrorPage(bool readSucceeded, const std::string& body);

    // makeErrorで設定したステータスを保ち、エラー本文は送信準備時に確定する
    static HttpResponse makeError(int code);
    static HttpResponse makeUploadSuccess(const std::string& filename);

private:
    int statusCode_;
    std::string reasonPhrase_;
    std::map<std::string, std::string> headers_;
    std::string body_;

    // Status and error pages
    static const char* defaultReasonPhrase(int code);
    static std::string buildDefaultErrorBody(int code);

    // Body headers
    static std::string formatContentLength(std::size_t size);
    void updateBodyHeaders(const std::string& contentType);
    void removeBodyHeaders();

    // Response serialization
    static bool shouldSendBody(int code);
    static bool shouldSendContentLength(int code);
    void appendHeaders(std::string& output) const;
};

#endif
