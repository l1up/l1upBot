#include "../includes.hpp"
#include "record_layer.hpp"

#include <Geode/modify/MenuLayer.hpp>
#include <Geode/ui/OverlayManager.hpp>

// Opens the menu from anywhere, for phones, where there are no keybinds. It can be
// dragged around. Geode draws the overlay it's in over every scene, so it's never part
// of a level, nor of a render.
class FloatingButton : public cocos2d::CCLayer {

    cocos2d::CCSprite* image = nullptr;
    cocos2d::CCPoint touchStart, grabbedAt;
    bool dragging = false;

public:

    static FloatingButton* create() {
        auto* ret = new FloatingButton();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

private:

    bool init() override {
        if (!CCLayer::init()) return false;

        image = Utils::createMenuButtonSprite(0.4f);
        if (!image) return false;
        image->setCascadeOpacityEnabled(true);
        addChild(image);
        press(false);

        setID("floating-button"_spr);
        setTouchEnabled(true);
        return true;
    }

    // Before anything in the game gets the touch.
    void registerWithTouchDispatcher() override {
        cocos2d::CCTouchDispatcher::get()->addTargetedDelegate(this, -10000, true);
    }

    // By hand: a render plays by itself, and can be stopped with the menu.
    static bool playing() {
        if (Global::get().renderer.running()) return false;
        if (PlayLayer* pl = PlayLayer::get()) return !pl->m_isPaused && !pl->m_hasCompletedLevel;
        LevelEditorLayer* editor = LevelEditorLayer::get();
        return editor && editor->m_playbackMode == PlaybackMode::Playing;
    }

    static bool shown() {
        auto& g = Global::get();
        if (!g.mod->getSettingValue<bool>("floating_button") || g.layer) return false;
        if (playing() && g.mod->getSettingValue<bool>("floating_button_hide_playing")) return false;

        // It would be in front of a popup, and take the touches meant for it.
        auto* scene = CCDirector::sharedDirector()->getRunningScene();
        if (!scene) return false;
        for (auto* node : CCArrayExt<CCNode*>(scene->getChildren()))
            if (node->isVisible() && typeinfo_cast<FLAlertLayer*>(node)) return false;
        return true;
    }

    void press(bool down) {
        image->setOpacity(down ? 255 : 150);
    }

    // Always on the screen with all of it.
    void place(cocos2d::CCPoint pos) {
        auto screen = CCDirector::sharedDirector()->getWinSize();
        auto half = image->getScaledContentSize() / 2;
        image->setPosition({
            std::clamp(pos.x, half.width, std::max(half.width, screen.width - half.width)),
            std::clamp(pos.y, half.height, std::max(half.height, screen.height - half.height))
        });
    }

    void visit() override {
        if (!shown()) return;

        // As a part of the screen, its size can change.
        if (!dragging) {
            auto screen = CCDirector::sharedDirector()->getWinSize();
            auto* mod = Mod::get();
            place({
                static_cast<float>(mod->getSavedValue<double>("floating_button_x", 0.04)) * screen.width,
                static_cast<float>(mod->getSavedValue<double>("floating_button_y", 0.65)) * screen.height
            });
        }
        CCLayer::visit();
    }

    bool ccTouchBegan(cocos2d::CCTouch* touch, cocos2d::CCEvent*) override {
        if (!shown()) return false;

        auto away = touch->getLocation() - image->getPosition();
        auto half = image->getScaledContentSize() / 2;
        if (std::abs(away.x) > half.width + 3.f || std::abs(away.y) > half.height + 3.f) return false;

        touchStart = touch->getLocation();
        grabbedAt = away;
        dragging = false;
        press(true);
        return true;
    }

    void ccTouchMoved(cocos2d::CCTouch* touch, cocos2d::CCEvent*) override {
        // A finger never stays at the exact same point.
        if (!dragging && ccpDistance(touch->getLocation(), touchStart) < 8.f) return;
        dragging = true;
        place(touch->getLocation() - grabbedAt);
    }

    void ccTouchEnded(cocos2d::CCTouch*, cocos2d::CCEvent*) override {
        press(false);
        if (dragging) return drop();
        if (shown()) RecordLayer::openMenu();
    }

    void ccTouchCancelled(cocos2d::CCTouch*, cocos2d::CCEvent*) override {
        press(false);
        if (dragging) drop();
    }

    void drop() {
        dragging = false;
        auto screen = CCDirector::sharedDirector()->getWinSize();
        Mod::get()->setSavedValue("floating_button_x", static_cast<double>(image->getPositionX() / screen.width));
        Mod::get()->setSavedValue("floating_button_y", static_cast<double>(image->getPositionY() / screen.height));
    }
};

class $modify(MenuLayer) {

    // Also comes again after the textures were reloaded, the old one is useless then.
    bool init() {
        if (!MenuLayer::init()) return false;

        auto* overlay = geode::OverlayManager::get();
        if (auto* old = overlay->getChildByID("floating-button"_spr)) old->removeFromParent();
        if (auto* button = FloatingButton::create()) overlay->addChild(button);
        return true;
    }
};
