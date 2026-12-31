#ifndef IP_ADDRESS_HPP
#define IP_ADDRESS_HPP

#include <cstddef>
#include <string>

class IpAddress
{
    private:
        static bool isValidH16(const std::string& value);
        static bool isValidIpv4Address(const std::string& value);
        static bool countIpv6Groups(const std::string& part, bool allowIpv4, std::size_t& count);

    public:
        static bool isValidIpv6Address(const std::string& value);
};

#endif
