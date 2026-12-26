#include "load_macro_layer.hpp"
#include "autosave_settings_layer.hpp"
#include "macro_editor.hpp"

#include <Geode/modify/CCMenu.hpp>

#include <algorithm>
#include <functional>
#ifndef GEODE_IS_WINDOWS
#include <sys/stat.h>
#endif

class $modify(CCMenu) {
	virtual bool ccTouchBegan(cocos2d::CCTouch* touch, cocos2d::CCEvent* event) {
		CCScene* scene = CCDirector::sharedDirector()->getRunningScene();
		LoadMacroLayer* layer = scene->getChildByType<LoadMacroLayer>(0);

        if (!layer) return CCMenu::ccTouchBegan(touch, event);

        cocos2d::CCPoint pos = touch->getLocation();
		float yCenter = CCDirector::sharedDirector()->getWinSize().height / 2.f;

		if (pos.y > yCenter - 100) return CCMenu::ccTouchBegan(touch, event);

		for (MacroCell* cell : layer->allMacros) {
			if (cell->menu == this)
			 	return false;
		}

		return CCMenu::ccTouchBegan(touch, event);
	}
};

void LoadMacroLayer::open(geode::Popup* layer, geode::Popup* layer2, bool autosaves) {
	std::filesystem::path path = Utils::getPathSetting("macros_folder");

	if (!std::filesystem::exists(path)) {
		if (utils::file::createDirectoryAll(Utils::fromStd(path)).isErr())
			return FLAlertLayer::create("Error", "There was an error getting the folder. ID: 6", "Ok")->show();
	}

	path = Utils::getPathSetting("autosaves_folder");

	if (!std::filesystem::exists(path)) {
		if (utils::file::createDirectoryAll(Utils::fromStd(path)).isErr())
			return FLAlertLayer::create("Error", "There was an error getting the folder. ID: 61", "Ok")->show();
	}

	LoadMacroLayer* layerReal = create(layer, layer2, autosaves);
	layerReal->m_noElasticity = true;
	layerReal->show();
}

void LoadMacroLayer::onSearchChanged(std::string const& text) {
	search = Utils::toLower(text);
	if (search != "") {
		searchOff->setVisible(true);
		searchOff->setOpacity(184);
	}
	else
		searchOff->setVisible(false);

	reloadList(0);
}

void LoadMacroLayer::reloadList(int amount) {
	if (CCNode* scrollbar = m_buttonMenu->getChildByID("scrollbar"))
		scrollbar->removeFromParentAndCleanup(true);

	if (CCNode* lbl = menu->getChildByID("no-macros-label"))
		lbl->removeFromParentAndCleanup(true);

	CCNode* listLayer = m_buttonMenu->getChildByID("list-layer");
	if (!listLayer) return;

	ListView* listView = listLayer->getChildByType<ListView>(0);

	CCLayer* contentLayer = nullptr;
	contentLayer = typeinfo_cast<CCLayer*>(listView->m_tableView->getChildren()->objectAtIndex(0));

	int childrenCount = 0;
	float posY = 0.f;
	if (contentLayer) {
		if (CCArray* children = contentLayer->getChildren())
			childrenCount = children->count();

		posY = contentLayer->getPositionY();
	}
	listLayer->removeFromParentAndCleanup(true);
	if (CCNode* bg = m_buttonMenu->getChildByID("background"))
		bg->removeFromParentAndCleanup(true);

	selectedMacros.clear();
	allMacros.clear();

	if (!isMerge)
		selectAllToggle->toggle(false);

	addList(childrenCount > 7 && amount != 0, posY + (35.f * amount));
}

void LoadMacroLayer::deleteSelected(CCObject*) {
	int amount = selectedMacros.size();
	if (amount < 1) return;

	geode::createQuickPopup(
		"Warning",
		"Are you sure you want to <cr>delete</c> <cy>" + std::to_string(amount) + "</c> " + (isAutosaves ? "autosave" : "macro") + "(s)?",
		"Cancel", "Yes",
		[this, amount](auto, bool btn2) {
			if (btn2) {
				for (size_t i = 0; i < this->selectedMacros.size(); i++)
					this->selectedMacros[i]->deleteMacro(false);

				this->reloadList(amount);
				Notification::create("Macros Deleted", NotificationIcon::Success)->show();
			}
		}
	);

}

void LoadMacroLayer::onSelectAll(CCObject* obj) {
	bool on = !static_cast<CCMenuItemToggler*>(obj)->isToggled();

	for (size_t i = 0; i < allMacros.size(); i++) {
		CCMenuItemToggler* toggle = allMacros[i]->toggler;
		if (toggle->isToggled() == on) continue;

		toggle->toggle(on);
		allMacros[i]->selectMacro(false);
	}
}

