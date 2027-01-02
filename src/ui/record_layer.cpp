#include "record_layer.hpp"
#include "macro_editor.hpp"
#include "game_ui.hpp"
#include "render_presets_layer.hpp"
#include "graphics_card_layer.hpp"
#include "autoclicker_settings_layer.hpp"
#include "trajectory_settings_layer.hpp"
#include "frame_stepper_settings_layer.hpp"
#include "mirror_settings_layer.hpp"
#include "../hacks/coin_finder.hpp"
#include "../hacks/show_trajectory.hpp"
#include "../hacks/frame_stepper.hpp"
#include "../utils/update_checker.hpp"

#include <Geode/modify/PauseLayer.hpp>
#include <Geode/utils/web.hpp>

static const std::vector<std::vector<RecordSetting>> settings {
	{
		{ "TPS:", "macro_tps", InputType::Tps, 0.4f },
		{ "Speed:", "macro_speed", InputType::Speed, 0.4f },
		{ "Record Deaths:", "macro_record_deaths", InputType::None },
		{ "Playback Noclip:", "macro_noclip_playback", InputType::None },
		{ "Accuracy:", "macro_accuracy", InputType::Accuracy, 0.4f },
		{ "Show Trajectory:", "macro_show_trajectory", InputType::Settings, 0.325f, menu_selector(TrajectorySettingsLayer::open) }
	},
	{
		{ "Seed:", "macro_seed_enabled", InputType::Seed, 0.4f },
		{ "Frame Offset:", "macro_frame_offset", InputType::FrameOffset, 0.35f },
		{ "Enable Layout Mode:", "macro_layout_mode", InputType::None },
		{ "Enable Coin Finder:", "macro_coin_finder", InputType::None },
		{ "Enable Autoclicker:", "autoclicker_enabled", InputType::Settings, 0.3f, menu_selector(AutoclickerLayer::open) },
		{ "Input Mirror:", "p2_input_mirror", InputType::Settings, 0.325f, menu_selector(MirrorSettingsLayer::open) }
	},
	{
		{ "Ignore inputs:", "macro_ignore_inputs", InputType::None },
		{ "Desync Check:", "macro_desync_check", InputType::None },
		{ "Frame Stepper:", "macro_frame_stepper", InputType::Settings, 0.325f, menu_selector(FrameStepperSettingsLayer::open) }
	}
};

class $modify(PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();

        if (Utils::usesFloatingButton()) return;

        #ifdef GEODE_IS_WINDOWS

        if (!Mod::get()->getSettingValue<bool>("menu_show_button")) return;

        #endif

        CCMenuItemSpriteExtra* btn = CCMenuItemSpriteExtra::create(
            Utils::createMenuButtonSprite(0.35f), this, menu_selector(RecordLayer::openMenu2));

        // Node IDs may be missing, or may not cover this game version's pause
        // screen yet; either way fall back to a menu of our own.
        CCNode* menu = nullptr;

        if (Loader::get()->isModLoaded("geode.node-ids"))
            menu = this->getChildByID("right-button-menu");

        if (!menu) {
            CCMenu* ownMenu = CCMenu::create();
            ownMenu->setID("button"_spr);
            addChild(ownMenu);
            btn->setPosition({214, 88});
            ownMenu->addChild(btn);
            return;
        }

        menu->addChild(btn);
        menu->updateLayout();
    }
};

$execute{

    geode::listenForSettingChanges<cocos2d::ccColor3B>("background_color", [](cocos2d::ccColor3B value) {
        auto& g = Global::get();
        if (g.layer) {
            CCArray* children = CCDirector::sharedDirector()->getRunningScene()->getChildren();
            if (FLAlertLayer* layer = typeinfo_cast<FLAlertLayer*>(children->lastObject()))
                layer->keyBackClicked();

            static_cast<RecordLayer*>(g.layer)->onClose(nullptr);
            RecordLayer::openMenu(true);
        }
  });
};

void RecordLayer::openSaveMacro(CCObject*) {
    SaveMacroLayer::open();
}

void RecordLayer::openLoadMacro(CCObject*) {
    LoadMacroLayer::open(static_cast<geode::Popup*>(this), nullptr);
}

