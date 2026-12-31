#include "layout_mode.hpp"

#include <Geode/modify/LevelTools.hpp>
#include <Geode/modify/PlayLayer.hpp>

class $modify(LevelTools) {
    static bool verifyLevelIntegrity(compat::String v1, int v2) {
        if (Global::get().layoutMode) return true;
        return LevelTools::verifyLevelIntegrity(v1, v2);
    }
};

class $modify(PlayLayer) {

    void addObject(GameObject * obj) {
        if (!Global::get().layoutMode) return PlayLayer::addObject(obj);

        if (excludedTriggerIDs.contains(obj->m_objectID)) return; 

        PlayLayer::addObject(obj);

        obj->m_activeMainColorID = -1;
        obj->m_activeDetailColorID = -1;
        obj->m_detailUsesHSV = false;
        obj->m_baseUsesHSV = false;
        obj->m_hasNoGlow = true;
        obj->m_isHide = obj->m_objectID == 2065;
        obj->setOpacity(obj->m_objectID == 2065 ? 0 : 255);
        obj->setVisible(obj->m_objectID != 2065);
    }

    bool init(L1UP_PLAYLAYER_INIT_PARAMS) {
        auto& g = Global::get();

#ifdef GEODE_IS_ANDROID

        if (robtopLevelIDs.contains(level->m_levelID.value())) {
            g.layoutMode = false; // not left on from the level before
            return PlayLayer::init(L1UP_PLAYLAYER_INIT_ARGS);
        }

#endif

        g.layoutMode = Mod::get()->getSavedValue<bool>("macro_layout_mode");
        std::string oldString = level->m_levelString;

        if (g.layoutMode)
            level->m_levelString = LayoutMode::getModifiedString(level->m_levelString);

        if (!PlayLayer::init(L1UP_PLAYLAYER_INIT_ARGS)) {
            if (g.layoutMode)
                level->m_levelString = oldString;

            return false;
        }

        if (g.layoutMode)
            level->m_levelString = oldString;

        return true;
    }
};

namespace {

    int toInt(std::string const& str) {
        return numFromString<int>(str).unwrapOr(0);
    }

}

std::string LayoutMode::getModifiedString(std::string levelString) {
    if (levelString.empty()) return "";

    std::string decompString = ZipUtils::decompressString(levelString.c_str(), true, 0);

    std::vector<std::string> objectStrings = Utils::splitByChar(decompString, ';');
    std::string firstPart = objectStrings[0];

    std::vector<std::string> levelSettings = Utils::splitByChar(firstPart, ',');
    if (levelSettings.size() < 2) return levelString; // couldn't be read

    levelSettings[1] = newColors;

    firstPart = mergeVector(levelSettings);

    std::unordered_set<int> importantGroups;

    for (size_t i = 0; i + 1 < levelSettings.size(); i++) {
        if (levelSettings[i] == "kA36") {
            if (int group = toInt(levelSettings[i + 1]))
                importantGroups.insert(group);

            break;
        }
    }

    std::vector<LevelObject> objects;
    objects.reserve(objectStrings.size());

    for (int i = 1; i < objectStrings.size(); i++) {
        std::vector<std::string> result = Utils::splitByChar(objectStrings[i], ',');
        std::map<int, std::string> props;
        size_t hidden = 0;

        for (size_t i = 0; i + 1 < result.size(); i += 2) {
            auto propID = numFromString<int>(result[i]);

            if (propID.isErr()) continue;

            if (result[i] == "135") hidden = i;
            props[propID.unwrap()] = result[i + 1];
        }

        if (!props.contains(1)) continue; // not an object

        if (auto trigger = importantTriggerIDs.find(toInt(props.at(1))); trigger != importantTriggerIDs.end()) {
            for (int propID : trigger->second) {
                auto prop = props.find(propID);
                if (prop == props.end()) continue;

                if (int group = toInt(prop->second))
                    importantGroups.insert(group);
            }
        }

        objects.push_back({ std::move(result), std::move(props), hidden, std::move(objectStrings[i]) });
    }

    std::string newString = "";
    newString.reserve(decompString.size());

    for (LevelObject& obj : objects) {

        std::vector<std::string>& vec = obj.vecString;
        std::map<int, std::string> const& props = obj.props;
        size_t hidden = obj.hiddenIndex;
        int id = toInt(props.at(1));

        if (decoObjectIDs.contains(id) || props.contains(121)) {
            if (!props.contains(57)) continue;

            for (const auto& el : Utils::splitByChar(props.at(57), '.')) {
                if (el.empty()) continue;
                if (!importantGroups.contains(toInt(el))) continue;

                if (!props.contains(135)) {
                    vec.push_back("135");
                    vec.push_back("1");
                }
                newString += ";" + mergeVector(vec);

                break;
            }

            continue;
        }

        if (!solidObjectIDs.contains(id)) {
            newString += ";" + obj.ogString;
            continue;
        }

        if (props.contains(129)) {
            if (numFromString<float>(props.at(129)).unwrapOr(1.f) <= 0.f && hidden == 0) {
                vec.push_back("135");
                vec.push_back("1");

                newString += ";" + mergeVector(vec);
                continue;
            }
        }

        if (hidden != 0) {
            vec.erase(vec.begin() + hidden);
            vec.erase(vec.begin() + hidden);
            newString += ";" + mergeVector(vec);
        }
        else
            newString += ";" + obj.ogString;
    }

    return firstPart + newString + ";";

}

std::string LayoutMode::mergeVector(std::vector<std::string> const& vec, std::string const& separator) {
    if (vec.empty()) return "";

    std::string result;

    size_t total_size = 0;
    for (const auto& s : vec)
        total_size += s.size() + separator.size();

    result.reserve(total_size);

    for (size_t i = 0; i < vec.size(); ++i) {
        result += vec[i];

        if (i != vec.size() - 1)
            result += separator;
    }

    return result;
}