LoadMacroLayer* LoadMacroLayer::create(geode::Popup* layer, geode::Popup* layer2, bool autosaves) {
	LoadMacroLayer* ret = new LoadMacroLayer();
	if (ret->geode::Popup::init(385, 291, Utils::getTexture().c_str()) && ret->setup(layer, layer2, autosaves)) {
		ret->autorelease();
		return ret;
	}

	delete ret;
	return nullptr;
}

void LoadMacroLayer::onImportMacro(CCObject*) {
	file::FilePickOptions::Filter textFilter;
	file::FilePickOptions fileOptions;
	textFilter.description = "Macro Files";
	textFilter.files = { "*.gdr", "*.xd", "*.json" };
	fileOptions.filters.push_back(textFilter);

	async::spawn(file::pick(file::PickMode::OpenFile, { dirs::getGameDir(), { textFilter } }), [this, self = Ref(this)](file::PickResult res) {
		if (res.isOk() && res.unwrap().has_value()) {
			std::filesystem::path path = Utils::toStd(res.unwrap().value());

			auto& g = Global::get();
			Macro tempMacro;

			if (path.extension() == ".xd") {
				tempMacro = Macro::XDtoGDR(path);

				if (tempMacro.description == "fail")
					return FLAlertLayer::create("Error", "There was an error importing this macro. ID: 46", "Ok")->show();

			}
			else {

				std::ifstream f(path, std::ios::binary);

				f.seekg(0, std::ios::end);
				size_t fileSize = f.tellg();
				f.seekg(0, std::ios::beg);

				std::vector<std::uint8_t> macroData(fileSize);

				f.read(reinterpret_cast<char*>(macroData.data()), fileSize);
				f.close();

				tempMacro = Macro::importData(macroData);

			}

			bool xdMacro = path.extension() == ".xd";

			int iterations = 0;

			std::string name = path.filename().string().substr(0, path.filename().string().find_last_of('.'));

			std::filesystem::path newPath = Utils::getPathSetting("macros_folder") / name;

			std::string pathString = newPath.string();

			while (std::filesystem::exists(pathString + ".gdr.json")) {
				iterations++;

				if (iterations > 1) {
					int length = 3 + std::to_string(iterations - 1).length();
					pathString.erase(pathString.length() - length, length);
				}

				pathString += fmt::format(" ({})", std::to_string(iterations));
			}

			pathString += ".gdr.json";

			std::ofstream f2(Utils::toPath(pathString), std::ios::binary);
			auto data = tempMacro.exportData(true);

			f2.write(reinterpret_cast<const char*>(data.data()), data.size());
			f2.close();

			this->reloadList(0);

			if (xdMacro)
				FLAlertLayer::create("Warning", "<cl>.xd</c> extension macros may not function correctly in this version.", "Ok")->show();

			Notification::create("Macro Imported", NotificationIcon::Success)->show();
		}
		});
}

