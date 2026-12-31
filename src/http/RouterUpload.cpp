#include "http/Router.hpp"

namespace
{
    // The limit includes every CRLF, including the final empty line.
    bool readPartLine(const std::string& body, std::size_t start, std::size_t& pos, std::string& line)
    {
        const std::size_t maxHeaderBytes = 8 * 1024;
        const std::size_t lineStart = pos;

        while (pos < body.size() && pos - start < maxHeaderBytes)
        {
            if (body[pos] == '\n')
                return false;
            if (body[pos] == '\r')
            {
                if (pos - start > maxHeaderBytes - 2 || body.compare(pos, 2, "\r\n") != 0)
                    return false;
                line.assign(body, lineStart, pos - lineStart);
                pos += 2;
                return true;
            }
            ++pos;
        }
        return false;
    }

    bool readPartValue(const std::string& line, std::size_t start, std::string& value)
    {
        const std::size_t first = line.find_first_not_of(" \t", start);
        if (first == std::string::npos)
        {
            value.clear();
            return true;
        }

        const std::size_t last = line.find_last_not_of(" \t");
        std::size_t i = first;
        while (i <= last)
        {
            const unsigned char c = static_cast<unsigned char>(line[i]);
            if ((c < 0x20 && c != '\t') || c == 0x7f)
                return false;
            ++i;
        }
        value.assign(line, first, last - first + 1);
        return true;
    }
}

int Router::extractUploadFilename(const std::string& rawFilename, std::string& filename)
{
    // Keep only the final component. Percent escapes are literal filename bytes.
    const std::size_t separator = rawFilename.find_last_of("/\\");
    std::size_t start = 0;
    if (separator != std::string::npos)
        start = separator + 1;

    std::string name = rawFilename.substr(start);
    if (name.empty() || name == "." || name == "..")
        return 400;

    std::size_t i = 0;
    while (i < name.size())
    {
        const unsigned char c = static_cast<unsigned char>(name[i]);
        if (c < 0x20 || c == 0x7f)
            return 400;
        ++i;
    }

    filename.swap(name);
    return 0;
}

bool Router::isValidBoundary(const std::string& boundary)
{
    static const std::string allowed = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789'()+_,-./:=? ";

    if (boundary.empty() || boundary.size() > 70 || boundary[boundary.size() - 1] == ' ')
        return false;
    return boundary.find_first_not_of(allowed) == std::string::npos;
}

std::string Router::toLowerAscii(const std::string& value)
{
    std::string result = value;
    std::size_t i = 0;

    while (i < result.size())
    {
        if (result[i] >= 'A' && result[i] <= 'Z')
            result[i] = static_cast<char>(result[i] - 'A' + 'a');
        ++i;
    }

    return result;
}

void Router::skipWhitespace(const std::string& text, std::size_t& pos)
{
    while (pos < text.size() && (text[pos] == ' ' || text[pos] == '\t'))
    {
        ++pos;
    }
}

bool Router::readUploadToken(const std::string& text, std::size_t& pos, std::string& token)
{
    static const std::string tokenChars = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789!#$%&'*+-.^_`|~";
    const std::size_t start = pos;

    while (pos < text.size() && tokenChars.find(text[pos]) != std::string::npos)
    {
        ++pos;
    }

    if (pos == start)
        return false;

    token.assign(text, start, pos - start);

    return true;
}

bool Router::readParameterValue(const std::string& text, std::size_t& pos, std::string& value, bool isFilename)
{
    if (pos >= text.size())
        return false;

    // Token
    if (text[pos] != '"')
        return Router::readUploadToken(text, pos, value);

    // Quoted-string
    std::string result;
    std::size_t i = pos + 1;

    while (i < text.size())
    {
        unsigned char c = static_cast<unsigned char>(text[i]);
        ++i;

        // Closing quote
        if (c == '"')
        {
            value.swap(result);
            pos = i;
            return true;
        }

        // Escape character
        if (c == '\\')
        {
            if (i >= text.size())
                return false;

            c = static_cast<unsigned char>(text[i]);
            ++i;

            // Preserve Windows path separators until basename extraction.
            if (isFilename && c != '"' && c != '\\')
                result += '\\';
        }

        // Invalid control character
        if ((c < 32 && c != '\t') || c == 127)
            return false;

        result += static_cast<char>(c);
    }

    // Missing closing quote
    return false;
}

bool Router::parseParameter(const std::string& text, std::size_t& pos, std::string& name, std::string& value)
{
    std::size_t i = pos;
    std::string paramName;
    std::string paramValue;

    Router::skipWhitespace(text, i);

    if (Router::readUploadToken(text, i, paramName) == false)
        return false;

    paramName = Router::toLowerAscii(paramName);

    if (i >= text.size() || text[i] != '=')
        return false;
    ++i;

    const bool isFilename = (paramName == "filename");
    if (Router::readParameterValue(text, i, paramValue, isFilename) == false)
        return false;

    Router::skipWhitespace(text, i);

    if (i < text.size() && text[i] != ';')
        return false;

    name.swap(paramName);
    value.swap(paramValue);
    pos = i;

    return true;
}

