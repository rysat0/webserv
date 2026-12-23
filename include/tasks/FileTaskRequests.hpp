#ifndef FILE_TASK_REQUESTS_HPP
#define FILE_TASK_REQUESTS_HPP

#include <string>

struct FileReadRequest
{
    std::string path;
    std::string contentType;
};

#endif
