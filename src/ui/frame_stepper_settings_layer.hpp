#pragma once

#include "../includes.hpp"
#include "../hacks/frame_stepper.hpp"

class FrameStepperSettingsLayer : public geode::Popup, public compat::InputOwner {

public:

	STATIC_CREATE(FrameStepperSettingsLayer, 260, 220)

	void open(CCObject*) {
		create()->show();
	}

private:

	TextInput* delayInput = nullptr;
	TextInput* speedInput = nullptr;
	TextInput* stepInput = nullptr;
	CCMenuItemToggler* labelToggle = nullptr;
	CCMenuItemToggler* buttonsToggle = nullptr;

	void addLabel(const char* text, float x, float y, float scale = 0.35f, int opacity = 255) {
		CCLabelBMFont* lbl = CCLabelBMFont::create(text, "bigFont.fnt");
		lbl->setPosition({x, y});
		lbl->setScale(scale);
		lbl->setOpacity(opacity);
		m_mainLayer->addChild(lbl);
	}

	TextInput* addInput(float x, float y, int maxChars, int64_t value) {
		TextInput* input = TextInput::create(60.f, "0");
		input->setPosition({x, y});
		input->setScale(0.65f);
		compat::setInputFilter(input, "0123456789");
		compat::setInputMaxChars(input, maxChars);
		input->setString(std::to_string(value).c_str());
		m_mainLayer->addChild(input);
		return input;
	}

	CCMenuItemToggler* addToggle(float x, float y, SEL_MenuHandler callback, bool value) {
		CCMenuItemToggler* toggle = CCMenuItemToggler::create(
			CCSprite::createWithSpriteFrameName("GJ_checkOff_001.png"),
			CCSprite::createWithSpriteFrameName("GJ_checkOn_001.png"),
			this, callback
		);
		toggle->setPosition({x, y});
		toggle->setScale(0.5f);
		toggle->toggle(value);
		m_buttonMenu->addChild(toggle);
		return toggle;
	}

	bool setup() {
		setTitle("Frame Stepper");
		Utils::setBackgroundColor(m_bgSprite);

		auto* mod = Mod::get();
		float left = 68.f;
		float center = m_size.width / 2.f;
		float right = m_size.width - 68.f;

		addLabel("Hold Delay", left, 170);
		addLabel("milliseconds", left, 130, 0.22f, 120);
		delayInput = addInput(left, 150, 4, mod->getSettingValue<int64_t>("frame_stepper_hold_delay"));
		compat::onInputChanged(this, delayInput, [this](std::string const&) { store(delayInput, "frame_stepper_hold_delay", 50, 2000); });

		addLabel("Hold Speed", right, 170);
		addLabel("steps per second", right, 130, 0.22f, 120);
		speedInput = addInput(right, 150, 3, mod->getSettingValue<int64_t>("frame_stepper_speed"));
		compat::onInputChanged(this, speedInput, [this](std::string const&) { store(speedInput, "frame_stepper_speed", 1, 240); });

		float cols[3] = { 52.f, center, m_size.width - 52.f };

		addLabel("Steps per Press", cols[0], 104, 0.28f);
		stepInput = addInput(cols[0], 82, 2, FrameStepper::stepSize());
		compat::onInputChanged(this, stepInput, [this](std::string const&) {
			int value = geode::utils::numFromString<int>(stepInput->getString()).unwrapOr(0);
			if (value >= 1 && value <= FrameStepper::maxStepSize) Mod::get()->setSavedValue("frame_stepper_step_size", value);
		});

		addLabel("Show Label", cols[1], 104, 0.28f);
		labelToggle = addToggle(cols[1], 82, menu_selector(FrameStepperSettingsLayer::onLabel), FrameStepper::showLabel());

		addLabel("Screen Buttons", cols[2], 104, 0.28f);
		buttonsToggle = addToggle(cols[2], 82, menu_selector(FrameStepperSettingsLayer::onButtons), FrameStepper::showButtons());

		ButtonSprite* keysSpr = ButtonSprite::create("Keybinds");
		keysSpr->setScale(0.45f);
		CCMenuItemSpriteExtra* btn = CCMenuItemSpriteExtra::create(keysSpr, this, menu_selector(FrameStepperSettingsLayer::onKeybinds));
		btn->setPosition({center, 54});
		m_buttonMenu->addChild(btn);

		ButtonSprite* okSpr = ButtonSprite::create("Ok");
		okSpr->setScale(0.73f);
		btn = CCMenuItemSpriteExtra::create(okSpr, this, menu_selector(FrameStepperSettingsLayer::onClose));
		btn->setPosition({center, 23});
		m_buttonMenu->addChild(btn);

		ButtonSprite* restoreSpr = ButtonSprite::create("Restore");
		restoreSpr->setScale(0.3f);
		btn = CCMenuItemSpriteExtra::create(restoreSpr, this, menu_selector(FrameStepperSettingsLayer::onRestore));
		btn->setPosition({m_size.width - 27, 14});
		m_buttonMenu->addChild(btn);

		return true;
	}

	// A value that is out of range (half typed, say) is left alone.
	void store(TextInput* input, const char* key, int64_t min, int64_t max) {
		int64_t value = geode::utils::numFromString<int64_t>(input->getString()).unwrapOr(-1);
		if (value >= min && value <= max) Mod::get()->setSettingValue<int64_t>(key, value);
	}

	void onLabel(CCObject* obj) {
		Mod::get()->setSavedValue("frame_stepper_label", !static_cast<CCMenuItemToggler*>(obj)->isToggled());
	}

	void onButtons(CCObject* obj) {
		Mod::get()->setSavedValue("frame_stepper_buttons", !static_cast<CCMenuItemToggler*>(obj)->isToggled());
	}

	void onKeybinds(CCObject*) {
		geode::openKeybindsPopup(std::nullopt, Mod::get());
	}

	void onRestore(CCObject*) {
		auto* mod = Mod::get();
		mod->setSettingValue<int64_t>("frame_stepper_hold_delay", 300);
		mod->setSettingValue<int64_t>("frame_stepper_speed", 15);
		mod->setSavedValue("frame_stepper_step_size", 1);
		mod->setSavedValue("frame_stepper_label", true);
		mod->setSavedValue("frame_stepper_buttons", FrameStepper::buttonsByDefault);

		delayInput->setString("300");
		speedInput->setString("15");
		stepInput->setString("1");
		labelToggle->toggle(true);
		buttonsToggle->toggle(FrameStepper::buttonsByDefault);
	}

};
