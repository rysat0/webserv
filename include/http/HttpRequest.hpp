#ifndef HTTP_REQUEST_HPP
#define HTTP_REQUEST_HPP

#include <cstddef>
#include <string>
#include <utility>
#include <vector>
#include <limits>

class HttpRequest
{
	public:
	    // Renew state according to every calling appendData()
		// INCOMPLITE -> keep input, COMPLETE -> call router once, ERROR -> proceed to error
		enum State { INCOMPLETE, COMPLETE, ERROR };

		// constractor
		explicit HttpRequest(std::size_t maxBodySize);

		void appendData(const char* data, std::size_t len);
		void releaseBody();
		State getState() const;
		int getErrorCode() const;

		const std::string& getMethod() const;
		const std::string& getPath() const;
		const std::string& getQueryString() const;
		const std::string& getVersion() const;
		std::string getHeader(const std::string& key) const;
		const std::string& getBody() const;
		const std::vector<std::pair<std::string, std::string> >& getHeaders() const;

	private:
		//shows internal state, REQUEST_LINE -> line1, HEADERS -> line2~
		enum Phase { REQUEST_LINE, HEADERS, FIXED_BODY, CHUNK_SIZE, CHUNK_DATA, TRAILERS, CHUNK_CRLF};

		State state_;
		Phase phase_;
		int errorCode_;
		std::size_t maxBodySize_;

		std::string method_;
		std::string path_;
		std::string queryString_;
		std::string version_;
		std::vector<std::pair<std::string, std::string> > headers_;
		std::string body_;
		std::size_t chunkCrlfBytes_;
		std::size_t trailerBytes_;
		std::size_t chunkExtensionBytes_;
		std::size_t extensionStart_;

		// without newline(\r\n)
		std::string line_;
		bool pendingCR_;

		// including newline
		std::size_t lineBytes_;
		// including last empty line
		std::size_t headerBytes_;
		std::size_t remainingBodyBytes_;

		// function that fills 'line_' 'pendingCR_' 'lineBytes_' 'headerBytes_'
		bool consumeLineByte(char byte);
		void parseRequestLine();
		void parseHeaderLine();
		void finishHeaders();
		void resetLine();
		void fail(int code);

		static bool parseRequestTarget(const std::string& target, std::string& path, std::string& query);
		static bool parseHeaderFields(const std::string& line, std::string& name, std::string& value);
		static bool isValidHost(const std::string& value);
		static bool parseContentLength(const std::string& value, std::size_t& length);
		static int checkTransferEncoding(const std::string& value);
		static bool isValidConnection(const std::string& value);

		std::size_t consumeBody(const char* data, std::size_t len);
		void parseChunkSizeLine();
		static bool isValidChunkExtensions(const std::string& line, std::size_t start);

		void consumeChunkCrlfByte(char byte);
		void parseTrailerLine();

};

#endif
