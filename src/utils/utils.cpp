#include <algorithm>
#include <ctime>
#include "utils.hpp"

std::string Utils::narrow(const wchar_t* str) {
    if (!str) {
        return "";
    }

#ifdef GEODE_IS_ANDROID
    std::string result;
    size_t len = wcslen(str);
    
    if (len == 0) {
        return result;
    }
    
    result.reserve(len);

    for (size_t i = 0; i < len; ++i) {
        if (str[i] > 0x7F) {
            return "";
        }
        result.push_back(static_cast<char>(str[i]));
    }

    return result;

#else
    int size = WideCharToMultiByte(CP_UTF8, 0, str, -1, nullptr, 0, nullptr, nullptr);
    if (size <= 0) {
        return "";
    }

    auto buffer = new char[size];
    if (!buffer) {
        return "";
    }

    WideCharToMultiByte(CP_UTF8, 0, str, -1, buffer, size, nullptr, nullptr);
    std::string result(buffer, size_t(size) - 1);
    delete[] buffer;

    return result;
#endif
}

std::filesystem::path Utils::toPath(const std::string& str) {
#ifdef GEODE_IS_WINDOWS
    return std::filesystem::path(widen(str));
#else
    return std::filesystem::path(str);
#endif
}

std::string Utils::toUtf8(const std::filesystem::path& path) {
#ifdef GEODE_IS_WINDOWS
    return narrow(path.wstring());
#else
    return path.string();
#endif
}

std::string Utils::safeFileName(std::string name) {
    for (char& c : name)
        if (static_cast<unsigned char>(c) < 32 || std::string_view("<>:\"/\\|?*").find(c) != std::string_view::npos)
            c = '_';

    // Windows drops these from the end of a name.
    while (!name.empty() && (name.back() == ' ' || name.back() == '.'))
        name.pop_back();

    return name.empty() ? "macro" : name;
}

#if L1UP_GD_2091

std::filesystem::path Utils::toStd(asp::fs::PathView path) {
    auto res = path.toStdPath();
    if (res.isOk()) return std::move(res).unwrap();
    return Utils::toPath(path.string());
}

asp::fs::Path Utils::fromStd(const std::filesystem::path& path) {
    return asp::fs::Path::fromStdPath(path);
}

#endif

void Utils::setInputActive(geode::TextInput* input, bool active) {
    input->setEnabled(active);

    if (auto label = compat::inputLabel(input))
        label->setOpacity(active ? 255 : 100);

#if L1UP_GD_2091
    if (!active) input->unfocus();
#else
    if (!active) {
        auto node = input->getInputNode();
        node->detachWithIME();
        node->onClickTrackNode(false);
        node->m_cursor->setVisible(false);
    }
#endif
}

std::filesystem::path Utils::getPathSetting(const char* key) {
    return Utils::fromLinuxPath(Utils::toStd(Mod::get()->getSettingValue<compat::Path>(key)));
}

// Wine opens "/home/me/file", but Geode turns the slashes around when it loads a
// setting, and "\\home\\me\\file" is a path on the game's own drive.
std::filesystem::path Utils::fromLinuxPath(std::filesystem::path path) {
#ifdef GEODE_IS_WINDOWS
    std::wstring text = path.wstring();
    auto slash = [](wchar_t c) { return c == L'/' || c == L'\\'; };
    if (text.size() < 2 || !slash(text[0]) || slash(text[1])) return path;

    // Only Wine has it.
    using ToDos = wchar_t* (__cdecl*)(char const*);
    static auto toDos = reinterpret_cast<ToDos>(reinterpret_cast<void*>(
        GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "wine_get_dos_file_name")));
    if (!toDos) return path;

    std::replace(text.begin(), text.end(), L'\\', L'/');
    if (wchar_t* dos = toDos(narrow(text).c_str())) {
        path = dos;
        HeapFree(GetProcessHeap(), 0, dos);
    }
#endif
    return path;
}

