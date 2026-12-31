#include "common/IpAddress.hpp"

bool IpAddress::isValidH16(const std::string& value)
{
    static const std::string hexChars = "0123456789ABCDEFabcdef";

    if (value.empty() || value.size() > 4)
        return false;
    return value.find_first_not_of(hexChars) == std::string::npos;
}

bool IpAddress::isValidIpv4Address(const std::string& value)
{
    std::size_t pos = 0;
    std::size_t octetCount = 0;

    while (octetCount < 4)
    {
        if (octetCount != 0)
        {
            if (pos == value.size() || value[pos] != '.')
                return false;
            ++pos;
        }

        const std::size_t start = pos;
        int octet = 0;

        while (pos < value.size() && value[pos] >= '0' && value[pos] <= '9')
        {
            if (pos - start >= 3)
                return false;
            octet = octet * 10 + (value[pos] - '0');
            ++pos;
        }

        if (pos == start || octet > 255)
            return false;

        // 単独の 0 は許可し、01 や 001 は拒否する。
        if (pos - start > 1 && value[start] == '0')
            return false;

        ++octetCount;
    }

    return pos == value.size();
}

bool IpAddress::countIpv6Groups(const std::string& part, bool allowIpv4, std::size_t& count)
{
    // Either side of "::" may contain zero groups.
    std::size_t pos = 0;
    std::size_t groups = 0;

    while (pos < part.size())
    {
        const std::size_t end = part.find(':', pos);
        std::size_t length = part.size() - pos;
        if (end != std::string::npos)
            length = end - pos;
        const std::string group = part.substr(pos, length);

        if (group.find('.') != std::string::npos)
        {
            // An IPv4 suffix occupies the last two 16-bit groups.
            if (allowIpv4 == false || end != std::string::npos)
                return false;
            if (IpAddress::isValidIpv4Address(group) == false)
                return false;
            groups += 2;
        }
        else
        {
            if (IpAddress::isValidH16(group) == false)
                return false;
            ++groups;
        }

        if (groups > 8)
            return false;
        if (end == std::string::npos)
            break;

        pos = end + 1;
        if (pos == part.size())
            return false;
    }

    count = groups;
    return true;
}

bool IpAddress::isValidIpv6Address(const std::string& value)
{
    // 最長は16進数6組と区切りのコロン6個、末尾のIPv4アドレス15文字
    const std::size_t maxLength = 6 * 5 + 15;
    if (value.empty() || value.size() > maxLength)
        return false;

    const std::size_t pos = value.find("::");
    if (pos == std::string::npos)
    {
        std::size_t count = 0;

        if (IpAddress::countIpv6Groups(value, true, count) == false)
            return false;

        return count == 8;
    }

    // pos + 1 から探すと ":::" のように重なる区切りも検出
    if (value.find("::", pos + 1) != std::string::npos)
        return false;

    std::size_t leftCount = 0;
    std::size_t rightCount = 0;

    // An embedded IPv4 address can only appear after the compression marker.
    if (IpAddress::countIpv6Groups(value.substr(0, pos), false, leftCount) == false)
        return false;

    if (IpAddress::countIpv6Groups(value.substr(pos + 2), true, rightCount) == false)
        return false;

    // At least one group must be compressed
    return leftCount + rightCount < 8;
}
