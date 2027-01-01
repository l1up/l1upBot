#include "macro_editor.hpp"
#include "record_layer.hpp"

#include <Geode/modify/FLAlertLayer.hpp>

static MacroEditLayer* editLayer = nullptr;

static constexpr char const* btnNames[] = { "Jump", "Left", "Right", "Jump", "Left", "Right" };

#ifdef GEODE_IS_WINDOWS

// CCEGLView::onGLFWMouseMoveCallBack is inlined in 2.2081 and can't be hooked
// anymore, so listen to Geode's mouse move event instead. Geode sends it before
// cocos updates its stored mouse position, so read the position one tick later.
$execute {
    MouseMoveEvent().listen([](int32_t, int32_t) {
        if (editLayer) {
            Loader::get()->queueInMainThread([] {
                if (!editLayer) return;

                CCScene* scene = CCDirector::get()->getRunningScene();
                if (!scene) return;

                if (MacroEditLayer* layer = scene->getChildByType<MacroEditLayer>(0)) {
                    editLayer = layer;
                    editLayer->updateHover(getMousePos());
                }
            });
        }

        return false; // never consume the event
    }).leak();
}

#endif

class $modify(FLAlertLayer) {

#ifdef GEODE_IS_ANDROID

    virtual bool ccTouchBegan(cocos2d::CCTouch * touch, cocos2d::CCEvent * event) {
        if (!FLAlertLayer::ccTouchBegan(touch, event)) return false;
        MacroEditLayer* layer = typeinfo_cast<MacroEditLayer*>(this);

        if (!layer) return true;

        layer->updateHover(touch->getLocation());

        return true;
    }

    virtual void ccTouchMoved(cocos2d::CCTouch * touch, cocos2d::CCEvent * event) {
        FLAlertLayer::ccTouchMoved(touch, event);
        MacroEditLayer* layer = typeinfo_cast<MacroEditLayer*>(this);

        if (!layer) return;

        layer->updateHover(touch->getLocation());
    }

#endif

    virtual void ccTouchEnded(cocos2d::CCTouch * touch, cocos2d::CCEvent * event) {
        FLAlertLayer::ccTouchEnded(touch, event);
        MacroEditLayer* layer = typeinfo_cast<MacroEditLayer*>(this);

        if (!layer) return;

        layer->selectInput(layer->hoveredInput);
        layer->updateHover(touch->getLocation());
    }

};

MacroEditLayer::~MacroEditLayer() {
    editLayer = nullptr;
};

void MacroEditLayer::onClose(CCObject*) {
    auto close = [this] {
        editLayer = nullptr;
        this->setKeypadEnabled(false);
        this->setTouchEnabled(false);
        this->removeFromParentAndCleanup(true);
    };
    if (saved) return close();

    geode::createQuickPopup("Exit", "<cr>Exit</c> without applying changes?", "Cancel", "Yes",
        [close](auto, bool btn2) { if (btn2) close(); });
}

void MacroEditLayer::updateHover(cocos2d::CCPoint pos) {
    if (pageInputs.empty()) return;

    cocos2d::CCSize center = CCDirector::sharedDirector()->getWinSize() / 2.f;

    float xMin = center.width - 91 - 95;
    float xMax = center.width - 91 + 95;

    float yMin = center.height - 87.5;
    float yMax = center.height + 87.5;

    if (pos.x < xMin || pos.x > xMax) return stopHovering();
    if (pos.y < yMin || pos.y > yMax) return stopHovering();

    for (int i = 1; i < 7; i++) {
        if (pos.y > yMax - (i * 29))
            return hoverInput(i - 1);
    }

    stopHovering();
}

