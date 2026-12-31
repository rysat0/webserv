#ifndef IP_ADDRESS_HPP
#define IP_ADDRESS_HPP

#include <cstddef>
#include <string>

class IpAddress
{
    public:
        // 角括弧とポートを除いたIPv6アドレスを渡す（ex. 2001:db8::1）
        static bool isValidIpv6Address(const std::string& value);

    private:
        static bool isValidH16(const std::string& value);
        static bool isValidIpv4Address(const std::string& value);

        // 末尾のIPv4アドレスは16ビットのグループ2個分として数える
        static bool countIpv6Groups(const std::string& part, bool allowIpv4, std::size_t& count);
};

#endif