bool LoadMacroLayer::setup(geode::Popup* layer, geode::Popup* layer2, bool autosaves) {

	sort = static_cast<Sort>(std::clamp(Mod::get()->getSavedValue<int>("load_menu_sort", 0), 0, 3));

	menu = CCMenu::create();
	menu->setZOrder(110);
	m_mainLayer->addChild(menu);

	Utils::setBackgroundColor(m_bgSprite);

	menuLayer = layer;
	mergeLayer = layer2;
	isAutosaves = autosaves;
	isMerge = mergeLayer != nullptr;

	setTitle(isMerge ? "Merge Macro" : "Load Macro");
	m_title->setPositionY(m_title->getPositionY() + 5);
    compat::buttonImage(m_closeBtn)->setScale(0.6f);

	cocos2d::CCPoint offset = (CCDirector::sharedDirector()->getWinSize() - m_mainLayer->getContentSize()) / 2;
    m_mainLayer->setPosition(m_mainLayer->getPosition() - offset);
    m_bgSprite->setPosition(m_bgSprite->getPosition() + offset);
    m_closeBtn->setPosition(m_closeBtn->getPosition() + offset);
    m_title->setPosition(m_title->getPosition() + offset);

	if (!isMerge) {
		CCSprite* icon = CCSprite::createWithSpriteFrameName("GJ_plusBtn_001.png");
		icon->setScale(0.585f);
		CCMenuItemSpriteExtra* btn = CCMenuItemSpriteExtra::create(
			icon,
			this,
			menu_selector(LoadMacroLayer::onImportMacro)
		);
		btn->setPosition(ccp(165, -121));

		menu->addChild(btn);

		searchInput = TextInput::create(235, "Search Macro", "bigFont.fnt");
		searchInput->setPositionY(100);
		compat::onInputChanged(this, searchInput, [this](std::string const& text) { onSearchChanged(text); });
		menu->addChild(searchInput);

		CCSprite* emptyBtn = CCSprite::createWithSpriteFrameName("GJ_plainBtn_001.png");
		emptyBtn->setScale(0.585f);
		CCSprite* folderIcon = CCSprite::createWithSpriteFrameName("folderIcon_001.png");
		folderIcon->setPosition(emptyBtn->getContentSize() / 2);
		folderIcon->setScale(0.7f);
		emptyBtn->addChild(folderIcon);
		btn = CCMenuItemSpriteExtra::create(
			emptyBtn,
			this,
			menu_selector(LoadMacroLayer::openFolder)
		);
		btn->setPosition(ccp(115, -121));

		menu->addChild(btn);

		CCSprite* spr = CCSprite::createWithSpriteFrameName("GJ_trashBtn_001.png");
		spr->setScale(0.585f);
		btn = CCMenuItemSpriteExtra::create(
			spr,
			this,
			menu_selector(LoadMacroLayer::deleteSelected)
		);
		btn->setPosition(ccp(65, -121));

		menu->addChild(btn);

		// Only on the autosaves tab.
		spr = CCSprite::createWithSpriteFrameName("GJ_optionsBtn_001.png");
		spr->setScale(0.55f);
		autosaveSettingsBtn = CCMenuItemSpriteExtra::create(
			spr,
			this,
			menu_selector(AutoSaveLayer::open)
		);
		autosaveSettingsBtn->setPosition(ccp(15, -121));
		menu->addChild(autosaveSettingsBtn);

		// The tabs take the place of the title.
		m_title->setVisible(false);

		macrosTab = ButtonSprite::create("Macros", "bigFont.fnt", "GJ_button_01.png", 0.6f);
		macrosTab->setScale(0.55f);
		btn = CCMenuItemSpriteExtra::create(macrosTab, this, menu_selector(LoadMacroLayer::onTab));
		btn->setPosition(ccp(-48, 128));
		btn->setTag(0);
		btn->setID("macros-tab"_spr);
		menu->addChild(btn);

		autosavesTab = ButtonSprite::create("Autosaves", "bigFont.fnt", "GJ_button_01.png", 0.6f);
		autosavesTab->setScale(0.55f);
		btn = CCMenuItemSpriteExtra::create(autosavesTab, this, menu_selector(LoadMacroLayer::onTab));
		btn->setPosition(ccp(42, 128));
		btn->setTag(1);
		btn->setID("autosaves-tab"_spr);
		menu->addChild(btn);

		updateTabs();
	}

	CCSprite* sortSpr = CCSprite::create("GJ_button_01.png");
	sortSpr->setScale(0.62f);
	sortIcon = CCNode::create();
	sortIcon->setPosition(sortSpr->getContentSize() / 2);
	sortSpr->addChild(sortIcon);
	fillSortIcon(sortIcon, sort);

	CCMenuItemSpriteExtra* sortBtn = CCMenuItemSpriteExtra::create(sortSpr, this, menu_selector(LoadMacroLayer::onSort));
	sortBtn->setPosition({-147, 100});
	sortBtn->setID("sort-button"_spr);
	menu->addChild(sortBtn);

	CCSprite* spriteOn = CCSprite::createWithSpriteFrameName("GJ_checkOn_001.png");
	CCSprite* spriteOff = CCSprite::createWithSpriteFrameName("GJ_checkOff_001.png");

	selectAllToggle = CCMenuItemToggler::create(spriteOff, spriteOn, this, menu_selector(LoadMacroLayer::onSelectAll));
	selectAllToggle->setScale(0.585f);
	selectAllToggle->setPosition({ -165, -121 });

	if (!isMerge)
		menu->addChild(selectAllToggle);

	CCLabelBMFont* lbl = CCLabelBMFont::create("Select all", "bigFont.fnt");
	lbl->setScale(0.4f);
	lbl->setPosition({ -110, -121 });

	if (!isMerge)
		menu->addChild(lbl);

	CCSprite* spr = CCSprite::createWithSpriteFrameName("gj_findBtnOff_001.png");
	spr->setScale(0.685f);
	searchOff = CCMenuItemSpriteExtra::create(
		spr,
		this,
		menu_selector(LoadMacroLayer::clearSearch)
	);
	searchOff->setPosition(ccp(137, 100));
	searchOff->setVisible(false);
	menu->addChild(searchOff);

	macroCountLbl = CCLabelBMFont::create("13 Macros", "chatFont.fnt");
	macroCountLbl->setOpacity(108);
	macroCountLbl->setScale(0.55f);
	macroCountLbl->setAnchorPoint({1.f, 0.5f});
	macroCountLbl->setPosition({180, 130});
	menu->addChild(macroCountLbl);

	if (isMerge) {
		p1Toggle = CCMenuItemToggler::create(spriteOff, spriteOn, this, nullptr);
		p1Toggle->setID("p1-toggle");
		p1Toggle->setScale(0.675f);
		p1Toggle->setPosition({ -23, -121 });
		menu->addChild(p1Toggle);

		p2Toggle = CCMenuItemToggler::create(spriteOff, spriteOn, this, nullptr);
		p2Toggle->setID("p2-toggle");
		p2Toggle->setScale(0.675f);
		p2Toggle->setPosition({ 98, -121 });
		menu->addChild(p2Toggle);

		owToggle = CCMenuItemToggler::create(spriteOff, spriteOn, this, nullptr);
		owToggle->setID("ow-toggle");
		owToggle->setScale(0.675f);
		owToggle->setPosition({ -166, -121 });
		owToggle->toggle(true);
		menu->addChild(owToggle);

		lbl = CCLabelBMFont::create("Overwrite", "bigFont.fnt");
		lbl->setPosition({ -111, -121 });
		lbl->setScale(0.44f);
		menu->addChild(lbl);

		lbl = CCLabelBMFont::create("P1 only", "bigFont.fnt");
		lbl->setPosition({ 21, -121 });
		lbl->setScale(0.44f);
		menu->addChild(lbl);

		lbl = CCLabelBMFont::create("P2 only", "bigFont.fnt");
		lbl->setPosition({ 144, -121 });
		lbl->setScale(0.44f);
		menu->addChild(lbl);
	}

	addList();
	
	return true;
}

