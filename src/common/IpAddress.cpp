#include "common/IpAddress.hpp"

bool IpAddress::isValidH16(const std::string& value)
{
    static const std::string hexChars = "0123456789ABCDEFabcdef";

    if (value.empty() || value.size() > 4)
        return false;
    if (value.find_first_not_of(hexChars) != std::string::npos)
        return false;
    return true;
}

bool IpAddress::isValidIpv4Address(const std::string& value)
{
    std::size_t pos = 0;
    std::size_t count = 0;

    while (count < 4)
    {
        const std::size_t start = pos;
        int octet = 0;

        // Read decimal digits
        while (pos < value.size() && value[pos] >= '0' && value[pos] <= '9')
        {
            // Maximum three digits
            if (pos - start >= 3)
                return false;
            octet = octet * 10 + (value[pos] - '0');
            ++pos;
        }

        // Empty octet
        if (pos == start)
            return false;

        // Reject leading zeros
        if (pos - start > 1 && value[start] == '0')
            return false;

        // Validate range
        if (octet > 255)
            return false;

        ++count;

        // Check separator
        if (count < 4)
        {
            if (pos >= value.size() || value[pos] != '.')
                return false;

            ++pos;
        }
    }

    // Reject trailing characters
    if (pos != value.size())
        return false;

    return true;
}

bool IpAddress::countIpv6Groups(const std::string& part, bool allowIpv4, std::size_t& count)
{
    count = 0;

    // Either side of "::" may be empty.
    if (part.empty())
        return true;

    std::size_t pos = 0;
    std::size_t groups = 0;

    while (pos < part.size())
    {
        const std::size_t end = part.find(':', pos);
        const std::string group = part.substr(pos, end - pos);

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
    // Find compression marker
    const std::string::size_type pos = value.find("::");

    // Without compression
    if (pos == std::string::npos)
    {
        std::size_t count = 0;

        if (IpAddress::countIpv6Groups(value, true, count) == false)
            return false;

        return count == 8;
    }

    // Reject multiple compression markers
    if (value.find("::", pos + 1) != std::string::npos)
        return false;

    std::size_t leftCount = 0;
    std::size_t rightCount = 0;

    // Validate left side
    if (IpAddress::countIpv6Groups(value.substr(0, pos), false, leftCount) == false)
        return false;

    // Validate right side
    if (IpAddress::countIpv6Groups(value.substr(pos + 2), true, rightCount) == false)
        return false;

    // At least one group must be compressed
    return leftCount + rightCount < 8;
}
