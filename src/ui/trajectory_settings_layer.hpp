#pragma once

#include "popup.hpp"
#include "../hacks/show_trajectory.hpp"

class TrajectorySettingsLayer : public BotPopup {

public:

	STATIC_CREATE(TrajectorySettingsLayer, 260, 310)
	
	void open(CCObject*) {
		create()->show();
	}

private:

	// One checkbox per simulated thing. The tag of a toggler is its index here.
	struct Flag {
		const char* label;
		const char* key;
		bool ShowTrajectory::* member;
		bool defaultValue;
	};

	static constexpr int flagCount = 7;

	static constexpr Flag flags[flagCount] = {
		{ "Player 1", "trajectory_player1", &ShowTrajectory::player1Enabled, true },
		{ "Player 2", "trajectory_player2", &ShowTrajectory::player2Enabled, true },
		{ "Pads", "trajectory_pads", &ShowTrajectory::simPads, true },
		{ "Orbs", "trajectory_orbs", &ShowTrajectory::simOrbs, true },
		{ "Portals", "trajectory_portals", &ShowTrajectory::simPortals, true },
		{ "Game Hazards", "trajectory_game_hazards", &ShowTrajectory::gameHazards, true },
		{ "Debug Log", "trajectory_debug_log", &ShowTrajectory::debugLog, false }
	};

	ColorChannelSprite* color1 = nullptr;
	ColorChannelSprite* color2 = nullptr;

	TextInput* input = nullptr;

	CCMenuItemToggler* flagToggles[flagCount] = {};

	ColorChannelSprite* addColor(float x, cocos2d::ccColor4F color, int tag) {
		auto* sprite = ColorChannelSprite::create();
		sprite->setColor(ShowTrajectory::ccc3BFromccc4F(color));
		ui::button(m_buttonMenu, sprite, {x, 243}, 0.5f, this, menu_selector(TrajectorySettingsLayer::openColorPicker))->setTag(tag);
		return sprite;
	}

	bool setup() {
		setTitle("Show Trajectory");
		Utils::setBackgroundColor(m_bgSprite);

		auto& t = ShowTrajectory::get();
		float left = 68.f;
		float center = m_size.width / 2.f;
		float right = m_size.width - 68.f;

		ui::label(m_mainLayer, "Primary Color", {left, 260}, 0.35f);
		ui::label(m_mainLayer, "Secondary Color", {right, 260}, 0.35f);
		color1 = addColor(left, t.color1, 1);
		color2 = addColor(right, t.color2, 2);

		ui::label(m_mainLayer, "Trajectory Length", {left, 211}, 0.35f);
		input = numberInput(m_mainLayer, {left, 190}, 50.f, 0.65f, Mod::get()->getSavedValue<std::string>("trajectory_length"),
			"0123456789", 0, [this] { onTextChanged(); });

		ui::label(m_mainLayer, "Both Sides (Plat.)", {right, 211}, 0.35f);
		ui::toggle(m_buttonMenu, {right, 190}, 0.5f, this, menu_selector(TrajectorySettingsLayer::onToggle), Mod::get()->getSavedValue<bool>("macro_trajectory_both_sides"));

		// Which players get a line, what the simulation reacts to, how hazards are
		// checked and the developer log.
		CCPoint const places[flagCount] = { {left, 142}, {right, 142}, {52.f, 94}, {center, 94}, {m_size.width - 52.f, 94}, {left, 45}, {right, 45} };

		for (int i = 0; i < flagCount; i++) {
			ui::label(m_mainLayer, flags[i].label, {places[i].x, places[i].y + (i < 2 ? 20 : 19)}, 0.35f);
			flagToggles[i] = ui::toggle(m_buttonMenu, places[i], 0.5f, this, menu_selector(TrajectorySettingsLayer::onFlag), t.*(flags[i].member));
			flagToggles[i]->setTag(i);
		}

		ui::textButton(m_buttonMenu, "Ok", {center, 23}, 0.73f, this, menu_selector(TrajectorySettingsLayer::onClose));
		ui::textButton(m_buttonMenu, "Restore", {m_size.width - 27, 14}, 0.3f, this, menu_selector(TrajectorySettingsLayer::onRestore));

		return true;
	}

	void onToggle(CCObject* obj) {
		CCMenuItemToggler* toggle = static_cast<CCMenuItemToggler*>(obj);

		Mod::get()->setSavedValue("macro_trajectory_both_sides", !toggle->isToggled());
		Global::get().trajectoryBothSides = !toggle->isToggled();
	}

	void onFlag(CCObject* obj) {
		CCMenuItemToggler* toggle = static_cast<CCMenuItemToggler*>(obj);
		int index = toggle->getTag();
		if (index < 0 || index >= flagCount) return;

		bool value = !toggle->isToggled();
		ShowTrajectory::get().*(flags[index].member) = value;
		Mod::get()->setSavedValue(flags[index].key, value);
	}

	void onRestore(CCObject*) {
		color1->setColor(ccc3(74, 226, 85));
		color2->setColor(ccc3(130, 8, 8));
		input->setString("240");

		// Every player, object type and option back to its default.
		for (int i = 0; i < flagCount; i++) {
			flagToggles[i]->toggle(flags[i].defaultValue);
			ShowTrajectory::get().*(flags[i].member) = flags[i].defaultValue;
			Mod::get()->setSavedValue(flags[i].key, flags[i].defaultValue);
		}

		updateColor({});
		onTextChanged();
	}

	void openColorPicker(CCObject* obj) {
		ColorChannelSprite* color = static_cast<CCNode*>(obj)->getTag() == 1 ? color1 : color2;
		ColorPickPopup* popup = ColorPickPopup::create(color->getColor());
		popup->setColorTarget(color);
		popup->setCallback([this](cocos2d::ccColor4B const& color) { updateColor(color); });
		popup->show();
	}

	void updateColor(const cocos2d::ccColor4B&) {
		ShowTrajectory& t = ShowTrajectory::get();
		t.color1 = ccc4FFromccc3B(color1->getColor());
		t.color2 = ccc4FFromccc3B(color2->getColor());
		t.updateMergedColor();

		Mod::get()->setSavedValue("trajectory_color1", ShowTrajectory::ccc3BFromccc4F(t.color1));
		Mod::get()->setSavedValue("trajectory_color2", ShowTrajectory::ccc3BFromccc4F(t.color2));
	}

	void onTextChanged() {
		std::string str = input->getString();
		int length = geode::utils::numFromString<int>(str).unwrapOr(0);

		// Emptied to type a new one: the last length stays until there is one.
		if (length < 1) return;
		if (length > 2560)
			return input->setString(Mod::get()->getSavedValue<std::string>("trajectory_length"));

		ShowTrajectory::get().length = length;
		Mod::get()->setSavedValue("trajectory_length", str);
	}

};
