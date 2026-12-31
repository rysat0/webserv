#include "http/Router.hpp"

namespace
{
    bool isAsciiLetter(unsigned char c)
    {
        return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
    }

    std::size_t trimmedEnd(const std::string& text, std::size_t start)
    {
        std::size_t end = text.size();
        while (end > start && (text[end - 1] == ' ' || text[end - 1] == '\t'))
            --end;
        return end;
    }

    bool isManagedHeader(const std::string& name)
    {
        return name == "status" || name == "content-type" || name == "content-length";
    }

    bool isRedirectStatus(int code)
    {
        return code == 301 || code == 302 || code == 303 || code == 307 || code == 308;
    }
}

int Router::readCgiHeaderLine(const std::string& output, std::size_t& pos, std::string& line)
{
    // The 8 KiB limit includes the empty line separating headers and body.
    const std::size_t maxHeaderSize = 8 * 1024;
    std::size_t end = pos;
    while (end < output.size() && end < maxHeaderSize)
    {
        if (output[end] == '\r' || output[end] == '\n')
            break;
        ++end;
    }

    std::size_t lf = end;
    if (lf < output.size() && lf < maxHeaderSize && output[lf] == '\r')
        ++lf;
    if (lf >= output.size() || lf >= maxHeaderSize || output[lf] != '\n')
        return 502;

    line.assign(output, pos, end - pos);
    pos = lf + 1;
    return 0;
}

int Router::parseCgiHeaderLine(const std::string& line, std::string& name, std::string& value)
{
    std::size_t pos = 0;
    std::string parsedName;
    if (Router::readUploadToken(line, pos, parsedName) == false)
        return 502;
    if (pos >= line.size() || line[pos] != ':')
        return 502;
    ++pos;

    Router::skipWhitespace(line, pos);

    const std::size_t start = pos;

    while (pos < line.size())
    {
        const unsigned char c = static_cast<unsigned char>(line[pos]);
        if ((c < 0x20 && c != '\t') || c == 0x7f)
            return 502;
        ++pos;
    }

    name = Router::toLowerAscii(parsedName);

    // CGI-61 requires the separator after the code even for an empty reason.
    if (name != "status")
        pos = trimmedEnd(line, start);
    value.assign(line, start, pos - start);
    return 0;
}

int Router::parseCgiStatus(const std::string& value, int& code, std::string& reason)
{
    if (value.size() < 4 || value[3] != ' ')
        return 502;

    int parsedCode = 0;
    std::size_t i = 0;

    while (i < 3)
    {
        if (value[i] < '0' || value[i] > '9')
            return 502;

        parsedCode = parsedCode * 10 + (value[i] - '0');

        ++i;
    }
    if (parsedCode < 100 || parsedCode > 599)
        return 502;

    std::size_t start = 4;
    Router::skipWhitespace(value, start);

    reason.assign(value, start, trimmedEnd(value, start) - start);
    code = parsedCode;
    return 0;
}

bool Router::isValidCgiContentType(const std::string& value)
{
    std::size_t pos = 0;
    std::string token;
    if (Router::readUploadToken(value, pos, token) == false)
        return false;
    if (pos >= value.size() || value[pos] != '/')
        return false;
    ++pos;
    if (Router::readUploadToken(value, pos, token) == false)
        return false;

    Router::skipWhitespace(value, pos);

    while (pos < value.size())
    {
        if (value[pos] != ';')
            return false;
        ++pos;

        std::string paramName;
        std::string paramValue;
        if (Router::parseParameter(value, pos, paramName, paramValue) == false)
            return false;
    }
    return true;
}

bool Router::isValidUriScheme(const std::string& scheme)
{
    if (scheme.empty() || !isAsciiLetter(scheme[0]))
        return false;

    std::size_t i = 1;
    while (i < scheme.size())
    {
        const char c = scheme[i];
        const bool digit = c >= '0' && c <= '9';
        if (!isAsciiLetter(c) && !digit && c != '+' && c != '-' && c != '.')
            return false;
        ++i;
    }
    return true;
}

