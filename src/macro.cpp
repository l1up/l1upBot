#include "includes.hpp"
#include "ui/record_layer.hpp"
#include "ui/game_ui.hpp"

#include <Geode/modify/PlayLayer.hpp>

void Macro::recordAction(int frame, int button, bool player2, bool hold) {
    PlayLayer* pl = PlayLayer::get();
    if (!pl) return;

    auto& g = Global::get();

    if (g.macro.inputs.empty())
        Macro::updateInfo(pl);

    g.macro.framerate = Global::getTPS();

    if (Macro::flipControls())
      player2 = !player2;

    g.macro.inputs.push_back(input(frame + g.deathOffset, button, player2, hold));
}

void Macro::recordFrameFix(int frame, PlayerObject* p1, PlayerObject* p2) {
    float p1Rotation = p1->getRotation();
    float p2Rotation = p2->getRotation();

    while (p1Rotation < 0 || p1Rotation > 360)
      p1Rotation += p1Rotation < 0 ? 360.f : -360.f;
    
    while (p2Rotation < 0 || p2Rotation > 360)
      p2Rotation += p2Rotation < 0 ? 360.f : -360.f;

    gdr::FrameData d1 { p1->getPosition(), p1Rotation };
    gdr::FrameData d2 { p2->getPosition(), p2Rotation };
    d1.hasVel = d2.hasVel = true;
    d1.yVel = p1->m_yVelocity;
    d2.yVel = p2->m_yVelocity;
    d1.xVel = p1->m_platformerXVelocity;
    d2.xVel = p2->m_platformerXVelocity;

    Global::get().macro.frameFixes.push_back({ frame + Global::get().deathOffset, d1, d2 });
}

bool Macro::flipControls() {
    GJBaseGameLayer* pl = Global::activeLayer();
    if (!pl) return GameManager::get()->getGameVariable("0010");

    return pl->m_levelSettings->m_platformerMode ? false : GameManager::get()->getGameVariable("0010");
}

void Macro::autoSave(GJGameLevel* level, int number) {
    if (!level) level = PlayLayer::get() != nullptr ? PlayLayer::get()->m_level : nullptr;
    if (!level) return;

    std::string levelname = level->m_levelName;
    std::filesystem::path autoSavesPath = Utils::getPathSetting("autosaves_folder");
    std::filesystem::path path = autoSavesPath / fmt::format("autosave_{}_{}", levelname, number);

    if (!std::filesystem::exists(autoSavesPath)) return;

    std::string username = GJAccountManager::sharedState() != nullptr ? GJAccountManager::sharedState()->m_username : "";
    int result = Macro::save(username, fmt::format("AutoSave {} in level {}", number, levelname), path.string());

    if (result != 0)
        log::debug("Failed to autosave macro. ID: {}. Path: {}", result, path);
}

void Macro::tryAutosave(GJGameLevel* level, CheckpointObject* cp) {
    auto& g = Global::get();

    if (g.state != state::recording) return;
    if (!g.autosaveEnabled) return;
    if (!g.checkpoints.contains(cp)) return;
    if (g.checkpoints[cp].frame < g.lastAutoSaveFrame) return;

    std::filesystem::path autoSavesPath = Utils::getPathSetting("autosaves_folder");

    if (!std::filesystem::exists(autoSavesPath))
        return log::debug("Failed to access auto saves path.");

    std::string levelname = level->m_levelName;
    std::filesystem::path path = autoSavesPath / fmt::format("autosave_{}_{}", levelname, g.currentSession);
    std::error_code ec;
    std::filesystem::remove(path.string() + ".gdr", ec); // Remove previous save
    if (ec) log::warn("Failed to remove previous autosave");

    autoSave(level, g.currentSession);

}

void Macro::updateInfo(PlayLayer* pl) {
    if (!pl) return;

    auto& g = Global::get();

    GJGameLevel* level = pl->m_level;
    if (level->m_lowDetailModeToggled != g.macro.ldm)
        g.macro.ldm = level->m_lowDetailModeToggled;

    int id = level->m_levelID.value();
    if (id != g.macro.levelInfo.id)
        g.macro.levelInfo.id = id;

    std::string name = level->m_levelName;
    if (name != g.macro.levelInfo.name)
        g.macro.levelInfo.name = name;

    std::string author = GJAccountManager::sharedState()->m_username;
    if (g.macro.author != author)
        g.macro.author = author;

    if (g.macro.author == "")
        g.macro.author = "N/A";

    g.macro.botInfo.name = l1upBotName;
    g.macro.botInfo.version = l1upBotVersion;
    g.macro.xdBotMacro = true;
}

