#include <Geode/Geode.hpp>

#include "gdr.hpp"

cocos2d::CCPoint dataFromString(std::string dataString) {
    std::vector<std::string> parts = splitByChar(dataString, ',');
    if (parts.size() < 3) return { 0.f, 0.f };

    return {
        geode::utils::numFromString<float>(parts[1]).unwrapOr(0.f),
        geode::utils::numFromString<float>(parts[2]).unwrapOr(0.f)
    };
};

std::vector<std::string> splitByChar(std::string const& str, char splitChar) {
    std::vector<std::string> strs;
    strs.reserve(std::count(str.begin(), str.end(), splitChar) + 1);

    size_t start = 0;
    size_t end = str.find(splitChar);
    while (end != std::string::npos) {
        strs.emplace_back(str.substr(start, end - start));
        start = end + 1;
        end = str.find(splitChar, start);
    }
    strs.emplace_back(str.substr(start));

    return strs;
}

geode::prelude::VersionInfo getVersion(std::vector<std::string> nums) {
    nums.resize(std::max<size_t>(nums.size(), 3), "0"); // "2.3" is 2.3.0

    size_t major = geode::utils::numFromString<int>(nums[0]).unwrapOr(-1);
    size_t minor = geode::utils::numFromString<int>(nums[1]).unwrapOr(-1);
    size_t patch = geode::utils::numFromString<int>(nums[2]).unwrapOr(-1);
    
    geode::prelude::VersionInfo ret(major, minor, patch);

    return ret;
}