RecordLayer* RecordLayer::openMenu(bool instant) {
    auto& g = Global::get();
    PlayLayer* pl = PlayLayer::get();
    bool cursor = false;

    if (g.layer)
        static_cast<RecordLayer*>(g.layer)->onClose(nullptr);

    if (pl && g.mod->getSettingValue<bool>("menu_pause_on_open")) {
        if (!pl->m_isPaused)
            pl->pauseGame(false);
    }
#ifdef GEODE_IS_WINDOWS
    else if (pl && g.mod->getSettingValue<bool>("menu_show_cursor")) {
        cursor = cocos2d::CCEGLView::sharedOpenGLView()->getShouldHideCursor();
        cocos2d::CCEGLView::sharedOpenGLView()->showCursor(true);
    }
#endif

    RecordLayer* layer = create();
    layer->cursorWasHidden = cursor;
    // No animation: it runs on the game's clock, so Speed would slow it down.
    layer->m_noElasticity = true;
    GLubyte opacity = layer->getOpacity();
    layer->show();
    layer->stopAllActions(); // the background's fade
    layer->setOpacity(opacity);

    g.layer = static_cast<geode::Popup*>(layer);

    return layer;
}

void RecordLayer::onClose(CCObject*) {
    PlayLayer* pl = PlayLayer::get();

    if (cursorWasHidden && pl)
        PlatformToolbox::hideCursor();

    forget();

    // Closing with a text input still focused must not leave it holding the keyboard.
    Global::releaseInputFocus(false);

    this->setKeypadEnabled(false);
    this->setTouchEnabled(false);
    this->removeFromParentAndCleanup(true);
}

void RecordLayer::toggleRecording(CCObject*) {
    auto& g = Global::get();

    if (Global::hasIncompatibleMods())
        return recording->toggle(true);

    Macro::endContinue();

    if (g.state == state::playing) playing->toggle(false);
    g.state = g.state == state::recording ? state::none : state::recording;

    if (g.state == state::recording) {
        g.currentAction = 0;
        g.currentFrameFix = 0;
        g.restart = true;
        g.pendingInputs.clear();
        g.lastStepFrame = -1;

        // A fresh recording uses step timing. Adding onto an existing old
        // macro (practice) keeps that macro's timing so frames stay consistent.
        if (g.macro.inputs.empty())
            g.macro.progressFrames = true;

        PlayLayer* pl = PlayLayer::get();
        if (pl) {
            if (!pl->m_isPaused)
                pl->pauseGame(false);
        }
    }

    Interface::updateLabels();
    Macro::updateTPS();
    this->updateTPS();
}

void RecordLayer::updateFrameOffsetWarning() {
    int value = Global::get().frameOffset;
    if (warningLabel) {
        warningLabel->setString(("WARNING: Currently recording / playing macros with a frame offset of " + std::to_string(value)).c_str());
        warningLabel->setVisible(value != 0);
    }
    if (warningSprite) warningSprite->setVisible(value != 0);
}

void RecordLayer::onAccuracy(CCObject* obj) {
    auto& g = Global::get();
    constexpr const char* modes[] = { "Vanilla", "Input Fixes", "Frame Fixes" };

    // The arrows' tags: 0 is left, 1 is right.
    int current = g.frameFixes ? 2 : (g.inputFixes ? 1 : 0);
    int next = (current + (static_cast<CCNode*>(obj)->getTag() == 0 ? 2 : 1)) % 3;

    Global::setAccuracy(modes[next]);
    goToSettingsPage(g.currentPage);
}

void RecordLayer::onAccuracyInfo(CCObject*) {
    FLAlertLayer::create(
        nullptr,
        "Accuracy",
        "<cg>Vanilla</c>\n"
        "Plays back only your clicks and corrects nothing, so the macro is exactly as accurate as the recording was. Desync Check tells you when a run drifts.\n\n"
        "<cy>Frame Fixes</c>\n"
        "Also puts the player back at the recorded position and speed many times a second (see the Frame Fixes limit setting). It keeps a drifting run on track, but it is a correction and not the game's real physics.\n\n"
        "<cl>Input Fixes</c>\n"
        "The same correction, but only at each click: the player is put back at the recorded state right as a press or release happens.\n\n"
        "Every macro stores the data for all three, so you can switch modes after recording.\n\n"
        "Starting from a start position, the bot finds where in the macro the player is from its x position, and Vanilla moves the player less than one step along x so its steps line up with the recording (Align Start Position in More Settings). Nothing else is changed; the other two modes restore the recorded state themselves.",
        "OK",
        nullptr,
        420.f,
        true,
        240.f,
        1.f
    )->show();
}