void Macro::updateTPS() {
    auto& g = Global::get();

    // Playing a macro switches the bot's TPS to the macro's.
    if (g.state == state::playing && !g.macro.inputs.empty()) {
        float macroTPS = g.macro.framerate >= 240.f ? g.macro.framerate : 240.f;

        if (std::abs(macroTPS - Global::getTPS()) > 0.01f) {
            Global::setTPS(macroTPS);
            Notification::create(
                fmt::format("TPS set to {} to match the macro", Utils::getSimplifiedString(fmt::format("{:.2f}", macroTPS))),
                NotificationIcon::Info, 2.5f
            )->show();
        }
    }

    if (g.layer) static_cast<RecordLayer*>(g.layer)->updateTPS();
}

int Macro::save(std::string author, std::string desc, std::string path, bool json, bool overwrite) {
    auto& g = Global::get();

    if (g.macro.inputs.empty()) return 31;

    std::string extension = json ? ".gdr.json" : ".gdr";

    int iterations = 0;

    // Without overwrite, an existing name gets " (1)", " (2)"... appended.
    while (!overwrite && std::filesystem::exists(path + extension)) {
        iterations++;

        if (iterations > 1) {
            int length = 3 + std::to_string(iterations - 1).length();
            path.erase(path.length() - length, length);
        }

        path += fmt::format(" ({})", std::to_string(iterations));
    }

    path += extension;

    log::debug("Saving macro to path: {}", path);

    g.macro.author = author;
    g.macro.description = desc;
    g.macro.duration = g.macro.inputs.back().frame / g.macro.framerate;

#ifdef GEODE_IS_WINDOWS
    std::wstring widePath = Utils::widen(path);

    if (widePath == L"Widen Error")
        return 30;
#endif

    std::ofstream f(Utils::toPath(path), std::ios::binary);

    if (!f)
        f.open(path, std::ios::binary);

    if (!f)
        return 20;

    // Fixes are written in the compact block unless the old layout is asked for
    // (older versions of the bot only read that one).
    g.macro.compactFixes = !g.mod->getSettingValue<bool>("macro_legacy_fixes");

    auto data = g.macro.exportData(json);

    log::info("Macro saved: {} inputs, {} frame fixes, {} bytes ({})", g.macro.inputs.size(), g.macro.frameFixes.size(), data.size(),
        json ? "json" : (g.macro.compactFixes ? "compact fixes" : "old fix layout"));

    f.write(reinterpret_cast<const char*>(data.data()), data.size());

    if (!f) {
        f.close();
        return 21;
    }

    if (!f)
        return 22;

    f.close();

    return 0;
}

bool Macro::loadXDFile(std::filesystem::path path) {

    Macro newMacro = Macro::XDtoGDR(path);
    if (newMacro.description == "fail")
        return false;

    Global::get().macro = newMacro;
    return true;
}

Macro Macro::XDtoGDR(std::filesystem::path path) {

    Macro newMacro;
    newMacro.author = "N/A";
    newMacro.description = "N/A";
    newMacro.gameVersion = GEODE_GD_VERSION;

    std::ifstream file(path);
    std::string line;

    if (!file.is_open()) {
        newMacro.description = "fail";
        return newMacro;
    }

    bool firstIt = true;
    bool andr = false;

    float fpsMultiplier = 1.f;

    while (std::getline(file, line)) {
        std::string item;
        std::stringstream ss(line);
        std::vector<std::string> action;

        while (std::getline(ss, item, '|'))
            action.push_back(item);

        if (action.size() < 4) {
            if (action[0] == "android")
                fpsMultiplier = 4.f;
            else {
                int fps = std::stoi(action[0]);
                fpsMultiplier = 240.f / fps;
            }

            continue;
        }

        int frame = static_cast<int>(round(std::stoi(action[0]) * fpsMultiplier));
        int button = std::stoi(action[2]);
        bool hold = action[1] == "1";
        bool player2 = action[3] == "1";
        bool posOnly = action[4] == "1";

        if (!posOnly)
            newMacro.inputs.push_back(input(frame, button, player2, hold));
        else {
            cocos2d::CCPoint p1Pos = ccp(std::stof(action[5]), std::stof(action[6]));
            cocos2d::CCPoint p2Pos = ccp(std::stof(action[11]), std::stof(action[12]));

            newMacro.frameFixes.push_back({ frame, {p1Pos, 0.f, false}, {p2Pos, 0.f, false} });
        }
    }

    file.close();

    return newMacro;

}

void Macro::resetDeathState() {
    auto& g = Global::get();
    g.deathOffset = 0;
    g.currentDeath = 0;
    g.deathRestart = false;
}

void Macro::resetVariables() {
    auto& g = Global::get();

    g.ignoreFrame = -1;
    g.ignoreJumpButton = -1;

    g.delayedFrameReleaseMain[0] = -1;
    g.delayedFrameReleaseMain[1] = -1;

    g.delayedFrameInput[0] = -1;
    g.delayedFrameInput[1] = -1;

    g.addSideHoldingMembers[0] = false;
    g.addSideHoldingMembers[1] = false;
    for (int x = 0; x < 2; x++) {
        for (int y = 0; y < 2; y++)
            g.delayedFrameRelease[x][y] = -1;
    }
}

