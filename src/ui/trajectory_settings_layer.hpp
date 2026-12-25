#include "../includes.hpp"
#include "../hacks/show_trajectory.hpp"

class TrajectorySettingsLayer : public geode::Popup, public compat::InputOwner {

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
	
	void addLabel(const char* text, float x, float y) {
		CCLabelBMFont* lbl = CCLabelBMFont::create(text, "bigFont.fnt");
		lbl->setPosition({x, y});
		lbl->setScale(0.35f);
		m_mainLayer->addChild(lbl);
	}

	CCMenuItemToggler* addToggle(float x, float y, SEL_MenuHandler callback, bool value) {
		CCSprite* spriteOn = CCSprite::createWithSpriteFrameName("GJ_checkOn_001.png");
		CCSprite* spriteOff = CCSprite::createWithSpriteFrameName("GJ_checkOff_001.png");

		CCMenuItemToggler* toggle = CCMenuItemToggler::create(spriteOff, spriteOn, this, callback);
		toggle->setPosition({x, y});
		toggle->setScale(0.5f);
		toggle->toggle(value);
		m_buttonMenu->addChild(toggle);
		return toggle;
	}

	bool setup() {
		setTitle("Show Trajectory");

		Utils::setBackgroundColor(m_bgSprite);

		float left = 68.f;
		float right = m_size.width - 68.f;

		// Colors
		addLabel("Primary Color", left, 260);
		addLabel("Secondary Color", right, 260);

		color1 = ColorChannelSprite::create();
		color1->setColor(ShowTrajectory::ccc3BFromccc4F(ShowTrajectory::get().color1));
		color1->setScale(0.5f);

		CCMenuItemSpriteExtra* colorButton = CCMenuItemSpriteExtra::create(
			color1,
			this,
			menu_selector(TrajectorySettingsLayer::openColorPicker)
		);
		colorButton->setPosition({left, 243});
		colorButton->setTag(1);
		m_buttonMenu->addChild(colorButton);

		color2 = ColorChannelSprite::create();
		color2->setColor(ShowTrajectory::ccc3BFromccc4F(ShowTrajectory::get().color2));
		color2->setScale(0.5f);

		colorButton = CCMenuItemSpriteExtra::create(
			color2,
			this,
			menu_selector(TrajectorySettingsLayer::openColorPicker)
		);
		colorButton->setPosition({right, 243});
		m_buttonMenu->addChild(colorButton);

		// Length / both sides
		addLabel("Trajectory Length", left, 211);

		input = TextInput::create(50.f, "0");
		input->setPosition({left, 190});
		input->setScale(0.65f);
		compat::setInputFilter(input, "0123456789");
		compat::onInputChanged(this, input, [this](std::string const&) { onTextChanged(); });
		input->setString(Mod::get()->getSavedValue<std::string>("trajectory_length").c_str());
		m_mainLayer->addChild(input);

		addLabel("Both Sides (Plat.)", right, 211);
		addToggle(right, 190, menu_selector(TrajectorySettingsLayer::onToggle), Mod::get()->getSavedValue<bool>("macro_trajectory_both_sides"));

		// Which players get a line
		addLabel("Player 1", left, 162);
		addLabel("Player 2", right, 162);

		// What the simulation reacts to
		float cols[3] = { 52.f, m_size.width / 2.f, m_size.width - 52.f };
		for (int i = 2; i < 5; i++)
			addLabel(flags[i].label, cols[i - 2], 113);

		// How hazards are checked, and the developer log
		addLabel("Game Hazards", left, 64);
		addLabel("Debug Log", right, 64);

		auto& t = ShowTrajectory::get();
		for (int i = 0; i < flagCount; i++) {
			float x = i == 0 ? left : i == 1 ? right : i < 5 ? cols[i - 2] : (i == 5 ? left : right);
			float y = i < 2 ? 142 : i < 5 ? 94 : 45;

			flagToggles[i] = addToggle(x, y, menu_selector(TrajectorySettingsLayer::onFlag), t.*(flags[i].member));
			flagToggles[i]->setTag(i);
		}

		ButtonSprite* btnSpr = ButtonSprite::create("Ok");
		btnSpr->setScale(0.73f);
		CCMenuItemSpriteExtra* btn = CCMenuItemSpriteExtra::create(btnSpr, this, menu_selector(TrajectorySettingsLayer::onClose));
		btn->setPosition({m_size.width / 2, 23});
		m_buttonMenu->addChild(btn);

		btnSpr = ButtonSprite::create("Restore");
		btnSpr->setScale(0.3f);
		btn = CCMenuItemSpriteExtra::create(btnSpr, this, menu_selector(TrajectorySettingsLayer::onRestore));
		btn->setPosition({m_size.width - 27, 14});
		m_buttonMenu->addChild(btn);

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

		if (length > 2560 || length < 1 || str.empty()) 
			return input->setString(Mod::get()->getSavedValue<std::string>("trajectory_length").c_str());

		ShowTrajectory::get().length = length;
		Mod::get()->setSavedValue("trajectory_length", str);
	}

};
