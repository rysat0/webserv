#include "http/HttpResponse.hpp"
#include "config/ServerConfig.hpp"
#include "tasks/FileTaskRequests.hpp"

namespace
{
    bool isBodyHeader(const std::string& name)
    {
        if (name.compare(0, 8, "content-") == 0)
            return true;
        if (name == "etag" || name == "last-modified")
            return true;
        return name == "digest" || name == "repr-digest";
    }

    void appendEscapedFilename(std::string& body, const std::string& filename)
    {
        std::size_t i = 0;

        while (i < filename.size())
        {
            if (filename[i] == '&')
                body += "&amp;";
            else if (filename[i] == '<')
                body += "&lt;";
            else if (filename[i] == '>')
                body += "&gt;";
            else if (filename[i] == '"')
                body += "&quot;";
            else if (filename[i] == '\'')
                body += "&#39;";
            else
                body += filename[i];
            ++i;
        }
    }
}

HttpResponse::HttpResponse() : statusCode_(200), reasonPhrase_(HttpResponse::defaultReasonPhrase(200))
{
}

const char* HttpResponse::defaultReasonPhrase(int code)
{
    switch (code)
    {
        case 200: return "OK";
        case 201: return "Created";
        case 204: return "No Content";
        case 205: return "Reset Content";

        case 301: return "Moved Permanently";
        case 302: return "Found";
        case 303: return "See Other";
        case 304: return "Not Modified";
        case 307: return "Temporary Redirect";
        case 308: return "Permanent Redirect";

        case 400: return "Bad Request";
        case 401: return "Unauthorized";
        case 403: return "Forbidden";
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 408: return "Request Timeout";
        case 409: return "Conflict";
        case 411: return "Length Required";
        case 413: return "Content Too Large";
        case 414: return "URI Too Long";
        case 415: return "Unsupported Media Type";
        case 417: return "Expectation Failed";
        case 431: return "Request Header Fields Too Large";

        case 500: return "Internal Server Error";
        case 501: return "Not Implemented";
        case 502: return "Bad Gateway";
        case 503: return "Service Unavailable";
        case 504: return "Gateway Timeout";
        case 505: return "HTTP Version Not Supported";

        default: return "";
    }
}

void HttpResponse::setStatus(int code)
{
    this->setStatus(code, HttpResponse::defaultReasonPhrase(code));
}

void HttpResponse::setStatus(int code, const std::string& reason)
{
    this->statusCode_ = code;
    this->reasonPhrase_ = reason;
}

void HttpResponse::setHeader(const std::string& key, const std::string& value)
{
    std::string name = key;
    std::size_t i = 0;

    while (i < name.size())
    {
        if (name[i] >= 'A' && name[i] <= 'Z')
            name[i] = static_cast<char>(name[i] - 'A' + 'a');
        ++i;
    }
    this->headers_[name] = value;
}

std::string HttpResponse::formatContentLength(std::size_t size)
{
    std::ostringstream length;
    length.imbue(std::locale::classic());
    length << size;

    return length.str();
}

void HttpResponse::updateBodyHeaders(const std::string& contentType)
{
    if (contentType.empty())
        this->headers_.erase("content-type");
    else
        this->setHeader("Content-Type", contentType);

    this->setHeader("Content-Length", HttpResponse::formatContentLength(this->body_.size()));
}

void HttpResponse::setBody(const std::string& body, const std::string& contentType)
{
    this->body_ = body;
    this->updateBodyHeaders(contentType);
}

void HttpResponse::setBodyBySwap(std::string& body, const std::string& contentType)
{
    this->body_.swap(body);

    std::string empty;
    body.swap(empty);

    this->updateBodyHeaders(contentType);
}

void HttpResponse::reset()
{
    std::string emptyBody;
    std::string defaultReason(HttpResponse::defaultReasonPhrase(200));

    this->body_.swap(emptyBody);
    this->reasonPhrase_.swap(defaultReason);
    this->headers_.clear();
    this->statusCode_ = 200;
}

bool HttpResponse::shouldSendBody(int code)
{
    return code != 204 && code != 205 && code != 304;
}

