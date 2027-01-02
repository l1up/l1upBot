#pragma once

#include "popup.hpp"

// Chooses what makes the video: the chip for it on the graphics card, or the processor.
class GraphicsCardLayer : public BotPopup {

	struct Card {
		char const* name;
		char const* codec;
	};

	static constexpr Card cards[] = {
		{ "NVIDIA", "h264_nvenc" }, { "AMD", "h264_amf" }, { "Intel", "h264_qsv" }, { "None", "libx264" }
	};

	std::function<void()> changed;

public:

	STATIC_CREATE(GraphicsCardLayer, 260, 180)

	static void open(std::function<void()> changed) {
		auto* layer = create();
		layer->changed = std::move(changed);
		layer->show();
	}

	// A codec that isn't one of these, from an older version or a preset, keeps its name.
	static std::string name(std::string const& codec) {
		for (auto const& card : cards)
			if (codec == card.codec) return card.name;
		return codec.empty() ? "None" : codec;
	}

private:

	bool setup() {
		setTitle("Graphics Card");
		centerContent();
		Utils::setBackgroundColor(m_bgSprite);

		CCMenu* menu = CCMenu::create();
		m_mainLayer->addChild(menu);

		ui::label(menu, "Renders are faster with your graphics card.", { 0, 44 }, 0.6f, 255, "chatFont.fnt");

		std::string current = name(Mod::get()->getSavedValue<std::string>("render_codec"));
		for (int i = 0; i < 4; i++) {
			bool chosen = current == cards[i].name;
			auto* image = ButtonSprite::create(cards[i].name, 90, true, "bigFont.fnt", chosen ? "GJ_button_02.png" : "GJ_button_01.png", 30.f, 0.6f);
			ui::button(menu, image, { i % 2 ? 56.f : -56.f, i < 2 ? 14.f : -22.f }, 0.9f, this, menu_selector(GraphicsCardLayer::onCard))->setTag(i);
		}

		ui::label(menu, "Not sure, or the render fails? Choose None.", { 0, -58 }, 0.6f, 150, "chatFont.fnt");

		return true;
	}

	void onCard(CCObject* button) {
		Mod::get()->setSavedValue("render_codec", std::string(cards[button->getTag()].codec));
		if (changed) changed();
		onClose(nullptr);
	}

};
