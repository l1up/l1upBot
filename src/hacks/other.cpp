#include "../includes.hpp"
#include "../ui/record_layer.hpp"

#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/EndLevelLayer.hpp>
#include <Geode/modify/GJGameLevel.hpp>
#include <Geode/modify/GameLevelOptionsLayer.hpp>

class $modify(PlayLayer) {

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);

        auto& g = Global::get();

        if (!g.autosaveEnabled) return;
        if (!g.autosaveIntervalEnabled || g.autosaveInterval <= 0) return;
        if (g.state != state::recording) return; // nothing new to save

        if (g.autosaveCheck < g.autosaveInterval) {
            g.autosaveCheck += dt;
            return;
        }
        g.autosaveCheck = 0.f;
        auto now = std::chrono::steady_clock::now();
        int currentTime = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() & 0x7fffffff;

        Macro::autoSave(m_level, currentTime);
    }

    void destroyPlayer(PlayerObject * p0, GameObject * p1) {
        PlayLayer::destroyPlayer(p0, p1);

        // A death the macro doesn't have. The recorded ones are part of the video, and
        // so is anything before the audio's own attempt. The game also "kills" the
        // player with its anticheat spike when an attempt starts, that isn't a death.
        auto& r = Global::get().renderer;
        bool died = (p0 == m_player1 || p0 == m_player2) && p1 != m_anticheatSpike && p0->m_isDead;
        if (!died || (!r.recording && !r.recordingAudio) || r.deathRecorded()) return;

        if (r.recording) r.desynced(this);
        else if (r.startedAudio) r.stopAudio("the player died");
    }

    void showNewBest(bool po, int p1, int p2, bool p3, bool p4, bool p5) {
        if (!Global::get().safeMode || !Mod::get()->getSettingValue<bool>("macro_auto_safe_mode"))
            PlayLayer::showNewBest(po, p1, p2, p3, p4, p5);
    };

    void levelComplete() {
        auto& g = Global::get();

        g.firstAttempt = true;

        if (g.state == state::recording && g.autosaveEnabled && g.mod->getSavedValue<bool>("autosave_levelend_enabled"))
            Macro::autoSave(nullptr, g.currentSession);

        bool wasTestMode = m_isTestMode;

        if (g.safeMode && g.mod->getSettingValue<bool>("macro_auto_safe_mode"))
            m_isTestMode = true;

        if (m_isPracticeMode)
            g.safeMode = false;

        PlayLayer::levelComplete();
        
        Macro::resetState(true);

        m_isTestMode = wasTestMode;
    }

};

class $modify(EndLevelLayer) {
    
    void customSetup() {
        EndLevelLayer::customSetup();
        auto& g = Global::get();

        if (g.mod->getSettingValue<bool>("endscreen_button") && !Utils::usesFloatingButton()) {
			cocos2d::CCSize winSize = CCDirector::sharedDirector()->getWinSize();

			CCSprite* sprite = Utils::createMenuButtonSprite(0.350f);
            
        	CCMenuItemSpriteExtra* btn = CCMenuItemSpriteExtra::create(
                sprite,
			    this,
			    menu_selector(RecordLayer::openMenu2)
            );
			btn->setPosition({160, -99});

			CCNode* layer = this->getChildByType<CCLayer>(0);
			if (!layer) layer = m_mainLayer;
			if (!layer) layer = this;

			CCMenu* menu = CCMenu::create();
            menu->setID("button-menu"_spr);
			layer->addChild(menu);

        	menu->addChild(btn);
		}

        if (g.layer) {
            static_cast<RecordLayer*>(g.layer)->cursorWasHidden = false;
            static_cast<RecordLayer*>(g.layer)->onClose(nullptr);
        }

        if (!g.safeMode) return;

        if (CCMenu* menu = m_mainLayer->getChildByType<CCMenu>(0)) {
            if (CCMenuItemSpriteExtra* btn = menu->getChildByType<CCMenuItemSpriteExtra>(0))
                btn->setPositionX(btn->getPositionX() - 1);
            if (CCMenuItemSpriteExtra* btn = menu->getChildByType<CCMenuItemSpriteExtra>(1))
                btn->setPositionX(btn->getPositionX() + 1);
            if (CCMenuItemSpriteExtra* btn = menu->getChildByType<CCMenuItemSpriteExtra>(2))
                btn->setPositionX(btn->getPositionX() - 1);
        }

        if (CCMenu* menu = m_mainLayer->getChildByType<CCMenu>(1)) {
            if (CCMenuItemSpriteExtra* btn = menu->getChildByType<CCMenuItemSpriteExtra>(0))
                btn->setPositionX(btn->getPositionX() - 1);
            if (CCMenuItemSpriteExtra* btn = menu->getChildByType<CCMenuItemSpriteExtra>(1))
                btn->setPositionX(btn->getPositionX() + 1);
        }

        if (!g.mod->getSettingValue<bool>("macro_auto_safe_mode")) return;

        CCLabelBMFont* lbl = CCLabelBMFont::create("Auto-safe-mode", "goldFont.fnt");
        lbl->setPosition({ 3.5, 10 });
        lbl->setOpacity(155);
        lbl->setID("safe-mode-label"_spr);
        lbl->setScale(0.55f);
        lbl->setAnchorPoint({ 0, 0.5 });

        addChild(lbl);
    }

    void onHideLayer(CCObject* obj) {
        EndLevelLayer::onHideLayer(obj);

        if (CCNode* lbl = getChildByID("safe-mode-label"_spr))
            lbl->setVisible(!lbl->isVisible());
    }

};

class $modify(GJGameLevel) {

    void savePercentage(int p0, bool p1, int p2, int p3, bool p4) {
        if (!Global::get().safeMode || !Mod::get()->getSettingValue<bool>("macro_auto_safe_mode"))
            GJGameLevel::savePercentage(p0, p1, p2, p3, p4);
    }
};

class $modify(GameLevelOptionsLayer) {

    static GameLevelOptionsLayer* create(GJGameLevel* level) {
        GameLevelOptionsLayer* ret = GameLevelOptionsLayer::create(level);

        if (!Mod::get()->getSettingValue<bool>("level_settings_button") || Utils::usesFloatingButton()) return ret;

        CCSprite* sprite = Utils::createMenuButtonSprite(0.350f);
            
        CCMenuItemSpriteExtra* btn = CCMenuItemSpriteExtra::create(
            sprite,
		    ret,
		    menu_selector(RecordLayer::openMenu2)
        );
		btn->setPosition({-174, -114});

        if (CCLayer* layer = ret->getChildByType<CCLayer>(0))
            if (CCMenu* menu = layer->getChildByType<CCMenu>(1))
                menu->addChild(btn);

        return ret;
    }
    
};