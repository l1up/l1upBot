#pragma once

#include "popup.hpp"

class AutoSaveLayer : public BotPopup {

public:

	STATIC_CREATE(AutoSaveLayer, 250, 190)

	void open(CCObject*) {
		create()->show();
	}

private:

	TextInput* intervalInput = nullptr;
	CCLabelBMFont* intervalLbl = nullptr;
	CCLabelBMFont* minutesLbl = nullptr;

	bool setup() {
		setTitle("AutoSave");
		m_title->setScale(0.575f);
		m_title->setPositionY(171);

		struct { const char* name; const char* key; float y; } const options[] = {
			{ "Per Interval", "autosave_interval_enabled", 130 },
			{ "Per Checkpoint", "autosave_checkpoint_enabled", 94 },
			{ "On Level End", "autosave_levelend_enabled", 57 }
		};

		for (auto const& option : options) {
			ui::leftLabel(m_mainLayer, option.name, {56, option.y}, 0.32f);
			ui::toggle(m_buttonMenu, {35, option.y}, 0.6f, this, menu_selector(AutoSaveLayer::onToggle), Mod::get()->getSavedValue<bool>(option.key), option.key);
		}

		intervalLbl = ui::label(m_mainLayer, "Interval", {169, 150}, 0.325f);
		minutesLbl = ui::leftLabel(m_mainLayer, "mins", {188, 130}, 0.22f);
		intervalInput = numberInput(m_mainLayer, {169, 130}, 50, 0.675f, Mod::get()->getSavedValue<std::string>("autosave_interval"),
			"0123456789.", 4, [this] { onTextChanged(); });

		ui::textButton(m_buttonMenu, "Ok", {m_size.width / 2, 24}, 0.7f, this, menu_selector(AutoSaveLayer::onClose));

		onTextChanged();
		updateInputs();

		return true;
	}

	void onTextChanged() {
		std::string str = intervalInput->getString();
		Global::get().autosaveInterval = static_cast<int>(geode::utils::numFromString<float>(str).unwrapOr(0.f) * 60);
		Mod::get()->setSavedValue("autosave_interval", str);
	}

	void onToggle(CCObject* obj) {
		auto* toggle = static_cast<CCMenuItemToggler*>(obj);
		Mod::get()->setSavedValue(toggle->getID(), !toggle->isToggled());
		updateInputs();
	}

	void updateInputs() {
		bool on = Mod::get()->getSavedValue<bool>("autosave_interval_enabled");
		Global::get().autosaveIntervalEnabled = on;

		intervalLbl->setOpacity(on ? 255 : 100);
		minutesLbl->setOpacity(on ? 255 : 100);
		intervalInput->getBGSprite()->setOpacity(on ? 90 : 30);
		Utils::setInputActive(intervalInput, on);
	}

};
