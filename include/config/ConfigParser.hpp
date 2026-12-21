#ifndef CONFIG_PARSER_HPP
#define CONFIG_PARSER_HPP

#include "config/Config.hpp"

#include <cstddef>
#include <string>
#include <vector>
#include <set>
#include <cstdlib>

class ConfigParser
{
public:
    ConfigParser();
    Config parse(const std::string& configPath);

private:
    std::vector<std::string> tokens_;
    std::size_t pos_;
    std::string configDir_;

	bool atEnd() const;
	const std::string& peek() const;
	std::string take();
	void expect(const std::string& token);
	std::vector<std::string> readArguments(const std::string& name);
	ServerConfig parseServer();
	LocationConfig parseLocation();

	void parseServerDirective(ServerConfig& server, std::set<std::string>& seen);
	void parseLocationDirective(LocationConfig& location, std::set<std::string>& seen);

	void finishServer(ServerConfig& server, const std::set<std::string>& seen) const;
	void finishLocation(LocationConfig& location, const std::set<std::string>& seen) const;

    std::string readFile(const std::string& configPath) const;
    void tokenize(const std::string& text);

	std::size_t parseDecimal(const std::string& text,
    std::size_t minValue, std::size_t maxValue, const std::string& context) const;

	void parseListen(const std::string& text, std::string& host, int& port) const;
	void requireArgumentCount(const std::vector<std::string>& args, std::size_t minCount, std::size_t maxCount, const std::string& name) const;

	void validateRedirectUrl(const std::string& url) const;
	void validateLocationPrefix(const std::string& prefix) const;
	void validateRedirectHostPort(const std::string& hostPort) const;

	std::string resolveConfigPath(const std::string& path) const;
	std::string makeAbsoluteConfigPath(const std::string& path) const;

	void requireDirectory(const std::string& path, const std::string& context) const;
	void requireExecutableFile(const std::string& path, const std::string& context) const;
	void validateListenConflicts(const Config& config) const;


};

#endif
