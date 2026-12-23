#ifndef CGI_TYPES_HPP
#define CGI_TYPES_HPP

#include <string>
#include <vector>

struct CgiRequest
{
    std::string interpreterPath;
    std::string scriptPath;
    std::string workingDirectory;
    std::vector<std::string> environment;
    std::string body;
};

struct CgiResult
{
    std::string stdoutData;
    int errorStatus;
};

#endif