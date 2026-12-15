#include "http/HttpRequest.hpp"

namespace
{
    bool isTargetChar(char byte)
    {
        static const std::string allowed =
            "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-._~!$&'()*+,;=:@/";

		if(allowed.find(byte) != std::string::npos)
			return (true);
        return (false);
    }

    int hexValue(char byte)
    {
        if (byte >= '0' && byte <= '9')
            return byte - '0';
        if (byte >= 'a' && byte <= 'f')
            return byte - 'a' + 10;
        if (byte >= 'A' && byte <= 'F')
            return byte - 'A' + 10;
        return -1;
    }

	// pos means position of '%'
	// "%xx to bytes"
    int readPercentByte(const std::string& text, std::size_t pos)
    {
        if (text.size() - pos < 3)
            return -1;

		// 10 to 16
        const int high = hexValue(text[pos + 1]);
        const int low = hexValue(text[pos + 2]);
        if (high < 0 || low < 0)
            return -1;

        return high * 16 + low;
    }

	bool normalizePath(const std::string& decodedPath, std::string& normalizedPath)
	{
		const std::size_t lastSlash = decodedPath.rfind('/');
		const std::string lastPart = decodedPath.substr(lastSlash + 1);
		const bool keepTrailingSlash = lastPart.empty() || lastPart == "." || lastPart == "..";

		std::vector<std::string> parts;
		std::size_t start = 1;

		while (start < decodedPath.size())
		{
			std::size_t end = decodedPath.find('/', start);
			if (end == std::string::npos)
				end = decodedPath.size();

			const std::string part = decodedPath.substr(start, end - start);
			if (part == "..")
			{
				if (parts.empty())
					return false;
				parts.pop_back();
			}
			else if (!part.empty() && part != ".")
			{
				parts.push_back(part);
			}

			start = end + 1;
		}

		normalizedPath = "/";
		std::size_t i = 0;

		while (i < parts.size())
		{
			if (i != 0)
				normalizedPath += '/';
			normalizedPath += parts[i];
			++i;
		}
		if (keepTrailingSlash && normalizedPath != "/")
			normalizedPath += '/';

		return true;
	}

	bool isAsciiAlnum(char byte)
	{
		return (byte >= 'A' && byte <= 'Z') || (byte >= 'a' && byte <= 'z') || (byte >= '0' && byte <= '9');
	}

	bool parseBoundedDecimal(const std::string& text, std::size_t maxValue, std::size_t& result)
	{
		if (text.empty())
			return false;

		std::size_t number = 0;
		std::size_t i = 0;
		while (i < text.size())
		{
			if (text[i] < '0' || text[i] > '9')
				return false;

			const std::size_t digit = text[i] - '0';
			if (number > maxValue / 10 || (number == maxValue / 10 && digit > maxValue % 10))
				return false;

			number = number * 10 + digit;

			++i;
		}

		result = number;
		return true;
	}

	void skipOws(const std::string& text, std::size_t& pos)
	{
		while (pos < text.size() && (text[pos] == ' ' || text[pos] == '\t'))
			++pos;
	}

	bool readToken(const std::string& text, std::size_t& pos)
	{
		static const std::string tokenChars =
			"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789!#$%&'*+-.^_`|~";
		const std::size_t start = pos;

		while (pos < text.size() && tokenChars.find(text[pos]) != std::string::npos)
			++pos;
		if(pos != start)
			return (true);
		return (false);
	}

	// 呼び出し時点でposは値の先頭を指してる
	// = の後ろにあるパラメーター値を1つ読み、`pos` を値の直後まで進める関数
	bool readParameterValue(const std::string& text, std::size_t& pos)
	{
		if (pos == text.size() || text[pos] != '"')
			return readToken(text, pos);

		++pos;

		while (pos < text.size())
		{
			unsigned char byte = static_cast<unsigned char>(text[pos]);
			++pos;

			if (byte == '"')
				return true;
			if (byte == '\\')
			{
				if (pos == text.size())
					return false;
				byte = static_cast<unsigned char>(text[pos]);
				++pos;
			}
			if ((byte < 0x20 && byte != '\t') || byte == 0x7f)
				return false;
		}
		return false;
	}
}