bool Router::isUriUnreserved(unsigned char c)
{
    if (isAsciiLetter(c) || (c >= '0' && c <= '9'))
        return true;
    return c == '-' || c == '.' || c == '_' || c == '~';
}

bool Router::isUriSubDelimiter(unsigned char c)
{
    static const std::string delimiters = "!$&'()*+,;=";

    return delimiters.find(static_cast<char>(c)) != std::string::npos;
}

bool Router::isValidPercentEncoding(const std::string& value, std::size_t pos)
{
    static const std::string hexChars = "0123456789ABCDEFabcdef";
    if (pos >= value.size() || value.size() - pos < 3 || value[pos] != '%')
        return false;
    return hexChars.find(value[pos + 1]) != std::string::npos
        && hexChars.find(value[pos + 2]) != std::string::npos;
}

bool Router::isValidUriComponent(const std::string& value, const std::string& extraAllowed)
{
    std::size_t pos = 0;

    while (pos < value.size())
    {
        const unsigned char c = static_cast<unsigned char>(value[pos]);
        if (c == '%')
        {
            if (Router::isValidPercentEncoding(value, pos) == false)
                return false;

            pos += 3;
            continue;
        }
        if (!Router::isUriUnreserved(c) && !Router::isUriSubDelimiter(c) && extraAllowed.find(value[pos]) == std::string::npos)
            return false;
        ++pos;
    }
    return true;
}

bool Router::splitUriAuthority(const std::string& authority, std::string& host)
{
    std::size_t start = 0;

    const std::size_t at = authority.find('@');
    if (at != std::string::npos)
    {
        if (authority.find('@', at + 1) != std::string::npos)
            return false;

        const std::string userinfo = authority.substr(0, at);
        if (Router::isValidUriComponent(userinfo, ":") == false)
            return false;

        start = at + 1;
    }

    std::size_t end = authority.size();
    if (start < authority.size() && authority[start] == '[')
    {
        const std::size_t close = authority.find(']', start + 1);
        if (close == std::string::npos)
            return false;

        end = close + 1;

        // Only a port separator may follow ']'
        if (end < authority.size() && authority[end] != ':')
            return false;
    }
    else
    {
        const std::size_t colon = authority.find(':', start);
        if (colon != std::string::npos)
            end = colon;
    }
    if (end < authority.size())
    {
        std::size_t i = end + 1;

        while (i < authority.size())
        {
            if (authority[i] < '0' || authority[i] > '9')
                return false;

            ++i;
        }
    }

    host = authority.substr(start, end - start);
    return true;
}

bool Router::isValidIpvFuture(const std::string& value)
{
    static const std::string hexChars = "0123456789ABCDEFabcdef";

    // Minimum format: v1.a
    if (value.size() < 4)
        return false;
    if (value[0] != 'v' && value[0] != 'V')
        return false;

    const std::size_t dot = value.find('.', 1);
    if (dot == std::string::npos || dot == 1 || dot + 1 == value.size())
        return false;
    if (value.find_first_not_of(hexChars, 1) != dot)
        return false;

    std::size_t pos = dot + 1;

    while (pos < value.size())
    {
        const unsigned char c = static_cast<unsigned char>(value[pos]);
        if (Router::isUriUnreserved(c) == false && Router::isUriSubDelimiter(c) == false && c != ':')
            return false;
        ++pos;
    }
    return true;
}

bool Router::isValidIpLiteral(const std::string& host)
{
    // Minimum format: [::]
    if (host.size() < 4)
        return false;
    if (host[0] != '[' || host[host.size() - 1] != ']')
        return false;

    const std::string value = host.substr(1, host.size() - 2);
    if (value[0] == 'v' || value[0] == 'V')
        return Router::isValidIpvFuture(value);

    return IpAddress::isValidIpv6Address(value);
}