bool MacroEditLayer::setup() {
    Utils::setBackgroundColor(m_bgSprite);

    CCMenu* menu = CCMenu::create();
    menu->setID("main-menu");
    m_mainLayer->addChild(menu);

    selectedInputMenu = CCMenu::create();
    selectedInputMenu->setID("selected-input-menu");
    m_mainLayer->addChild(selectedInputMenu);

    ui::label(menu, "Edit Macro", { 117, 104 }, 0.55f, 255, "goldFont.fnt");
    inputCountLbl = ui::leftLabel(menu, "", { -187, 112 }, 0.45f, 99, "chatFont.fnt");
    notSavedLabel = ui::label(menu, "*", { -3, 94 }, 0.7f, 139, "chatFont.fnt");
    notSavedLabel->setVisible(false);
    noInputsLabel1 = ui::label(menu, "Empty", { -91, 0 }, 0.85f, 174);
    noInputsLabel2 = ui::label(menu, "No Input", { 117, 0 }, 0.625f, 174);

    hoveredBg = ui::box(menu, { -91, 0 }, { 471, 65 }, 0.375f, 44);
    hoveredBg->setColor({ 255, 255, 255 });
    hoveredBg->setVisible(false);
    selectedBg = ui::box(menu, { -91, 0 }, { 471, 65 }, 0.375f, 44);
    selectedBg->setColor({ 232, 255, 0 });
    listBg = ui::box(menu, { -91, 0 }, { 194, 209 }, 1.f, 78);
    selectedInputBg = ui::box(menu, { 117, 4 }, { 151, 167 }, 1.f, 78);

    pageLeftBtn = ui::frameButton(menu, "GJ_arrow_01_001.png", { -199, 0 }, 0.55f, this, menu_selector(MacroEditLayer::switchPage));
    pageLeftBtn->setID("left");
    CCSprite* arrow = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
    arrow->setFlipX(true);
    pageRightBtn = ui::button(menu, arrow, { 17, 0 }, 0.55f, this, menu_selector(MacroEditLayer::switchPage));

    saveBtn = ui::textButton(menu, "Apply", { 185, -99 }, 0.5f, this, menu_selector(MacroEditLayer::onSave));
    ui::textButton(menu, "Merge", { 72, -99 }, 0.5f, this, menu_selector(MacroEditLayer::onMerge));
    ui::textButton(menu, "Clear", { 128.5f, -99 }, 0.5f, this, menu_selector(MacroEditLayer::onClear));
    ui::frameButton(menu, "GJ_plusBtn_001.png", { 23.5f, -94 }, 0.45f, this, menu_selector(MacroEditLayer::onAddInput));
    deleteBtn = ui::frameButton(menu, "GJ_deleteSongBtn_001.png", { 23.5f, -64 }, 0.55f, this, menu_selector(MacroEditLayer::onRemoveInput));

    ui::label(menu, "Page", { 23.5f, 108 }, 0.26f);
    pageInput = numberInput(menu, { 23.5f, 91 }, 36, 0.55f, "", "0123456789", 5, [this] { onPageTextChanged(pageInput->getString()); });

    ui::label(menu, "Selected Input", { 117, 73 }, 0.4f, 196);

    // A name, and the value between two arrows. Returns the value's label.
    constexpr float x = 57.f;
    auto row = [&](char const* name, float y, SEL_MenuHandler callback, bool text = true) -> CCLabelBMFont* {
        ui::leftLabel(selectedInputMenu, name, { x, y }, 0.375f);
        ui::frameButton(selectedInputMenu, "edit_leftBtn_001.png", { x + 62, y }, 0.55f, this, callback)->setID("left");
        ui::frameButton(selectedInputMenu, "edit_rightBtn_001.png", { x + 120, y }, 0.55f, this, callback);
        if (!text) return nullptr;

        ui::box(selectedInputMenu, { x + 91, y }, { 140, 60 }, 0.3125f, 90);
        return ui::label(selectedInputMenu, "", { x + 91, y }, 0.375f);
    };

    row("Frame: ", 44.5f, menu_selector(MacroEditLayer::switchFrame), false);
    frameInput = numberInput(selectedInputMenu, { x + 91, 44.5f }, 70, 0.625f, "", "0123456789", 8, [this] { onFrameTextChanged(frameInput->getString()); });
    buttonLabel = row("Button: ", 9.5f, menu_selector(MacroEditLayer::switchButton));
    actionLabel = row("Action: ", -21.5f, menu_selector(MacroEditLayer::switchAction));
    playerLabel = row("Player: ", -52.5f, menu_selector(MacroEditLayer::switchPlayer));

    for (int i = 0; i < 7; i++) {
        separators.push_back(ui::label(menu, "_____________________", { -91, 93.5f - i * 29 }, 1.f, 80, "chatFont.fnt"));
        separators.back()->setColor({ 0, 0, 0 });
    }

    inputs = Global::get().macro.inputs;
    ogInputs = inputs;
    twoPlayers = Macro::usesTwoPlayers(inputs);

    loadPage(1);

    hoveredInput = -2;
    selectInput(0);

    updateSaved();

    editLayer = this;
    centerContent();

    return true;
}