void LoadMacroLayer::clearSearch(CCObject*) {
	searchOff->setVisible(false);
	searchInput->setString("");
	search = "";

	reloadList(0);
}

namespace {

	// The list that drops down from the sort button. A tap next to it closes it.
	class SortList : public geode::Popup {

		using Fill = std::function<void(CCNode*, int)>;
		using Pick = std::function<void(int)>;

		Pick pick;
		bool tappedOutside = false;

		bool setup(cocos2d::CCPoint topLeft, int current, Fill const& fill) {
			constexpr const char* names[] = { "Newest first", "Name A-Z", "Oldest first", "Name Z-A" };
			constexpr float rowHeight = 23.f;

			m_closeBtn->setVisible(false);
			m_closeBtn->setPosition({ -5000.f, -5000.f });

			Utils::setBackgroundColor(m_bgSprite);
			m_mainLayer->setPosition(topLeft + CCPoint(m_size.width / 2.f, -m_size.height / 2.f));

			for (int i = 0; i < 4; i++) {
				auto* row = CCSprite::create();
				row->setContentSize({ m_size.width - 12.f, rowHeight - 2.f });

				auto* icon = CCNode::create();
				icon->setPosition({ 18.f, row->getContentSize().height / 2.f });
				fill(icon, i);
				row->addChild(icon);

				auto* label = CCLabelBMFont::create(names[i], "bigFont.fnt");
				label->setAnchorPoint({ 0.f, 0.5f });
				label->setPosition({ 38.f, row->getContentSize().height / 2.f });
				label->limitLabelWidth(row->getContentSize().width - 42.f, 0.36f, 0.1f);
				if (i == current) label->setColor({ 90, 255, 90 });
				row->addChild(label);

				auto* btn = CCMenuItemSpriteExtra::create(row, this, menu_selector(SortList::onPick));
				btn->setTag(i);
				btn->m_scaleMultiplier = 1.05f;
				btn->setPosition({ m_size.width / 2.f, m_size.height - 7.f - rowHeight * (i + 0.5f) });
				m_buttonMenu->addChild(btn);
			}

			return true;
		}

		void onPick(CCObject* obj) {
			int index = static_cast<CCNode*>(obj)->getTag();
			Pick callback = std::move(pick);

			onClose(nullptr);
			if (callback) callback(index);
		}

		bool ccTouchBegan(CCTouch* touch, CCEvent*) override {
			auto point = m_mainLayer->convertTouchToNodeSpace(touch);
			tappedOutside = !CCRect(0.f, 0.f, m_size.width, m_size.height).containsPoint(point);
			return true;
		}

		void ccTouchEnded(CCTouch*, CCEvent*) override {
			if (tappedOutside) onClose(nullptr);
		}

	public:

		static SortList* create(cocos2d::CCPoint topLeft, int current, Fill const& fill, Pick pick) {
			auto* ret = new SortList();
			if (ret->geode::Popup::init(128.f, 106.f, Utils::getTexture().c_str()) && ret->setup(topLeft, current, fill)) {
				ret->pick = std::move(pick);
				ret->m_noElasticity = true;
				ret->setOpacity(0); // the load menu stays as bright as it is
				ret->autorelease();
				return ret;
			}
			delete ret;
			return nullptr;
		}

	};

}

