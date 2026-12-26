#include "http/Router.hpp"

int Router::extractUploadFilename(const std::string& rawFilename, std::string& filename)
{
    const std::size_t pos = rawFilename.find_last_of("/\\");

    std::string name;

    if (pos == std::string::npos)
        name = rawFilename;
    else
        name = rawFilename.substr(pos + 1);

    if (name.empty() || name == "." || name == "..")
        return 400;

    std::size_t i = 0;

    while (i < name.size())
    {
        const unsigned char c =
            static_cast<unsigned char>(name[i]);

        if (c < 32 || c == 127)
            return 400;

        ++i;
    }

    filename = name;

    return 0;
}

bool Router::isValidBoundary(const std::string& boundary)
{
    if (boundary.empty() || boundary.size() > 70)
        return false;

    if (boundary[boundary.size() - 1] == ' ')
        return false;

    const std::string allowed = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789'()+_,-./:=? ";

    std::size_t i = 0;

    while (i < boundary.size())
    {
        if (allowed.find(boundary[i]) == std::string::npos)
            return false;
        ++i;
    }

    return true;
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

    token = text.substr(start, pos - start);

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
            value = result;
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

    // Skip leading whitespace
    Router::skipWhitespace(text, i);

    // Read parameter name
    if (Router::readUploadToken(text, i, paramName) == false)
        return false;

    paramName = Router::toLowerAscii(paramName);

    // Check '='
    if (i >= text.size() || text[i] != '=')
        return false;
    ++i;

    // Read parameter value
    const bool isFilename = (paramName == "filename");

    if (Router::readParameterValue(text, i, paramValue, isFilename) == false)
        return false;

    // Skip trailing whitespace
    Router::skipWhitespace(text, i);

    // Check parameter delimiter
    if (i < text.size() && text[i] != ';')
        return false;

    name = paramName;
    value = paramValue;
    pos = i;

    return true;
}

int Router::extractBoundary(const std::string& contentType, std::string& boundary)
{
    std::size_t pos = 0;

    Router::skipWhitespace(contentType, pos);

    // Extract media type
    const std::size_t start = pos;

    while (pos < contentType.size() && contentType[pos] != ';' && contentType[pos] != ' ' && contentType[pos] != '\t')
        ++pos;

    const std::string mediaType = Router::toLowerAscii(
        contentType.substr(start, pos - start));

    if (mediaType != "multipart/form-data")
        return 415;
        // 415 Unsupported Media Type

    Router::skipWhitespace(contentType, pos);

    // Parse parameters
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

        if (name == "boundary")
        {
            if (found == true)
                return 400;

            if (Router::isValidBoundary(value) == false)
                return 400;

            result = value;
            found = true;
        }
    }

    // Missing boundary
    if (found == false)
        return 400;

    boundary = result;

    return 0;
}

int Router::parseContentDisposition(const std::string& text, std::string& fieldName, std::string& filename)
{
    std::size_t pos = 0;

    Router::skipWhitespace(text, pos);

    // Read disposition type
    std::string disposition;

    if (Router::readUploadToken(text, pos, disposition) == false)
        return 400;

    if (Router::toLowerAscii(disposition) != "form-data")
        return 400;

    Router::skipWhitespace(text, pos);

    // Parse parameters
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
            if (nameFound == true)
                return 400;

            parsedName = value;
            nameFound = true;
        }
        else if (name == "filename")
        {
            if (filenameFound == true)
                return 400;

            parsedFilename = value;
            filenameFound = true;
        }
    }

    if (nameFound == false)
        return 400;

    fieldName = parsedName;
    filename = parsedFilename;

    return 0;
}

int Router::parsePartHeaders(const std::string& body, std::size_t& pos, std::string& fieldName, std::string& filename)
{
    const std::size_t maxHeaderSize = 8192;
    const std::size_t start = pos;
    std::size_t i = pos;

    bool dispositionFound = false;
    std::string parsedName;
    std::string parsedFilename;

    while (i < body.size())
    {
        const std::size_t lineStart = i;

        // Find CRLF
        while (i < body.size() && body[i] != '\r')
        {
            if (body[i] == '\n' || i - start >= maxHeaderSize)
                return 400;
            ++i;
        }

        if (body.size() - i < 2 || body[i + 1] != '\n')
            return 400;

        const std::size_t lineEnd = i;
        i += 2;

        // Check total header size
        if (i - start > maxHeaderSize)
            return 400;

        // End of part headers
        if (lineStart == lineEnd)
        {
            if (dispositionFound == false)
                return 400;

            fieldName = parsedName;
            filename = parsedFilename;
            pos = i;

            return 0;
        }

        const std::string line =
            body.substr(lineStart, lineEnd - lineStart);

        std::size_t p = 0;
        std::string name;

        // Parse header name
        if (Router::readUploadToken(line, p, name) == false)
            return 400;

        if (p >= line.size() || line[p] != ':')
            return 400;
        ++p;

        name = Router::toLowerAscii(name);

        // Parse header value
        Router::skipWhitespace(line, p);

        std::size_t end = line.size();

        while (end > p
            && (line[end - 1] == ' ' || line[end - 1] == '\t'))
        {
            --end;
        }

        const std::string value = line.substr(p, end - p);

        // Validate header value
        std::size_t j = 0;

        while (j < value.size())
        {
            const unsigned char c =
                static_cast<unsigned char>(value[j]);

            if ((c < 32 && c != '\t') || c == 127)
                return 400;
            ++j;
        }

        // Content-Disposition
        if (name == "content-disposition")
        {
            if (dispositionFound == true)
                return 400;

            const int status = Router::parseContentDisposition(
                value, parsedName, parsedFilename);

            if (status != 0)
                return status;

            dispositionFound = true;
        }
        // Content-Transfer-Encoding
        else if (name == "content-transfer-encoding")
        {
            if (value.empty() == false
                && Router::toLowerAscii(value) != "binary")
                return 415;
        }
    }

    // Missing terminating empty line
    return 400;
}