int Router::extractBoundary(const std::string& contentType, std::string& boundary)
{
    std::size_t pos = 0;
    Router::skipWhitespace(contentType, pos);

    // Extract media type
    const std::size_t start = pos;

    while (pos < contentType.size() && contentType[pos] != ';'
           && contentType[pos] != ' ' && contentType[pos] != '\t')
        ++pos;

    const std::string mediaType = Router::toLowerAscii(contentType.substr(start, pos - start));

    if (mediaType != "multipart/form-data")
        return 415;

    Router::skipWhitespace(contentType, pos);
    bool found = false;
    std::string result;

    while (pos < contentType.size())
    {
        if (contentType[pos] != ';')
            return 400;
        ++pos;

        Router::skipWhitespace(contentType, pos);

        if (pos == contentType.size())
            break;

        if (contentType[pos] == ';')
            continue;

        std::string name;
        std::string value;

        if (Router::parseParameter(contentType, pos, name, value) == false)
            return 400;

        if (name != "boundary")
            continue;
        if (found || !Router::isValidBoundary(value))
            return 400;

        result.swap(value);
        found = true;
    }

    if (!found)
        return 400;
    boundary.swap(result);
    return 0;
}

int Router::parseContentDisposition(const std::string& text, std::string& fieldName, std::string& filename)
{
    std::size_t pos = 0;
    Router::skipWhitespace(text, pos);
    std::string disposition;

    if (Router::readUploadToken(text, pos, disposition) == false)
        return 400;

    if (Router::toLowerAscii(disposition) != "form-data")
        return 400;

    Router::skipWhitespace(text, pos);
    bool nameFound = false;
    bool filenameFound = false;
    std::string parsedName;
    std::string parsedFilename;

    while (pos < text.size())
    {
        if (text[pos] != ';')
            return 400;
        ++pos;

        std::string name;
        std::string value;

        if (Router::parseParameter(text, pos, name, value) == false)
            return 400;

        if (name == "name")
        {
            if (nameFound)
                return 400;

            parsedName.swap(value);
            nameFound = true;
        }
        else if (name == "filename")
        {
            if (filenameFound)
                return 400;

            parsedFilename.swap(value);
            filenameFound = true;
        }
    }

    if (!nameFound)
        return 400;

    fieldName.swap(parsedName);
    filename.swap(parsedFilename);

    return 0;
}

int Router::parsePartHeaders(const std::string& body, std::size_t& pos, std::string& fieldName, std::string& filename)
{
    std::size_t cursor = pos;
    bool dispositionFound = false;
    std::string parsedName;
    std::string parsedFilename;
    std::string line;

    while (readPartLine(body, pos, cursor, line))
    {
        if (line.empty())
        {
            if (!dispositionFound)
                return 400;
            fieldName.swap(parsedName);
            filename.swap(parsedFilename);
            pos = cursor;
            return 0;
        }

        std::size_t colon = 0;
        std::string name;
        if (!Router::readUploadToken(line, colon, name) || colon == line.size() || line[colon] != ':')
            return 400;

        std::string value;
        if (!readPartValue(line, colon + 1, value))
            return 400;

        name = Router::toLowerAscii(name);
        if (name == "content-disposition")
        {
            if (dispositionFound)
                return 400;
            const int status = Router::parseContentDisposition(value, parsedName, parsedFilename);
            if (status != 0)
                return status;
            dispositionFound = true;
        }
        else if (name == "content-transfer-encoding" && !value.empty() && Router::toLowerAscii(value) != "binary")
            return 415;
    }
    return 400;
}

bool Router::findMultipartBoundary(const std::string& body, const std::string& boundary, std::size_t& pos, std::size_t& contentEnd, bool& isFinal)
{
    const std::string marker = "--" + boundary;
    const std::string delimiter = "\r\n" + marker;
    std::size_t searchPos = pos;

    while (searchPos < body.size())
    {
        std::size_t candidate;
        std::size_t end;

        // Only the first delimiter can start without a preceding CRLF.
        if (searchPos == 0 && body.compare(0, marker.size(), marker) == 0)
        {
            candidate = 0;
            end = marker.size();
        }
        else
        {
            candidate = body.find(delimiter, searchPos);
            if (candidate == std::string::npos)
                return false;
            end = candidate + delimiter.size();
        }

        const bool closing = body.compare(end, 2, "--") == 0;
        if (closing)
            end += 2;
        Router::skipWhitespace(body, end);

        if (body.compare(end, 2, "\r\n") == 0)
            end += 2;
        else if (!closing || end != body.size())
        {
            // A matching prefix with an invalid suffix is part of the payload.
            searchPos = candidate + 1;
            continue;
        }

        contentEnd = candidate;
        isFinal = closing;
        pos = end;
        return true;
    }
    return false;
}