void LoadMacroLayer::onSort(CCObject* obj) {
	auto* btn = static_cast<CCNode*>(obj);
	auto corner = btn->convertToWorldSpace({ 0.f, -2.f });

	auto* list = SortList::create(corner, static_cast<int>(sort),
		[](CCNode* node, int index) { fillSortIcon(node, static_cast<Sort>(index)); },
		[this](int index) { setSort(index); });
	if (list) list->show();
}

void LoadMacroLayer::setSort(int index) {
	sort = static_cast<Sort>(index);
	Mod::get()->setSavedValue("load_menu_sort", index);

	fillSortIcon(sortIcon, sort);
	reloadList(0);
}

// A clock or "Ab", and an arrow next to it.
void LoadMacroLayer::fillSortIcon(CCNode* sortIcon, Sort sort) {
	sortIcon->removeAllChildrenWithCleanup(true);

	bool byName = sort == Sort::Name || sort == Sort::NameReverse;
	bool reverse = sort == Sort::DateReverse || sort == Sort::NameReverse;

	CCNode* what = nullptr;
	if (!byName) what = CCSprite::createWithSpriteFrameName("GJ_timeIcon_001.png");
	if (!what) what = CCLabelBMFont::create(byName ? "Ab" : "Date", "bigFont.fnt");

	auto fit = [](CCNode* node, float width, float height) {
		auto size = node->getContentSize();
		if (size.width > 0.f && size.height > 0.f)
			node->setScale(std::min(width / size.width, height / size.height));
	};

	fit(what, 19.f, 19.f);
	what->setPosition({-6.f, 1.f});
	sortIcon->addChild(what);

	CCSprite* arrow = CCSprite::createWithSpriteFrameName("navArrowBtn_001.png");
	if (!arrow) arrow = CCSprite::createWithSpriteFrameName("GJ_arrow_02_001.png");
	if (!arrow) return;

	// navArrowBtn points right; turned a quarter it points down.
	fit(arrow, 14.f, 11.f);
	arrow->setRotation(reverse ? -90.f : 90.f);
	arrow->setPosition({10.f, 1.f});
	sortIcon->addChild(arrow);
}

void LoadMacroLayer::onTab(CCObject* obj) {
	bool autosaves = static_cast<CCNode*>(obj)->getTag() == 1;
	if (autosaves == isAutosaves) return;

	isAutosaves = autosaves;
	updateTabs();
	reloadList(0);
}

void LoadMacroLayer::updateTabs() {
	macrosTab->updateBGImage(isAutosaves ? "GJ_button_05.png" : "GJ_button_01.png");
	autosavesTab->updateBGImage(isAutosaves ? "GJ_button_01.png" : "GJ_button_05.png");
	autosaveSettingsBtn->setVisible(isAutosaves);
}

