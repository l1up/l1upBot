#include "record_layer.hpp"
#include "macro_editor.hpp"
#include "game_ui.hpp"
#include "render_presets_layer.hpp"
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

const std::vector<std::vector<RecordSetting>> settings {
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

        #ifdef GEODE_IS_WINDOWS

        if (!Mod::get()->getSettingValue<bool>("menu_show_button")) return;

        #endif

        CCSprite* sprite = nullptr;

        sprite = Utils::createMenuButtonSprite(0.35f);


        CCMenuItemSpriteExtra* btn = CCMenuItemSpriteExtra::create(sprite,
            this,
            menu_selector(RecordLayer::openMenu2));
        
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

    CCArray* children = CCDirector::sharedDirector()->getRunningScene()->getChildren();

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

    Global::get().layer = nullptr;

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

    g.lastAutoSaveMS = std::chrono::steady_clock::now();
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
    if (!Renderer::toggle())
        static_cast<CCMenuItemToggler*>(btn)->toggle(true);

    if (Global::get().renderer.recordingAudio)
        static_cast<CCMenuItemToggler*>(btn)->toggle(false);
}

void RecordLayer::onEditMacro(CCObject*) {
    MacroEditLayer::open();
}

void RecordLayer::toggleFPS(bool on) { // forgotten
    return;
    float scaleSpr = -0.8, scaleBtn = -1;
    int opacityBtn = 57, opacityLbl = 80;

    if (on) {
        return;
        scaleSpr = 0.8;
        scaleBtn = 1;
        opacityBtn = 230;
        opacityLbl = 255;
    }

    CCSprite* spr = CCSprite::createWithSpriteFrameName("edit_leftBtn_001.png");
    spr->setScale(scaleSpr);
    FPSLeft->setSprite(spr);
    FPSLeft->setScale(scaleBtn);
    FPSLeft->setOpacity(opacityBtn);

    spr = CCSprite::createWithSpriteFrameName("edit_rightBtn_001.png");
    spr->setScale(scaleSpr);
    FPSRight->setSprite(spr);
    FPSRight->setScale(scaleBtn);
    FPSRight->setOpacity(opacityBtn);

    fpsLabel->setOpacity(opacityLbl);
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

    if (node == codecInput)
        mod->setSavedValue("render_codec", std::string(codecInput->getString()));

    if (std::string_view(widthInput->getString()) != "" && node == widthInput)
        mod->setSavedValue("render_width2", std::string(widthInput->getString()));

    if (std::string_view(heightInput->getString()) != "" && node == heightInput)
        mod->setSavedValue("render_height", std::string(heightInput->getString()));

    if (std::string_view(bitrateInput->getString()) != "" && node == bitrateInput)
        mod->setSavedValue("render_bitrate", std::string(bitrateInput->getString()));

    if (std::string_view(fpsInput->getString()) != "" && node == fpsInput) {
        // Also when it's too long to be a number at all.
        if (numFromString<int>(fpsInput->getString()).unwrapOr(241) > 240)
            return fpsInput->setString(mod->getSavedValue<std::string>("render_fps").c_str());
        mod->setSavedValue("render_fps", std::string(fpsInput->getString()));
    }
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
    mod = g.mod;

    bool value = !toggle->isToggled(); 

    g.mod->setSavedValue(id, value);

    // Some of these get checked every frame so idk i didnt want to do mod->getSavedValue<bool> every time
    if (id == "macro_seed_enabled") g.seedEnabled = value;
    if (id == "macro_lock_delta") { g.lockDelta = value; g.leftOver = 0.0; }
    if (id == "macro_real_time") { g.realTime = value; g.leftOver = 0.0; }
    if (id == "macro_record_deaths") g.recordDeaths = value;
    if (id == "macro_noclip_playback") g.noclipPlayback = value;
    if (id == "macro_desync_check") g.desyncCheck = value;
    if (id == "p2_input_mirror") g.p2mirror = value;
    if (id == "autoclicker_enabled") g.autoclicker = value;
    if (id == "macro_auto_save") g.autosaveEnabled = value;

    if (id == "macro_coin_finder") {
        g.coinFinder = value;
        if (!value) CoinFinder::finderOff();
    }

    if (id == "macro_frame_stepper") FrameStepper::setActive(value, false);

    if (id == "macro_show_trajectory") {
        g.showTrajectory = value;
        if (!value) ShowTrajectory::trajectoryOff();
    }

    if (id == "macro_show_frame_label") {
        g.frameLabel = value;
        Interface::updateLabels();
    }

    if (id == "macro_hide_recording_label" || id == "macro_hide_playing_label" || id == "render_hide_labels")
        Interface::updateLabels();

    if (id == "render_only_song" && value) {
        CCScene* scene = CCDirector::sharedDirector()->getRunningScene();
        if (RenderSettingsLayer* layer = scene->getChildByType<RenderSettingsLayer>(0)) {
            if (!layer->recordAudioToggle) return;
            layer->recordAudioToggle->toggle(false);
            g.mod->setSavedValue("render_record_audio", false);
        }
    }

    if (id == "render_record_audio" && value) {
        CCScene* scene = CCDirector::sharedDirector()->getRunningScene();
        if (RenderSettingsLayer* layer = scene->getChildByType<RenderSettingsLayer>(0)) {
            if (!layer->onlySongToggle) return;
            layer->onlySongToggle->toggle(false);
            g.mod->setSavedValue("render_only_song", false);
        }
    }

    if (id == "menu_show_button") {
        PlayLayer* pl = PlayLayer::get();

        if (!pl) return;
        if (!pl->m_isPaused) return;

        if (PauseLayer* layer = Global::getPauseLayer()) {
            layer->onResume(nullptr);
            PlayLayer::get()->pauseGame(false);

            this->onClose(nullptr);
            RecordLayer::openMenu(true);
        }

        if (!value)
            Notification::create("l1upBot Button is disabled.", NotificationIcon::Warning)->show();
    }
}