// initialize
HttpRequest::HttpRequest(std::size_t maxBodySize)
: state_(INCOMPLETE), phase_(REQUEST_LINE), errorCode_(0), maxBodySize_(maxBodySize),
	chunkCrlfBytes_(0), trailerBytes_(0), chunkExtensionBytes_(0), extensionStart_(std::string::npos),
	pendingCR_(false), lineBytes_(0), headerBytes_(0), remainingBodyBytes_(0)
{
}

const std::string& HttpRequest::getMethod() const
{
    return this->method_;
}

const std::string& HttpRequest::getPath() const
{
    return this->path_;
}

const std::string& HttpRequest::getQueryString() const
{
    return this->queryString_;
}

const std::string& HttpRequest::getVersion() const
{
    return this->version_;
}

const std::vector<std::pair<std::string, std::string> >&HttpRequest::getHeaders() const
{
    return this->headers_;
}

std::string HttpRequest::getHeader(const std::string& key) const
{
    std::string name = key;
	std::size_t i = 0;

    while (i < name.size())
    {
        if (name[i] >= 'A' && name[i] <= 'Z')
            name[i] = static_cast<char>(name[i] - 'A' + 'a');
			++i;
    }
	i = 0;

    while (i < this->headers_.size())
    {
        if (this->headers_[i].first == name)
            return this->headers_[i].second;
			++i;
    }

    return std::string();
}

void HttpRequest::releaseBody()
{
    if (this->state_ != COMPLETE)
        return;

    std::string empty;
    this->body_.swap(empty);
}

HttpRequest::State HttpRequest::getState() const
{
    return this->state_;
}

int HttpRequest::getErrorCode() const
{
    return this->errorCode_;
}

void HttpRequest::fail(int code)
{
    if (this->state_ != INCOMPLETE)
        return;

    this->errorCode_ = code;
    this->state_ = ERROR;
}

bool HttpRequest::consumeLineByte(char byte)
{
	// 8KiB, default amount in nginx
    const std::size_t maxRequestLineBytes = 8 * 1024;
	// 8KiB x 4, default amount in nginx
    const std::size_t maxHeaderBytes = 32 * 1024;
	const std::size_t maxChunkSizeLineBytes = 8 * 1024;
	const std::size_t maxChunkExtensionBytes = 32 * 1024;
	const std::size_t maxTrailerBytes = 32 * 1024;

    if (this->phase_ == REQUEST_LINE && this->lineBytes_ >= maxRequestLineBytes)
    {
		// 414 URI Too Long
        this->fail(414);
        return false;
    }

    if (this->phase_ == HEADERS && this->headerBytes_ >= maxHeaderBytes)
    {
		// 431 Request Header Fields Too Large
        this->fail(431);
        return false;
    }

	if (this->phase_ == CHUNK_SIZE && this->lineBytes_ >= maxChunkSizeLineBytes)
	{
		this->fail(400);
		return false;
	}

	if (this->phase_ == TRAILERS && this->trailerBytes_ >= maxTrailerBytes)
	{
		this->fail(431);
		return false;
	}

    ++(this->lineBytes_);

    if (this->phase_ == HEADERS)
        ++(this->headerBytes_);
    else if (this->phase_ == TRAILERS)
        ++this->trailerBytes_;

    if (this->pendingCR_)
    {
        if (byte != '\n')
        {
			// 400 Bad Request
            this->fail(400);
            return false;
        }

		// request line end -> \r\n(correct method)
        this->pendingCR_ = false;
		// line end
        return true;
    }

    if (byte == '\r')
    {
        this->pendingCR_ = true;
        return false;
    }

    if (byte == '\n')
    {
        this->fail(400);
        return false;
    }

	if (this->phase_ == CHUNK_SIZE)
	{
		if (this->extensionStart_ == std::string::npos && hexValue(byte) < 0)
			this->extensionStart_ = this->line_.size();

		if (this->extensionStart_ != std::string::npos)
		{
			const std::size_t currentExtensionBytes = this->line_.size() - this->extensionStart_;

			if (currentExtensionBytes >= maxChunkExtensionBytes - this->chunkExtensionBytes_)
			{
				this->fail(400);
				return false;
			}
		}
	}

	this->line_ = this->line_ + byte;

    return false;
}

