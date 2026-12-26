#pragma once

#include "../includes.hpp"
#include "record_layer.hpp"
#include <locale>
#include <string>
#include <ctime>

class MacroCell : public CCNode {
	std::string name;
	std::filesystem::path path;
	std::time_t date;

	geode::Popup* menuLayer = nullptr;
	geode::Popup* mergeLayer = nullptr;
	CCLayer* loadLayer = nullptr;

	bool isMerge = false;
	
public:

	CCMenu* menu = nullptr;
	CCMenuItemToggler* toggler = nullptr;

	static MacroCell* create(std::filesystem::path path, std::string name, std::time_t date, geode::Popup* menuLayer, geode::Popup* mergeLayer, CCLayer* loadLayer);

	bool init(std::filesystem::path path, std::string name, std::time_t date, geode::Popup* menuLayer, geode::Popup* mergeLayer, CCLayer* loadLayer);

	void onLoad(CCObject*);

	void handleLoad();

	void onDelete(CCObject*);

	void deleteMacro(bool reload);

	void onSelect(CCObject*);

	void selectMacro(bool single);
};

class LoadMacroLayer : public geode::Popup, public compat::InputOwner {
public:

	geode::Popup* menuLayer = nullptr;
	geode::Popup* mergeLayer = nullptr;
	CCMenu* menu = nullptr;

	CCMenuItemToggler* selectAllToggle = nullptr;
	// The sort button goes through these in order. The arrow points down for
	// the usual order: newest first, A to Z.
	enum class Sort { Date, Name, DateReverse, NameReverse };

	static void fillSortIcon(CCNode* node, Sort sort);

	CCNode* sortIcon = nullptr;
	Sort sort = Sort::Date;

	// Tabs of the load menu.
	ButtonSprite* macrosTab = nullptr;
	ButtonSprite* autosavesTab = nullptr;
	CCMenuItemSpriteExtra* autosaveSettingsBtn = nullptr;

	CCMenuItemToggler* p1Toggle = nullptr;
	CCMenuItemToggler* p2Toggle = nullptr;
	CCMenuItemToggler* owToggle = nullptr;

	CCMenuItemSpriteExtra* searchOff = nullptr;
	TextInput* searchInput = nullptr;

	CCLabelBMFont* macroCountLbl = nullptr;

	std::vector<MacroCell*> selectedMacros;
	std::vector<MacroCell*> allMacros;
	std::string search = "";

	bool isAutosaves = false;
	bool isMerge = false;

	static LoadMacroLayer* create(geode::Popup* layer, geode::Popup* layer2, bool autosaves);

	bool setup(geode::Popup* layer, geode::Popup* layer2, bool autosaves);

	static void open(geode::Popup* layer, geode::Popup* layer2, bool autosaves = false);

	void openFolder(CCObject*) {
		file::openFolder(Utils::fromStd(Utils::getPathSetting(isAutosaves ? "autosaves_folder" : "macros_folder")));
	}

	void onSearchChanged(std::string const& text);

	void clearSearch(CCObject*);

	void addList(bool refresh = false, float prevScroll = 0.f);

	void reloadList(int amount = 1);

	void deleteSelected(CCObject*);

	void onSelectAll(CCObject*);

	void onImportMacro(CCObject*);

	void onSort(CCObject*);

	void setSort(int index);

	void onTab(CCObject*);

	void updateTabs();
};