#include "../includes.hpp"
#include "game_ui.hpp"
#include "../hacks/coin_finder.hpp"
#include "../hacks/show_trajectory.hpp"

#include <Geode/modify/PlayLayer.hpp>

static bool levelMoved = false;

class $modify(PlayLayer) {

    // Runs for every step, often a few times per picture.
    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        levelMoved = true;

        auto& g = Global::get();
        if (g.coinFinder || g.showTrajectory) g.safeMode = true;
    }

    bool init(L1UP_PLAYLAYER_INIT_PARAMS) {
        if (!PlayLayer::init(L1UP_PLAYLAYER_INIT_ARGS)) return false;

        Interface::addLabels(this);
        return true;
    }
};

void Interface::updateOverlays() {
    auto& g = Global::get();
    PlayLayer* pl = PlayLayer::get();
    if (!pl || !levelMoved || g.renderer.soundOnly()) return;
    levelMoved = false;

    if (g.coinFinder) CoinFinder::draw(pl);
    if (g.showTrajectory) ShowTrajectory::updateTrajectory(pl);

    if (g.state != state::none && g.frameLabel && !g.renderer.recording)
        if (auto* label = static_cast<CCLabelBMFont*>(pl->getChildByID("frame-label"_spr)))
            label->setString(fmt::format("Frame: {}", Global::getCurrentFrame()).c_str());
}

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

    auto hidden = [&](char const* setting) { return g.mod->getSettingValue<bool>(setting); };
    char const* text = "";

    if (g.state == state::recording && !hidden("macro_hide_recording_label")) text = "Recording";
    if (g.state == state::playing && !hidden("macro_hide_playing_label")) text = "Playing";

    if (g.renderer.recording && hidden("render_hide_labels")) {
        text = "";
        if (auto* frameLabel = typeinfo_cast<CCLabelBMFont*>(pl->getChildByID("frame-label"_spr)))
            frameLabel->setString("");
    }

    label->setString(text);
}
