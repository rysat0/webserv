#include "http/HttpResponse.hpp"

HttpResponse::HttpResponse(): statusCode_(200), reasonPhrase_("OK")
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
    this->statusCode_ = code;
    this->reasonPhrase_ = HttpResponse::defaultReasonPhrase(code);
}

void HttpResponse::setStatus(int code, const std::string& reason)
{
    this->statusCode_ = code;
    this->reasonPhrase_ = reason;
}

// A -> a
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

// update Content-Type and Content-Length
void HttpResponse::updateBodyHeaders(const std::string& contentType)
{
    if (contentType.empty())
        this->headers_.erase("content-type");
    else
        this->setHeader("Content-Type", contentType);

    std::ostringstream length;
	// change output template
    length.imbue(std::locale::classic());
    length << this->body_.size();

    this->setHeader("Content-Length", length.str());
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
    std::string defaultReason("OK");

    this->body_.swap(emptyBody);
    this->reasonPhrase_.swap(defaultReason);
    this->headers_.clear();
    this->statusCode_ = 200;
}

bool HttpResponse::shouldSendBody(int code)
{
	if(code != 204 && code != 205 && code != 304)
		return(true);
    return(false);
}

bool HttpResponse::shouldSendContentLength(int code)
{
	if(code != 204 && code != 304)
		return(true);
    return(false);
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
        if (it->first != "content-length" && it->first != "connection" && it->first != "transfer-encoding")
        {
            output += it->first;
            output += ": ";
            output += it->second;
            output += "\r\n";
        }
        ++it;
    }

    if (HttpResponse::shouldSendContentLength(this->statusCode_))
    {
        std::ostringstream length;
        length.imbue(std::locale::classic());
        length << this->getBody().size();

        output += "content-length: ";
        output += length.str();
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
