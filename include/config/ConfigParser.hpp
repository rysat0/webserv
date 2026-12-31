#ifndef CONFIG_PARSER_HPP
#define CONFIG_PARSER_HPP

#include "common/IpAddress.hpp"
#include "config/Config.hpp"

#include <cstddef>
#include <cstdlib>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

class ConfigParser
{
	public:
		ConfigParser();

		// 検証済みのConfigを返す、設定の読み込みや検証に失敗した場合はstd::runtime_errorを出す
		Config parse(const std::string& configPath);

	private:
		std::vector<std::string> tokens_;
		std::size_t pos_;
		std::string configDir_;

		// 設定ファイル自体の相対パスは検証済みのPWDを基準にする
		std::string makeAbsoluteConfigPath(const std::string& path) const;
		std::string readFile(const std::string& configPath) const;
		void tokenize(const std::string& text);

		// Token access
		bool atEnd() const;
		const std::string& peek() const;
		std::string take();
		void expect(const std::string& token);
		std::vector<std::string> readArguments(const std::string& name);

		// Block and directive parsing
		ServerConfig parseServer();
		LocationConfig parseLocation();
		void parseServerDirective(ServerConfig& server, std::set<std::string>& seen);
		void parseLocationDirective(LocationConfig& location, std::set<std::string>& seen);

		// Argument validation
		void requireArgumentCount(const std::vector<std::string>& args, std::size_t minCount, std::size_t maxCount, const std::string& name) const;
		std::size_t parseDecimal(const std::string& text, std::size_t minValue, std::size_t maxValue, const std::string& context) const;
		void parseListen(const std::string& text, std::string& host, int& port) const;

		// Location and redirect validation
		void validateLocationPrefix(const std::string& prefix) const;
		void validateRedirectUrl(const std::string& url) const;
		void validateRedirectHostPort(const std::string& hostPort) const;

		// 設定内の相対パスは設定ファイルのあるディレクトリを基準にする
		std::string resolveConfigPath(const std::string& path) const;

		// File system checks
		void requireDirectory(const std::string& path, const std::string& context) const;
		void requireExecutableFile(const std::string& path, const std::string& context) const;

		// Defaults and consistency checks
		void finishLocation(LocationConfig& location, const std::set<std::string>& seen) const;
		void finishServer(ServerConfig& server, const std::set<std::string>& seen) const;
		void validateListenConflicts(const Config& config) const;
};

#endif