void RecordLayer::onContinue(CCObject*) {
    if (!Macro::startContinue()) return;

    PauseLayer* pause = Global::getPauseLayer();
    onClose(nullptr);

    if (pause) pause->onResume(nullptr);
}

void RecordLayer::togglePlaying(CCObject*) {
    auto& g = Global::get();

    if (Global::hasIncompatibleMods())
        return playing->toggle(true);

    Macro::endContinue();

    if (g.state == state::recording)
        recording->toggle(false);

    g.state = g.state == state::playing ? state::none : state::playing;
    g.editorRun = false;

    // A playtest that is already going can't pick up a macro halfway.
    LevelEditorLayer* editor = PlayLayer::get() ? nullptr : LevelEditorLayer::get();
    if (g.state == state::playing && editor && editor->m_playbackMode != PlaybackMode::Not)
        Notification::create("Start a new playtest to play the macro", NotificationIcon::Info)->show();

    if (g.state == state::playing) {
        g.currentAction = 0;
        g.currentFrameFix = 0;

        g.macro.xdBotMacro = isOwnBot(g.macro.botInfo.name);
        
        PlayLayer* pl = PlayLayer::get();

        if (pl) {
            if (!pl->m_isPaused && !pl->m_levelEndAnimationStarted)
                pl->m_levelSettings->m_platformerMode ? pl->resetLevelFromStart() : pl->resetLevel();
            else
                g.restart = true;
        }
    }

    Interface::updateLabels();
    Macro::updateTPS();
    this->updateTPS();
}

void RecordLayer::toggleRender(CCObject* btn) {
    Renderer::toggle();

    // It changes once more after this.
    static_cast<CCMenuItemToggler*>(btn)->toggle(!Global::get().renderer.running());
}

void RecordLayer::onEditMacro(CCObject*) {
    MacroEditLayer::open();
}

void RecordLayer::macroInfo(CCObject*) {
    MacroInfoLayer::create()->show();
}

void RecordLayer::textChanged(CCTextInputNode* node) {
    if (!node) return;

    mod = Mod::get();

    if (node == seedInput) {
        // Emptied to type a new one; the last seed stays until there is one.
        if (std::string_view(seedInput->getString()).empty()) return;

        if (auto num = numFromString<unsigned long long>(seedInput->getString())) {
            mod->setSavedValue("macro_seed", std::to_string(num.unwrap()));
            return;
        }
        else {
            return seedInput->setString(mod->getSavedValue<std::string>("macro_seed").c_str());
        }
    }

    if (frameOffsetInput && node == frameOffsetInput) {
        std::string str = frameOffsetInput->getString();
        if (str.empty() || str == "-") return;
        auto num = numFromString<int>(str);
        if (num && num.unwrap() >= -8 && num.unwrap() <= 8) {
            Global::get().frameOffset = num.unwrap();
            mod->setSavedValue("macro_frame_offset", static_cast<int64_t>(num.unwrap()));
            updateFrameOffsetWarning();
        }
        return;
    }

    if (tpsInput && node == tpsInput) {
        auto num = numFromString<float>(tpsInput->getString());
        // Applied while typing only once it's a valid value; below 240 isn't supported.
        if (num && num.unwrap() >= 240.f && num.unwrap() <= 100000.f) {
            Global::setTPS(num.unwrap());
            updateTPS(false);
        }
        return;
    }

    if (speedInput && node == speedInput) {
        auto num = numFromString<float>(speedInput->getString());
        if (num && num.unwrap() > 0.f && num.unwrap() <= 100.f) {
            Global::get().speed = num.unwrap();
            mod->setSavedValue("macro_speed", static_cast<double>(num.unwrap()));
        }
        return;
    }

    std::string text = node->getString();
    if (text.empty()) return;

    // Also when it's too long to be a number at all.
    if (node == fpsInput && numFromString<int>(text).unwrapOr(241) > 240)
        return fpsInput->setString(mod->getSavedValue<std::string>("render_fps").c_str());

    std::pair<CCTextInputNode*, char const*> const fields[] = {
        { widthInput, "render_width2" }, { heightInput, "render_height" },
        { bitrateInput, "render_bitrate" }, { fpsInput, "render_fps" }
    };
    for (auto [input, key] : fields)
        if (node == input) mod->setSavedValue(key, text);
}

