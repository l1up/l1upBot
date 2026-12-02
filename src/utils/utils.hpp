
#pragma once

#include "../includes.hpp"
#include <asp/fs/std.hpp>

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
    static std::filesystem::path toStd(asp::fs::PathView path);
    static asp::fs::Path fromStd(const std::filesystem::path& path);

    // Greys a geode::TextInput out (or back in) and drops the keyboard from it.
    static void setInputActive(geode::TextInput* input, bool active);

    // Value of a path setting of this mod as a std::filesystem::path.
    static std::filesystem::path getPathSetting(const char* key);

    static std::wstring widen(const char* str);
    static inline auto widen(const std::string& str) {
        return widen(str.c_str());
    }

};