#pragma once
#include "popup.hpp"
#include <Geode/ui/MDTextArea.hpp>

class MacroInfoLayer : public geode::Popup {

public:

    static MacroInfoLayer* create() {
        MacroInfoLayer* ret = new MacroInfoLayer();
        if (ret->geode::Popup::init(417, 268, Utils::getTexture().c_str()) && ret->setup()) {
            ret->m_noElasticity = true;
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

private:

    bool setup() {
        setTitle("Current Macro");
        Utils::setBackgroundColor(m_bgSprite);
        auto& g = Global::get();

        int playerInputs[2][3][2] = { { { 0, 0 }, { 0, 0 }, { 0, 0 } }, { { 0, 0 }, { 0, 0 }, { 0, 0 } } };

        // [player][button][0: holds, 1: releases]
        bool twoPlayers = Macro::usesTwoPlayers(g.macro.inputs);

        for (const auto& input : g.macro.inputs)
            if (input.button >= 1 && input.button <= 3)
                playerInputs[Macro::isPlayerTwo(input, twoPlayers)][input.button - 1][!input.down]++;

        ui::cornerBox(m_mainLayer, { 29, 225 }, { 162, 202 });
        ui::cornerBox(m_mainLayer, { 226, 225 }, { 162, 202 });

        ui::label(m_mainLayer, "General Info", { 108, 211 }, 0.55f, 255, "goldFont.fnt");
        ui::label(m_mainLayer, "Inputs Info", { 308, 211 }, 0.55f, 255, "goldFont.fnt");

        auto line = [&](float x, float y) { ui::label(m_mainLayer, "____________________________", { x, y }, 0.55f, 136, "chatFont.fnt"); };

        ui::label(m_mainLayer, g.macro.author, { 108, 184 }, 0.7f, 255, "chatFont.fnt");
        line(108, 177);
        ui::label(m_mainLayer, "Author", { 108, 166 }, 0.5f, 137, "chatFont.fnt");

        MDTextArea* desc = MDTextArea::create((g.macro.description == "" ? "N/A" : g.macro.description).c_str(), { 140, 30 });
        desc->setPosition({ 108, 141 });
        m_mainLayer->addChild(desc);

        ui::label(m_mainLayer, "Description", { 108, 118 }, 0.5f, 137, "chatFont.fnt");

        // `width`: what the value has room for, 0 if it's always short.
        auto info = [&](char const* name, std::string const& value, float x, float y, float width) {
            ui::leftLabel(m_mainLayer, name, { 36, y }, 0.475f, 255, "chatFont.fnt");
            auto* lbl = ui::leftLabel(m_mainLayer, value, { x, y }, 0.475f, 150, "chatFont.fnt");
            if (width > 0.f) {
                lbl->limitLabelWidth(width, 0.475f, 0.01f);
                lbl->updateLabel();
            }
        };

        auto& level = g.macro.levelInfo;
        info("Framerate:", std::to_string(g.macro.framerate), 76, 100, 221);
        info("Duration:", g.macro.inputs.empty() ? "0s" : std::to_string(g.macro.inputs.back().frame / g.macro.framerate) + "s", 70.6f, 89, 231);
        info("Game version:", g.macro.gameVersion != 0 ? Utils::getSimplifiedString(fmt::format("{:.4f}", g.macro.gameVersion)) : "N/A", 88, 78, 198);
        info("Seed:", g.macro.seeded ? std::to_string(g.macro.seedValue) : g.macro.seed != 0 ? std::to_string(g.macro.seed) : "N/A", 58, 67, 257);
        info("Used LDM:", g.macro.ldm ? "true" : "false", 75.5f, 56, 0);
        info("Level:", fmt::format("{} ({})", level.name != "" ? level.name : "N/A", level.id != 0 ? std::to_string(level.id) : ""), 59.3f, 45, 257);
        info("Bot:", g.macro.botInfo.name + " " + g.macro.botInfo.version, 52.3f, 34, 271);

        ui::leftLabel(m_mainLayer, "Total actions:", { 233, 189 }, 0.55f, 255, "chatFont.fnt");
        ui::leftLabel(m_mainLayer, std::to_string(g.macro.inputs.size()), { 286, 189 }, 0.55f, 150, "chatFont.fnt");
        line(308, 177);

        for (int player = 0; player < 2; player++) {
            float top = player == 0 ? 163.f : 87.f;
            ui::label(m_mainLayer, fmt::format("P{} Holds / Releases", player + 1), { 308, top }, 0.55f, 255, "chatFont.fnt");
            line(308, top - 7);

            struct { char const* name; float x; } const buttons[3] = { { "Click:", 258.5f }, { "Left:", 256.f }, { "Right:", 260.f } };
            for (int b = 0; b < 3; b++) {
                float y = top - 25 - 13 * b;
                auto* count = playerInputs[player][b];
                ui::leftLabel(m_mainLayer, buttons[b].name, { 233, y }, 0.55f, 255, "chatFont.fnt");
                ui::leftLabel(m_mainLayer, fmt::format("{} / {}", count[0], count[1]), { buttons[b].x, y }, 0.55f, 150, "chatFont.fnt");
            }

            if (player == 0) line(308, 101);
        }

        return true;
    }

};