void Macro::resetState(bool cp) {
    auto& g = Global::get();

    g.restart = false;
    g.state = state::none;

    if (!cp)
        g.checkpoints.clear();

    Interface::updateLabels();

    Macro::resetVariables();
}

void Macro::togglePlaying() {
    if (Global::hasIncompatibleMods()) return;

    auto& g = Global::get();
    
    if (g.layer) {
        static_cast<RecordLayer*>(g.layer)->playing->toggle(Global::get().state != state::playing);
        static_cast<RecordLayer*>(g.layer)->togglePlaying(nullptr);
    } else {
        RecordLayer* layer = RecordLayer::create();
        layer->togglePlaying(nullptr);
        layer->onClose(nullptr);
    }
}

void Macro::endContinue() {
    auto& g = Global::get();
    g.continuing = false;
    g.continueSession = false;
}

bool Macro::startContinue() {
    auto& g = Global::get();
    PlayLayer* pl = PlayLayer::get();

    auto fail = [](char const* msg) {
        Notification::create(msg, NotificationIcon::Warning)->show();
        return false;
    };

    if (!pl) return fail("Open a level first");
    if (g.macro.inputs.empty()) return fail("Load a macro first");
    if (!isOwnBot(g.macro.botInfo.name)) return fail("Continue only works with macros made with this bot");
    if (pl->m_isPracticeMode && !g.macro.deaths.empty()) return fail("Macros with recorded deaths can't be continued in practice mode");
    if (pl->m_levelEndAnimationStarted) return fail("Restart the level first");
    if (Global::hasIncompatibleMods()) return false;

    endContinue();

    if (g.state != state::none) {
        g.state = state::none;
        Macro::resetVariables();
        if (g.layer) {
            static_cast<RecordLayer*>(g.layer)->recording->toggle(false);
            static_cast<RecordLayer*>(g.layer)->playing->toggle(false);
        }
    }

    // Start from the very beginning, not an old checkpoint.
    if (pl->m_isPracticeMode) {
        pl->removeAllCheckpoints();
        g.checkpoints.clear();
    }

    Macro::togglePlaying();
    if (g.state != state::playing) return false;

    g.continuing = true;
    // Fix data makes the fast-forward land exactly where the recording ended.
    if (g.macro.frameFixes.empty())
        Notification::create("Continuing (old macro without fix data, may drift)", NotificationIcon::Warning, 2.f)->show();
    else
        Notification::create("Continuing macro...", NotificationIcon::Loading, 1.f)->show();
    return true;
}

void Macro::finishContinue(PlayLayer* pl) {
    auto& g = Global::get();
    g.continuing = false;

    Global::updatePitch(1.f);

    // Practice: checkpoint right here, so dying brings you back to this point.
    if (pl->m_isPracticeMode)
        pl->markCheckpoint();

    // Music ran at normal pitch during the fast part; put it where it belongs.
    if (!pl->m_isPracticeMode) {
        FMODAudioEngine* fmod = FMODAudioEngine::sharedEngine();
        int musicTime = static_cast<int>((static_cast<float>(pl->m_gameState.m_levelTime) + pl->m_levelSettings->m_songOffset) * 1000.f) + fmod->m_musicOffset;
        if (musicTime > 0) fmod->setMusicTimeMS(musicTime, true, 0);
    }

    g.state = state::recording;
    Macro::resetVariables();

    // Normal mode: on death / restart, the macro is replayed up to here again.
    g.continueSession = true;
    g.continueInputs = g.macro.inputs.size();
    g.continueFrameFixes = g.macro.frameFixes.size();
    g.continueDeaths = g.macro.deaths.size();
    g.continueHoldStates = g.macro.holdStates.size();

    if (g.layer) {
        static_cast<RecordLayer*>(g.layer)->playing->toggle(false);
        static_cast<RecordLayer*>(g.layer)->recording->toggle(true);
    }

    Interface::updateLabels();

    if (!pl->m_isPaused)
        pl->pauseGame(false);

    Notification::create("Macro finished, now recording", NotificationIcon::Success, 1.5f)->show();
}

void Macro::toggleRecording() {
    if (Global::hasIncompatibleMods()) return;
    
    auto& g = Global::get();
    
    if (g.layer) {
        static_cast<RecordLayer*>(g.layer)->recording->toggle(Global::get().state != state::recording);
        static_cast<RecordLayer*>(g.layer)->toggleRecording(nullptr);
    } else {
        RecordLayer* layer = RecordLayer::create();
        layer->toggleRecording(nullptr);
        layer->onClose(nullptr);
    }
}