void MacroEditLayer::loadPage(int page) {
    currentPage = page;

    pageInput->setString(std::to_string(currentPage).c_str());

    if (pageMenu)
        pageMenu->removeFromParentAndCleanup(true);
    
    pageMenu = CCMenu::create();
    pageMenu->setID("page-menu");
    m_mainLayer->addChild(pageMenu);

    updatePageInputs(page);

    bool empty = pageInputs.empty();

    noInputsLabel1->setVisible(empty); 
    noInputsLabel2->setVisible(empty);

    selectedInputMenu->setVisible(!empty);

    bool disableArrows = inputs.size() <= 6;

    deleteBtn->getChildByType<CCSprite>(0)->setOpacity(empty ? 130 : 255);
    deleteBtn->setEnabled(!empty);

    pageLeftBtn->getChildByType<CCSprite>(0)->setOpacity((disableArrows && !empty) || inputs.empty() ? 130 : 255);
    pageLeftBtn->setEnabled(!((disableArrows && !empty) || inputs.empty()));

    disableArrows = disableArrows || (empty && !inputs.empty());

    pageRightBtn->getChildByType<CCSprite>(0)->setOpacity(disableArrows ? 130 : 255);
    pageRightBtn->setEnabled(!disableArrows);

    for (int i = 0; i < 7; i++)
        separators[i]->setVisible(i <= pageInputs.size() && !empty);

    if (empty) {
        selectedBg->setVisible(false);
        hoveredBg->setVisible(false);

        selectedInput = -1;
        selectedInputIndex = -1;
        hoveredInput = -1;

        return;
    }

    if (selectedInput == -1)
        selectInput(pageInputs.size() - 1);

    for (size_t i = 0; i < pageInputs.size(); i++) {
        InputText inp = getInputText(pageInputs[i]);
        float y = 78.f - i * 29.f;

        struct { char const* name; std::string const& value; float x; } const columns[] = {
            { "Frame", inp.frame, -153 }, { "Button", inp.button, -112 }, { "Action", inp.action, -69 }, { "Player", inp.player, -31 }
        };
        for (auto const& column : columns) {
            ui::label(pageMenu, column.name, { column.x, y }, 0.525f, 134, "chatFont.fnt");
            ui::label(pageMenu, column.value, { column.x, y - 11 }, 0.55f, 218, "chatFont.fnt");
        }
    }
}

InputText MacroEditLayer::getInputText(input const& input) {
    InputText ret = {
        std::to_string(input.frame),
        input.button >= 1 && input.button <= 6 ? btnNames[input.button - 1] : std::to_string(input.button),
        Macro::isPlayerTwo(input, twoPlayers) ? "Two" : "One",
        input.down ? "Hold" : "Release"
    };

    return ret;
}

void MacroEditLayer::onPageTextChanged(std::string const& text) {
    if (!editLayer || text.empty()) return;

    int page = numFromString<int>(text).unwrapOr(0);

    if (page <= 0) return;

    editLayer->loadPage(page);
    editLayer->reSelectInput();
}

void MacroEditLayer::onFrameTextChanged(std::string const& text) {
    if (!editLayer || text.empty()) return;

    auto frame = numFromString<int>(text);
    if (!frame) return;

    editLayer->changeSelectedInputFrame(frame.unwrap());
}

