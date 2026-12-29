#include "http/Router.hpp"

int Router::readCgiHeaderLine(const std::string& output, std::size_t& pos, std::string& line)
{
    const std::size_t maxHeaderSize = 8 * 1024;
    const std::size_t start = pos;

    std::size_t i = pos;

    while (i < output.size() && i < maxHeaderSize)
    {
        // LF
        if (output[i] == '\n')
        {
            line = output.substr(start, i - start);
            pos = i + 1;
            return 0;
        }

        // CRLF
        if (output[i] == '\r')
        {
            if (i + 1 >= output.size() || i + 1 >= maxHeaderSize || output[i + 1] != '\n')
                return 502;

            line = output.substr(start, i - start);
            pos = i + 2;
            return 0;
        }

        ++i;
    }

    // Missing newline or header size exceeded
    return 502;
}

int Router::parseCgiHeaderLine(const std::string& line, std::string& name, std::string& value)
{
    std::size_t pos = 0;
    std::string parsedName;

    // Read header name
    if (Router::readUploadToken(line, pos, parsedName) == false)
        return 502;

    // Check colon
    if (pos >= line.size() || line[pos] != ':')
        return 502;

    ++pos;

    // Skip leading whitespace
    Router::skipWhitespace(line, pos);

    const std::size_t start = pos;

    // Validate header value
    while (pos < line.size())
    {
        const unsigned char c = static_cast<unsigned char>(line[pos]);

        if ((c < 0x20 && c != '\t') || c == 0x7f)
            return 502;

        ++pos;
    }

    // Normalize header name
    name = Router::toLowerAscii(parsedName);

    // Keep trailing whitespace for Status validation
    if (name != "status")
    {
        while (pos > start
            && (line[pos - 1] == ' ' || line[pos - 1] == '\t'))
        {
            --pos;
        }
    }

    value = line.substr(start, pos - start);

    return 0;
}

int Router::parseCgiStatus(const std::string& value, int& code, std::string& reason)
{
    // Check status format
    if (value.size() < 4 || value[3] != ' ')
        return 502;

    // Parse three-digit status code
    int parsedCode = 0;
    std::size_t i = 0;

    while (i < 3)
    {
        if (value[i] < '0' || value[i] > '9')
            return 502;

        parsedCode = parsedCode * 10 + (value[i] - '0');

        ++i;
    }

    // Validate status code range
    if (parsedCode < 100 || parsedCode > 599)
        return 502;

    // Skip leading whitespace in reason phrase
    std::size_t start = 4;
    Router::skipWhitespace(value, start);

    // Remove trailing whitespace
    std::size_t end = value.size();

    while (end > start && (value[end - 1] == ' ' || value[end - 1] == '\t'))
    {
        --end;
    }

    // Set parsed status
    reason = value.substr(start, end - start);
    code = parsedCode;

    return 0;
}

bool Router::isValidCgiContentType(const std::string& value)
{
    std::size_t pos = 0;
    std::string token;

    // Read type
    if (Router::readUploadToken(value, pos, token) == false)
        return false;

    // Check slash
    if (pos >= value.size() || value[pos] != '/')
        return false;

    ++pos;

    // Read subtype
    if (Router::readUploadToken(value, pos, token) == false)
        return false;

    // Skip whitespace
    Router::skipWhitespace(value, pos);

    // Parse parameters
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
    if (scheme.empty())
        return false;

    // First character must be an ASCII letter
    const char first = scheme[0];

    if ((first < 'A' || first > 'Z')
        && (first < 'a' || first > 'z'))
        return false;

    // Validate remaining characters
    std::size_t i = 1;

    while (i < scheme.size())
    {
        const char c = scheme[i];

        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')
            || c == '+' || c == '-' || c == '.')
        {
            ++i;
            continue;
        }

        return false;
    }

    return true;
}

bool Router::isUriUnreserved(unsigned char c)
{
    // ASCII uppercase
    if (c >= 'A' && c <= 'Z')
        return true;

    // ASCII lowercase
    if (c >= 'a' && c <= 'z')
        return true;

    // Digit
    if (c >= '0' && c <= '9')
        return true;

    // Unreserved symbols
    if (c == '-' || c == '.' || c == '_' || c == '~')
        return true;

    return false;
}

bool Router::isUriSubDelimiter(unsigned char c)
{
    static const std::string delimiters = "!$&'()*+,;=";

    if (delimiters.find(static_cast<char>(c)) != std::string::npos)
        return true;

    return false;
}

bool Router::isValidPercentEncoding(const std::string& value, std::size_t pos)
{
    static const std::string hexChars = "0123456789ABCDEFabcdef";

    // Check position
    if (pos >= value.size())
        return false;

    // Check percent sign
    if (value[pos] != '%')
        return false;

    // Check remaining length
    if (value.size() - pos < 3)
        return false;

    // Check first hexadecimal digit
    if (hexChars.find(value[pos + 1]) == std::string::npos)
        return false;

    // Check second hexadecimal digit
    if (hexChars.find(value[pos + 2]) == std::string::npos)
        return false;

    return true;
}

bool Router::isValidUriComponent(const std::string& value, const std::string& extraAllowed)
{
    std::size_t pos = 0;

    while (pos < value.size())
    {
        const unsigned char c = static_cast<unsigned char>(value[pos]);

        // Percent encoding
        if (c == '%')
        {
            if (Router::isValidPercentEncoding(value, pos) == false)
                return false;

            pos += 3;
            continue;
        }

        // Unreserved characters and sub-delimiters
        if (Router::isUriUnreserved(c) == true || Router::isUriSubDelimiter(c) == true)
        {
            ++pos;
            continue;
        }

        // Component-specific characters
        if (extraAllowed.find(value[pos]) != std::string::npos)
        {
            ++pos;
            continue;
        }

        // Invalid character
        return false;
    }

    return true;
}