bool HttpResponse::shouldSendContentLength(int code)
{
    return code != 204 && code != 304;
}

const std::string& HttpResponse::getBody() const
{
    static const std::string emptyBody;

    if (HttpResponse::shouldSendBody(this->statusCode_) == false)
        return emptyBody;
    return this->body_;
}

void HttpResponse::appendHeaders(std::string& output) const
{
    std::map<std::string, std::string>::const_iterator it = this->headers_.begin();

    while (it != this->headers_.end())
    {
        // Content-Length and Connection are generated from the final response.
        const std::string& name = it->first;
        const bool generated = name == "content-length" || name == "connection";
        if (!generated && name != "transfer-encoding")
        {
            output += name;
            output += ": ";
            output += it->second;
            output += "\r\n";
        }
        ++it;
    }

    if (HttpResponse::shouldSendContentLength(this->statusCode_))
    {
        output += "content-length: ";
        output += HttpResponse::formatContentLength(this->getBody().size());
        output += "\r\n";
    }

    output += "connection: close\r\n";
    output += "\r\n";
}

std::string HttpResponse::serializeHeaders() const
{
    std::ostringstream status;
    status.imbue(std::locale::classic());
    status << "HTTP/1.0 " << this->statusCode_ << " " << this->reasonPhrase_ << "\r\n";

    std::string output = status.str();
    this->appendHeaders(output);

    return output;
}

HttpResponse HttpResponse::makeError(int code)
{
    HttpResponse response;
    response.setStatus(code);

    return response;
}

std::string HttpResponse::buildDefaultErrorBody(int code)
{
    std::ostringstream body;
    body.imbue(std::locale::classic());

    const char* reason = HttpResponse::defaultReasonPhrase(code);

    body << "<!DOCTYPE html>\n";
    body << "<html>\n";
    body << "<head>\n";
    body << "<title>" << code << " " << reason << "</title>\n";
    body << "</head>\n";
    body << "<body>\n";
    body << "<h1>" << code << " " << reason << "</h1>\n";
    body << "</body>\n";
    body << "</html>\n";

    return body.str();
}

void HttpResponse::removeBodyHeaders()
{
    std::map<std::string, std::string>::iterator it = this->headers_.begin();

    while (it != this->headers_.end())
    {
        std::map<std::string, std::string>::iterator current = it;
        ++it;
        if (isBodyHeader(current->first))
            this->headers_.erase(current);
    }
}

bool HttpResponse::prepareErrorPage(const ServerConfig& config, FileReadRequest& file)
{
    if (this->statusCode_ < 400 || this->statusCode_ > 599)
        return false;

    const std::map<int, std::string>& errorPages = config.getErrorPages();

    std::map<int, std::string>::const_iterator it = errorPages.find(this->statusCode_);

    if (it != errorPages.end())
    {
        file.path = it->second;
        file.contentType = "text/html";
        return true;
    }

    // 未指定時も読み取り失敗時と同じ内蔵 HTML を使う。
    this->finishErrorPage(false, std::string());
    return false;
}

void HttpResponse::finishErrorPage(bool readSucceeded, const std::string& body)
{
    this->removeBodyHeaders();

    // 空ファイルも読み取り成功ならそのまま採用
    if (readSucceeded)
    {
        this->setBody(body, "text/html");
        return;
    }

    std::string defaultBody = HttpResponse::buildDefaultErrorBody(this->statusCode_);
    this->setBodyBySwap(defaultBody, "text/html");
}

HttpResponse HttpResponse::makeUploadSuccess(const std::string& filename)
{
    HttpResponse response;
    std::string body;

    body += "<!DOCTYPE html>\n";
    body += "<html>\n";
    body += "<head>\n";
    body += "<title>Upload Successful</title>\n";
    body += "</head>\n";
    body += "<body>\n";
    body += "<h1>Upload Successful</h1>\n";
    body += "<p>Filename: ";
    appendEscapedFilename(body, filename);
    body += "</p>\n";
    body += "</body>\n";
    body += "</html>\n";

    response.setStatus(200);
    response.setBodyBySwap(body, "text/html");

    return response;
}
