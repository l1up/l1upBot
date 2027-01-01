#pragma once

#include "../includes.hpp"

// The pieces every screen of the bot is built from. Each adds itself to `parent`.
namespace ui {

    using cocos2d::CCPoint;

    inline CCLabelBMFont* label(CCNode* parent, std::string const& text, CCPoint pos, float scale, int opacity = 255, char const* font = "bigFont.fnt") {
        auto* lbl = CCLabelBMFont::create(text.c_str(), font);
        lbl->setPosition(pos);
        lbl->setScale(scale);
        lbl->setOpacity(opacity);
        parent->addChild(lbl);
        return lbl;
    }

    // Starts at `pos` instead of being centered on it.
    inline CCLabelBMFont* leftLabel(CCNode* parent, std::string const& text, CCPoint pos, float scale, int opacity = 255, char const* font = "bigFont.fnt") {
        auto* lbl = label(parent, text, pos, scale, opacity, font);
        lbl->setAnchorPoint({ 0.f, 0.5f });
        return lbl;
    }

    // A dark rounded box.
    inline CCScale9Sprite* box(CCNode* parent, CCPoint pos, CCSize size, float scale = 1.f, int opacity = 75) {
        auto* bg = CCScale9Sprite::create("square02b_001.png", { 0, 0, 80, 80 });
        bg->setScale(scale);
        bg->setColor({ 0, 0, 0 });
        bg->setOpacity(opacity);
        bg->setPosition(pos);
        bg->setContentSize(size);
        parent->addChild(bg);
        return bg;
    }

    // The same with `pos` as its top left corner.
    inline CCScale9Sprite* cornerBox(CCNode* parent, CCPoint pos, CCSize size, float scale = 1.f, int opacity = 75) {
        auto* bg = box(parent, pos, size, scale, opacity);
        bg->setAnchorPoint({ 0.f, 1.f });
        return bg;
    }

    inline CCMenuItemToggler* toggle(CCNode* parent, CCPoint pos, float scale, CCObject* target, cocos2d::SEL_MenuHandler callback, bool on = false, char const* id = nullptr) {
        auto* item = CCMenuItemToggler::create(
            CCSprite::createWithSpriteFrameName("GJ_checkOff_001.png"),
            CCSprite::createWithSpriteFrameName("GJ_checkOn_001.png"),
            target, callback);
        item->setPosition(pos);
        item->setScale(scale);
        item->toggle(on);
        if (id) item->setID(id);
        parent->addChild(item);
        return item;
    }

    // `image` is scaled, not the button.
    inline CCMenuItemSpriteExtra* button(CCNode* parent, CCNode* image, CCPoint pos, float scale, CCObject* target, cocos2d::SEL_MenuHandler callback) {
        image->setScale(scale);
        auto* btn = CCMenuItemSpriteExtra::create(image, target, callback);
        btn->setPosition(pos);
        parent->addChild(btn);
        return btn;
    }

    inline CCMenuItemSpriteExtra* textButton(CCNode* parent, char const* text, CCPoint pos, float scale, CCObject* target, cocos2d::SEL_MenuHandler callback) {
        return button(parent, ButtonSprite::create(text), pos, scale, target, callback);
    }

    inline CCMenuItemSpriteExtra* frameButton(CCNode* parent, char const* frame, CCPoint pos, float scale, CCObject* target, cocos2d::SEL_MenuHandler callback) {
        return button(parent, CCSprite::createWithSpriteFrameName(frame), pos, scale, target, callback);
    }

    inline CCMenuItemSpriteExtra* folderButton(CCNode* parent, CCPoint pos, float scale, CCObject* target, cocos2d::SEL_MenuHandler callback) {
        auto* image = CCSprite::createWithSpriteFrameName("GJ_plainBtn_001.png");
        auto* folder = CCSprite::createWithSpriteFrameName("folderIcon_001.png");
        folder->setPosition(image->getContentSize() / 2);
        folder->setScale(0.7f);
        image->addChild(folder);
        return button(parent, image, pos, scale, target, callback);
    }

    // A bare text field, its box is added separately.
    inline CCTextInputNode* field(CCNode* parent, char const* placeholder, CCPoint pos, CCSize size, std::string const& text, char const* allowed, TextInputDelegate* delegate) {
        auto* input = CCTextInputNode::create(150, 30, placeholder, "chatFont.fnt");
        input->m_textField->setAnchorPoint({ 0.5f, 0.5f });
        input->ignoreAnchorPointForPosition(true);
        input->m_textLabel->setAnchorPoint({ 0.5f, 0.5f });
        input->setPosition(pos);
        input->setMouseEnabled(true);
        input->setTouchEnabled(true);
        input->setContentSize(size);
        input->setAllowedChars(allowed);
        input->setString(text.c_str());
        input->setDelegate(delegate);
        parent->addChild(input);
        return input;
    }

}

class BotPopup : public geode::Popup, public compat::InputOwner {
protected:

    // Puts the middle of the popup at (0, 0) of the menus that are added to it.
    void centerContent() {
        auto offset = (CCDirector::sharedDirector()->getWinSize() - m_mainLayer->getContentSize()) / 2;
        m_mainLayer->setPosition(m_mainLayer->getPosition() - offset);
        for (CCNode* node : std::initializer_list<CCNode*>{ m_closeBtn, m_bgSprite, m_title })
            if (node) node->setPosition(node->getPosition() + offset);
    }

    geode::TextInput* numberInput(CCNode* parent, cocos2d::CCPoint pos, float width, float scale, std::string const& text, char const* allowed, int maxChars,
                                  std::function<void()> changed, char const* placeholder = "0", char const* font = "bigFont.fnt") {
        auto* input = geode::TextInput::create(width, placeholder, font);
        input->setPosition(pos);
        input->setScale(scale);
        input->setString(text);
        compat::setInputFilter(input, allowed);
        if (maxChars > 0) compat::setInputMaxChars(input, maxChars);
        if (changed) compat::onInputChanged(this, input, [changed = std::move(changed)](std::string const&) { changed(); });
        parent->addChild(input);
        return input;
    }
};