bool Router::isValidUriAuthority(const std::string& authority)
{
    std::string host;
    if (Router::splitUriAuthority(authority, host) == false)
        return false;
    if (host.empty() == false && host[0] == '[')
        return Router::isValidIpLiteral(host);

    return Router::isValidUriComponent(host, "");
}

bool Router::isValidCgiLocation(const std::string& value)
{
    const std::size_t colon = value.find(':');
    if (colon == std::string::npos)
        return false;
    if (Router::isValidUriScheme(value.substr(0, colon)) == false)
        return false;
    std::size_t pos = colon + 1;

    // Validate authority
    if (value.compare(pos, 2, "//") == 0)
    {
        pos += 2;

        std::size_t end = value.find_first_of("/?#", pos);
        if (end == std::string::npos)
            end = value.size();
        if (Router::isValidUriAuthority(value.substr(pos, end - pos)) == false)
            return false;

        pos = end;
    }

    // Validate path
    std::size_t end = value.find_first_of("?#", pos);
    if (end == std::string::npos)
        end = value.size();
    if (Router::isValidUriComponent(
            value.substr(pos, end - pos), ":@/") == false)
        return false;

    pos = end;

    // Validate query
    if (pos < value.size() && value[pos] == '?')
    {
        ++pos;

        end = value.find('#', pos);
        if (end == std::string::npos)
            end = value.size();
        if (Router::isValidUriComponent(value.substr(pos, end - pos), ":@/?") == false)
            return false;

        pos = end;
    }

    // Validate fragment
    if (pos < value.size() && value[pos] == '#')
    {
        return Router::isValidUriComponent(value.substr(pos + 1), ":@/?");
    }
    return true;
}

int Router::parseCgiContentLength(const std::string& value, std::size_t& length)
{
    if (value.empty())
        return 502;

    const std::size_t maxValue = std::numeric_limits<std::size_t>::max();
    std::size_t result = 0;
    std::size_t i = 0;

    while (i < value.size())
    {
        if (value[i] < '0' || value[i] > '9')
            return 502;

        const std::size_t digit = value[i] - '0';

        // Check overflow before multiplication
        if (result > (maxValue - digit) / 10)
            return 502;

        result = result * 10 + digit;
        ++i;
    }

    length = result;
    return 0;
}

int Router::parseCgiHeaders(const std::string& output, CgiOutputHeaders& headers)
{
    std::size_t pos = 0;
    std::set<std::string> seen;
    std::map<std::string, std::string> fields;

    while (pos < output.size())
    {
        std::string line;
        int status = Router::readCgiHeaderLine(output, pos, line);
        if (status != 0)
            return status;
        if (line.empty())
        {
            headers.fields.swap(fields);
            headers.bodyStart = pos;
            return 0;
        }

        std::string name;
        std::string value;
        status = Router::parseCgiHeaderLine(line, name, value);
        if (status != 0)
            return status;

        // Empty and excluded fields still count as duplicates.
        if (seen.insert(name).second == false)
            return 502;
        if (value.empty())
            continue;

        fields[name] = value;
    }

    return 502;
}

int Router::collectCgiOutputExclusions(const CgiOutputHeaders& headers, std::set<std::string>& excluded)
{
    if (headers.fields.count("transfer-encoding") != 0)
        return 502;

    excluded.clear();
    excluded.insert("connection");
    excluded.insert("keep-alive");
    excluded.insert("te");
    excluded.insert("upgrade");
    excluded.insert("proxy-connection");

    std::map<std::string, std::string>::const_iterator it = headers.fields.find("connection");
    if (it == headers.fields.end())
        return 0;

    std::istringstream stream(it->second);
    std::string item;
    while (std::getline(stream, item, ','))
    {
        std::size_t pos = 0;
        Router::skipWhitespace(item, pos);
        if (pos == item.size())
            continue;

        std::string name;
        if (!Router::readUploadToken(item, pos, name))
            return 502;
        Router::skipWhitespace(item, pos);
        if (pos != item.size())
            return 502;

        // Connection must not suppress fields that determine the response form.
        name = Router::toLowerAscii(name);
        if (isManagedHeader(name) || name == "location")
            return 502;
        excluded.insert(name);
    }
    return 0;
}

