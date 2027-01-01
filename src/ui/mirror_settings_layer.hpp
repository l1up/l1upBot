#pragma once

#include "popup.hpp"
#include "record_layer.hpp"

class MirrorSettingsLayer : public BotPopup {

public:

	STATIC_CREATE(MirrorSettingsLayer, 200, 146)

	void open(CCObject*) {
		create()->show();
	}

private:

	bool setup() {
		setTitle("Input Mirror");
		centerContent();
		Utils::setBackgroundColor(m_bgSprite);

		CCMenu* menu = CCMenu::create();
		m_mainLayer->addChild(menu);

		ui::label(menu, "Inverted", {17, 0}, 0.5f);
		ui::toggle(menu, {-47, 0}, 0.875f, this, menu_selector(RecordLayer::toggleSetting),
			Mod::get()->getSavedValue<bool>("p2_input_mirror_inverted"), "p2_input_mirror_inverted");

		return true;
	}

};