int Router::parseMultipart(const std::string& body, const std::string& boundary, std::string& filename, std::string& fileBody)
{
    std::size_t pos = 0;
    std::size_t contentEnd = 0;
    bool isFinal = false;

    // Find first boundary
    if (!Router::findMultipartBoundary(body, boundary, pos, contentEnd, isFinal))
        return 400;

    if (isFinal)
        return 400;

    bool fileFound = false;
    std::string savedFilename;
    std::size_t fileStart = 0;
    std::size_t fileSize = 0;

    while (!isFinal)
    {
        std::string fieldName;
        std::string rawFilename;

        int status = Router::parsePartHeaders(body, pos, fieldName, rawFilename);

        if (status != 0)
            return status;

        const std::size_t contentStart = pos;

        if (!Router::findMultipartBoundary(body, boundary, pos, contentEnd, isFinal))
            return 400;

        // Ignore ordinary fields and unselected files, but validate every part.
        if (rawFilename.empty())
            continue;
        if (fileFound)
            return 400;

        status = Router::extractUploadFilename(rawFilename, savedFilename);
        if (status != 0)
            return status;

        fileStart = contentStart;
        fileSize = contentEnd - contentStart;
        fileFound = true;
    }

    // Exactly one file is required
    if (!fileFound)
        return 400;

    // Extract file after validating all parts
    fileBody.assign(body, fileStart, fileSize);
    filename.swap(savedFilename);

    return 0;
}

int Router::prepareUpload(const HttpRequest& request, const LocationConfig& location, FileWriteRequest& write)
{
    // Check Content-Encoding
    const std::vector<std::pair<std::string, std::string> >& headers =
        request.getHeaders();

    std::size_t i = 0;

    while (i < headers.size())
    {
        if (headers[i].first == "content-encoding"
            && headers[i].second.empty() == false)
            return 415;
        ++i;
    }

    std::string boundary;
    int status = Router::extractBoundary(request.getHeader("Content-Type"), boundary);

    if (status != 0)
        return status;

    // Parse multipart body
    std::string filename;
    std::string fileBody;

    status = Router::parseMultipart(
        request.getBody(), boundary, filename, fileBody);

    if (status != 0)
        return status;

    // Build upload path
    std::string path = location.getUploadPath();

    if (path.empty())
        return 500;

    if (path[path.size() - 1] != '/')
        path += '/';

    path += filename;

    // Publish the write request only after the entire multipart body is valid.
    write.path.swap(path);
    write.filename.swap(filename);
    write.body.swap(fileBody);

    return 0;
}

RouteResult Router::handlePost(const HttpRequest& request, const LocationConfig& location, const ConnectionInfo& connection, HttpResponse& response, CgiRequest& cgi, FileWriteRequest& write) const
{
    if (!location.getUploadPath().empty())
    {
        const int status = Router::prepareUpload(request, location, write);
        if (status == 0)
            return FILE_WRITE_REQUIRED;

        response = HttpResponse::makeError(status);
        return RESPONSE_READY;
    }

    const std::string& urlPath = request.getPath();
    CgiTarget target;
    bool cgiFound = false;
    int status = this->findCgiScript(urlPath, location, target, cgiFound);

    std::string path;
    bool isDirectory = false;
    if (status == 0 && !cgiFound)
    {
        path = this->resolvePath(urlPath, location);
        status = Router::checkStaticTarget(path, isDirectory);
    }

    // Directory POST checks the index without redirecting or listing the directory.
    if (status == 0 && isDirectory)
    {
        std::string indexPath;
        bool indexFound = false;
        status = Router::findIndexFile(path, location, indexPath, indexFound);
        if (status == 0 && !indexFound)
            status = 403;

        if (status == 0)
        {
            std::string indexUrl = urlPath;
            if (indexUrl[indexUrl.size() - 1] != '/')
                indexUrl += '/';
            indexUrl += location.getIndex();
            status = this->findCgiScript(indexUrl, location, target, cgiFound);
        }
    }

    if (status == 0 && !cgiFound)
    {
        // A non-CGI target cannot accept POST, even when the location allows it.
        std::string allow;
        if (this->isMethodAllowed("GET", location))
            allow = "GET";
        response = HttpResponse::makeError(405);
        response.setHeader("Allow", allow);
        return RESPONSE_READY;
    }

    if (status == 0)
        status = this->prepareCgiRequest(request, location, connection, target, cgi);

    if (status != 0)
    {
        response = HttpResponse::makeError(status);
        return RESPONSE_READY;
    }
    return CGI_REQUIRED;
}
