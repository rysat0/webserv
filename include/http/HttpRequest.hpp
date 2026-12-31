#ifndef HTTP_REQUEST_HPP
#define HTTP_REQUEST_HPP

#include <cstddef>
#include <limits>
#include <string>
#include <utility>
#include <vector>

class HttpRequest
{
    public:
        enum State { INCOMPLETE, COMPLETE, ERROR };

        explicit HttpRequest(std::size_t maxBodySize);

        // COMPLETEまたはERRORになった後は追加データを無視
        void appendData(const char* data, std::size_t len);
        State getState() const;
        int getErrorCode() const; 
        // ERRORのときだけエラーコードを返し、それ以外は0

        // Request line
        const std::string& getMethod() const;
        const std::string& getPath() const;
        const std::string& getQueryString() const;
        const std::string& getVersion() const;

        // getHeaderは最初の値を返す、欠落と空値の区別や重複の確認にはgetHeaders
        std::string getHeader(const std::string& key) const;
        const std::vector<std::pair<std::string, std::string> >& getHeaders() const;

        // releaseBodyはCOMPLETEのときだけ本文の保持領域を解放す
        const std::string& getBody() const;
        void releaseBody();

    private:
        enum Phase { REQUEST_LINE, HEADERS, FIXED_BODY, CHUNK_SIZE, CHUNK_DATA, TRAILERS, CHUNK_CRLF };

        // Parser state
        State state_;
        Phase phase_;
        int errorCode_;
        std::size_t maxBodySize_;

        // Parsed request
        std::string method_;
        std::string path_;
        std::string queryString_;
        std::string version_;
        std::vector<std::pair<std::string, std::string> > headers_;
        std::string body_;

        // Chunked decoding
        std::size_t chunkCrlfBytes_;
        std::size_t trailerBytes_;
        std::size_t chunkExtensionBytes_;
        std::size_t extensionStart_;

        // line_はCRLFを含まず、行とヘッダーのバイト数にはCRLFを含める
        std::string line_;
        bool pendingCR_;
        std::size_t lineBytes_;
        std::size_t headerBytes_; 
        // ヘッダー終端の空行を含む

        // 固定長本文または現在のチャンクの残りバイト数
        std::size_t remainingBodyBytes_;

        // Line parsing and error handling
        bool consumeLineByte(char byte);
        void resetLine();
        void fail(int code);

        // Request line
        void parseRequestLine();
        static bool parseRequestTarget(const std::string& target, std::string& path, std::string& query);

        // Header parsing and validation
        void parseHeaderLine();
        void finishHeaders();
        static bool parseHeaderFields(const std::string& line, std::string& name, std::string& value);
        static bool isValidHost(const std::string& value);
        static bool parseContentLength(const std::string& value, std::size_t& length);
        static int checkTransferEncoding(const std::string& value);
        static bool isValidConnection(const std::string& value);

        // Body and trailers
        std::size_t consumeBody(const char* data, std::size_t len);
        void parseChunkSizeLine();
        static bool isValidChunkExtensions(const std::string& line, std::size_t start);
        void consumeChunkCrlfByte(char byte);
        void parseTrailerLine();
};

#endif
