#include "http/Router.hpp"
#include "config/ServerConfig.hpp"
#include "config/LocationConfig.hpp"

#include <cstddef>
#include <vector>
#include <set>

const LocationConfig* Router::findLocation(const std::string& urlPath, const ServerConfig& config) const
{
    // Location lists
    const std::vector<LocationConfig>& locations = config.getLocations();
    // store 最長一致
    const LocationConfig* best = NULL;
    std::size_t i = 0;

    // actual search
    while (i < locations.size())
    {
        // Get Location Path
        const std::string& prefix = locations[i].getPath();

        if (urlPath.compare(0, prefix.size(), prefix) == 0)
        {
            if (best == NULL || prefix.size() > best->getPath().size())
                best = &locations[i];
        }
        ++i;
    }

    return best;
}

bool Router::isMethodAllowed(const std::string& method, const LocationConfig& location) const
{
    // 許可メソッド一覧取得
    const std::set<std::string>& allowedMethods = location.getAllowedMethods();

    if (allowedMethods.count(method) != 0)
        return true;
    return false;
}