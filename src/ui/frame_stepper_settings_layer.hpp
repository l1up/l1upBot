#pragma once

#include "popup.hpp"
#include "../hacks/frame_stepper.hpp"

class FrameStepperSettingsLayer : public BotPopup {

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

	bool setup() {
		setTitle("Frame Stepper");
		Utils::setBackgroundColor(m_bgSprite);

		auto* mod = Mod::get();
		float left = 68.f;
		float center = m_size.width / 2.f;
		float right = m_size.width - 68.f;
		float cols[3] = { 52.f, center, m_size.width - 52.f };

		auto number = [&](float x, float y, int maxChars, int64_t value, std::function<void()> changed) {
			return numberInput(m_mainLayer, {x, y}, 60.f, 0.65f, std::to_string(value), "0123456789", maxChars, std::move(changed));
		};

		ui::label(m_mainLayer, "Hold Delay", {left, 170}, 0.35f);
		ui::label(m_mainLayer, "milliseconds", {left, 130}, 0.22f, 120);
		delayInput = number(left, 150, 4, mod->getSettingValue<int64_t>("frame_stepper_hold_delay"),
			[this] { store(delayInput, "frame_stepper_hold_delay", 50, 2000); });

		ui::label(m_mainLayer, "Hold Speed", {right, 170}, 0.35f);
		ui::label(m_mainLayer, "steps per second", {right, 130}, 0.22f, 120);
		speedInput = number(right, 150, 3, mod->getSettingValue<int64_t>("frame_stepper_speed"),
			[this] { store(speedInput, "frame_stepper_speed", 1, 240); });

		ui::label(m_mainLayer, "Steps per Press", {cols[0], 104}, 0.28f);
		stepInput = number(cols[0], 82, 2, FrameStepper::stepSize(), [this] {
			int value = geode::utils::numFromString<int>(stepInput->getString()).unwrapOr(0);
			if (value >= 1 && value <= FrameStepper::maxStepSize) Mod::get()->setSavedValue("frame_stepper_step_size", value);
		});

		ui::label(m_mainLayer, "Show Label", {cols[1], 104}, 0.28f);
		labelToggle = ui::toggle(m_buttonMenu, {cols[1], 82}, 0.5f, this, menu_selector(FrameStepperSettingsLayer::onLabel), FrameStepper::showLabel());

		ui::label(m_mainLayer, "Screen Buttons", {cols[2], 104}, 0.28f);
		buttonsToggle = ui::toggle(m_buttonMenu, {cols[2], 82}, 0.5f, this, menu_selector(FrameStepperSettingsLayer::onButtons), FrameStepper::showButtons());

		ui::textButton(m_buttonMenu, "Keybinds", {center, 54}, 0.45f, this, menu_selector(FrameStepperSettingsLayer::onKeybinds));
		ui::textButton(m_buttonMenu, "Ok", {center, 23}, 0.73f, this, menu_selector(FrameStepperSettingsLayer::onClose));
		ui::textButton(m_buttonMenu, "Restore", {m_size.width - 27, 14}, 0.3f, this, menu_selector(FrameStepperSettingsLayer::onRestore));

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