void RecordLayer::updatePage(CCObject* obj) {
    auto& g = Global::get();
    g.currentPage += static_cast<CCNode*>(obj)->getID() == "page-left" ? -1 : 1;
    if (g.currentPage == -1) g.currentPage = settings.size() - 1;
    else if (g.currentPage == settings.size()) g.currentPage = 0;

    goToSettingsPage(g.currentPage);
}

void RecordLayer::toggleSetting(CCObject* obj) {
    CCMenuItemToggler* toggle = static_cast<CCMenuItemToggler*>(obj);
    std::string id = toggle->getID();
    auto& g = Global::get();
    bool value = !toggle->isToggled();

    g.mod->setSavedValue(id, value);

    // The ones that are looked at all the time have a copy in Global.
    static std::unordered_map<std::string_view, bool Global::*> const copies = {
        { "macro_seed_enabled", &Global::seedEnabled }, { "macro_record_deaths", &Global::recordDeaths },
        { "macro_noclip_playback", &Global::noclipPlayback }, { "macro_desync_check", &Global::desyncCheck },
        { "p2_input_mirror", &Global::p2mirror }, { "autoclicker_enabled", &Global::autoclicker },
        { "macro_coin_finder", &Global::coinFinder }, { "macro_show_trajectory", &Global::showTrajectory }
    };
    if (auto it = copies.find(id); it != copies.end()) g.*(it->second) = value;

    if (id == "macro_coin_finder" && !value) CoinFinder::off();
    if (id == "macro_show_trajectory" && !value) ShowTrajectory::trajectoryOff();
    if (id == "macro_frame_stepper") FrameStepper::setActive(value, false);

    // Only one of these two at a time.
    bool song = id == "render_only_song";
    if (value && (song || id == "render_record_audio")) {
        if (auto* layer = CCDirector::sharedDirector()->getRunningScene()->getChildByType<RenderSettingsLayer>(0)) {
            (song ? layer->recordAudioToggle : layer->onlySongToggle)->toggle(false);
            g.mod->setSavedValue(song ? "render_record_audio" : "render_only_song", false);
        }
    }
}

void RecordLayer::openKeybinds(CCObject*) {
    geode::openKeybindsPopup(std::nullopt, Mod::get());
}

void RecordLayer::openPresets(CCObject*) {
    RenderPresetsLayer::create()->show();
}

void RecordLayer::openGraphicsCard(CCObject*) {
    GraphicsCardLayer::open([self = Ref<RecordLayer>(this)] { self->updateGraphicsCard(); });
}

// Shows the chosen one.
void RecordLayer::updateGraphicsCard() {
    if (cardButton) cardButton->removeFromParent();

    auto* image = ButtonSprite::create(GraphicsCardLayer::name(mod->getSavedValue<std::string>("render_codec")).c_str());
    float scale = std::min(0.5f, 62.f / image->getContentSize().width);
    cardButton = ui::button(menu, image, { -60.5f, -59.5f }, scale, this, menu_selector(RecordLayer::openGraphicsCard));
}

void RecordLayer::updateDots() {
    for (int i = 0; i < static_cast<int>(dots.size()); i++) {
        bool current = i == Global::get().currentPage;
        dots[i]->setScale(current ? 0.4f : 0.3f);
        dots[i]->setOpacity(current ? 255 : 70);
    }
}