void LoadMacroLayer::addList(bool refresh, float prevScroll) {
	cocos2d::CCSize winSize = cocos2d::CCDirector::sharedDirector()->getWinSize();

	std::filesystem::path path = Utils::getPathSetting(isAutosaves ? "autosaves_folder" : "macros_folder");

	struct Entry {
		std::filesystem::path path;
		std::string name;
		std::string sortName;
		std::time_t date = 0;
	};
	std::vector<Entry> macros;

	for (auto const& found : file::readDirectory(Utils::fromStd(path)).unwrapOrDefault()) {
		Entry entry;
		entry.path = Utils::toStd(found);

		auto extension = entry.path.extension();
		if (extension != ".gdr" && extension != ".xd" && extension != ".json") continue;

		std::string file = entry.path.filename().string();
		entry.name = file.substr(0, file.find_last_of('.'));

		if (extension == ".json")
			entry.name = entry.name.substr(0, entry.name.find_last_of('.'));

		entry.sortName = Utils::toLower(entry.name);
		if (search != "" && entry.sortName.find(search) == std::string::npos) continue;

#ifdef GEODE_IS_WINDOWS
		entry.date = Utils::getFileCreationTime(entry.path);
#else
		struct stat info;
		if (stat(entry.path.c_str(), &info) == 0) entry.date = info.st_mtime;
#endif

		macros.push_back(std::move(entry));
	}

	std::stable_sort(macros.begin(), macros.end(), [this](Entry const& a, Entry const& b) {
		switch (sort) {
			case Sort::Name: return a.sortName < b.sortName;
			case Sort::NameReverse: return b.sortName < a.sortName;
			// Files from the same second: by name, so the list never jumps around.
			case Sort::DateReverse: return a.date != b.date ? a.date < b.date : a.sortName < b.sortName;
			default: return a.date != b.date ? a.date > b.date : a.sortName < b.sortName;
		}
	});

	CCArray* cells = CCArray::create();

	for (auto const& entry : macros)
		cells->addObject(MacroCell::create(entry.path, entry.name, entry.date, menuLayer, mergeLayer, static_cast<CCLayer*>(this)));

	macroCountLbl->setString(fmt::format("{} {}", cells->count(), isAutosaves ? "Autosaves" : "Macros").c_str());

	if (cells->count() == 0) {
		CCLabelBMFont* lbl = CCLabelBMFont::create(isAutosaves ? "No Autosaves" : "No Macros", "bigFont.fnt");
		lbl->setPosition(winSize / 2);
		lbl->setScale(0.5f);
		lbl->setOpacity(100);
		lbl->setID("no-macros-label");
		menu->addChild(lbl);
	}

	ListView* listView = ListView::create(cells, 35, 323, 180);
	CCNode* contentLayer = static_cast<CCNode*>(listView->m_tableView->getChildren()->objectAtIndex(0));

	if (refresh)
		contentLayer->setPositionY(prevScroll);

	cocos2d::ccColor3B color = Mod::get()->getSettingValue<cocos2d::ccColor3B>("background_color");

	CCArray* children = contentLayer->getChildren();
	int it = 0;

	cocos2d::ccColor3B color1 = ccc3(std::max(0, color.r - 70), std::max(0, color.g - 70), std::max(0, color.b - 70));
	cocos2d::ccColor3B color2 = ccc3(std::max(0, color.r - 55), std::max(0, color.g - 55), std::max(0, color.b - 55));

	for (auto child : CCArrayExt<CCObject*>(children)) {
		if (GenericListCell* cell = typeinfo_cast<GenericListCell*>(child)) {
			allMacros.push_back(static_cast<MacroCell*>(cell->getChildren()->objectAtIndex(2)));

			cocos2d::ccColor3B col = (it % 2 == 0) ? color1 : color2;
			it++;
			cell->m_backgroundLayer->setColor(col);
		}
	}

	GJCommentListLayer* listLayer = GJCommentListLayer::create(listView, "Custom Labels", ccc4(255, 255, 255, 0), 323, 180, true);
	listLayer->setPosition((winSize / 2) - (listLayer->getContentSize() / 2) - CCPoint((it >= 5) ? 6 : 0, 0) + ccp(0, 1));
	listLayer->setZOrder(1);
	listLayer->setID("list-layer");
	listView->setPositionY(-12);
	m_buttonMenu->addChild(listLayer);

	listLayer->setUserObject("dont-correct-borders", cocos2d::CCBool::create(true));

	CCSprite* topBorder = listLayer->getChildByType<CCSprite>(1);
	CCSprite* bottomBorder = listLayer->getChildByType<CCSprite>(0);
	CCSprite* rightBorder = listLayer->getChildByType<CCSprite>(3);
	CCSprite* leftBorder = listLayer->getChildByType<CCSprite>(2);

	if (color != ccc3(51, 68, 153)) {
		CCSprite* topSprite = CCSprite::create("GJ_commentTop2_001_White.png"_spr);
		CCSprite* bottomSprite = CCSprite::create("GJ_commentTop2_001_White.png"_spr);
		CCSprite* rightSprite = CCSprite::create("GJ_commentSide2_001_White.png"_spr);
		CCSprite* leftSprite = CCSprite::create("GJ_commentSide2_001_White.png"_spr);
		rightSprite->setScaleX(-1);
		bottomSprite->setScaleY(-1);

		topSprite->setColor(color);
		bottomSprite->setColor(color);
		rightSprite->setColor(color);
		leftSprite->setColor(color);

		topSprite->setAnchorPoint({ 0, 0 });
		bottomSprite->setAnchorPoint({ 0, 1 });
		rightSprite->setAnchorPoint({ 1, 0 });
		leftSprite->setAnchorPoint({ 0, 0 });

		topBorder->addChild(topSprite);
		bottomBorder->addChild(bottomSprite);
		rightBorder->addChild(rightSprite);
		leftBorder->addChild(leftSprite);
	}

	topBorder->setScaleX(0.945f);
	topBorder->setScaleY(1.f);
	topBorder->setPosition(ccp(161.25, 162.f));

	bottomBorder->setScaleX(0.945f);
	bottomBorder->setScaleY(1.f);
	bottomBorder->setPosition({ 161.25, -7.f });

	rightBorder->setScaleX(0.8f);
	rightBorder->setScaleY(5.9f);
	rightBorder->setPosition({ 328, -12 });

	leftBorder->setScaleX(0.8f);
	leftBorder->setScaleY(5.6f);
	leftBorder->setPosition({ -5.45, -1 });

	CCScale9Sprite* listBackground = CCScale9Sprite::create("square02b_001.png", { 0, 0, 80, 80 });
	listBackground->setScale(0.7f);
	listBackground->setColor({ 0,0,0 });
	listBackground->setOpacity(75);
	listBackground->setPosition(winSize / 2 + ccp(-0.11f - (it >= 5 ? 6 : 0), -10.5f));
	listBackground->setContentSize({ 461.1f, 255.1f });
	listBackground->setID("background");
	m_buttonMenu->addChild(listBackground);

	if (it >= 5) {
		Scrollbar* scrollbar = Scrollbar::create(listView->m_tableView);
		scrollbar->setPosition({ (winSize.width / 2) + (listLayer->getScaledContentSize().width / 2) + 4, winSize.height / 2 });
		scrollbar->setID("scrollbar");
		m_buttonMenu->addChild(scrollbar);
	}
}

