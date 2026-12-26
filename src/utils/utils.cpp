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
    return Utils::toStd(Mod::get()->getSettingValue<compat::Path>(key));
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
#ifdef GEODE_IS_WINDOWS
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
    std::time_t ret;
    return ret;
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

int Utils::copyFile(const std::string& sourcePath, const std::string& destinationPath) {
    std::ifstream source(sourcePath, std::ios::binary);
    std::ofstream destination(destinationPath, std::ios::binary);

    if (!source)
        return 1;

    if (!destination)
        return 2;

    destination << source.rdbuf();

    return 0;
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
cocos2d::CCSprite* Utils::createMenuButtonSprite(float vanillaScale) {
    cocos2d::CCSprite* vanilla = cocos2d::CCSprite::createWithSpriteFrameName("GJ_playBtn2_001.png");
    cocos2d::CCSprite* sprite = cocos2d::CCSprite::create("menu-button.png"_spr);

    if (!sprite || sprite->getContentSize().width <= 0.f) {
        if (vanilla) vanilla->setScale(vanillaScale);
        return vanilla;
    }

    float targetWidth = vanilla ? vanilla->getContentSize().width * vanillaScale : 40.f * vanillaScale;
    sprite->setScale(targetWidth / sprite->getContentSize().width);
    return sprite;
}