int Router::validateCgiSpecialHeaders(const CgiOutputHeaders& headers, std::size_t bodySize, int& code, std::string& reason)
{
    int parsedCode = 0;
    std::string parsedReason;
    std::map<std::string, std::string>::const_iterator it;

    it = headers.fields.find("status");
    if (it != headers.fields.end())
    {
        if (Router::parseCgiStatus(it->second, parsedCode, parsedReason) != 0)
            return 502;
    }

    it = headers.fields.find("content-type");
    if (it != headers.fields.end() && Router::isValidCgiContentType(it->second) == false)
        return 502;

    it = headers.fields.find("location");
    if (it != headers.fields.end() && Router::isValidCgiLocation(it->second) == false)
        return 502;

    it = headers.fields.find("content-length");
    if (it != headers.fields.end())
    {
        std::size_t length = 0;
        if (Router::parseCgiContentLength(it->second, length) != 0)
            return 502;
        if (length != bodySize)
            return 502;
    }

    code = parsedCode;
    reason.swap(parsedReason);
    return 0;
}

int Router::validateCgiResponseForm(const CgiOutputHeaders& headers, std::size_t bodySize, int& code)
{
    const bool hasLocation = headers.fields.count("location") != 0;
    const bool hasType = headers.fields.count("content-type") != 0;
    if (code >= 100 && code < 200)
        return 502;

    // Only a standalone Location can omit Content-Type and imply 302.
    if (hasLocation && headers.fields.size() == 1 && bodySize == 0)
    {
        code = 302;
        return 0;
    }
    if (!hasType)
        return 502;
    if (hasLocation && !isRedirectStatus(code))
        return 502;
    if ((code == 204 || code == 205 || code == 304) && bodySize != 0)
        return 502;
    if (code == 0)
        code = 200;
    return 0;
}

void Router::applyCgiHeaders(const CgiOutputHeaders& headers, const std::set<std::string>& excluded, HttpResponse& response)
{
    std::map<std::string, std::string>::const_iterator it = headers.fields.begin();

    while (it != headers.fields.end())
    {
        const std::string& name = it->first;
        if (!isManagedHeader(name) && excluded.count(name) == 0)
            response.setHeader(name, it->second);

        ++it;
    }
}

int Router::parseCgiOutput(const std::string& output, HttpResponse& response)
{
    const std::size_t maxOutputSize = 8 * 1024 * 1024;
    if (output.size() > maxOutputSize)
        return 502;

    CgiOutputHeaders headers;
    int status = Router::parseCgiHeaders(output, headers);
    if (status != 0)
        return status;

    std::set<std::string> excluded;
    status = Router::collectCgiOutputExclusions(headers, excluded);
    if (status != 0)
        return status;

    const std::size_t bodySize = output.size() - headers.bodyStart;

    int code = 0;
    std::string reason;
    status = Router::validateCgiSpecialHeaders(headers, bodySize, code, reason);
    if (status != 0)
        return status;

    status = Router::validateCgiResponseForm(headers, bodySize, code);
    if (status != 0)
        return status;

    std::string contentType;

    std::map<std::string, std::string>::const_iterator it = headers.fields.find("content-type");
    if (it != headers.fields.end())
        contentType = it->second;

    std::string body = output.substr(headers.bodyStart);

    // Commit only after every header and the complete body have passed validation.
    response.reset();
    if (headers.fields.count("status") != 0)
        response.setStatus(code, reason);
    else
        response.setStatus(code);

    response.setBodyBySwap(body, contentType);

    Router::applyCgiHeaders(headers, excluded, response);
    return 0;
}
