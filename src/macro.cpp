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

bool Macro::usesTwoPlayers(std::vector<input> const& inputs) {
    GJBaseGameLayer* layer = PlayLayer::get();
    if (!layer) layer = LevelEditorLayer::get();
    if (layer && layer->m_levelSettings) return layer->m_levelSettings->m_twoPlayerMode;

    // No level to ask: one-player macros only have false.
    return std::any_of(inputs.begin(), inputs.end(), [](input const& in) { return in.player2; });
}

void Macro::autoSave(GJGameLevel* level, int number, bool overwrite) {
    if (!level) level = PlayLayer::get() != nullptr ? PlayLayer::get()->m_level : nullptr;
    if (!level) return;

    std::string levelname = level->m_levelName;
    std::filesystem::path autoSavesPath = Utils::getPathSetting("autosaves_folder");
    std::filesystem::path path = autoSavesPath / Utils::toPath(fmt::format("autosave_{}_{}", Utils::safeFileName(levelname), number));

    std::error_code ec;
    if (!std::filesystem::exists(autoSavesPath, ec)) return;

    std::string username = GJAccountManager::sharedState() != nullptr ? GJAccountManager::sharedState()->m_username : "";
    int result = Macro::save(username, fmt::format("AutoSave {} in level {}", number, levelname), Utils::toUtf8(path), false, overwrite);

    if (result != 0)
        log::warn("Failed to autosave macro. ID: {}. Path: {}", result, Utils::toUtf8(path));
}

void Macro::tryAutosave(GJGameLevel* level, CheckpointObject* cp) {
    auto& g = Global::get();

    if (g.state != state::recording) return;
    if (!g.autosaveEnabled) return;
    if (!g.checkpoints.contains(cp)) return;
    if (g.checkpoints[cp].frame < g.lastAutoSaveFrame) return;

    // Takes the place of this session's previous one.
    autoSave(level, g.currentSession, true);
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
    g.macro.botInfo.version = Mod::get()->getVersion().toVString();
    g.macro.gameVersion = GEODE_GD_VERSION;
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
    std::error_code ec;

    // Without overwrite, an existing name gets " (1)", " (2)"... appended.
    while (!overwrite && std::filesystem::exists(Utils::toPath(path + extension), ec)) {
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

    // Fixes are written in the compact block unless the old layout is asked for
    // (older versions of the bot only read that one).
    g.macro.compactFixes = !g.mod->getSettingValue<bool>("macro_legacy_fixes");

    auto data = g.macro.exportData(json);

    log::info("Macro saved: {} inputs, {} frame fixes, {} bytes ({})", g.macro.inputs.size(), g.macro.frameFixes.size(), data.size(),
        json ? "json" : (g.macro.compactFixes ? "compact fixes" : "old fix layout"));

    // Written next to the old file and then swapped with it, so a crash or a full
    // disk halfway can't take the previous version of the macro with it.
    auto written = utils::file::writeBinarySafe(Utils::fromStd(Utils::toPath(path)), data);
    if (written.isErr()) {
        log::error("Couldn't save the macro to {}: {}", path, written.unwrapErr());
        return 20;
    }

    return 0;
}

bool Macro::readFile(std::filesystem::path const& path, Macro& macro) {
    auto read = utils::file::readBinary(Utils::fromStd(path));
    if (read.isErr()) {
        log::warn("Couldn't read {}: {}", Utils::toUtf8(path), read.unwrapErr());
        return false;
    }

    auto data = std::move(read).unwrap();
    Macro loaded = path.extension() == ".xd"
        ? Macro::XDtoGDR(std::string(data.begin(), data.end()))
        : Macro::importData(data);

    if (loaded.inputs.empty()) {
        log::warn("No inputs found in {} ({} bytes)", Utils::toUtf8(path), data.size());
        return false;
    }

    macro = std::move(loaded);
    return true;
}

Macro Macro::XDtoGDR(std::string const& text) {

    Macro newMacro;
    newMacro.author = "N/A";
    newMacro.description = "N/A";
    newMacro.gameVersion = GEODE_GD_VERSION;

    float fpsMultiplier = 1.f;

    // 0 for anything that isn't a number.
    auto number = [](std::string const& str) {
        return geode::utils::numFromString<float>(str).unwrapOr(0.f);
    };

    for (std::string& line : Utils::splitByChar(text, '\n')) {
        while (!line.empty() && std::isspace(static_cast<unsigned char>(line.back()))) line.pop_back();
        if (line.empty()) continue;

        std::vector<std::string> action = Utils::splitByChar(line, '|');

        if (action.size() < 4) {
            if (action[0] == "android")
                fpsMultiplier = 4.f;
            else if (float fps = number(action[0]); fps > 0.f)
                fpsMultiplier = 240.f / fps;

            continue;
        }

        // Not a line of a macro.
        auto recorded = geode::utils::numFromString<int>(action[0]);
        if (!recorded) continue;

        int frame = static_cast<int>(round(recorded.unwrap() * fpsMultiplier));
        int button = geode::utils::numFromString<int>(action[2]).unwrapOr(1);
        bool hold = action[1] == "1";
        bool player2 = action[3] == "1";
        bool posOnly = action.size() > 4 && action[4] == "1";

        if (!posOnly)
            newMacro.inputs.push_back(input(frame, button, player2, hold));
        else if (action.size() > 12) {
            cocos2d::CCPoint p1Pos = ccp(number(action[5]), number(action[6]));
            cocos2d::CCPoint p2Pos = ccp(number(action[11]), number(action[12]));

            newMacro.frameFixes.push_back({ frame, {p1Pos, 0.f, false}, {p2Pos, 0.f, false} });
        }
    }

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