void HttpRequest::resetLine()
{
    this->line_.clear();
    this->lineBytes_ = 0;
    this->pendingCR_ = false;
	this->extensionStart_ = std::string::npos;
}

void HttpRequest::appendData(const char* data, std::size_t len)
{
	std::size_t i = 0;

    while (i < len && this->state_ == INCOMPLETE)
    {
		if (this->phase_ == FIXED_BODY || this->phase_ == CHUNK_DATA)
		{
			i = i + this->consumeBody(data + i, len - i);
			continue;
		}

		char byte = data[i];
		++i;

        if (this->phase_ == CHUNK_CRLF)
        {
            this->consumeChunkCrlfByte(byte);
            continue;
        }

        if (this->consumeLineByte(byte) == false)
            continue;

        if (this->phase_ == REQUEST_LINE)
            this->parseRequestLine();
        else if (this->phase_ == CHUNK_SIZE)
            this->parseChunkSizeLine();
        else if (this->phase_ == TRAILERS)
            this->parseTrailerLine();
        else if (this->line_.empty())
            this->finishHeaders();
        else
            this->parseHeaderLine();

        if (this->state_ == INCOMPLETE)
            this->resetLine();

    }
}


void HttpRequest::parseRequestLine()
{
    const std::string& line = this->line_;
    const std::size_t firstSpace = line.find(' ');

    if (firstSpace == std::string::npos || firstSpace == 0)
    {
		// 400 Bad Request
        this->fail(400);
        return;
    }

    const std::size_t targetStart = firstSpace + 1;
    const std::size_t secondSpace = line.find(' ', targetStart);

    if (secondSpace == std::string::npos || secondSpace == targetStart || secondSpace + 1 == line.size()
        || line.find(' ', secondSpace + 1) != std::string::npos || line.find('\t') != std::string::npos)
    {
        this->fail(400);
        return;
    }

    const std::string method = line.substr(0, firstSpace);
    const std::string target = line.substr(targetStart, secondSpace - targetStart);
    const std::string version = line.substr(secondSpace + 1);

	// find_first_not_of can search existance of designated chars
    if (method.find_first_not_of(
            "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789!#$%&'*+-.^_`|~") != std::string::npos
        || version.size() != 8 || version.compare(0, 5, "HTTP/") != 0
        || version[5] < '0' || version[5] > '9' || version[6] != '.' || version[7] < '0' || version[7] > '9')
    {
        this->fail(400);
        return;
    }

    if (version[5] != '1')
    {
		// 505 HTTP Version Not Supported
        this->fail(505);
        return;
    }

    if (method != "GET" && method != "POST" && method != "DELETE")
    {
		// 501 Not Implemented
        this->fail(501);
        return;
    }

    std::string path;
    std::string query;

    if (HttpRequest::parseRequestTarget(target, path, query) == false)
    {
        this->fail(400);
        return;
    }

    this->method_ = method;
    this->path_ = path;
    this->queryString_ = query;
    this->version_ = version;
    this->phase_ = HEADERS;
}

// path only accept "origin-form"
bool HttpRequest::parseRequestTarget(const std::string& target, std::string& path, std::string& query)
{
    if (target.empty() || target[0] != '/')
        return false;

    const std::size_t separator = target.find('?');
    const std::string rawPath = target.substr(0, separator);
    std::string rawQuery;
	std::string decodedPath;

	if (separator != std::string::npos)
    	rawQuery = target.substr(separator + 1);

	std::size_t i = 0;
	while (i < rawPath.size())
	{
		if (rawPath[i] == '%')
		{
			const int value = readPercentByte(rawPath, i);
			if (value <= 0)
				return false;

			decodedPath += static_cast<char>(value);
			i = i + 2;
		}
		else
		{
			if (isTargetChar(rawPath[i]) == false)
				return false;
			decodedPath += rawPath[i];
		}
		++i;
	}

	i = 0;
	while (i < rawQuery.size())
	{
		if (rawQuery[i] == '%')
		{
			if (readPercentByte(rawQuery, i) < 0)
				return false;
			i = i + 2;
		}
		else if (rawQuery[i] != '?' && isTargetChar(rawQuery[i]) == false)
			return false;
		++i;
	}

	std::string normalizedPath;
	if (normalizePath(decodedPath, normalizedPath) == false)
		return false;

	path.swap(normalizedPath);
	query.swap(rawQuery);
	return true;
}


