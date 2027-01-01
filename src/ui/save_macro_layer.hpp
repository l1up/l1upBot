#pragma once

#include "popup.hpp"

class SaveMacroLayer : public BotPopup {

    TextInput* authorInput = nullptr;
    TextInput* descInput = nullptr;
    TextInput* nameInput = nullptr;

    CCMenuItemToggler* jsonToggle = nullptr;

private:

    bool setup() {
        Utils::setBackgroundColor(m_bgSprite);

        setTitle("Save Macro");
        centerContent();

        CCMenu* menu = CCMenu::create();
        m_mainLayer->addChild(menu);

        nameInput = TextInput::create(104, "Name", "chatFont.fnt");
        nameInput->setPosition({ -61, 42 });
        nameInput->setString(Global::get().macro.levelInfo.name);
        menu->addChild(nameInput);

        authorInput = TextInput::create(104, "Author", "chatFont.fnt");
        authorInput->setPosition({ 61, 42 });
        authorInput->setString(GJAccountManager::sharedState()->m_username.c_str());
        menu->addChild(authorInput);
        ui::label(menu, "(optional)", { 61, 20 }, 0.575f, 73, "chatFont.fnt");

        descInput = TextInput::create(226, "Description (optional)", "chatFont.fnt");
        descInput->setPositionY(-8);
        menu->addChild(descInput);

        ui::textButton(menu, "Save", { 0, -56 }, 0.725f, this, menu_selector(SaveMacroLayer::onSave));

        jsonToggle = ui::toggle(menu, { -124, -78 }, 0.575f, this, nullptr);
        ui::label(menu, "JSON", { -97, -77.5f }, 0.375f);

        return true;
    }

public:

    STATIC_CREATE(SaveMacroLayer, 285, 194)
    
    static void open() {
        if (Global::get().macro.inputs.empty())
            return FLAlertLayer::create("Save Macro", "You can't save an <cl>empty</c> macro.", "Ok")->show();

        std::filesystem::path path = Utils::getPathSetting("macros_folder");

        if (!std::filesystem::exists(path)) {
            if (!utils::file::createDirectoryAll(Utils::fromStd(path)).isOk())
                return FLAlertLayer::create("Error", ("There was an error getting the folder \"" + Utils::toUtf8(path) + "\". ID: 10").c_str(), "Ok")->show();
        }

        SaveMacroLayer* layerReal = create();
        layerReal->m_noElasticity = true;
        layerReal->show();
    }

    void onSave(CCObject*) {
        std::string macroName = nameInput->getString();
        if (macroName == "")
            return FLAlertLayer::create("Save Macro", "Give a <cl>name</c> to the macro.", "Ok")->show();

        std::filesystem::path path = Utils::getPathSetting("macros_folder") / Utils::toPath(Utils::safeFileName(macroName));
        std::string author = authorInput->getString();
        std::string desc = descInput->getString();

        // Saving with the name of an existing macro replaces that file.
        int result = Macro::save(author, desc, Utils::toUtf8(path), jsonToggle->isToggled(), true);

        if (result != 0)
            return FLAlertLayer::create("Error", "There was an error saving the macro. ID: " + std::to_string(result), "Ok")->show();

        this->keyBackClicked();
        Notification::create("Macro Saved", NotificationIcon::Success)->show();
    }

};