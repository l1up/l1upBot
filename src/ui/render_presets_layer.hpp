#pragma once

#include "popup.hpp"
#include "record_layer.hpp"

class RenderPresetsLayer : public BotPopup {

public:

	STATIC_CREATE(RenderPresetsLayer, 243, 231)

private:

    // What a slot remembers: its name in the slot and the option it belongs to.
    struct Option { char const* name; char const* key; };
    static constexpr Option texts[] = {
        { "width", "render_width2" }, { "height", "render_height" }, { "bitrate", "render_bitrate" }, { "fps", "render_fps" },
        { "codec", "render_codec" }, { "args", "render_args" }, { "video_args", "render_video_args" }, { "audio_args", "render_audio_args" },
        { "seconds_after", "render_seconds_after" }, { "fade_in_time", "render_fade_in_time" }, { "fade_out_time", "render_fade_out_time" },
        { "file_extension", "render_file_extension" }
    };
    static constexpr Option flags[] = {
        { "only_song", "render_only_song" }, { "record_audio", "render_record_audio" }, { "hide_endscreen", "render_hide_endscreen" },
        { "hide_levelcomplete", "render_hide_levelcomplete" }, { "fade_in", "render_fade_in" }, { "fade_out", "render_fade_out" }
    };
    static constexpr Option volumes[] = { { "sfx_volume", "render_sfx_volume" }, { "music_volume", "render_music_volume" } };

    bool setup() {
        setTitle("Render Presets");
        ui::box(m_mainLayer, { m_size.width / 2, 116.5f }, { 213, 151 });

        for (int i = 0; i < 5; i++) {
            float height = 170.f - 26.5f * i;
            std::string id = fmt::format("render_slot_{}", i + 1);
            bool used = Mod::get()->hasSavedValue(id);
            auto json = used ? Mod::get()->getSavedValue<matjson::Value>(id) : matjson::Value();

            ui::label(m_mainLayer, fmt::format("Slot {}", i + 1), { 63, height + 5.f }, 0.425f);
            ui::label(m_mainLayer, used ? json["width"].asString().unwrapOrDefault() + " x " + json["height"].asString().unwrapOrDefault() : "N/A",
                { 63, height - 6.f }, 0.4f, 105, "chatFont.fnt");

            ButtonSprite* spr = ButtonSprite::create("Load");
            auto* load = ui::button(m_buttonMenu, spr, { 123, height }, 0.6f, this, menu_selector(RenderPresetsLayer::onLoad));
            load->setID(id.c_str());
            load->setEnabled(used);
            if (!used) {
                spr->getChildByType<CCScale9Sprite>(0)->setOpacity(120);
                spr->getChildByType<CCLabelBMFont>(0)->setOpacity(120);
            }

            ui::textButton(m_buttonMenu, "Save", { 183, height }, 0.6f, this, menu_selector(RenderPresetsLayer::onSave))->setID(id.c_str());
        }

        ui::textButton(m_buttonMenu, "OK", { m_size.width / 2, 22 }, 0.75f, this, menu_selector(RenderPresetsLayer::onClose));
        ui::folderButton(m_buttonMenu, { 18, 18 }, 0.525f, this, menu_selector(RenderPresetsLayer::openRendersFolder));

        return true;
    }

    void update() {
        onClose(nullptr);

        Loader::get()->queueInMainThread([] {
            CCScene* scene = CCDirector::sharedDirector()->getRunningScene();
            if (RecordLayer* layer = scene->getChildByType<RecordLayer>(0))
                layer->onClose(nullptr);
            RecordLayer::openMenu(true);
            
            Loader::get()->queueInMainThread([] {
                RenderPresetsLayer* layer = RenderPresetsLayer::create();
                layer->m_noElasticity = true;
                layer->show();
            });
        });
    }

    void openRendersFolder(CCObject*) {
        std::filesystem::path path = Utils::getPathSetting("render_folder");

        // Nothing happens to it if it's there already.
        if (geode::utils::file::createDirectoryAll(Utils::fromStd(path)).isOk())
            file::openFolder(Utils::fromStd(path));
        else
            FLAlertLayer::create("Error", "There was an error getting the folder. ID: 4", "Ok")->show();
    }

    void onLoad(CCObject* obj) {
        std::string id = static_cast<CCNode*>(obj)->getID();

        Mod* m = Mod::get();
        if (!m->hasSavedValue(id)) return;

        matjson::Value json = m->getSavedValue<matjson::Value>(id);

        for (auto [name, key] : texts) {
            auto text = json[name].asString();
            // Slots saved by older versions have these empty, or not at all.
            bool canBeEmpty = std::string_view(name) != "seconds_after" && std::string_view(name) != "file_extension";
            if (text && (canBeEmpty || !text.unwrap().empty())) m->setSavedValue(key, text.unwrap());
        }
        for (auto [name, key] : flags) m->setSavedValue(key, json[name].asBool().unwrapOrDefault());
        for (auto [name, key] : volumes) m->setSavedValue(key, json[name].asDouble().unwrapOrDefault());

        update();
    }

    void onSave(CCObject* obj) {
        std::string id = static_cast<CCNode*>(obj)->getID();
        Mod* m = Mod::get();
        matjson::Value json;

        for (auto [name, key] : texts) json[name] = m->getSavedValue<std::string>(key);
        for (auto [name, key] : flags) json[name] = m->getSavedValue<bool>(key);
        for (auto [name, key] : volumes) json[name] = m->getSavedValue<double>(key);

        m->setSavedValue(id, json);
        update();
    }
};