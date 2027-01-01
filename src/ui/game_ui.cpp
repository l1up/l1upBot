#include "../includes.hpp"
#include "game_ui.hpp"

#include <Geode/modify/PlayLayer.hpp>

class $modify(PlayLayer) {

    struct Fields {
        CCLabelBMFont* frameLabel = nullptr;
    };

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        auto& g = Global::get();

        if (g.state != state::none && g.frameLabel && !g.renderer.recording)
            m_fields->frameLabel->setString(("Frame: " + std::to_string(Global::getCurrentFrame())).c_str());
    }

    bool init(L1UP_PLAYLAYER_INIT_PARAMS) {
        if (!PlayLayer::init(L1UP_PLAYLAYER_INIT_ARGS)) return false;

        Interface::addLabels(this);

        m_fields->frameLabel = static_cast<CCLabelBMFont*>(getChildByID("frame-label"_spr));

        return true;
    }
};

void Interface::addLabels(PlayLayer* pl) {
    CCLabelBMFont* lbl = CCLabelBMFont::create("", "chatFont.fnt");
    lbl->setPosition({ CCDirector::sharedDirector()->getWinSize().width - 6.5f, 12 });
    lbl->setAnchorPoint({ 1, 0.5 });
    lbl->setID("state-label"_spr);
    lbl->setZOrder(300);
    lbl->setScale(0.625f);
    pl->addChild(lbl);

    lbl = CCLabelBMFont::create("", "chatFont.fnt");
    lbl->setPosition({ 6.5f, 12 });
    lbl->setAnchorPoint({ 0, 0.5 });
    lbl->setID("frame-label"_spr);
    lbl->setZOrder(300);
    lbl->setScale(0.625f);
    pl->addChild(lbl);

    lbl = CCLabelBMFont::create("Recording Audio", "bigFont.fnt");
    lbl->setPosition(pl->getContentSize() / 2);
    lbl->setID("recording-audio-label"_spr);
    lbl->setZOrder(300);
    lbl->setOpacity(150); // all there is to see meanwhile
    lbl->setVisible(false);
    pl->addChild(lbl);

    Interface::updateLabels();
}

void Interface::updateLabels() {
    PlayLayer* pl = PlayLayer::get();
    auto& g = Global::get();

    if (!pl) return;

    if (g.state == state::none || !g.frameLabel)
        if (auto* frameLabel = typeinfo_cast<CCLabelBMFont*>(pl->getChildByID("frame-label"_spr)))
            frameLabel->setString("");

    CCLabelBMFont* label = typeinfo_cast<CCLabelBMFont*>(pl->getChildByID("state-label"_spr));

    if (!label) return;

    if (g.mod->getSavedValue<bool>("macro_hide_labels"))
        return label->setString("");

    state state = g.state;
    std::string labelText = state == state::none ? "" : "Playing";
    if (state == state::recording)
        labelText = "Recording";

    if (labelText == "Recording" && state == state::recording && g.mod->getSettingValue<bool>("macro_hide_recording_label"))
        labelText = "";

    if (labelText == "Playing" && state == state::playing && g.mod->getSettingValue<bool>("macro_hide_playing_label"))
        labelText = "";

    if (g.renderer.recording && g.mod->getSettingValue<bool>("render_hide_labels")) {
        labelText = "";
        if (CCLabelBMFont* lbl = typeinfo_cast<CCLabelBMFont*>(pl->getChildByID("frame-label"_spr)))
            lbl->setString("");
    }

    label->setString(labelText.c_str());
}