bool RecordLayer::setup() {
    auto& g = Global::get();
    mod = g.mod;

    Utils::setBackgroundColor(m_bgSprite);
    centerContent();

    m_closeBtn->setPosition(m_closeBtn->getPosition() + ccp(-6.75, 6.75));
    compat::buttonImage(m_closeBtn)->setScale(0.575f);

    menu = CCMenu::create();
    m_mainLayer->addChild(menu);

    for (size_t i = 0; i < settings.size(); i++) {
        CCSprite* dot = CCSprite::create("smallDot.png");
        dot->setPosition({ 103 + 10.f * (i - (settings.size() - 1) / 2.f), 96.5f });
        menu->addChild(dot);
        dots.push_back(dot);
    }

    warningSprite = CCSprite::createWithSpriteFrameName("geode.loader/info-alert.png");
    warningSprite->setScale(0.675f);
    warningSprite->setPosition({ 82, 307 });
    m_mainLayer->addChild(warningSprite);
    warningLabel = ui::leftLabel(m_mainLayer, "", { 92, 307 }, 0.275f);
    updateFrameOffsetWarning();

    versionLabel = ui::leftLabel(menu, l1upBotName + " " + mod->getVersion().toVString(), { -217, -125 }, 0.4f, 63, "chatFont.fnt");
    versionLabel->setSkewX(4);
    updateVersionStatus();

    // Macro
    ui::cornerBox(menu, { -212, 121 }, { 275, 151 }, 0.7f);
    ui::label(menu, "Macro", { -116.5f, 112 }, 0.575f, 255, "goldFont.fnt");

    auto* actionsLabel = ui::leftLabel(menu, fmt::format("Actions: {}", g.macro.inputs.size()), { -201, 110 }, 1.f, 83, "chatFont.fnt");
    actionsLabel->limitLabelWidth(57.f, 0.6f, 0.01f);
    actionsLabel->updateLabel();
    tpsLabel = ui::leftLabel(menu, "", { -201, 101 }, 1.f, 83, "chatFont.fnt");

    recording = ui::toggle(menu, { -161.5f, 78 }, 0.775f, this, menu_selector(RecordLayer::toggleRecording), g.state == state::recording);
    playing = ui::toggle(menu, { -74.5f, 78 }, 0.775f, this, menu_selector(RecordLayer::togglePlaying), g.state == state::playing);
    ui::label(menu, "Record", { -161.5f, 60 }, 0.325f);
    ui::label(menu, "Play", { -74, 60 }, 0.325f);
    ui::textButton(menu, "Continue", { -118, 69 }, 0.4f, this, menu_selector(RecordLayer::onContinue))->setID("continue-button"_spr);

    ui::textButton(menu, "Save", { -176, 34 }, 0.54f, this, menu_selector(RecordLayer::openSaveMacro));
    ui::textButton(menu, "Load", { -115, 34 }, 0.54f, this, menu_selector(RecordLayer::openLoadMacro));
    ui::textButton(menu, "Edit", { -56, 34 }, 0.54f, this, menu_selector(RecordLayer::onEditMacro));
    ui::frameButton(menu, "GJ_infoIcon_001.png", { -36, 107 }, 0.65f, this, menu_selector(RecordLayer::macroInfo));

    // Render
    ui::cornerBox(menu, { -212, 0 }, { 275, 169 }, 0.7f);
    ui::label(menu, "Render", { -116.5f, -9 }, 0.6f, 255, "goldFont.fnt");
    ui::label(menu, "X", { -114.5f, -31 }, 0.7f, 255, "chatFont.fnt");
    ui::label(menu, "Mbps", { -159.5f, -59 }, 0.49f, 255, "chatFont.fnt")->limitLabelWidth(19.f, 0.49f, 0.1f);
    ui::label(menu, "Bitrate", { -186, -76 }, 0.45f, 150, "chatFont.fnt");
    ui::label(menu, "FPS", { -108.5f, -59 }, 0.49f, 255, "chatFont.fnt");

    auto field = [&](char const* placeholder, CCPoint pos, CCSize size, char const* key, CCPoint boxPos, float boxWidth, char const* allowed = "0123456789") {
        auto* input = ui::field(menu, placeholder, pos, size, mod->getSavedValue<std::string>(key), allowed, this);
        ui::cornerBox(menu, boxPos, { boxWidth, 55 }, 0.375f)->setZOrder(29);
        return input;
    };

    widthInput = field("Width", { -157, -31 }, { 60, 20 }, "render_width2", { -188, -21 }, 162);
    heightInput = field("Height", { -72.5f, -31 }, { 60, 20 }, "render_height", { -103.5f, -21 }, 162);
    bitrateInput = field("br", { -185.5f, -59 }, { 32, 20 }, "render_bitrate", { -201.5f, -49 }, 82);
    fpsInput = field("FPS", { -133, -59 }, { 32, 20 }, "render_fps", { -148.5f, -49 }, 82);
    for (auto* input : { widthInput, heightInput, bitrateInput, fpsInput }) input->setMaxLabelScale(0.7f);

#ifndef GEODE_IS_ANDROID
    updateGraphicsCard();
    ui::label(menu, "Graphics card", { -60.5f, -76 }, 0.45f, 150, "chatFont.fnt");
#endif

    ui::folderButton(menu, { -177.5f, -97 }, 0.67f, this, menu_selector(RecordLayer::openPresets));
    ui::frameButton(menu, "GJ_optionsBtn_001.png", { -129.5f, -97 }, 0.65f, this, menu_selector(RenderSettingsLayer::open));

    ButtonSprite* stop = ButtonSprite::create("Stop");
    ButtonSprite* start = ButtonSprite::create("Start");
    stop->setScale(0.74f);
    start->setScale(0.74f);
    renderToggle = CCMenuItemToggler::create(start, stop, this, menu_selector(RecordLayer::toggleRender));
    renderToggle->toggle(g.renderer.running());
    renderToggle->setPosition({ -65.5f, -100 });
    menu->addChild(renderToggle);

    // Settings
    ui::box(menu, { 103, 2 }, { 313, 339 }, 0.7f);
    ui::label(menu, "Settings", { 103, 111 }, 0.7f, 255, "goldFont.fnt");

    for (int i = 0; i < 7; i++)
        ui::label(menu, "_______________________", { 103, 97.f - i * 29 }, 1.f, 80, "chatFont.fnt")->setColor({ 0, 0, 0 });

    ui::frameButton(menu, "GJ_arrow_01_001.png", { -5, 0 }, 0.58f, this, menu_selector(RecordLayer::updatePage))->setID("page-left");

    CCSprite* arrow = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
    auto* right = ui::button(menu, arrow, { 209, 4.3f }, 0.58f, this, menu_selector(RecordLayer::updatePage));
    arrow->setScaleX(-0.58f);
    arrow->setPositionX(13);
    right->setContentSize({ 26, 32.4f });

#ifdef GEODE_IS_WINDOWS
    ui::textButton(menu, "Keybinds", { 40, -100 }, 0.54f, this, menu_selector(RecordLayer::openKeybinds));
#endif
    ui::textButton(menu, "More Settings", { 148, -100 }, 0.54f, this, menu_selector(RecordLayer::moreSettings));

    if (!mod->getSettingValue<bool>("restore_page") || g.currentPage < 0 || g.currentPage >= static_cast<int>(settings.size()))
        g.currentPage = 0;
    goToSettingsPage(g.currentPage);

    CCSprite* discord = CCSprite::createWithSpriteFrameName("gj_discordIcon_001.png");
    ui::button(m_buttonMenu, discord, CCDirector::sharedDirector()->getWinSize() / 2 - m_size / 2 + ccp(-16, 16), 0.9f, this, menu_selector(RecordLayer::onDiscord));

    if (!mod->setSavedValue("dickord", true))
        discord->runAction(CCSequence::create(CCScaleTo::create(0.25f, 1.5f), CCRotateTo::create(0.25f, 90), CCRotateTo::create(0.25f, 180), CCRotateTo::create(0.25f, 270), CCRotateTo::create(0.25f, 0), CCScaleTo::create(0.25f, 0.9f), nullptr));

    return true;
}

