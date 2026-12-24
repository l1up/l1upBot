#pragma once

// Everything that differs between the two builds of the mod lives here:
//
//   GD 2.2081 -> Geode 5 (targets/2.2081)      GD 2.2091 -> Geode 6 (targets/2.2091)
//
// The rest of src/ is shared. When a Geode API or a game member is different
// between the two, add a small wrapper to this file instead of putting #if
// blocks all over the code. Anything that is not a wrapper is behind
// `#if L1UP_GD_2091`, which is the only place the version is checked.

#include <Geode/Geode.hpp>

#include <filesystem>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#if GEODE_COMP_GD_VERSION >= 22091
    #define L1UP_GD_2091 1
#else
    #define L1UP_GD_2091 0
#endif

// PlayLayer::init gained a third parameter in 2.2081 and lost it again in 2.2091.
#if L1UP_GD_2091
    #define L1UP_PLAYLAYER_INIT_PARAMS GJGameLevel* level, bool b1
    #define L1UP_PLAYLAYER_INIT_ARGS level, b1
#else
    #define L1UP_PLAYLAYER_INIT_PARAMS GJGameLevel* level, bool b1, bool b2
    #define L1UP_PLAYLAYER_INIT_ARGS level, b1, b2
#endif

namespace compat {

    // ------------------------------------------------------------------
    // Types
    // ------------------------------------------------------------------

#if L1UP_GD_2091
    // Geode 6 hands out asp::fs::Path. Utils::toStd / Utils::fromStd convert.
    using Path = asp::fs::Path;
    // Geode 6 dropped the gd:: namespace; the game's strings and vectors are the std ones.
    using String = std::string;
    template <class T> using Vector = std::vector<T>;
#else
    using Path = std::filesystem::path;
    using String = gd::string;
    template <class T> using Vector = gd::vector<T>;
#endif

    // ------------------------------------------------------------------
    // PlayerObject members that were renamed
    // ------------------------------------------------------------------

    inline auto& usedRings(PlayerObject* player) {
#if L1UP_GD_2091
        return player->m_usedRings;
#else
        return player->m_ringRelatedSet;
#endif
    }

    inline auto& touchedForceIds(PlayerObject* player) {
#if L1UP_GD_2091
        return player->m_touchedForceIds;
#else
        return player->m_jumpPadRelated;
#endif
    }

    // The ceiling height the game caches every step. Same field in both
    // versions, it just has no name yet in the 2.2081 bindings.
    inline float& cachedMaxPortalY(GJBaseGameLayer* layer) {
#if L1UP_GD_2091
        return layer->m_gameState.m_maxPortalY;
#else
        return layer->m_gameState.m_unkUint17;
#endif
    }

    // Copies every element of `from` into `to`, keeping what `to` already has.
    // Geode 5's Android STL can't insert a range that comes from a different
    // container type, so there it is done one element at a time.
    template <class To, class From>
    void copyAll(To& to, From const& from) {
#if L1UP_GD_2091
        to.insert(from.begin(), from.end());
#else
        for (auto const& el : from) {
            if constexpr (requires { el.first; })
                to.emplace(el.first, el.second);
            else
                to.insert(el);
        }
#endif
    }

    // ------------------------------------------------------------------
    // Buttons
    // ------------------------------------------------------------------

    // The sprite inside a button (a popup's close button, for example).
    template <class Btn>
    auto* buttonImage(Btn* button) {
#if L1UP_GD_2091
        return button->getDisplayNode();
#else
        return button->getNormalImage();
#endif
    }

    // ------------------------------------------------------------------
    // geode::TextInput
    //
    // Geode 6 rewrote TextInput (callbacks and filters on the input itself).
    // Geode 5 wraps a CCTextInputNode that reports to a TextInputDelegate.
    //
    // A class that owns TextInputs inherits compat::InputOwner and sets them
    // up with the functions below. A class that has to override
    // textChanged(CCTextInputNode*) itself can do that on both versions.
    // ------------------------------------------------------------------

#if L1UP_GD_2091
    // Every popup is already a TextInputDelegate in 2.2091 (FLAlertLayer is).
    struct InputOwner {};

    inline void setInputFilter(geode::TextInput* input, std::string const& allowed) {
        input->setFilter(allowed);
    }

    inline void setInputMaxChars(geode::TextInput* input, int count) {
        input->setMaxCharCount(count);
    }

    // `callback` runs with the new text every time it changes.
    inline void onInputChanged(InputOwner*, geode::TextInput* input, std::function<void(std::string const&)> callback) {
        input->setCallback(std::move(callback));
    }

    inline auto* inputLabel(geode::TextInput* input) {
        return input->getContentLabel();
    }
#else
    struct InputOwner : public TextInputDelegate {
        std::unordered_map<CCTextInputNode*, std::function<void(std::string const&)>> inputCallbacks;

        void textChanged(CCTextInputNode* node) override {
            if (!node) return;
            auto it = inputCallbacks.find(node);
            if (it != inputCallbacks.end()) it->second(node->getString());
        }
    };

    inline void setInputFilter(geode::TextInput* input, std::string const& allowed) {
        input->getInputNode()->setAllowedChars(allowed);
    }

    inline void setInputMaxChars(geode::TextInput* input, int count) {
        input->getInputNode()->setMaxLabelLength(count);
    }

    inline void onInputChanged(InputOwner* owner, geode::TextInput* input, std::function<void(std::string const&)> callback) {
        auto* node = input->getInputNode();
        owner->inputCallbacks[node] = std::move(callback);
        node->setDelegate(owner);
    }

    inline auto* inputLabel(geode::TextInput* input) {
        return input->getInputNode()->m_textLabel;
    }
#endif

}