bool HttpRequest::parseHeaderFields(const std::string& line, std::string& name, std::string& value)
{
    static const std::string tokenChars =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789!#$%&'*+-.^_`|~";
	std::size_t i = 0;
    const std::size_t colon = line.find(':');
    if (colon == std::string::npos || colon == 0)
        return false;

    std::string parsedName = line.substr(0, colon);
    if (parsedName.find_first_not_of(tokenChars) != std::string::npos)
        return false;

	// 'A' -> 'a'
    while (i < parsedName.size())
    {
        if (parsedName[i] >= 'A' && parsedName[i] <= 'Z')
            parsedName[i] = static_cast<char>(parsedName[i] - 'A' + 'a');
		++i;
    }

	i = 0;
    std::string parsedValue = line.substr(colon + 1);
    while (i < parsedValue.size())
    {
        const unsigned char byte = static_cast<unsigned char>(parsedValue[i]);
		// ASCII 0~31 unavailable chars, 0x7f == delete
        if ((byte < 0x20 && byte != '\t') || byte == 0x7f)
            return false;
		++i;
    }

	// first occurance of normal char
    const std::size_t first = parsedValue.find_first_not_of(" \t");
    if (first == std::string::npos)
        parsedValue.clear();
    else
    {
		// last occurance of normal char
        const std::size_t last = parsedValue.find_last_not_of(" \t");
        parsedValue = parsedValue.substr(first, last - first + 1);
    }

    name.swap(parsedName);
    value.swap(parsedValue);
    return true;
}


void HttpRequest::parseHeaderLine()
{
    std::string name;
    std::string value;

    if (HttpRequest::parseHeaderFields(this->line_, name, value) == false)
    {
        this->fail(400);
        return;
    }

    this->headers_.push_back(std::make_pair(name, value));
}

void HttpRequest::finishHeaders()
{
	// pointer indicates corresponding heaader parts are exsisting/where are they
    const std::string* host = NULL;
    const std::string* contentLength = NULL;
    const std::string* contentType = NULL;
    const std::string* transferEncoding = NULL;
    bool hasExpect = false;

	std::size_t i = 0;

    while (i < this->headers_.size())
    {
        const std::string& name = this->headers_[i].first;
        const std::string& value = this->headers_[i].second;

        const std::string** field = NULL;
		++i;

        if (name == "host")
            field = &host;
        else if (name == "content-length")
            field = &contentLength;
        else if (name == "content-type")
            field = &contentType;
        else if (name == "transfer-encoding")
            field = &transferEncoding;
        else if (name == "expect")
            hasExpect = true;

        if (field == NULL)
            continue;

        if (*field != NULL)
        {
            this->fail(400);
            return;
        }
        *field = &value;

    }

    const bool requiresHost = this->version_ != "HTTP/1.0";
    if (requiresHost && host == NULL)
    {
        this->fail(400);
        return;
    }

    if (host != NULL && HttpRequest::isValidHost(*host) == false)
	{
		this->fail(400);
		return;
	}

	if (transferEncoding != NULL && (contentLength != NULL || this->version_ == "HTTP/1.0"))
	{
		this->fail(400);
		return;
	}

	std::size_t bodyLength = 0;
	if (contentLength != NULL && HttpRequest::parseContentLength(*contentLength, bodyLength) == false)
	{
		this->fail(400);
		return;
	}

	int transferEncodingStatus = 0;
	if (transferEncoding != NULL)
	{
		transferEncodingStatus = HttpRequest::checkTransferEncoding(*transferEncoding);
		if (transferEncodingStatus == 400)
		{
			this->fail(400);
			return;
		}
	}

	std::size_t index = 0;
	while (index < this->headers_.size())
	{
		if (this->headers_[index].first == "connection" && HttpRequest::isValidConnection(this->headers_[index].second) == false)
		{
			this->fail(400);
			return;
		}
		++index;
	}

	if (bodyLength > this->maxBodySize_)
	{
		// 413 Content Too Large
		this->fail(413);
		return;
	}

	if (transferEncodingStatus == 501)
	{
		// 501 Not Implemented
		this->fail(501);
		return;
	}

	if (requiresHost && hasExpect)
	{
		// 417 Expectation Failed
		this->fail(417);
		return;
	}

	if (transferEncoding != NULL)
	{
		this->phase_ = CHUNK_SIZE;
		return;
	}

	if (bodyLength > 0)
	{
		this->remainingBodyBytes_ = bodyLength;
		this->phase_ = FIXED_BODY;
		return;
	}

	this->state_ = COMPLETE;
}