void Utils::fixPathSettings() {
#ifdef GEODE_IS_WINDOWS
    for (auto key : { "ffmpeg_path", "macros_folder", "autosaves_folder", "render_folder" }) {
        std::filesystem::path saved = Utils::toStd(Mod::get()->getSettingValue<compat::Path>(key));
        std::filesystem::path fixed = fromLinuxPath(saved);

        // Geode goes back to the default if the file isn't there (right now).
        std::error_code ec;
        if (fixed == saved || !std::filesystem::exists(fixed, ec)) continue;

        log::info("Setting {}: {} is {}", key, toUtf8(saved), toUtf8(fixed));
        Mod::get()->setSettingValue<compat::Path>(key, Utils::fromStd(fixed));
    }
#endif
}

std::wstring Utils::widen(const char* str) {
#ifdef GEODE_IS_ANDROID

    std::wstring result;
    result.reserve(strlen(str));

    for (size_t i = 0; i < strlen(str); ++i) {
        result.push_back(static_cast<wchar_t>(str[i]));
    }

    return result;

#else

    if (str == nullptr) {
        return L"Widen Error";
    }

    int size = MultiByteToWideChar(CP_UTF8, 0, str, -1, nullptr, 0);
    if (size <= 0) {
        return L"Widen Error";
    }

    auto buffer = new wchar_t[size];
    if (!buffer) {
        return L"Widen Error";
    }

    if (MultiByteToWideChar(CP_UTF8, 0, str, -1, buffer, size) <= 0) {
        delete[] buffer;
        return L"Widen Error";
    }

    std::wstring result(buffer, size_t(size) - 1);
    delete[] buffer;
    return result;

#endif
}

std::string Utils::toLower(std::string str) {
    std::transform(str.begin(), str.end(), str.begin(), ::tolower);
    return str;
}

std::time_t Utils::getFileCreationTime(const std::filesystem::path& path) {
#ifndef GEODE_IS_WINDOWS
    return 0;
#else
    HANDLE hFile = CreateFileW(
        path.wstring().c_str(),
        GENERIC_READ,
        FILE_SHARE_READ,
        NULL,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        NULL
    );

    if (hFile == INVALID_HANDLE_VALUE) {
        return 0;
    }

    FILETIME creationTime, lastAccessTime, lastWriteTime;
    if (!GetFileTime(hFile, &creationTime, &lastAccessTime, &lastWriteTime)) {
        CloseHandle(hFile);
        return 0;
    }

    CloseHandle(hFile);

    ULARGE_INTEGER ull;
    ull.LowPart = creationTime.dwLowDateTime;
    ull.HighPart = creationTime.dwHighDateTime;

    return ull.QuadPart / 10000000ULL - 11644473600ULL;
#endif
}

std::string Utils::formatTime(std::time_t time) {
    std::tm tm{};
#ifdef GEODE_IS_WINDOWS
    localtime_s(&tm, &time);
#else
    localtime_r(&time, &tm);
#endif
    // No stream here: they can crash on Android in mods built for Geode 6.1.
    char text[32] = {};
    std::strftime(text, sizeof(text), "%Y-%m-%d %H:%M:%S", &tm);
    return text;
}