void RecordLayer::showKeybindsWarning() {
    if (!mod->setSavedValue("opened_keybinds", true))
        FLAlertLayer::create(
            "Warning",
            "Scroll down to find l1upBot's keybinds",
            "Ok"
        )->show();
}

void RecordLayer::openKeybinds(CCObject*) {
    geode::openKeybindsPopup(std::nullopt, Mod::get());
}

void RecordLayer::openPresets(CCObject*) {
    RenderPresetsLayer::create()->show();
}

void RecordLayer::onAutosaves(CCObject*) {
    std::filesystem::path path = Utils::getPathSetting("autosaves_folder");

    if (std::filesystem::exists(path))
        LoadMacroLayer::open(static_cast<geode::Popup*>(this), nullptr, true);
    else {
        FLAlertLayer::create("Error", "There was an error getting the folder. ID: 5", "Ok")->show();
    }
}

void RecordLayer::showCodecPopup(CCObject*) {
    FLAlertLayer::create("Codec", "<cr>AMD:</c> h264_amf\n<cg>NVIDIA:</c> h264_nvenc\n<cl>INTEL:</c> h264_qsv\nI don't know: libx264", "Ok")->show();
}

void RecordLayer::updateDots() {
    for (int i = 0; i < dots.size(); i++) {
        if (i == Global::get().currentPage) {
            dots[i]->setScale(0.4);
            dots[i]->setOpacity(255);
        }
        else {
            dots[i]->setScale(0.3f);
            dots[i]->setOpacity(70);
        }
    }
}