void RecordLayer::loadSetting(RecordSetting const& sett, float yPos) {
    auto& g = Global::get();

    auto keep = [&](auto* node) {
        nodes.push_back(node);
        return node;
    };

    // A number with its box.
    auto number = [&](char const* placeholder, std::string const& text, char const* allowed, int maxLength, float boxX, float boxWidth, float x, float width, float maxWidth) {
        keep(ui::cornerBox(menu, { boxX, yPos + 10 }, { boxWidth, 55 }, 0.355f))->setZOrder(29);
        auto* input = keep(ui::field(menu, placeholder, { x, yPos }, { width, 20 }, text, allowed, this));
        input->setMaxLabelScale(0.7f);
        input->setMaxLabelWidth(maxWidth);
        input->setMaxLabelLength(maxLength);
        return input;
    };
    auto decimal = [](float value) { return Utils::getSimplifiedString(fmt::format("{:.2f}", value)); };

    keep(ui::leftLabel(menu, sett.name, { 19.f, yPos }, sett.labelScale, 200));

    switch (sett.input) {
        case InputType::Accuracy: {
            auto* mode = keep(ui::label(menu, g.frameFixes ? "Frame Fixes" : g.inputFixes ? "Input Fixes" : "Vanilla", { 139, yPos }, 1.f));
            mode->limitLabelWidth(56.f, 0.34f, 0.1f);
            mode->setID("accuracy-label"_spr);

            // An arrow on each side, like the selector in the mod settings.
            for (int side = 0; side < 2; side++) {
                CCSprite* arrow = CCSprite::createWithSpriteFrameName("navArrowBtn_001.png");
                arrow->setFlipX(side == 0);
                auto* btn = keep(ui::button(menu, arrow, { side == 0 ? 102.f : 176.f, yPos }, 0.32f, this, menu_selector(RecordLayer::onAccuracy)));
                btn->setTag(side);
                btn->setID(side == 0 ? "accuracy-left"_spr : "accuracy-right"_spr);
            }

            keep(ui::frameButton(menu, "GJ_infoIcon_001.png", { 193, yPos }, 0.45f, this, menu_selector(RecordLayer::onAccuracyInfo)))->setID("accuracy-info-button"_spr);
            return;
        }
        case InputType::FrameOffset:
            frameOffsetInput = number("0", std::to_string(g.frameOffset), "-0123456789", 2, 127, 165, 156.3f, 55, 50);
            return;
        case InputType::Tps:
            tpsInput = number("240", decimal(Global::getTPS()), "0123456789.", 8, 127, 165, 156.3f, 55, 50);
            return;
        case InputType::Speed:
            speedInput = number("1", decimal(g.speed), "0123456789.", 8, 127, 165, 156.3f, 55, 50);
            return;
        default: break;
    }

    auto* toggle = keep(ui::toggle(menu, { 175, yPos }, 0.555f, this, menu_selector(RecordLayer::toggleSetting), mod->getSavedValue<bool>(sett.id), sett.id.c_str()));
    if (sett.id == "macro_show_trajectory") trajectoryToggle = toggle;
    if (sett.id == "macro_frame_stepper") frameStepperToggle = toggle;

    // Left of the checkbox, shown while the option is on.
    if (Utils::isCheatOption(sett.id)) {
        if (CCSprite* icon = Utils::createCheatIcon(sett.id, 11.f)) {
            icon->setPosition({ 157, yPos });
            menu->addChild(keep(icon));
        }
    }

    if (sett.input == InputType::Settings) {
        CCSprite* spr = CCSprite::createWithSpriteFrameName("GJ_optionsBtn_001.png");
        spr->setOpacity(215);
        keep(ui::button(menu, spr, { 138, yPos }, 0.41f, this, sett.callback));
    }

    if (sett.input == InputType::Seed)
        seedInput = number("Seed", mod->getSavedValue<std::string>("macro_seed"), "0123456789", 20, 64, 258, 109.5f, 85, 70);
}