void MacroEditLayer::updatePageInputs(int page) {

    if (!pageInputs.empty())
        pageInputs.clear();

    for (int i = 0; i < 6; i++) {
        int index = (page - 1) * 6 + i;

        if (index >= inputs.size()) break;

        pageInputs.push_back(inputs[index]);
    }
}

void MacroEditLayer::hoverInput(int input) {
    if (input == selectedInput) return stopHovering();
    if (input >= pageInputs.size()) return stopHovering();

    float y = 72.5f - (29 * input);
    hoveredBg->setPositionY(y);
    hoveredBg->setVisible(true);

    hoveredInput = input;
}

void MacroEditLayer::stopHovering() {
    hoveredBg->setVisible(false);
    hoveredInput = -1;
}

void MacroEditLayer::updateLabels() {
    auto currentInput = inputs[selectedInputIndex];
    InputText inp = getInputText(currentInput);

    frameInput->setString(inp.frame.c_str());
    playerLabel->setString(inp.player.c_str());
    buttonLabel->setString(inp.button.c_str());

    actionLabel->setString(inp.action.c_str());
    actionLabel->limitLabelWidth(33.f, 1.f, 0.01f);
    actionLabel->updateLabel();
}

void MacroEditLayer::selectInput(int input) {
    if (hoveredInput == -1 || hoveredInput == selectedInput || selectedInput == input) return;

    if (hoveredInput == -2)
        hoveredInput = -1;

    if (pageInputs.empty()) return;

    if (input >= pageInputs.size())
        input = pageInputs.size() - 1;

    float y = 72.5f - (29 * input);
    selectedBg->setPositionY(y);
    selectedBg->setVisible(true);

    selectedInput = input;
    selectedInputIndex = (currentPage - 1) * 6 + input;
    
    updateLabels();    
    flashSelected();
}

void MacroEditLayer::reSelectInput() {
    int prevSelected = selectedInput;

    selectedInput = -1;
    selectedInputIndex = -1;
    hoveredInput = -2;

    selectInput(prevSelected);
}

int MacroEditLayer::getSum(CCObject* obj) {
    if (std::string_view(static_cast<CCNode*>(obj)->getID()) == "left")
        return -1;
        
    return 1;
}

void MacroEditLayer::switchPage(CCObject* obj) {
    int sum = getSum(obj);

    currentPage += sum;

    int lastPage = inputs.size() / 6;
    bool empty = pageInputs.empty();

    if (inputs.size() != lastPage * 6)
        lastPage++;

    if (currentPage == 0 || empty) {
        currentPage = lastPage;
    }
    else if (currentPage >= lastPage + 1) {
        currentPage = 1;
    }

    loadPage(currentPage);
    reSelectInput();
    
    if (empty)
        selectInput(5);
}

void MacroEditLayer::switchFrame(CCObject* obj) {
    auto input = inputs[selectedInputIndex];
    
    int sum = getSum(obj);

    if (input.frame == 0 && sum == -1) return;

    changeSelectedInputFrame(input.frame + sum);
}

void MacroEditLayer::changeSelectedInputFrame(int frame) {
    if (selectedInputIndex < 0 || selectedInputIndex >= static_cast<int>(inputs.size())) return;

    size_t addedAt = selectedInputIndex;
    auto input = inputs[addedAt];
    int before = input.frame;
    input.frame = frame;

    // Moves past the inputs in between, never past ones of the frame it lands on:
    // a press and a release that end up on the same frame keep their order.
    inputs.erase(inputs.begin() + addedAt);
    if (frame > before)
        while (addedAt < inputs.size() && static_cast<int>(inputs[addedAt].frame) < frame) addedAt++;
    else
        while (addedAt > 0 && static_cast<int>(inputs[addedAt - 1].frame) > frame) addedAt--;
    inputs.insert(inputs.begin() + addedAt, input);

    int co = addedAt / 6;
    int newPage = co + 1;
    int newSelected = addedAt - co * 6;

    loadPage(newPage);

    selectedInput = newSelected;
    reSelectInput();
    updateSaved();
}

