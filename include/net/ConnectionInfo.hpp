#ifndef CONNECTION_INFO_HPP
#define CONNECTION_INFO_HPP

#include <string>

struct ConnectionInfo
{
    std::string remoteAddr;
    std::string serverAddr;
    unsigned short serverPort;
};

#endif
