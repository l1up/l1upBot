#pragma once

#include <Geode/ui/GeodeUI.hpp>
#include "popup.hpp"

#include "load_macro_layer.hpp"
#include "render_settings_layer.hpp"
#include "save_macro_layer.hpp"
#include "macro_info_layer.hpp"

enum InputType {
	None,
	Settings,
	Seed,
	Tps,
	Speed,
	Accuracy,
	FrameOffset
};

struct RecordSetting {
	std::string name;
	std::string id;
	InputType input;
	float labelScale = 0.325f;
	cocos2d::SEL_MenuHandler callback = nullptr;
};

const float ySettingPositions[6]{
	76.5f, 47.5f, 18.5f, -11.5f, -40.5f, -69.5f
};

class RecordLayer : public BotPopup {
public:
	CCMenuItemToggler* recording = nullptr;
	CCMenuItemToggler* playing = nullptr;
	CCMenuItemToggler* trajectoryToggle = nullptr;
	CCMenuItemToggler* frameStepperToggle = nullptr;
	CCMenuItemToggler* renderToggle = nullptr;

	CCLabelBMFont* tpsLabel = nullptr;
	CCLabelBMFont* warningLabel = nullptr;
	CCLabelBMFont* versionLabel = nullptr;
	CCNode* versionStatus = nullptr;

	CCSprite* warningSprite = nullptr;

	CCTextInputNode* widthInput = nullptr;
	CCTextInputNode* heightInput = nullptr;
	CCTextInputNode* bitrateInput = nullptr;
	CCTextInputNode* fpsInput = nullptr;
	CCMenuItemSpriteExtra* cardButton = nullptr; // not on Android
	CCTextInputNode* seedInput = nullptr;
	CCTextInputNode* tpsInput = nullptr;
	CCTextInputNode* frameOffsetInput = nullptr;

	void onAccuracy(CCObject*);
	void onAccuracyInfo(CCObject*);
	void updateFrameOffsetWarning();
	CCTextInputNode* speedInput = nullptr;

	std::vector<CCNode*> nodes;
	std::vector<CCSprite*> dots;

	CCMenu* menu = nullptr;

	Mod* mod = nullptr;

	bool cursorWasHidden = false;

protected:

	bool setup();

	~RecordLayer() override {
		cocos2d::CCTouchDispatcher::get()->unregisterForcePrio(this);
		forget();
	}

	// A menu that was replaced goes away later than the new one comes.
	void forget() {
		auto& g = Global::get();
		if (g.layer == static_cast<geode::Popup*>(this)) g.layer = nullptr;
	}

public:

	STATIC_CREATE(RecordLayer, 455, 271)
	
	virtual void onClose(cocos2d::CCObject*) override;

	void textChanged(CCTextInputNode* node) override;

	static RecordLayer* openMenu(bool instant = false);

	void openMenu2(CCObject*) {
		RecordLayer::openMenu();
	}

	void moreSettings(CCObject*) {
		geode::openSettingsPopup(mod, false);
	}

	void updateDots();

	void openLoadMacro(CCObject*);

	void openSaveMacro(CCObject*);

	void openGraphicsCard(CCObject*);
	void updateGraphicsCard();

	void toggleRecording(CCObject*);

	void togglePlaying(CCObject*);
	void onContinue(CCObject*);

	void toggleRender(CCObject* btn);

	void openPresets(CCObject*);

	void goToSettingsPage(int page);

	void loadSetting(RecordSetting const& sett, float yPos);

	void onEditMacro(CCObject*);

	void macroInfo(CCObject*);

	void updatePage(CCObject* obj);

	void toggleSetting(CCObject* obj);

	void openKeybinds(CCObject*);

	void onDiscord(CCObject*);

	void onUpdate(CCObject*);

	void updateVersionStatus();

	void updateTPS(bool refreshInput = true);

};