void MacroEditLayer::switchButton(CCObject* obj) {
    int sum = getSum(obj);

    auto& input = inputs[selectedInputIndex];
    
    input.button += sum;

    if (input.button == 0) input.button = 3;   
    if (input.button == 4) input.button = 1; 

    loadPage(currentPage);
    reSelectInput();
    updateSaved();
}

void MacroEditLayer::switchAction(CCObject* obj) {
    auto& input = inputs[selectedInputIndex];

    input.down = !input.down;

    loadPage(currentPage);
    reSelectInput();
    updateSaved();
}

void MacroEditLayer::switchPlayer(CCObject* obj) {
    auto& input = inputs[selectedInputIndex];

    input.player2 = !input.player2;

    loadPage(currentPage);
    reSelectInput();
    updateSaved();
}

void MacroEditLayer::flashSelected() {
    if (!selectedBg->isVisible()) return;

    CCTintTo* tintTo = CCTintTo::create(0.05f, 247, 255, 140);
    CCTintTo* tintFrom = CCTintTo::create(0.35f, 232, 255, 0);

    CCFadeTo* fadeTo = CCFadeTo::create(0.05f, 100);
    CCFadeTo* fadeFrom = CCFadeTo::create(0.35f, 44);

    CCSequence* colorSeq = CCSequence::create(tintTo, tintFrom, nullptr);
    CCSequence* opacitySeq = CCSequence::create(fadeTo, fadeFrom, nullptr);

    CCSpawn* spawn = CCSpawn::create(colorSeq, opacitySeq, nullptr);

    selectedBg->runAction(spawn);

    tintTo = CCTintTo::create(0.05f, 20, 20, 20);
    tintFrom = CCTintTo::create(0.35f, 0, 0, 0);

    selectedInputBg->runAction(CCSequence::create(tintTo, tintFrom, nullptr));
}

void MacroEditLayer::onAddInput(CCObject*) {
    if (inputs.empty()) {
        inputs.push_back({1, 1, Macro::playerFlag(true, twoPlayers), true});
        loadPage(1);

        hoveredInput = -2;
        selectInput(0);

        return updateSaved();
    }

    if (pageInputs.empty()) {
        int lastPage = inputs.size() / 6;

        if (inputs.size() != lastPage * 6)
            lastPage++;

        loadPage(lastPage);

        if (pageInputs.empty()) return updateSaved();

        hoveredInput = -2;
        selectInput(pageInputs.size() - 1);
    }

    auto input = inputs[selectedInputIndex];
    input.frame++;

    inputs.insert(inputs.begin() + (selectedInputIndex + 1), input);

    if (selectedInput == 5) {
        loadPage(currentPage + 1);

        hoveredInput = -2;
        selectInput(0);
        flashSelected();

        return updateSaved();
    }

    hoveredInput = -2;
    loadPage(currentPage);
    selectInput(selectedInput + 1);
    updateSaved();
}

void MacroEditLayer::onRemoveInput(CCObject*) {
    if (inputs.empty() || pageInputs.empty() || selectedInput == -1) return;

    inputs.erase(inputs.begin() + selectedInputIndex);

    loadPage(currentPage);
    reSelectInput();

    while (pageInputs.empty() && currentPage != 1) {
        loadPage(currentPage - 1);
        selectedInput != 5 ? selectInput(5) : reSelectInput();
    }

    if (inputs.empty()) {
        CCTintTo* tintTo = CCTintTo::create(0.05f, 20, 20, 20);
        CCTintTo* tintFrom = CCTintTo::create(0.35f, 0, 0, 0);

        selectedInputBg->runAction(CCSequence::create(tintTo, tintFrom, nullptr));
        listBg->runAction(CCSequence::create(tintTo, tintFrom, nullptr));
    }
    
    updateSaved();
}