void RecordLayer::goToSettingsPage(int page) {
    for (size_t i = 0; i < nodes.size(); i++)
        nodes[i]->removeFromParentAndCleanup(false);

    nodes.clear();

    trajectoryToggle = nullptr;
    frameStepperToggle = nullptr;
    seedInput = nullptr;
    tpsInput = nullptr;
    frameOffsetInput = nullptr;
    speedInput = nullptr;

    for (size_t i = 0; i < settings[page].size() && i < 6; i++)
        loadSetting(settings[page][i], ySettingPositions[i]);

    updateDots();
    updateTPS();

    Mod::get()->setSavedValue("current_page", page);
}

void RecordLayer::onUpdate(CCObject*) {
    UpdateChecker::openLatestRelease();
}

// Golden letters, with a light that runs over them from left to right.
static void shine(CCLabelBMFont* label) {
    constexpr float step = 0.05f, round = 2.2f;
    float delay = 0.f;

    for (auto* node : CCArrayExt<CCNode*>(label->getChildren())) {
        auto* letter = typeinfo_cast<CCSprite*>(node);
        if (!letter) continue;

        letter->setColor({ 255, 190, 30 });
        letter->runAction(CCRepeatForever::create(CCSequence::create(
            CCDelayTime::create(delay),
            CCTintTo::create(0.12f, 255, 255, 255),
            CCTintTo::create(0.3f, 255, 190, 30),
            CCDelayTime::create(std::max(0.f, round - delay - 0.42f)), nullptr)));
        delay += step;
    }
}

