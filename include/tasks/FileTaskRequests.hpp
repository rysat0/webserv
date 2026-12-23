#ifndef FILE_TASK_REQUESTS_HPP
#define FILE_TASK_REQUESTS_HPP

#include <string>

// file read
struct FileReadRequest
{
    std::string path;
    std::string contentType;
};

// file save(write)
struct FileWriteRequest
{
    std::string path;
    std::string filename;
    std::string body;
};

// dir list generate
struct AutoindexRequest
{
    std::string path;
    std::string urlPath;
};

#endif
