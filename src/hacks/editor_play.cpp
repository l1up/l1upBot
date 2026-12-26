#include "../includes.hpp"
#include "../ui/record_layer.hpp"

#include <Geode/modify/LevelEditorLayer.hpp>
#include <Geode/modify/EditorPauseLayer.hpp>

// In-editor macro play. With Play on, a playtest in the editor plays the macro
// through the same code as a level (handlePlaying in main.cpp) and on the same
// fixed steps (physics.cpp). This file only starts and ends such a run.

class $modify(LevelEditorLayer) {

    void onPlaytest() {
        auto& g = Global::get();
        g.editorRun = false;

        if (g.state != state::playing || g.macro.inputs.empty())
            return LevelEditorLayer::onPlaytest();

        // What a level does for playback when an attempt starts.
        Macro::endContinue();
        Macro::resetVariables();
        Macro::resetDeathState();

        g.pendingInputs.clear();
        g.currentAction = 0;
        g.currentFrameFix = 0;
        g.lastStepFrame = -1;
        g.previousFrame = 0;
        g.leftOver = 0.0;
        g.restart = false;
        g.firstAttempt = false;

        // The first step finds out where in the macro the playtest starts, so a
        // start position in the editor works like one in a level.
        g.attemptFirstStep = true;
        g.respawnFrame = -1;
        g.midStartFrame = -1;
        g.alignPending = false;
        g.startShift = 0;

        g.desyncWarned = false;
        g.startOffsetSet = false;
        g.startOffset = cocos2d::CCPoint(0.f, 0.f);
        g.startChecksLeft = 6;
        g.stepLogsLeft = 3;

        g.editorRun = true;
        LevelEditorLayer::onPlaytest();

        log::info("Editor playtest plays the macro: {} inputs, levelTime {:.9f}, player x {:.4f}",
            g.macro.inputs.size(), m_gameState.m_levelTime, m_player1 ? m_player1->getPositionX() : 0.f);
        Notification::create("Playing macro", NotificationIcon::Info, 0.75f)->show();
    }

    void onStopPlaytest() {
        Global::get().editorRun = false;
        LevelEditorLayer::onStopPlaytest();
    }

};

// The bot's button on the editor's pause menu, like on the one in a level.
class $modify(EditorPauseLayer) {

    bool init(LevelEditorLayer* layer) {
        if (!EditorPauseLayer::init(layer)) return false;

        #ifdef GEODE_IS_WINDOWS
        if (!Mod::get()->getSettingValue<bool>("menu_show_button")) return true;
        #endif

        auto* btn = CCMenuItemSpriteExtra::create(
            Utils::createMenuButtonSprite(0.35f), this, menu_selector(RecordLayer::openMenu2));
        btn->setID("menu-button"_spr);

        // Node IDs may be missing; then the button gets a menu of its own.
        if (auto* menu = this->getChildByID("settings-menu")) {
            menu->addChild(btn);
            menu->updateLayout();
            return true;
        }

        auto winSize = CCDirector::sharedDirector()->getWinSize();
        auto* menu = CCMenu::create();
        menu->setID("button-menu"_spr);
        menu->setPosition({ winSize.width / 2.f + 130.f, winSize.height / 2.f });
        menu->addChild(btn);
        this->addChild(menu);
        return true;
    }

};
