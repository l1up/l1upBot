#include "render_settings_layer.hpp"
#include "record_layer.hpp"

void RenderSettingsLayer::textChanged(CCTextInputNode* node) {

    if (secondsInput->getString() != "" && node == secondsInput) {
        std::string value = secondsInput->getString();
        if (value == ".")
            secondsInput->setString("0.");
        else if (std::count(value.begin(), value.end(), '.') == 2)
            return secondsInput->setString(mod->getSavedValue<std::string>("render_seconds_after").c_str());
    }

    auto save = [this](char const* key, auto* input) { mod->setSavedValue(key, std::string(input->getString())); };
    save("render_seconds_after", secondsInput);
    save("render_args", argsInput);
    save("render_audio_args", audioArgsInput);
    save("render_video_args", videoArgsInput);
    save("render_fade_in_time", fadeInInput);
    save("render_fade_out_time", fadeOutInput);
    save("render_file_extension", extensionInput);
}

void RenderSettingsLayer::onDefaults(CCObject*) {
	geode::createQuickPopup(
        "Restore",
        "<cr>Restore</c> default render settings?",
        "Cancel", "Yes",
        [this](auto, bool btn2) {
            auto& g = Global::get();
            
            g.mod->setSavedValue("render_args", std::string("-pix_fmt yuv420p"));
	        g.mod->setSavedValue("render_audio_args", std::string(""));
            #ifdef GEODE_IS_WINDOWS
            g.mod->setSavedValue("render_video_args", std::string("colorspace=all=bt709:iall=bt470bg:fast=1"));
            #else
            g.mod->setSavedValue("render_video_args", std::string(""));
            #endif
            g.mod->setSavedValue("render_record_audio", true);
            g.mod->setSavedValue("render_only_song", false);
            g.mod->setSavedValue("render_music_volume", 1.0);
            g.mod->setSavedValue("render_sfx_volume", 1.0);
            g.mod->setSavedValue("render_file_extension", std::string(".mp4"));
            g.mod->setSavedValue("render_fade_in", false);
            g.mod->setSavedValue("render_fade_out", false);
            g.mod->setSavedValue("render_fade_in_time", std::to_string(2));
            g.mod->setSavedValue("render_fade_out_time", std::to_string(2));
            g.mod->setSavedValue("render_hide_endscreen", false);
            g.mod->setSavedValue("render_hide_levelcomplete", false);

            if (g.layer) static_cast<RecordLayer*>(g.layer)->onClose(nullptr);

            this->keyBackClicked();
            RecordLayer::openMenu(true);
            RenderSettingsLayer* layer = create();
            layer->m_noElasticity = true;
            layer->show();
        }
    );
}