MacroCell* MacroCell::create(std::filesystem::path path, std::string name, std::time_t date, geode::Popup* menuLayer, geode::Popup* mergeLayer, CCLayer* loadLayer) {
	MacroCell* ret = new MacroCell();
	if (!ret->init(path, name, date, menuLayer, mergeLayer, loadLayer)) {
		delete ret;
		return nullptr;
	}

	ret->autorelease();
	return ret;
}

bool MacroCell::init(std::filesystem::path path, std::string name, std::time_t date, geode::Popup* menuLayer, geode::Popup* mergeLayer, CCLayer* loadLayer) {

	this->path = path;
	this->date = date;
	this->name = name;
	this->menuLayer = menuLayer;
	this->mergeLayer = mergeLayer;
	this->loadLayer = loadLayer;
	this->isMerge = mergeLayer != nullptr;

	bool autosave = false;

	size_t pos = name.find('_');
	if (pos != std::string::npos) {
		std::string firstPart = name.substr(0, pos);
		std::string secondPart = name.substr(pos + 1);
		if (firstPart == "autosave") {
			pos = secondPart.find('_');
			if (pos != std::string::npos) {
				std::string str = secondPart.substr(pos + 1);

				if (std::all_of(str.begin(), str.end(), ::isdigit)) {
					autosave = true;
					this->name = secondPart.substr(0, pos);
				}
			}
		}
	}

	menu = CCMenu::create();
	menu->setPosition({0, 0});
	addChild(menu);

	CCLabelBMFont* lbl = CCLabelBMFont::create(this->name.c_str(), "chatFont.fnt");
	lbl->limitLabelWidth(194.f, 0.8f, 0.01f);
	lbl->setAnchorPoint({ 0, 0.5 });
	lbl->updateLabel();
	addChild(lbl);

	lbl->setPosition({ 10, 23 });

	std::string subText = date != 0 ? Utils::formatTime(date) + " | " : "";
	subText += autosave ? "Auto Save" : path.extension().string();

	lbl = CCLabelBMFont::create(subText.c_str(), "chatFont.fnt");

	lbl->setPosition({ 10, 9 });
	lbl->setScale(0.55f);
	lbl->setSkewX(2);
	lbl->setAnchorPoint({ 0, 0.5 });
	lbl->setOpacity(80);
	addChild(lbl);

	std::string btnText = isMerge ? "Merge" : "Load";

	ButtonSprite* spr = ButtonSprite::create(btnText.c_str());
	spr->setScale(isMerge ? 0.5425f : 0.62f);
	CCMenuItemSpriteExtra* btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(MacroCell::onLoad));
	btn->setPosition(ccp(isMerge ? 277.26f : 288.26f, 17.5f));
	menu->addChild(btn);

	CCSprite* spr2 = CCSprite::createWithSpriteFrameName("GJ_trashBtn_001.png");
	spr2->setScale(0.485f);
	btn = CCMenuItemSpriteExtra::create(
		spr2,
		this,
		menu_selector(MacroCell::onDelete)
	);
	btn->setPosition(ccp(246, 17.5f));

	if (!isMerge)
		menu->addChild(btn);

	CCSprite* spriteOn = CCSprite::createWithSpriteFrameName("GJ_checkOn_001.png");
	CCSprite* spriteOff = CCSprite::createWithSpriteFrameName("GJ_checkOff_001.png");

	toggler = CCMenuItemToggler::create(spriteOff, spriteOn, this, menu_selector(MacroCell::onSelect));
	toggler->setScale(0.485f);
	toggler->setPosition({ 220, 17.5 });

	if (!isMerge)
		menu->addChild(toggler);

	return true;
}