void MacroEditLayer::onSave(CCObject*) {
    std::string extension = Global::get().macro.frameFixes.empty() || inputs.empty() ? "." : " \n<cr>All Frame Fixes will be removed</c>.";

    geode::createQuickPopup(
        "Apply",
        "Apply <cl>changes</c> to current macro?" + extension,
        "Cancel", "Yes",
        [this](auto, bool btn2) {
            if (!btn2) return;

            auto& g = Global::get();
            g.macro.frameFixes.clear();
            g.macro.holdStates.clear();
            g.macro.hasHoldStates = false;
            g.macro.inputs = this->inputs;

            this->saved = true;

            onClose(nullptr);

            if (g.layer) static_cast<RecordLayer*>(g.layer)->onClose(nullptr);

            RecordLayer::openMenu(true);
            MacroEditLayer::open(true);

            Notification::create("Applied", NotificationIcon::Success)->show();
        }
    );
}

void MacroEditLayer::toggleSaveButton(bool toggle) {
    ButtonSprite* btnSpr = saveBtn->getChildByType<ButtonSprite>(0);
    CCScale9Sprite* spr = btnSpr->getChildByType<CCScale9Sprite>(0);
    CCLabelBMFont* lbl = btnSpr->getChildByType<CCLabelBMFont>(0);

    saveBtn->setEnabled(toggle);
    spr->setOpacity(toggle ? 255 : 130);
    lbl->setOpacity(toggle ? 255 : 130);
}

void MacroEditLayer::updateSaved() {
    saved = inputs == ogInputs;

    notSavedLabel->setVisible(!saved);
    toggleSaveButton(!saved);

    inputCountLbl->setString(fmt::format("Inputs: {}", inputs.size()).c_str());
}

void MacroEditLayer::onClear(CCObject*) {
    if (inputs.empty()) return;

    geode::createQuickPopup(
        "Clear",
        "Clear <cy>" + std::to_string(inputs.size()) + "</c> macro actions?",
        "Cancel", "Yes",
        [this](auto, bool btn2) {
            if (btn2) {
                inputs.clear();
                loadPage(1);
                updateSaved();
            }
        }
    );
}

void MacroEditLayer::onMerge(CCObject*) {
    if (auto* layer = Global::get().layer) LoadMacroLayer::open(layer, this, false);
    else onClose(nullptr);
}

void MacroEditLayer::mergeMacro(std::vector<input> mergeInputs, bool players[2], bool overwrite) {
    if (mergeInputs.empty()) return;

    std::vector<input> actualInputs;
    int endFrame[2] = {0, 0};

    for (input inp : mergeInputs) {
        if (players[static_cast<int>(inp.player2)])
            actualInputs.push_back(inp);
    }

    for (int i = 0; i < 2; i++) {
        for (int j = mergeInputs.size() - 1; j >= 0; j--) {
            if (!players[i]) break;
            input inp = mergeInputs[j];
            if (static_cast<int>(inp.player2) != i) continue;
            endFrame[i] = inp.frame;
            break;
        }
    }

    if (overwrite) {
        int startFrame[2] = {0, 0};

        for (int i = 0; i < 2; i++) {
            for (input inp : mergeInputs) {
                if (!players[i]) break;
                if (static_cast<int>(inp.player2) != i) continue;
                startFrame[i] = inp.frame;
                break;
            }
        }

        auto condition = [startFrame, endFrame, players](const input& element) {
            int p = static_cast<int>(element.player2);
            return element.frame >= startFrame[p] && element.frame <= endFrame[p] && players[p];
        };
    
        auto newEnd = std::remove_if(inputs.begin(), inputs.end(), condition);
    
        inputs.erase(newEnd, inputs.end());
    }

    std::vector<input> mergedVector;
    mergedVector.resize(inputs.size() + actualInputs.size());
    std::merge(actualInputs.begin(), actualInputs.end(), inputs.begin(), inputs.end(), mergedVector.begin());

    inputs = std::move(mergedVector);

    // Show where the merged part ends. Always, since what was selected may be gone.
    int lastFrame = std::max(endFrame[0], endFrame[1]);
    int shown = 0;
    while (shown + 1 < static_cast<int>(inputs.size()) && static_cast<int>(inputs[shown + 1].frame) <= lastFrame) shown++;

    loadPage(shown / 6 + 1);

    selectedInput = -1;
    hoveredInput = -2;
    selectInput(shown % 6);

    updateSaved();
}