bool RenderSettingsLayer::setup() {
    setTitle("Render Settings");
    centerContent();
    Utils::setBackgroundColor(m_bgSprite);

    mod = Mod::get();
    bool usingApi = Renderer::shouldUseAPI();

    if (mod->getSavedValue<std::string>("render_seconds_after") == "")
        mod->setSavedValue("render_seconds_after", std::to_string(0));

    CCMenu* menu = CCMenu::create();
    m_mainLayer->addChild(menu);
    menu->setPositionX(menu->getPositionX() - 67);

    // FFmpeg API doesn't have all of these, what it can't do is greyed out.
    auto name = [&](char const* text, CCPoint pos, bool exeOnly = false, float scale = 0.325f) {
        ui::leftLabel(menu, text, pos, scale, exeOnly && usingApi ? 90 : 200);
    };

    auto field = [&](char const* placeholder, CCPoint pos, CCSize size, float maxWidth, char const* key, char const* allowed) {
        auto* input = ui::field(menu, placeholder, pos, size, mod->getSavedValue<std::string>(key), allowed, this);
        input->setLabelPlaceholderColor(ccc3(163, 135, 121));
        input->setMaxLabelWidth(maxWidth);
        input->setScale(0.75f);
        return input;
    };
    constexpr auto anything = " 0123456789abcdefghijklmnopqrstuvwxyz-_:;.\"\\/[](){}+=<>|!*&'%@";

    name("Extra Args:", { -105, 88 }, true);
    ui::cornerBox(menu, { -28, 97 }, { 392, 55 }, 0.355f, usingApi ? 40 : 75);
    argsInput = field("args", { 25, 86 }, { 120, 20 }, 170, "render_args", anything);

    name("Audio Args:", { -105, 55 }, true);
    ui::cornerBox(menu, { -31, 65 }, { 401, 55 }, 0.355f, usingApi ? 40 : 75);
    audioArgsInput = field("audio args", { 18, 53 }, { 180, 20 }, 165, "render_audio_args", anything);

    name("Video Args:", { -105, 24 });
    ui::cornerBox(menu, { -29, 34 }, { 395, 55 }, 0.355f);
    videoArgsInput = field("video args", { 19, 22 }, { 180, 20 }, 165, "render_video_args", anything);

    name("Render after completion:", { -105, -5 });
    ui::cornerBox(menu, { 49, 4 }, { 82, 55 }, 0.375f);
    secondsInput = field("sec", { 50, -8 }, { 120, 20 }, 90, "render_seconds_after", "0123456789.");
    secondsInput->setMaxLabelLength(2);
    ui::leftLabel(menu, "s", { 84, -5 }, 0.825f, 255, "chatFont.fnt");

    auto toggle = [&](CCPoint pos, char const* key, bool exeOnly = false) {
        bool off = exeOnly && usingApi;
        auto* item = ui::toggle(menu, pos, 0.555f, this, menu_selector(RecordLayer::toggleSetting), !off && mod->getSavedValue<bool>(key), key);
        if (off) {
            item->setCascadeOpacityEnabled(true);
            item->setEnabled(false);
            item->setOpacity(100);
        }
        return item;
    };

    name("Legacy Audio:", { -105, -32 }, true);
    onlySongToggle = toggle({ 0, -32 }, "render_only_song", true);
    name("Record Audio:", { -105, -58 });
    recordAudioToggle = toggle({ 0, -58 }, "render_record_audio");
    name("Hide Endscreen:", { -105, -83 });
    toggle({ 0, -83 }, "render_hide_endscreen");
    name("Hide Level Complete:", { -105, -108 }, false, 0.25f);
    toggle({ 0, -108 }, "render_hide_levelcomplete");

    auto text = [&](CCPoint pos, float width, float scale, char const* key, char const* allowed, char const* placeholder, char const* font) {
        auto* input = numberInput(menu, pos, width, scale, mod->getSavedValue<std::string>(key), allowed, 0, [this] { textChanged(nullptr); }, placeholder, font);
        if (usingApi) {
            input->setEnabled(false);
            compat::inputLabel(input)->setOpacity(100);
            input->getBGSprite()->setOpacity(40);
        }
        return input;
    };

    name("Fade In:", { 25, -32 }, true);
    fadeInInput = text({ 100, -32 }, 50, 0.5f, "render_fade_in_time", "0123456789.", "s", "bigFont.fnt");
    toggle({ 130, -32 }, "render_fade_in", true);
    name("Fade Out:", { 25, -58 }, true);
    fadeOutInput = text({ 100, -58 }, 50, 0.5f, "render_fade_out_time", "0123456789.", "s", "bigFont.fnt");
    toggle({ 130, -58 }, "render_fade_out", true);
    name("File Extension:", { 110, -5 }, true, 0.3f);
    extensionInput = text({ 209, -5 }, 46, 0.8f, "render_file_extension", "abcdefghijklmnopqrstuvwxyz0123456789.", "", "chatFont.fnt");

    auto slider = [&](char const* title, float y, char const* key) {
        ui::label(menu, title, { 188, y }, 0.475f, 255, "goldFont.fnt");
        auto* item = Slider::create(this, menu_selector(RenderSettingsLayer::onSlider), 1.f);
        item->setPosition({ 188, y - 18 });
        item->setAnchorPoint({ 0.f, 0.f });
        item->setScale(0.545f);
        item->setValue(mod->getSavedValue<double>(key));
        menu->addChild(item);
        return item;
    };
    sfxSlider = slider("SFX Volume", 42, "render_sfx_volume");
    musicSlider = slider("Music Volume", 87, "render_music_volume");

    ui::textButton(menu, "Ok", { 67, -100 }, 0.875f, this, menu_selector(RenderSettingsLayer::close));
    ui::textButton(menu, "Restore Defaults", { 211, -123 }, 0.375f, this, menu_selector(RenderSettingsLayer::onDefaults));
    ui::frameButton(menu, "GJ_infoIcon_001.png", { 13, -22 }, 0.33f, this, menu_selector(RenderSettingsLayer::showInfoPopup))->setTag(1);
    ui::frameButton(menu, "GJ_infoIcon_001.png", { 13, -48 }, 0.33f, this, menu_selector(RenderSettingsLayer::showInfoPopup))->setTag(0);

    if (usingApi) {
        for (auto* input : { argsInput, audioArgsInput }) {
            input->m_textLabel->setOpacity(100);
            input->setID("disabled-input"_spr);
        }
    }

    return true;
}

void RenderSettingsLayer::onSlider(CCObject*) {
    Mod::get()->setSavedValue("render_sfx_volume", sfxSlider->getValue());
    Mod::get()->setSavedValue("render_music_volume", musicSlider->getValue());
}

void RenderSettingsLayer::showInfoPopup(CCObject* obj) {
    int tag = static_cast<CCNode*>(obj)->getTag();
    std::string title = tag ? "Legacy Audio" : "Record Audio";
    std::string msg = tag ? "Adds only the original level song to the video, ignoring all song and SFX triggers." : "Records the game's audio in another attempt and adds it to the video. This ensures all song and SFX triggers are captured.";
    FLAlertLayer::create(
        title.c_str(),
        msg.c_str(),
        "Ok"
    )->show();
};