bool HttpRequest::isValidHost(const std::string& value)
{
    const std::size_t colon = value.find(':');
    std::string hostName = value.substr(0, colon);

    if (colon != std::string::npos)
    {
        std::size_t port = 0;
        if (parseBoundedDecimal(value.substr(colon + 1), 65535, port) == false || port == 0)
            return false;
    }

    if (hostName.empty())
        return false;

	//完全修飾ドメイン名を許容
    if (hostName[hostName.size() - 1] == '.')
        hostName.erase(hostName.size() - 1);

    if (hostName.empty() || hostName[hostName.size() - 1] == '.')
        return false;

    std::size_t labelCount = 0;
    bool allLabelsNumeric = true;
	// 0~255
    bool octetsInRange = true;
    std::size_t start = 0;

	// divide by '.', analyze one by one from host name
    while (start < hostName.size())
    {
        std::size_t end = hostName.find('.', start);
        if (end == std::string::npos)
            end = hostName.size();

        if (start == end || isAsciiAlnum(hostName[start]) == false || isAsciiAlnum(hostName[end - 1]) == false)
            return false;

        const std::string label = hostName.substr(start, end - start);
		std::size_t i = 0;

        while (i < label.size())
        {
            if (isAsciiAlnum(label[i]) == false && label[i] != '-')
                return false;
			++i;
        }

        if (label.find_first_not_of("0123456789") != std::string::npos)
            allLabelsNumeric = false;
        else
        {
            std::size_t octet = 0;
            if (parseBoundedDecimal(label, 255, octet) == false)
                octetsInRange = false;
        }

        ++labelCount;
        start = end + 1;
    }

	// IPv4 check
    if (labelCount == 4 && allLabelsNumeric == true)
        return octetsInRange;

    return true;
}


bool HttpRequest::parseContentLength(const std::string& value, std::size_t& length)
{
    return parseBoundedDecimal(value, std::numeric_limits<std::size_t>::max(), length);
}


int HttpRequest::checkTransferEncoding(const std::string& value)
{
    std::size_t pos = 0;
    bool sawChunked = false;
    bool sawUnsupported = false;

    while (pos < value.size())
    {
        skipOws(value, pos);
        if (pos == value.size())
            break;
        if (value[pos] == ',')
        {
            ++pos;
            continue;
        }

        const std::size_t start = pos;
        if (sawChunked == true || readToken(value, pos) == false)
            return 400;

        std::string coding = value.substr(start, pos - start);
		std::size_t i = 0;

        while (i < coding.size())
        {
            if (coding[i] >= 'A' && coding[i] <= 'Z')
                coding[i] = static_cast<char>(coding[i] - 'A' + 'a');
			++i;
        }

        if (coding == "chunked")
            sawChunked = true;
        else
            sawUnsupported = true;

        skipOws(value, pos);
        while (pos < value.size() && value[pos] == ';')
        {
            if (sawChunked)
                return 400;

            ++pos;
            skipOws(value, pos);
            if (readToken(value, pos) == false)
                return 400;
            skipOws(value, pos);
            if (pos == value.size() || value[pos] != '=')
                return 400;

            ++pos;
            skipOws(value, pos);
            if (readParameterValue(value, pos) == false)
                return 400;
            skipOws(value, pos);
        }

        if (pos < value.size())
        {
            if (value[pos] != ',')
                return 400;
            ++pos;
        }
    }

    if (sawChunked == false)
        return 400;
    if (sawUnsupported == true)
        return 501;
    return 0;
}