bool RecordLayer::setup() {
    auto& g = Global::get();
    mod = g.mod;

    Utils::setBackgroundColor(m_bgSprite);
    
    cocos2d::CCPoint offset = (CCDirector::sharedDirector()->getWinSize() - m_mainLayer->getContentSize()) / 2;
    m_mainLayer->setPosition(m_mainLayer->getPosition() - offset);
    m_closeBtn->setPosition(m_closeBtn->getPosition() + offset);
    m_bgSprite->setPosition(m_bgSprite->getPosition() + offset);

    m_closeBtn->setPosition(m_closeBtn->getPosition() + ccp(-6.75, 6.75));
    compat::buttonImage(m_closeBtn)->setScale(0.575f);

    menu = CCMenu::create();
    m_mainLayer->addChild(menu);

    for (int i = 0; i < settings.size(); i++) {
        CCSprite* dot = CCSprite::create("smallDot.png");
        menu->addChild(dot);
        dots.push_back(dot);
    }

    float spacing = 10.f;
    float width = (dots.size() - 1) * spacing;
    float center = 103 - (width / 2.0f);

    for (int i = 0; i < dots.size(); ++i)
        dots[i]->setPosition({ center + i * spacing, 96.5f });

    updateDots();

    warningSprite = CCSprite::createWithSpriteFrameName("geode.loader/info-alert.png");
    warningSprite->setScale(0.675f);
    warningSprite->setPosition({ 82, 307 });
    m_mainLayer->addChild(warningSprite);

    warningLabel = CCLabelBMFont::create(("WARNING: Currently recording / playing macros with a frame offset of " + std::to_string(g.frameOffset)).c_str(), "bigFont.fnt");
    warningLabel->setAnchorPoint({ 0, 0.5 });
    warningLabel->setPosition({ 92, 307 });
    warningLabel->setScale(0.275f);
    m_mainLayer->addChild(warningLabel);

    warningSprite->setVisible(g.frameOffset != 0);
    warningLabel->setVisible(g.frameOffset != 0);

    CCSprite* spriteOn = CCSprite::createWithSpriteFrameName("GJ_checkOn_001.png");
    CCSprite* spriteOff = CCSprite::createWithSpriteFrameName("GJ_checkOff_001.png");

    versionLabel = CCLabelBMFont::create((l1upBotName + " " + Mod::get()->getVersion().toVString()).c_str(), "chatFont.fnt");
    versionLabel->setOpacity(63);
    versionLabel->setPosition(ccp(-217, -125));
    versionLabel->setAnchorPoint({ 0, 0.5 });
    versionLabel->setScale(0.4f);
    versionLabel->setSkewX(4);
    menu->addChild(versionLabel);

    updateVersionStatus();

#ifdef GEODE_IS_WINDOWS

    CCLabelBMFont* codecBtnLbl = CCLabelBMFont::create("?", "chatFont.fnt");
    codecBtnLbl->setOpacity(148);
    codecBtnLbl->setScale(0.65f);

    CCMenuItemSpriteExtra* codecBtn = CCMenuItemSpriteExtra::create(codecBtnLbl, this, menu_selector(RecordLayer::showCodecPopup));
    codecBtn->setPosition({ -26, -49 });

    menu->addChild(codecBtn);

#endif

    CCScale9Sprite* bg = CCScale9Sprite::create("square02b_001.png", { 0, 0, 80, 80 });
    bg->setScale(0.7f);
    bg->setColor({ 0,0,0 });
    bg->setOpacity(75);
    bg->setPosition(ccp(-212, 121));
    bg->setAnchorPoint({ 0, 1 });
    bg->setContentSize({ 275, 151 });
    menu->addChild(bg);

    bg = CCScale9Sprite::create("square02b_001.png", { 0, 0, 80, 80 });
    bg->setScale(0.7f);
    bg->setColor({ 0,0,0 });
    bg->setOpacity(75);
    bg->setPosition(ccp(-212, 0));
    bg->setAnchorPoint({ 0, 1 });
    bg->setContentSize({ 275, 169 });
    menu->addChild(bg);

    bg = CCScale9Sprite::create("square02b_001.png", { 0, 0, 80, 80 });
    bg->setScale(0.7f);
    bg->setColor({ 0,0,0 });
    bg->setOpacity(75);
    bg->setPosition(ccp(103, 2));
    bg->setContentSize({ 313, 339 });
    menu->addChild(bg);

    recording = CCMenuItemToggler::create(spriteOff, spriteOn, this, menu_selector(RecordLayer::toggleRecording));
    recording->toggle(g.state == state::recording);

    playing = CCMenuItemToggler::create(spriteOff, spriteOn, this, menu_selector(RecordLayer::togglePlaying));
    playing->toggle(g.state == state::playing);

    recording->setPosition(ccp(-161.5, 78));
    recording->setScale(0.775);
    playing->setPosition(ccp(-74.5, 78));
    playing->setScale(0.775);

    menu->addChild(recording);
    menu->addChild(playing);

    actionsLabel = CCLabelBMFont::create(("Actions: " + std::to_string(g.macro.inputs.size())).c_str(), "chatFont.fnt");
    actionsLabel->limitLabelWidth(57.f, 0.6f, 0.01f);
    actionsLabel->updateLabel();
    actionsLabel->setAnchorPoint({ 0, 0.5 });
    actionsLabel->setOpacity(83);
    actionsLabel->setPosition(ccp(-201, 110));
    menu->addChild(actionsLabel);

    tpsLabel = CCLabelBMFont::create("", "chatFont.fnt");
    tpsLabel->setAnchorPoint({ 0, 0.5 });
    tpsLabel->setOpacity(83);
    tpsLabel->setPosition(ccp(-201, 101));
    menu->addChild(tpsLabel);

    CCLabelBMFont* lbl = CCLabelBMFont::create("Macro", "goldFont.fnt");
    lbl->setPosition(ccp(-116.5, 112));
    lbl->setScale(0.575f);
    menu->addChild(lbl);

    lbl = CCLabelBMFont::create("Render", "goldFont.fnt");
    lbl->setScale(0.6f);
    lbl->setPosition(ccp(-116.5, -9));
    menu->addChild(lbl);



    lbl = CCLabelBMFont::create("Settings", "goldFont.fnt");
    lbl->setPosition(ccp(103, 111));
    lbl->setScale(0.7f);
    menu->addChild(lbl);

    lbl = CCLabelBMFont::create("Record", "bigFont.fnt");
    lbl->setPosition(ccp(-161.5, 60));
    lbl->setScale(0.325f);
    menu->addChild(lbl);

    lbl = CCLabelBMFont::create("Play", "bigFont.fnt");
    lbl->setPosition(ccp(-74, 60));
    lbl->setScale(0.325f);
    menu->addChild(lbl);

    

    lbl = CCLabelBMFont::create("X", "chatFont.fnt");
    lbl->setPosition(ccp(-114.5, -31));
    lbl->setScale(0.7f);
    menu->addChild(lbl);



    lbl = CCLabelBMFont::create("M", "chatFont.fnt");
    lbl->setPosition(ccp(-164, -59));
    lbl->setScale(0.7f);
    menu->addChild(lbl);



    lbl = CCLabelBMFont::create("FPS", "chatFont.fnt");
    lbl->setPosition(ccp(-108.5, -59));
    lbl->setScale(0.49f);
    menu->addChild(lbl);



    ButtonSprite* btnSprite = ButtonSprite::create("Save");
    btnSprite->setScale(0.54f);

    CCMenuItemSpriteExtra* btn = CCMenuItemSpriteExtra::create(btnSprite,
        this,
        menu_selector(RecordLayer::openSaveMacro));

    btn->setPosition(ccp(-176, 34));
    menu->addChild(btn);

#ifdef GEODE_IS_WINDOWS
    btnSprite = ButtonSprite::create("Keybinds");
    btnSprite->setScale(0.54f);

    btn = CCMenuItemSpriteExtra::create(btnSprite,
        this,
        menu_selector(RecordLayer::openKeybinds));

    btn->setPosition(ccp(40, -100));
    menu->addChild(btn);
#endif


    btnSprite = ButtonSprite::create("More Settings");
    btnSprite->setScale(0.54f);

    btn = CCMenuItemSpriteExtra::create(btnSprite,
        this,
        menu_selector(RecordLayer::moreSettings));

    btn->setPosition(ccp(148, -100));
    menu->addChild(btn);

    btnSprite = ButtonSprite::create("Load");
    btnSprite->setScale(0.54f);

    btn = CCMenuItemSpriteExtra::create(btnSprite,
        this,
        menu_selector(RecordLayer::openLoadMacro));

    btn->setPosition(ccp(-115, 34));
    menu->addChild(btn);

    btnSprite = ButtonSprite::create("Continue");
    btnSprite->setScale(0.4f);

    btn = CCMenuItemSpriteExtra::create(btnSprite,
        this,
        menu_selector(RecordLayer::onContinue));

    btn->setPosition(ccp(-118, 69));
    btn->setID("continue-button"_spr);
    menu->addChild(btn);

    btnSprite = ButtonSprite::create("Edit");
    btnSprite->setScale(0.54f);

    btn = CCMenuItemSpriteExtra::create(btnSprite,
        this,
        menu_selector(RecordLayer::onEditMacro));

    btn->setPosition(ccp(-56, 34));
    menu->addChild(btn);

    widthInput = CCTextInputNode::create(150, 30, "Width", "chatFont.fnt");
    widthInput->m_textField->setAnchorPoint({ 0.5f, 0.5f });
    widthInput->ignoreAnchorPointForPosition(true);
    widthInput->m_textLabel->setAnchorPoint({ 0.5f, 0.5f });
    widthInput->setPosition(ccp(-157, -31));
    widthInput->setMaxLabelScale(0.7f);
    widthInput->setMouseEnabled(true);
    widthInput->setContentSize({ 60, 20 });
    widthInput->setTouchEnabled(true);
    widthInput->setAllowedChars("0123456789");
    widthInput->setString(mod->getSavedValue<std::string>("render_width2").c_str());
    widthInput->setDelegate(this);
    widthInput->setID("render-input");
    menu->addChild(widthInput);

    heightInput = CCTextInputNode::create(150, 30, "Height", "chatFont.fnt");
    heightInput->m_textField->setAnchorPoint({ 0.5f, 0.5f });
    heightInput->ignoreAnchorPointForPosition(true);
    heightInput->m_textLabel->setAnchorPoint({ 0.5f, 0.5f });
    heightInput->setPosition(ccp(-72.5, -31));
    heightInput->setMaxLabelScale(0.7f);
    heightInput->setMouseEnabled(true);
    heightInput->setContentSize({ 60, 20 });
    heightInput->setTouchEnabled(true);
    heightInput->setAllowedChars("0123456789");
    heightInput->setString(mod->getSavedValue<std::string>("render_height").c_str());
    heightInput->setDelegate(this);
    heightInput->setID("render-input");
    menu->addChild(heightInput);

    bitrateInput = CCTextInputNode::create(150, 30, "br", "chatFont.fnt");
    bitrateInput->m_textField->setAnchorPoint({ 0.5f, 0.5f });
    bitrateInput->ignoreAnchorPointForPosition(true);
    bitrateInput->m_textLabel->setAnchorPoint({ 0.5f, 0.5f });
    bitrateInput->setPosition(ccp(-185.5, -59));
    bitrateInput->setMaxLabelScale(0.7f);
    bitrateInput->setMouseEnabled(true);
    bitrateInput->setContentSize({ 32, 20 });
    bitrateInput->setTouchEnabled(true);
    bitrateInput->setAllowedChars("0123456789");
    bitrateInput->setString(mod->getSavedValue<std::string>("render_bitrate").c_str());
    bitrateInput->setDelegate(this);
    menu->addChild(bitrateInput);

    CCSprite* emptyBtn = CCSprite::createWithSpriteFrameName("GJ_plainBtn_001.png");
    emptyBtn->setScale(0.67f);

    CCSprite* folderIcon = CCSprite::createWithSpriteFrameName("folderIcon_001.png");
    folderIcon->setPosition(emptyBtn->getContentSize() / 2);
    folderIcon->setScale(0.7f);

    emptyBtn->addChild(folderIcon);
    btn = CCMenuItemSpriteExtra::create(
        emptyBtn,
        this,
        menu_selector(RecordLayer::openPresets)
    );
    btn->setPosition(ccp(-177.5, -97));

    menu->addChild(btn);

    CCSprite* spr = CCSprite::createWithSpriteFrameName("GJ_optionsBtn_001.png");
    spr->setScale(0.65f);

    btn = CCMenuItemSpriteExtra::create(
        spr,
        this,
        menu_selector(RenderSettingsLayer::open)
    );
    btn->setPosition(ccp(-129.5, -97));
    menu->addChild(btn);


    codecInput = CCTextInputNode::create(150, 30, "Codec", "chatFont.fnt");
    codecInput->m_textField->setAnchorPoint({ 0.5f, 0.5f });
    codecInput->ignoreAnchorPointForPosition(true);
    codecInput->m_textLabel->setAnchorPoint({ 0.5f, 0.5f });
    codecInput->setPosition(ccp(-70.5, -62));
    codecInput->setMouseEnabled(true);
    codecInput->setTouchEnabled(true);
    codecInput->setContentSize({ 79, 20 });
    codecInput->setScale(0.75);
    codecInput->setString(mod->getSavedValue<std::string>("render_codec").c_str());
    codecInput->setDelegate(this);
    codecInput->setAllowedChars("0123456789abcdefghijklmnopqrstuvwxyz-_.\"\\/");
    codecInput->setMaxLabelWidth(74.f);
    menu->addChild(codecInput);

    fpsInput = CCTextInputNode::create(150, 30, "FPS", "chatFont.fnt");
    fpsInput->m_textField->setAnchorPoint({ 0.5f, 0.5f });
    fpsInput->ignoreAnchorPointForPosition(true);
    fpsInput->m_textLabel->setAnchorPoint({ 0.5f, 0.5f });
    fpsInput->m_textLabel->setScale(0.6);
    fpsInput->setPosition(ccp(-133, -59));
    fpsInput->setMaxLabelScale(0.7f);
    fpsInput->setMouseEnabled(true);
    fpsInput->setTouchEnabled(true);
    fpsInput->setContentSize({ 32, 20 });
    fpsInput->setAllowedChars("0123456789");
    fpsInput->setString(mod->getSavedValue<std::string>("render_fps").c_str());
    fpsInput->setDelegate(this);
    menu->addChild(fpsInput);

    bg = CCScale9Sprite::create("square02b_001.png", { 0, 0, 80, 80 });
    bg->setScale(0.375f);
    bg->setColor({ 0,0,0 });
    bg->setOpacity(75);
    bg->setPosition(ccp(-103.5, -21));
    bg->setAnchorPoint({ 0, 1 });
    bg->setContentSize({ 162, 55 });
    bg->setZOrder(29);
    menu->addChild(bg);

    bg = CCScale9Sprite::create("square02b_001.png", { 0, 0, 80, 80 });
    bg->setScale(0.375f);
    bg->setColor({ 0,0,0 });
    bg->setOpacity(75);
    bg->setPosition(ccp(-188, -21));
    bg->setAnchorPoint({ 0, 1 });
    bg->setContentSize({ 162, 55 });
    bg->setZOrder(29);
    menu->addChild(bg);

    bg = CCScale9Sprite::create("square02b_001.png", { 0, 0, 80, 80 });
    bg->setScale(0.375f);
    bg->setColor({ 0,0,0 });
    bg->setOpacity(75);
    bg->setPosition(ccp(-201.5, -49));
    bg->setAnchorPoint({ 0, 1 });
    bg->setContentSize({ 82, 55 });
    bg->setZOrder(29);
    menu->addChild(bg);

    bg = CCScale9Sprite::create("square02b_001.png", { 0, 0, 80, 80 });
    bg->setScale(0.375f);
    bg->setColor({ 0,0,0 });
    bg->setOpacity(75);
    bg->setPosition(ccp(-148.5, -49));
    bg->setAnchorPoint({ 0, 1 });
    bg->setContentSize({ 82, 55 });
    bg->setZOrder(29);
    menu->addChild(bg);

    bg = CCScale9Sprite::create("square02b_001.png", { 0, 0, 80, 80 });
    bg->setScale(0.375f);
    bg->setColor({ 0,0,0 });
    bg->setOpacity(75);
    bg->setPosition(ccp(-92, -49));
    bg->setAnchorPoint({ 0, 1 });
    bg->setContentSize({ 167, 55 });
    bg->setZOrder(29);
    menu->addChild(bg);

    ButtonSprite* spriteOn2 = ButtonSprite::create("Stop");
    spriteOn2->setScale(0.74f);
    ButtonSprite* spriteOff2 = ButtonSprite::create("Start");
    spriteOff2->setScale(0.74f);

    renderToggle = CCMenuItemToggler::create(spriteOff2, spriteOn2, this, menu_selector(RecordLayer::toggleRender));
    renderToggle->toggle(g.renderer.recording || g.renderer.recordingAudio);

    renderToggle->setPosition(ccp(-65.5, -100));
    menu->addChild(renderToggle);

    spr = CCSprite::createWithSpriteFrameName("GJ_infoIcon_001.png");
    spr->setScale(0.65f);
    btn = CCMenuItemSpriteExtra::create(
        spr,
        this,
        menu_selector(RecordLayer::macroInfo)
    );
    btn->setPosition(ccp(-36, 107));
    menu->addChild(btn);

    spr = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
    spr->setScale(0.58f);
    btn = CCMenuItemSpriteExtra::create(
        spr,
        this,
        menu_selector(RecordLayer::updatePage)
    );
    btn->setPosition(ccp(-5, 0));
    btn->setID("page-left");
    menu->addChild(btn);

    spr = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
    spr->setScale(0.58f);
    spr->setScaleX(-0.58f);
    btn = CCMenuItemSpriteExtra::create(
        spr,
        this,
        menu_selector(RecordLayer::updatePage)
    );
    btn->setPosition(ccp(209, 4.3));
    btn->setContentSize({ 26, 32.4 });
    menu->addChild(btn);
    static_cast<CCNode*>(btn->getChildren()->objectAtIndex(0))->setPositionX(13);

    for (int i = 0; i < 7; i++) {
        CCLabelBMFont* lbl = CCLabelBMFont::create("_______________________", "chatFont.fnt");
        lbl->setPosition(ccp(103, 97 - (i * 29)));
        lbl->setColor(ccc3(0, 0, 0));
        lbl->setOpacity(80);
        menu->addChild(lbl);
    }

    if (!mod->getSettingValue<bool>("restore_page") || g.currentPage < 0 || g.currentPage >= static_cast<int>(settings.size()))
        g.currentPage = 0;

    goToSettingsPage(g.currentPage);

    CCSprite* dickordSpr = CCSprite::createWithSpriteFrameName("gj_discordIcon_001.png");
    dickordSpr->setScale(0.9f);
    CCMenuItemSpriteExtra* dickordBtn = CCMenuItemSpriteExtra::create(dickordSpr, this, menu_selector(RecordLayer::onDiscord));
    dickordBtn->setPosition((CCDirector::sharedDirector()->getWinSize() / 2 - m_size / 2 + ccp(-16, 16)));
    m_buttonMenu->addChild(dickordBtn);

    if (!Mod::get()->setSavedValue<bool>("dickord", true))
        dickordSpr->runAction(CCSequence::create(CCScaleTo::create(0.25f, 1.5f), CCRotateTo::create(0.25f, 90), CCRotateTo::create(0.25f, 180), CCRotateTo::create(0.25f, 270), CCRotateTo::create(0.25f, 0), CCScaleTo::create(0.25f, 0.9f), nullptr));

    return true;
}

