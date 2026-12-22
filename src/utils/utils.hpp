
#pragma once

#include "../includes.hpp"

#if L1UP_GD_2091
    #include <asp/fs/std.hpp>
#endif

class Utils {
public:
    static std::string toLower(std::string str);

    static std::time_t getFileCreationTime(const std::filesystem::path& path);

    static std::string formatTime(std::time_t time);

    static std::string getTexture();

    // The mod's menu button (resources/menu-button.png), sized to match the
    // vanilla GJ_playBtn2_001.png at the given scale.
    static cocos2d::CCSprite* createMenuButtonSprite(float vanillaScale);

    static std::string getSimplifiedString(std::string str);

    static void setBackgroundColor(cocos2d::CCRGBAProtocol* bg);

    static std::vector<std::string> splitByChar(std::string str, char splitChar);

    static int copyFile(const std::string& sourcePath, const std::string& destinationPath);
    
    static std::string narrow(const wchar_t* str);
    static inline auto narrow(const std::wstring& str) {
        return narrow(str.c_str());
    }

    // UTF-8 string to a filesystem path (wide on Windows, as-is elsewhere).
    static std::filesystem::path toPath(const std::string& str);

    // Geode 6 hands out asp::fs::Path; the rest of the mod works with std::filesystem.
    // (Geode 5 already uses std::filesystem, so these do nothing there.)
#if L1UP_GD_2091
    static std::filesystem::path toStd(asp::fs::PathView path);
    static asp::fs::Path fromStd(const std::filesystem::path& path);
#else
    static inline std::filesystem::path toStd(const std::filesystem::path& path) { return path; }
    static inline std::filesystem::path fromStd(const std::filesystem::path& path) { return path; }
#endif

    // Greys a geode::TextInput out (or back in) and drops the keyboard from it.
    static void setInputActive(geode::TextInput* input, bool active);

    // Value of a path setting of this mod as a std::filesystem::path.
    static std::filesystem::path getPathSetting(const char* key);

    static std::wstring widen(const char* str);
    static inline auto widen(const std::string& str) {
        return widen(str.c_str());
    }

};