std::vector<std::string> Utils::splitByChar(std::string str, char splitChar) {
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

std::string Utils::getTexture() {
    cocos2d::ccColor3B color = Mod::get()->getSettingValue<cocos2d::ccColor3B>("background_color");
    
	std::string texture = color == ccc3(51, 68, 153) ? "GJ_square02.png" : "GJ_square06.png";

    return texture;
}

std::string Utils::getSimplifiedString(std::string str) {
    if (str.find(".") == std::string::npos) return str;

    while(str.back() == '0') {
        str.pop_back();
        if (str.empty()) break;
    }

    if (!str.empty())
        if (str.back() == '.') str.pop_back();

    return str;
}

void Utils::setBackgroundColor(cocos2d::CCRGBAProtocol* bg) {
    cocos2d::ccColor3B color = Mod::get()->getSettingValue<cocos2d::ccColor3B>("background_color");

	if (color == ccc3(51, 68, 153))
		color = ccc3(255, 255, 255);

	bg->setColor(color);
}

namespace {

    const std::vector<std::string> cheatOptions {
        "macro_noclip_playback",
        "macro_show_trajectory",
        "macro_layout_mode",
        "macro_coin_finder",
        "autoclicker_enabled",
        "macro_frame_stepper"
    };

    // Both sprites look at the saved options when they are drawn, so they are right
    // no matter what switched an option: the menu, a keybind or an on-screen button.
    class MenuButtonSprite : public cocos2d::CCSprite {
        geode::Ref<cocos2d::CCSprite> m_normal;
        geode::Ref<cocos2d::CCSprite> m_cheat;
        float m_width = 0.f;
        bool m_showsCheat = false;

        void show(bool cheat) {
            m_showsCheat = cheat;
            cocos2d::CCSprite* from = cheat ? m_cheat : m_normal;
            this->setTexture(from->getTexture());
            this->setTextureRect(from->getTextureRect(), from->isTextureRectRotated(), from->getContentSize());
            this->setScale(m_width / from->getContentSize().width);
        }

    public:
        static MenuButtonSprite* create(cocos2d::CCSprite* normal, cocos2d::CCSprite* cheat, float width) {
            auto* ret = new MenuButtonSprite();
            if (ret->initWithTexture(normal->getTexture())) {
                ret->autorelease();
                ret->m_normal = normal;
                ret->m_cheat = cheat;
                ret->m_width = width;
                ret->show(Utils::anyCheatEnabled());
                return ret;
            }
            delete ret;
            return nullptr;
        }

        void visit() override {
            bool cheat = Utils::anyCheatEnabled();
            if (cheat != m_showsCheat) show(cheat);
            CCSprite::visit();
        }
    };

    class CheatIcon : public cocos2d::CCSprite {
        std::string m_option;

    public:
        static CheatIcon* create(cocos2d::CCSprite* image, std::string const& option) {
            auto* ret = new CheatIcon();
            if (ret->initWithTexture(image->getTexture())) {
                ret->autorelease();
                ret->m_option = option;
                return ret;
            }
            delete ret;
            return nullptr;
        }

        void visit() override {
            if (Mod::get()->getSavedValue<bool>(m_option)) CCSprite::visit();
        }
    };

    bool usable(cocos2d::CCSprite* sprite) {
        return sprite && sprite->getContentSize().width > 0.f && sprite->getContentSize().height > 0.f;
    }

}

bool Utils::isCheatOption(std::string const& id) {
    return std::find(cheatOptions.begin(), cheatOptions.end(), id) != cheatOptions.end();
}

bool Utils::anyCheatEnabled() {
    return std::any_of(cheatOptions.begin(), cheatOptions.end(), [](std::string const& id) {
        return Mod::get()->getSavedValue<bool>(id);
    });
}

cocos2d::CCSprite* Utils::createCheatIcon(std::string const& id, float size) {
    cocos2d::CCSprite* image = cocos2d::CCSprite::create("cheat-icon.png"_spr);
    if (!usable(image)) return nullptr;

    auto* icon = CheatIcon::create(image, id);
    if (icon) icon->setScale(size / std::max(image->getContentSize().width, image->getContentSize().height));
    return icon;
}

cocos2d::CCSprite* Utils::createMenuButtonSprite(float vanillaScale) {
    cocos2d::CCSprite* vanilla = cocos2d::CCSprite::createWithSpriteFrameName("GJ_playBtn2_001.png");
    cocos2d::CCSprite* normal = cocos2d::CCSprite::create("menu-button.png"_spr);
    cocos2d::CCSprite* cheat = cocos2d::CCSprite::create("menu-button-cheat.png"_spr);

    if (!usable(normal)) {
        if (vanilla) vanilla->setScale(vanillaScale);
        return vanilla;
    }

    float targetWidth = vanilla ? vanilla->getContentSize().width * vanillaScale : 40.f * vanillaScale;
    return MenuButtonSprite::create(normal, usable(cheat) ? cheat : normal, targetWidth);
}