// Next to the version: a link when GitHub has a newer release, or a note when this
// build is newer than the latest one.
void RecordLayer::updateVersionStatus() {
    if (!menu || !versionLabel) return;

    if (versionStatus) {
        versionStatus->removeFromParentAndCleanup(true);
        versionStatus = nullptr;
    }

    auto status = UpdateChecker::status();
    bool outdated = status == UpdateChecker::Status::Outdated;
    if (!outdated && status != UpdateChecker::Status::Developer) return;

    CCLabelBMFont* lbl = CCLabelBMFont::create(outdated ? "Update available!" : "Developer build", outdated ? "bigFont.fnt" : "chatFont.fnt");
    if (outdated) lbl->limitLabelWidth(130.f, 0.5f, 0.1f);
    else {
        lbl->setScale(versionLabel->getScale());
        lbl->setSkewX(versionLabel->getSkewX());
    }

    float width = lbl->getScaledContentSize().width;
    float x = versionLabel->getPositionX() + versionLabel->getScaledContentSize().width + 6.f + width / 2.f;

    if (outdated) {
        shine(lbl);

        // The area around the text can be pressed too.
        CCNode* area = CCNode::create();
        area->setContentSize({ width + 8.f, 20.f });
        area->setAnchorPoint({ 0.5f, 0.5f });
        lbl->setPosition(area->getContentSize() / 2.f);
        area->addChild(lbl);
        area->runAction(CCRepeatForever::create(CCSequence::create(
            CCEaseSineInOut::create(CCScaleTo::create(0.6f, 1.07f)),
            CCEaseSineInOut::create(CCScaleTo::create(0.6f, 1.f)), nullptr)));

        CCMenuItemSpriteExtra* btn = CCMenuItemSpriteExtra::create(area, this, menu_selector(RecordLayer::onUpdate));
        btn->setID("update-button"_spr);
        versionStatus = btn;
    }
    else {
        lbl->setOpacity(versionLabel->getOpacity());
        lbl->setID("developer-build-label"_spr);
        versionStatus = lbl;
    }

    versionStatus->setPosition({ x, versionLabel->getPositionY() + (outdated ? 2.f : 0.f) }); // off the outline
    menu->addChild(versionStatus);
}

void RecordLayer::onDiscord(CCObject*) {
    geode::createQuickPopup(
        "Discord",
        "Join the <cb>Discord</c> server?\n(<cl>discord.gg/szhc354M9U</c>).",
        "No", "Yes",
        [](auto, bool btn2) {
        	if (btn2)
				geode::utils::web::openLinkInBrowser("https://discord.gg/szhc354M9U");
        }
    );
}

void RecordLayer::updateTPS(bool refreshInput) {
    if (refreshInput && tpsInput)
        tpsInput->setString(Utils::getSimplifiedString(fmt::format("{:.2f}", Global::getTPS())).c_str());

    if (!tpsLabel) return;
    auto& g = Global::get();

    std::string current = Utils::getSimplifiedString(fmt::format("{:.2f}", Global::getTPS()));
    std::string text = "TPS: " + current;

    if (!g.macro.inputs.empty() && std::abs(g.macro.framerate - Global::getTPS()) > 0.01f) {
        text += " (macro: " + Utils::getSimplifiedString(fmt::format("{:.2f}", g.macro.framerate)) + ")";
        tpsLabel->setColor({ 255, 120, 120 });
        tpsLabel->setOpacity(200);
    } else {
        tpsLabel->setColor({ 255, 255, 255 });
        tpsLabel->setOpacity(83);
    }

    tpsLabel->setString(text.c_str());
    tpsLabel->limitLabelWidth(140.f, 0.6f, 0.01f);
}