void MacroCell::handleLoad() {
	auto& g = Global::get();
	
	Macro newMacro;
	Macro oldMacro = g.macro;

	if (path.extension() == ".xd") {
		if (!Macro::loadXDFile(path)) {
			if (!isMerge)
				return FLAlertLayer::create("Error", "There was an error loading this macro. ID: 45", "Ok")->show();
			else
				return;
		}

		newMacro = g.macro;

		if (isMerge)
			g.macro = oldMacro;
	}
	else {
		std::ifstream f(path.string(), std::ios::binary);

		f.seekg(0, std::ios::end);
		size_t fileSize = f.tellg();
		f.seekg(0, std::ios::beg);

		std::vector<std::uint8_t> macroData(fileSize);

		f.read(reinterpret_cast<char*>(macroData.data()), fileSize);
		f.close();

		newMacro = Macro::importData(macroData);
	}

	if (isMerge) {
		bool players[2] = { true, true };
		bool p1 = static_cast<LoadMacroLayer*>(loadLayer)->p1Toggle->isToggled();
		bool p2 = static_cast<LoadMacroLayer*>(loadLayer)->p2Toggle->isToggled();

		if (p1)
			players[1] = false;
		else if (p2)
			players[0] = false;

		if (mergeLayer) {
			typeinfo_cast<MacroEditLayer*>(mergeLayer)->mergeMacro(newMacro.inputs, players, static_cast<LoadMacroLayer*>(loadLayer)->owToggle->isToggled());
			static_cast<FLAlertLayer*>(loadLayer)->keyBackClicked();
		}

		return;
	}

	g.macro = newMacro;
	g.currentAction = 0;
	g.currentFrameFix = 0;
	g.restart = true;
	g.macro.canChangeFPS = false;

    g.macro.xdBotMacro = isOwnBot(g.macro.botInfo.name);

	// Match the bot's TPS to the macro right away.
	if (!g.macro.inputs.empty() && g.macro.framerate >= 240.f && std::abs(g.macro.framerate - Global::getTPS()) > 0.01f) {
		Global::setTPS(g.macro.framerate);
		Notification::create(
			fmt::format("TPS set to {} to match the macro", Utils::getSimplifiedString(fmt::format("{:.2f}", g.macro.framerate))),
			NotificationIcon::Info, 2.5f
		)->show();
	}

	static_cast<FLAlertLayer*>(loadLayer)->keyBackClicked();

	RecordLayer* newLayer = nullptr;

	if (RecordLayer* layer = typeinfo_cast<RecordLayer*>(menuLayer)) {
		static_cast<FLAlertLayer*>(layer)->keyBackClicked();
		newLayer = RecordLayer::openMenu(true);
	}

	if (!newLayer) newLayer = g.layer != nullptr ? static_cast<RecordLayer*>(g.layer) : nullptr;
	if (newLayer) newLayer->updateTPS();

	if (!PlayLayer::get() && g.state != state::playing)
		Macro::togglePlaying();
	else if (g.state == state::recording) {
		if (newLayer) {
			newLayer->recording->toggle(Global::get().state != state::recording);
			newLayer->toggleRecording(nullptr);
		}
		else {
			RecordLayer* layer = RecordLayer::create();
			layer->toggleRecording(nullptr);
			layer->onClose(nullptr);
		}
	}

	if (path.extension() == ".xd")
		FLAlertLayer::create("Warning", "<cl>.xd</c> extension macros may not function correctly in this version.", "Ok")->show();

	Notification::create("Macro Loaded", NotificationIcon::Success)->show();
}

void MacroCell::onLoad(CCObject*) {
	if (Global::get().macro.inputs.empty() || isMerge)
		return handleLoad();

	geode::createQuickPopup(
		"Warning",
		"Replace the current <cy>" + std::to_string(Global::get().macro.inputs.size()) + "</c> macro actions?",
		"Cancel", "Yes",
		[this](auto, bool btn2) {
			if (btn2) {
				this->handleLoad();
			}
		}
	);

}

void MacroCell::onDelete(CCObject*) {
	geode::createQuickPopup(
		"Warning",
		"Are you sure you want to <cr>delete</c> this macro? (\"<cl>" + name + "</c>\")",
		"Cancel", "Yes",
		[this](auto, bool btn2) {
			if (btn2) {
				this->deleteMacro(true);
			}
		}
	);
}

void MacroCell::deleteMacro(bool reload) {
	std::error_code ec;
	std::filesystem::remove(path, ec);
	if (ec) {
		return FLAlertLayer::create("Error", "There was an error deleting this macro. ID: 7", "Ok")->show();
	}
	else {
		if (reload) {
			static_cast<LoadMacroLayer*>(loadLayer)->reloadList();
			Notification::create("Macro Deleted", NotificationIcon::Success)->show();
		}
		this->removeFromParentAndCleanup(true);
	}
}

void MacroCell::onSelect(CCObject*) {
	selectMacro(true);
}

void MacroCell::selectMacro(bool single) {
	LoadMacroLayer* layer = static_cast<LoadMacroLayer*>(loadLayer);
	std::vector<MacroCell*>& selectedMacros = layer->selectedMacros;

	auto it = std::remove(selectedMacros.begin(), selectedMacros.end(), this);

	if (it != selectedMacros.end()) {
		selectedMacros.erase(it, selectedMacros.end());
		if (single) layer->selectAllToggle->toggle(false);
	}
	else
		selectedMacros.push_back(this);

	if (selectedMacros.size() == layer->allMacros.size() && single)
		layer->selectAllToggle->toggle(true);
}