void RecordLayer::setToggleMember(CCMenuItemToggler* toggle, std::string id) {
    if (id == "macro_show_trajectory") trajectoryToggle = toggle;
    if (id == "macro_frame_stepper") frameStepperToggle = toggle;
}

void RecordLayer::loadSetting(RecordSetting sett, float yPos) {
    CCLabelBMFont* lbl = CCLabelBMFont::create(sett.name.c_str(), "bigFont.fnt");
    lbl->setPosition(ccp(19.f, yPos));
    lbl->setAnchorPoint({ 0, 0.5 });
    lbl->setOpacity(200);
    lbl->setScale(sett.labelScale);

    nodes.push_back(static_cast<CCNode*>(lbl));
    menu->addChild(lbl);

    CCSprite* spriteOn = CCSprite::createWithSpriteFrameName("GJ_checkOn_001.png");
    CCSprite* spriteOff = CCSprite::createWithSpriteFrameName("GJ_checkOff_001.png");
    float toggleScale = 0.555f;

    if (sett.disabled) {
        // Code when disabled xD!
    }

    if (sett.input == InputType::Accuracy) {
        auto& g = Global::get();
        std::string mode = g.frameFixes ? "Frame Fixes" : (g.inputFixes ? "Input Fixes" : "Vanilla");

        CCLabelBMFont* modeLbl = CCLabelBMFont::create(mode.c_str(), "bigFont.fnt");
        modeLbl->limitLabelWidth(56.f, 0.34f, 0.1f);
        modeLbl->setPosition(ccp(139, yPos));
        modeLbl->setID("accuracy-label"_spr);

        nodes.push_back(static_cast<CCNode*>(modeLbl));
        menu->addChild(modeLbl);

        // An arrow on each side, like the selector in the mod settings.
        for (int side = 0; side < 2; side++) {
            CCSprite* arrow = CCSprite::createWithSpriteFrameName("navArrowBtn_001.png");
            arrow->setFlipX(side == 0);
            arrow->setScale(0.32f);

            CCMenuItemSpriteExtra* btn = CCMenuItemSpriteExtra::create(arrow, this, menu_selector(RecordLayer::onAccuracy));
            btn->setPosition(ccp(side == 0 ? 102 : 176, yPos));
            btn->setTag(side);
            btn->setID(side == 0 ? "accuracy-left"_spr : "accuracy-right"_spr);

            nodes.push_back(static_cast<CCNode*>(btn));
            menu->addChild(btn);
        }

        CCSprite* infoSpr = CCSprite::createWithSpriteFrameName("GJ_infoIcon_001.png");
        infoSpr->setScale(0.45f);
        CCMenuItemSpriteExtra* infoBtn = CCMenuItemSpriteExtra::create(infoSpr, this, menu_selector(RecordLayer::onAccuracyInfo));
        infoBtn->setPosition(ccp(193, yPos));
        infoBtn->setID("accuracy-info-button"_spr);

        nodes.push_back(static_cast<CCNode*>(infoBtn));
        menu->addChild(infoBtn);
        return;
    }

    if (sett.input == InputType::FrameOffset) {
        CCScale9Sprite* bg = CCScale9Sprite::create("square02b_001.png", { 0, 0, 80, 80 });
        bg->setPosition(ccp(127, yPos + 10));
        bg->setScale(0.355f);
        bg->setColor({ 0,0,0 });
        bg->setOpacity(75);
        bg->setAnchorPoint({ 0, 1 });
        bg->setContentSize({ 165, 55 });
        bg->setZOrder(29);
        nodes.push_back(static_cast<CCNode*>(bg));
        menu->addChild(bg);

        CCTextInputNode* input = CCTextInputNode::create(150, 30, "0", "chatFont.fnt");
        input->setPosition(ccp(156.3f, yPos));
        input->m_textField->setAnchorPoint({ 0.5f, 0.5f });
        input->ignoreAnchorPointForPosition(true);
        input->m_textLabel->setAnchorPoint({ 0.5f, 0.5f });
        input->m_textLabel->setScale(0.6);
        input->setMaxLabelScale(0.7f);
        input->setMouseEnabled(true);
        input->setTouchEnabled(true);
        input->setContentSize({ 55, 20 });
        input->setAllowedChars("-0123456789");
        input->setString(std::to_string(Global::get().frameOffset).c_str());
        input->setMaxLabelWidth(50.f);
        input->setDelegate(this);
        input->setMaxLabelLength(2);
        nodes.push_back(static_cast<CCNode*>(input));
        menu->addChild(input);

        frameOffsetInput = input;
        return;
    }

    if (sett.input == InputType::Tps || sett.input == InputType::Speed) {
        bool isTps = sett.input == InputType::Tps;

        CCScale9Sprite* bg = CCScale9Sprite::create("square02b_001.png", { 0, 0, 80, 80 });
        bg->setPosition(ccp(127, yPos + 10));
        bg->setScale(0.355f);
        bg->setColor({ 0,0,0 });
        bg->setOpacity(75);
        bg->setAnchorPoint({ 0, 1 });
        bg->setContentSize({ 165, 55 });
        bg->setZOrder(29);
        nodes.push_back(static_cast<CCNode*>(bg));
        menu->addChild(bg);

        CCTextInputNode* input = CCTextInputNode::create(150, 30, isTps ? "240" : "1", "chatFont.fnt");
        input->setPosition(ccp(156.3f, yPos));
        input->m_textField->setAnchorPoint({ 0.5f, 0.5f });
        input->ignoreAnchorPointForPosition(true);
        input->m_textLabel->setAnchorPoint({ 0.5f, 0.5f });
        input->m_textLabel->setScale(0.6);
        input->setMaxLabelScale(0.7f);
        input->setMouseEnabled(true);
        input->setTouchEnabled(true);
        input->setContentSize({ 55, 20 });
        input->setAllowedChars("0123456789.");
        input->setString(Utils::getSimplifiedString(fmt::format("{:.2f}", isTps ? Global::getTPS() : Global::getSpeed())).c_str());
        input->setMaxLabelWidth(50.f);
        input->setDelegate(this);
        input->setMaxLabelLength(8);
        nodes.push_back(static_cast<CCNode*>(input));
        menu->addChild(input);

        if (isTps) tpsInput = input;
        else speedInput = input;

        return;
    }

    CCMenuItemToggler* toggle = CCMenuItemToggler::create(spriteOff, spriteOn, this, menu_selector(RecordLayer::toggleSetting));
    toggle->setPosition(ccp(175, yPos));
    toggle->setScale(toggleScale);
    toggle->toggle(mod->getSavedValue<bool>(sett.id));
    toggle->setID(sett.id.c_str());

    nodes.push_back(static_cast<CCNode*>(toggle));
    menu->addChild(toggle);

    setToggleMember(toggle, sett.id);

    // Left of the checkbox, shown while the option is on.
    if (Utils::isCheatOption(sett.id)) {
        if (CCSprite* icon = Utils::createCheatIcon(sett.id, 11.f)) {
            icon->setPosition(ccp(157, yPos));

            nodes.push_back(static_cast<CCNode*>(icon));
            menu->addChild(icon);
        }
    }

    if (sett.input == InputType::None) return;

    if (sett.input == InputType::Settings) {
        CCSprite* spr = CCSprite::createWithSpriteFrameName("GJ_optionsBtn_001.png");
        spr->setScale(0.41f);
        spr->setOpacity(215);

        CCMenuItemSpriteExtra* btn = CCMenuItemSpriteExtra::create(
            spr,
            this,
            sett.callback
        );
        btn->setPosition(ccp(138, yPos));

        nodes.push_back(static_cast<CCNode*>(btn));
        menu->addChild(btn);
    }

    if (sett.input == InputType::Autosave) {
        CCSprite* emptyBtn = CCSprite::createWithSpriteFrameName("GJ_plainBtn_001.png");
        emptyBtn->setScale(0.469f);

        CCSprite* folderIcon = CCSprite::createWithSpriteFrameName("folderIcon_001.png");
        folderIcon->setPosition(emptyBtn->getContentSize() / 2);
        folderIcon->setScale(0.7f);
        emptyBtn->addChild(folderIcon);

        CCMenuItemSpriteExtra* btn = CCMenuItemSpriteExtra::create(
            emptyBtn,
            this,
            menu_selector(RecordLayer::onAutosaves)
        );
        btn->setPosition(ccp(147, yPos));

        nodes.push_back(static_cast<CCNode*>(btn));
        menu->addChild(btn);
    }

    if (sett.input == InputType::Seed) {
        CCScale9Sprite* bg = CCScale9Sprite::create("square02b_001.png", { 0, 0, 80, 80 });
        bg->setPosition(ccp(64, yPos + 10));
        bg->setScale(0.355f);
        bg->setColor({ 0,0,0 });
        bg->setOpacity(75);
        bg->setAnchorPoint({ 0, 1 });
        bg->setContentSize({ 258, 55 });
        bg->setZOrder(29);
        nodes.push_back(static_cast<CCNode*>(bg));
        menu->addChild(bg);

        seedInput = CCTextInputNode::create(150, 30, "Seed", "chatFont.fnt");
        seedInput->setPosition(ccp(109.5, yPos));
        seedInput->m_textField->setAnchorPoint({ 0.5f, 0.5f });
        seedInput->ignoreAnchorPointForPosition(true);
        seedInput->m_textLabel->setAnchorPoint({ 0.5f, 0.5f });
        seedInput->m_textLabel->setScale(0.6);
        seedInput->setMaxLabelScale(0.7f);
        seedInput->setMouseEnabled(true);
        seedInput->setTouchEnabled(true);
        seedInput->setContentSize({ 85, 20 });
        seedInput->setAllowedChars("0123456789");
        seedInput->setString(mod->getSavedValue<std::string>("macro_seed").c_str());
        seedInput->setMaxLabelWidth(70.f);
        seedInput->setDelegate(this);
        seedInput->setMaxLabelLength(20);

        nodes.push_back(static_cast<CCNode*>(seedInput));
        menu->addChild(seedInput);
    }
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

    CCLabelBMFont* lbl = CCLabelBMFont::create(outdated ? "Update available!" : "Developer build", "chatFont.fnt");
    lbl->setScale(versionLabel->getScale());
    lbl->setSkewX(versionLabel->getSkewX());

    float width = lbl->getScaledContentSize().width;
    float x = versionLabel->getPositionX() + versionLabel->getScaledContentSize().width + 6.f + width / 2.f;

    if (outdated) {
        lbl->setColor({ 80, 165, 255 });

        // The text is tiny; the area around it can be pressed too.
        CCNode* area = CCNode::create();
        area->setContentSize({ width + 8.f, 16.f });
        area->setAnchorPoint({ 0.5f, 0.5f });
        lbl->setPosition(area->getContentSize() / 2.f);
        area->addChild(lbl);

        CCMenuItemSpriteExtra* btn = CCMenuItemSpriteExtra::create(area, this, menu_selector(RecordLayer::onUpdate));
        btn->setID("update-button"_spr);
        versionStatus = btn;
    }
    else {
        lbl->setOpacity(versionLabel->getOpacity());
        lbl->setID("developer-build-label"_spr);
        versionStatus = lbl;
    }

    versionStatus->setPosition({ x, versionLabel->getPositionY() });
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
