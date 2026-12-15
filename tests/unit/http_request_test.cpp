#include "http/HttpRequest.hpp"

#include <cassert>

int main()
{
	HttpRequest postRequest(1024);

	const char first[] =
		"POST / HTTP/1.1\r\n"
		"Host: localhost\r\n"
		"Content-Length: 3\r\n"
		"\r\n"
		"a";
	postRequest.appendData(first, sizeof(first) - 1);
	assert(postRequest.getState() == HttpRequest::INCOMPLETE);

	const char second[] = { '\0', 'b', 'x' };
	postRequest.appendData(second, sizeof(second));
	assert(postRequest.getState() == HttpRequest::COMPLETE);
	assert(postRequest.getBody() == std::string("a\0b", 3));

	HttpRequest chunkedRequest(1024);

	const char chunkedHeaders[] =
		"POST / HTTP/1.1\r\n"
		"Host: localhost\r\n"
		"Transfer-Encoding: chunked\r\n"
		"\r\n";
	chunkedRequest.appendData(chunkedHeaders, sizeof(chunkedHeaders) - 1);
	assert(chunkedRequest.getState() == HttpRequest::INCOMPLETE);

	const char firstChunk[] = "3\r\nabc\r";
	chunkedRequest.appendData(firstChunk, sizeof(firstChunk) - 1);
	assert(chunkedRequest.getState() == HttpRequest::INCOMPLETE);

	const char lastChunk[] = "\n0\r\n";
	chunkedRequest.appendData(lastChunk, sizeof(lastChunk) - 1);
	assert(chunkedRequest.getState() == HttpRequest::INCOMPLETE);

	const char end[] = "\r\n";
	chunkedRequest.appendData(end, sizeof(end) - 1);
	assert(chunkedRequest.getState() == HttpRequest::COMPLETE);
	assert(chunkedRequest.getBody() == "abc");

	assert(postRequest.getMethod() == "POST");
	assert(postRequest.getPath() == "/");
	assert(postRequest.getHeader("hOsT") == "localhost");

	postRequest.releaseBody();
	assert(postRequest.getBody().empty());
	assert(postRequest.getState() == HttpRequest::COMPLETE);
	assert(postRequest.getHeader("Host") == "localhost");
}