bool Router::findMultipartBoundary(const std::string& body, const std::string& boundary, std::size_t& pos, std::size_t& contentEnd, bool& isFinal)
{
    const std::string marker = "--" + boundary;
    const std::string delimiter = "\r\n" + marker;

    std::size_t searchPos = pos;
    bool first = (pos == 0);

    while (searchPos < body.size())
    {
        std::size_t candidate;
        std::size_t i;

        // First boundary at the beginning of the body
        if (first && body.compare(0, marker.size(), marker) == 0)
        {
            candidate = 0;
            i = marker.size();
        }
        else
        {
            candidate = body.find(delimiter, searchPos);

            if (candidate == std::string::npos)
                return false;

            i = candidate + delimiter.size();
        }

        first = false;

        // Check closing boundary
        bool finalBoundary = false;

        if (body.compare(i, 2, "--") == 0)
        {
            finalBoundary = true;
            i += 2;
        }

        // Skip optional SP and HTAB
        Router::skipWhitespace(body, i);

        // Check boundary line ending
        if (body.compare(i, 2, "\r\n") == 0)
        {
            i += 2;
        }
        else if (finalBoundary == false || i != body.size())
        {
            searchPos = candidate + 1;
            continue;
        }

        // Commit result
        contentEnd = candidate;
        isFinal = finalBoundary;
        pos = i;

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
    if (Router::findMultipartBoundary(
            body, boundary, pos, contentEnd, isFinal) == false)
        return 400;

    if (isFinal)
        return 400;

    bool fileFound = false;
    std::string savedFilename;
    std::size_t fileStart = 0;
    std::size_t fileSize = 0;

    while (isFinal == false)
    {
        std::string fieldName;
        std::string rawFilename;

        // Parse part headers
        int status = Router::parsePartHeaders(
            body, pos, fieldName, rawFilename);

        if (status != 0)
            return status;

        // Remember content start
        const std::size_t contentStart = pos;

        // Find next boundary
        if (Router::findMultipartBoundary(
                body, boundary, pos, contentEnd, isFinal) == false)
            return 400;

        // Process file part
        if (rawFilename.empty() == false)
        {
            if (fileFound)
                return 400;

            status = Router::extractUploadFilename(
                rawFilename, savedFilename);

            if (status != 0)
                return status;

            fileStart = contentStart;
            fileSize = contentEnd - contentStart;
            fileFound = true;
        }
    }

    // Exactly one file is required
    if (fileFound == false)
        return 400;

    // Extract file after validating all parts
    filename = savedFilename;
    fileBody.assign(body, fileStart, fileSize);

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

    // Extract boundary
    const std::string contentType =
        request.getHeader("Content-Type");

    std::string boundary;

    int status = Router::extractBoundary(contentType, boundary);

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

    // Prepare file write request
    write.path = path;
    write.filename = filename;
    write.body.swap(fileBody);

    return 0;
}

RouteResult Router::handlePost(const HttpRequest& request, const LocationConfig& location,
    const ConnectionInfo& connection, HttpResponse& response, CgiRequest& cgi, FileWriteRequest& write) const
{
    // Upload
    if (location.getUploadPath().empty() == false)
    {
        const int uploadStatus = Router::prepareUpload(request, location, write);

        if (uploadStatus != 0)
        {
            response = HttpResponse::makeError(uploadStatus);
            return RESPONSE_READY;
        }

        return FILE_WRITE_REQUIRED;
    }

    // Find CGI script
    const std::string& urlPath = request.getPath();

    CgiTarget target;
    bool cgiFound = false;

    int status = this->findCgiScript(urlPath, location, target, cgiFound);

    // Check non-CGI target
    if (status == 0 && cgiFound == false)
    {
        const std::string path = this->resolvePath(urlPath, location);

        bool isDirectory = false;

        status = Router::checkStaticTarget(path, isDirectory);

        // Directory handling
        if (status == 0 && isDirectory)
        {
            std::string indexPath;
            bool indexFound = false;

            status = Router::findIndexFile(path, location, indexPath, indexFound);

            // Missing index
            if (status == 0 && indexFound == false)
                status = 403;

            // Check whether index is CGI
            if (status == 0)
            {
                std::string indexUrl = urlPath;

                if (indexUrl[indexUrl.size() - 1] != '/')
                    indexUrl += '/';

                indexUrl += location.getIndex();

                status = this->findCgiScript(indexUrl, location, target, cgiFound);
            }
        }
    }

    // Non-CGI target
    if (status == 0 && cgiFound == false)
    {
        response = HttpResponse::makeError(405);

        std::string allow;

        if (this->isMethodAllowed("GET", location))
            allow = "GET";

        response.setHeader("Allow", allow);

        return RESPONSE_READY;
    }

    // Prepare CGI request
    if (status == 0)
    {
        status = this->prepareCgiRequest(request, location, connection, target, cgi);
    }

    // Error response
    if (status != 0)
    {
        response = HttpResponse::makeError(status);
        return RESPONSE_READY;
    }

    return CGI_REQUIRED;
}