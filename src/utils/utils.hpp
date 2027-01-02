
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

    // The box behind every menu.
    static std::string getTexture();
    // White unless another one was chosen.
    static cocos2d::ccColor3B menuColor();

    // The mod's menu button (resources/menu-button.png), sized to match the
    // vanilla GJ_playBtn2_001.png at the given scale. Shows menu-button-cheat.png
    // for as long as a cheat option is on.
    static cocos2d::CCSprite* createMenuButtonSprite(float vanillaScale);

    // Options that count as cheats, by their saved value (list in utils.cpp).
    static bool isCheatOption(std::string const& id);
    static bool anyCheatEnabled();
    // The floating button takes the place of the bot's buttons in the game's menus.
    static bool usesFloatingButton();

    // resources/cheat-icon.png, only visible while that option is on.
    static cocos2d::CCSprite* createCheatIcon(std::string const& id, float size);

    static std::string getSimplifiedString(std::string str);

    // For lines over the level; the caller keeps it forever.
    static cocos2d::CCDrawNode* createDrawNode();

    static void setBackgroundColor(cocos2d::CCRGBAProtocol* bg);

    static std::string narrow(const wchar_t* str);
    static inline auto narrow(const std::wstring& str) {
        return narrow(str.c_str());
    }

    // UTF-8 string to a filesystem path (wide on Windows, as-is elsewhere).
    static std::filesystem::path toPath(const std::string& str);

    // The other way round. path.string() is not UTF-8 on Windows, and it throws
    // when a name has a character that isn't in the system's code page.
    static std::string toUtf8(const std::filesystem::path& path);

    // A name with everything a file name can't have replaced by "_".
    static std::string safeFileName(std::string name);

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

    // Windows version of a Linux path ("/home/me/file"). Under Wine, mods like
    // Sobriety pick files with the system's own selector, which returns those.
    // Any other path stays as it is.
    static std::filesystem::path fromLinuxPath(std::filesystem::path path);

    // Saves the path settings that are Linux paths as Windows ones.
    static void fixPathSettings();

    // Value of a path setting of this mod as a std::filesystem::path.
    static std::filesystem::path getPathSetting(const char* key);

    static std::wstring widen(const char* str);
    static inline auto widen(const std::string& str) {
        return widen(str.c_str());
    }

};