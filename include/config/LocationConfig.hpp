#ifndef LOCATION_CONFIG_HPP
#define LOCATION_CONFIG_HPP

#include <set>
#include <string>

class ConfigParser;

class LocationConfig
{
    public:
        enum Kind { SERVE, REDIRECT };
        enum PathMode { ROOT, ALIAS };

        const std::string& getPath() const;
        const std::set<std::string>& getAllowedMethods() const;
        Kind getKind() const;

        // getBasePath()はrootまたはaliasの絶対パス
        PathMode getPathMode() const;
        const std::string& getBasePath() const;
        const std::string& getIndex() const;
        bool getAutoindex() const;

        // 無効な機能は空文字列を返す
        const std::string& getUploadPath() const;
        const std::string& getCgiExtension() const;
        const std::string& getCgiInterpreter() const;

        // returnで指定したステータスコードとURL
        int getRedirectCode() const;
        const std::string& getRedirectUrl() const;

    private:
        friend class ConfigParser;
        LocationConfig();

        std::string path_;
        std::set<std::string> allowedMethods_;
        Kind kind_;

        PathMode pathMode_;
        std::string basePath_;
        std::string index_;
        bool autoindex_;

        std::string uploadPath_;
        std::string cgiExtension_;
        std::string cgiInterpreter_;

        int redirectCode_;
        std::string redirectUrl_;
};

#endif