bool HttpRequest::isValidConnection(const std::string& value)
{
    std::size_t pos = 0;

    while (pos < value.size())
    {
        skipOws(value, pos);
        if (pos == value.size())
            break;

        if (value[pos] != ',')
        {
            if (readToken(value, pos) == false)
                return false;

            skipOws(value, pos);
            if (pos == value.size())
                break;
            if (value[pos] != ',')
                return false;
        }
        ++pos;
    }
    return true;
}


std::size_t HttpRequest::consumeBody(const char* data, std::size_t len)
{
    std::size_t count = len;
    if (count > this->remainingBodyBytes_)
        count = this->remainingBodyBytes_;

    this->body_.append(data, count);
    this->remainingBodyBytes_ = this->remainingBodyBytes_ - count;

    if (this->remainingBodyBytes_ == 0)
	{
		if (this->phase_ == FIXED_BODY)
			this->state_ = COMPLETE;
		else
		{
			this->chunkCrlfBytes_ = 0;
			this->phase_ = CHUNK_CRLF;
		}
	}

    return count;
}

const std::string& HttpRequest::getBody() const
{
    return this->body_;
}

// confirm chunk extension(;name=value)
// value is optional
bool HttpRequest::isValidChunkExtensions(const std::string& line, std::size_t start)
{
    std::size_t pos = start;

    while (pos < line.size())
    {
        skipOws(line, pos);
        if (pos == line.size() || line[pos] != ';')
            return false;

        ++pos;
        skipOws(line, pos);
        if (readToken(line, pos) == false)
            return false;

        std::size_t equals = pos;
        skipOws(line, equals);
        if (equals < line.size() && line[equals] == '=')
        {
            pos = equals + 1;
            skipOws(line, pos);
            if (readParameterValue(line, pos) == false)
                return false;
        }
    }

    return true;
}

void HttpRequest::parseChunkSizeLine()
{
    const std::size_t maxSize = std::numeric_limits<std::size_t>::max();
    std::size_t size = 0;
    std::size_t pos = 0;

	// base16->base10
	// Line 1 example "1A3;foo=bar\r\n"
    while (pos < this->line_.size())
    {
        const int value = hexValue(this->line_[pos]);
        if (value < 0)
            break;

        const std::size_t digit = static_cast<std::size_t>(value);
        if (size > (maxSize - digit) / 16)
        {
            this->fail(400);
            return;
        }

        size = size * 16 + digit;
        ++pos;
    }

    if (pos == 0 || HttpRequest::isValidChunkExtensions(this->line_, pos) == false)
    {
        this->fail(400);
        return;
    }

    if (size > (this->maxBodySize_ - this->body_.size()))
    {
        this->fail(413);
        return;
    }

	this->chunkExtensionBytes_ += this->line_.size() - pos;

    this->remainingBodyBytes_ = size;
    if (size == 0)
        this->phase_ = TRAILERS;
    else
        this->phase_ = CHUNK_DATA;
}

// confirm \r\n
void HttpRequest::consumeChunkCrlfByte(char byte)
{
    if (this->chunkCrlfBytes_ == 0)
    {
        if (byte != '\r')
        {
            this->fail(400);
            return;
        }

        this->chunkCrlfBytes_ = 1;
        return;
    }

    if (byte != '\n')
    {
        this->fail(400);
        return;
    }

    this->phase_ = CHUNK_SIZE;
}

// if it detect "0", then wait to come empty line
void HttpRequest::parseTrailerLine()
{
    if (this->line_.empty())
    {
        this->state_ = COMPLETE;
        return;
    }

    std::string name;
    std::string value;

    if (HttpRequest::parseHeaderFields(this->line_, name, value) == false)
        this->fail(400);
}
