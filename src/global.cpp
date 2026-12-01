#include "ui/record_layer.hpp"
#include "ui/game_ui.hpp"

#include <Geode/modify/CCTextInputNode.hpp>

#ifdef GEODE_IS_WINDOWS
#endif

#include <random>

class $modify(CCTextInputNode) {

    bool ccTouchBegan(cocos2d::CCTouch * v1, cocos2d::CCEvent * v2) {
        if (this->getID() == "disabled-input"_spr) return false;

        return CCTextInputNode::ccTouchBegan(v1, v2);
    }

    // Remember which input has the keyboard, so a screen that closes while an
    // input is still focused can't leave the keyboard stuck on it.
    bool onTextFieldAttachWithIME(cocos2d::CCTextFieldTTF * field) {
        bool result = CCTextInputNode::onTextFieldAttachWithIME(field);
        Global::setFocusedInput(this);
        return result;
    }

    bool onTextFieldDetachWithIME(cocos2d::CCTextFieldTTF * field) {
        bool result = CCTextInputNode::onTextFieldDetachWithIME(field);
        if (Global::get().focusedInput == this) Global::setFocusedInput(nullptr);
        return result;
    }
};

void Global::setFocusedInput(CCTextInputNode* node) {
  auto& g = Global::get();
  if (g.focusedInput == node) return;

  if (node) node->retain();
  CCTextInputNode* old = g.focusedInput;
  g.focusedInput = node;
  if (old) old->release();
}

// onlyIfStale: only when the focused input is no longer on screen (its popup
// was closed or replaced while it was still typing).
void Global::releaseInputFocus(bool onlyIfStale) {
  auto& g = Global::get();
  CCTextInputNode* node = g.focusedInput;
  if (!node) return;
  if (onlyIfStale && node->isRunning()) return;

  g.focusedInput = nullptr;

  // Its owner may already be gone, so no callbacks into it.
  node->setDelegate(nullptr);
  node->detachWithIME();
  node->onClickTrackNode(false);
  node->release();

  if (onlyIfStale)
    geode::log::info("Released the keyboard from a text input that was closed while focused");
}

struct IncompatibleSetting {
  std::string ID;
  bool incompatValue;
  bool isModToggle = false;
  bool isSavedValue = false;
};

struct IncompatibleMod {
  std::string ID;
  bool canBeDisabled;
  std::vector<IncompatibleSetting> incompatSettings;
};

const std::vector<IncompatibleMod> incompatibleMods {
  { "syzzi.click_between_frames", true, { {"soft-toggle", false, true }, { "actual-delta", true } } },
  { "alphalaneous.click_after_frames", true, { { "soft-toggle", false, true } } },
  { "thesillydoggo.qolmod", true, { { "tps-bypass_enabled", true, false, true } } },
  // { "zmx.cbf-lite", false, {  } }
};

bool Global::hasIncompatibleMods() {
  std::vector<std::string> modsToDisable;
  std::vector<std::string> settingsToDisable;

  // The bot runs its own TPS bypass, so a mod menu's one must be off.
  if (Mod* mod = Loader::get()->getLoadedMod("firee.prism")) {
    auto json = mod->getSavedValue<matjson::Value>("values");
    for (const auto& obj : json.asArray().unwrap()) {

      if (obj["name"].asString().unwrapOrDefault() != "TPS Bypass") continue;

      if (obj["value"].asInt().unwrapOrDefault() != 240)
        settingsToDisable.push_back("<cr>TPS Bypass (Prism Menu)</c>");

      break;

    }
  }

  #ifdef GEODE_IS_WINDOWS

  if (Mod* mod = Loader::get()->getLoadedMod("tobyadd.gdh")) {
    std::filesystem::path configPath = mod->getSaveDir() / "config.json";
	  using namespace nlohmann;

    if (std::filesystem::exists(configPath)) {
      std::ifstream jsonFile(configPath);
      if (jsonFile.is_open()) {
        json jsonData;
        jsonFile >> jsonData;
        if (jsonData.contains("tps_enabled")) {
          if (jsonData["tps_enabled"])
            settingsToDisable.push_back("<cr>TPS Bypass (GDH)</c>");
        }
      }
    }
  }

  #else

  if (Mod* mod = Loader::get()->getLoadedMod("tobyadd.gdh_mobile")) {
    std::filesystem::path configPath = mod->getSaveDir() / "config.json";
	  using namespace nlohmann;
    
    if (std::filesystem::exists(configPath)) {
      std::ifstream jsonFile(configPath);
      if (jsonFile.is_open()) {
        json jsonData;
        jsonFile >> jsonData;
        if (jsonData.contains("fps_value")) {
          if (jsonData["fps_value"] != 240)
            settingsToDisable.push_back("<cr>TPS Bypass (GDH)</c>");
        }
      }
    }
  }

  #endif

  for (IncompatibleMod incompatMod : incompatibleMods) {
    Mod* mod = Loader::get()->getLoadedMod(incompatMod.ID);

    if (!mod) continue;

    std::string modName = mod->getName();

    if (!incompatMod.canBeDisabled) {
      modsToDisable.push_back(modName);
      continue;
    }

    for (IncompatibleSetting sett : incompatMod.incompatSettings) {
      bool value = sett.isSavedValue ? mod->getSavedValue<bool>(sett.ID) : mod->getSettingValue<bool>(sett.ID);

      if (value != sett.incompatValue) continue;

      if (sett.isModToggle)
        modsToDisable.push_back(modName);
      else {
        std::string settName = sett.isSavedValue ? sett.ID : mod->getSetting(sett.ID)->getDisplayName();
        settingsToDisable.push_back(fmt::format("{} ({})", settName, modName));
      }

    }
  }

  if (!modsToDisable.empty()) {
    std::string incompatString = "";

    for (const std::string name : modsToDisable)
      incompatString += fmt::format("<cr>{}</c>{}", name, (name != modsToDisable.back() ? ", " : ""));

    FLAlertLayer::create("Warning", "The following mods are incompatible: \n" + incompatString, "Ok")->show();

  } else if (!settingsToDisable.empty()) {
    std::string incompatString = "";

    for (const std::string name : settingsToDisable)
      incompatString += fmt::format("<cr>{}</c>{}", name, (name != settingsToDisable.back() ? ", " : ""));

    FLAlertLayer::create("Warning", "The following mod settings are incompatible: \n" + incompatString, "Ok")->show();
    
  }

  bool ret = !modsToDisable.empty() || !settingsToDisable.empty();

  if (ret) {
    Global::get().state = state::none;
    Interface::updateLabels();
  }

  return ret;
}

float Global::getTPS() {
  auto& g = Global::get();
  return g.tps >= 240.f ? g.tps : 240.f;
}

int Global::getCurrentFrame(bool editor) {
  // double levelTime;
  PlayLayer* pl = PlayLayer::get();

  if (!pl) {
    if (!editor) return 0;

    // levelTime = GJBaseGameLayer::get()->m_gameState.m_levelTime;
  }

  auto& g = Global::get();
  int frame;
  // levelTime = pl->m_gameState.m_levelTime;

  if (!g.macro.xdBotMacro && g.state == state::playing) {
    frame = pl->m_gameState.m_currentProgress;
  }
  else {
    double raw = pl->m_gameState.m_levelTime * getTPS();

    // Step timing: level time is a running sum of floats, so a tick boundary can
    // land a hair under its integer (7.9999999 instead of 8) and flip the frame.
    // Snap anything within a millionth of a tick to the tick it belongs to.
    double nearest = std::nearbyint(raw);
    bool snap = g.macro.xdBotMacro && g.macro.progressFrames && std::abs(raw - nearest) < 1e-6;

    frame = static_cast<int>(snap ? nearest : raw);
    frame++;
  }

  frame -= g.frameOffset;
  if (frame < 0) return 0;

  return frame;
}

void Global::updateKeybinds() {
  // Geode v5 replaced Custom Keybinds, and GD's own player controls are no
  // longer rebindable through it, so the vanilla 2.2081 keys are tracked here.
  // Order: jump/left/right for P1, then jump/left/right for P2.
  static const std::vector<enumKeyCodes> gdKeys[6] = {
    { enumKeyCodes::KEY_Space, enumKeyCodes::KEY_W },
    { enumKeyCodes::KEY_A },
    { enumKeyCodes::KEY_D },
    { enumKeyCodes::KEY_Up },
    { enumKeyCodes::KEY_Left },
    { enumKeyCodes::KEY_Right }
  };

  auto& g = Global::get();
  g.allKeybinds.clear();

  for (size_t i = 0; i < 6; i++) {
    g.keybinds[i].clear();
    for (auto key : gdKeys[i]) {
      g.keybinds[i].push_back(static_cast<int>(key));
      g.allKeybinds.insert(static_cast<int>(key));
    }
  }
}

void Global::updateSeed(bool isRestart) {

  auto& g = Global::get();

  // Macros recorded with step timing carry their own seed; older ones use the setting.
  bool ownSeed = g.macro.xdBotMacro && g.macro.progressFrames;
  bool useSeed = ownSeed ? g.macro.seeded : g.seedEnabled;

  if (useSeed && g.state != state::none) {
    PlayLayer* pl = PlayLayer::get();
    if (!pl) return;

    unsigned long long ull = ownSeed
      ? g.macro.seedValue
      : std::stoull(g.mod->getSavedValue<std::string>("macro_seed"), nullptr, 0);
    uintptr_t seed = static_cast<uintptr_t>(ull);
    int finalSeed;

    if (!pl->m_player1->m_isDead) {
      std::mt19937 generator(seed + pl->m_gameState.m_currentProgress);
      std::uniform_int_distribution<int> distribution(10000, 999999999);
      finalSeed = distribution(generator);
    }
    else {
      std::random_device rd;
      std::mt19937 generator(rd());
      std::uniform_int_distribution<int> distribution(1000, 999999999);
      finalSeed = distribution(generator);
    }

    GameToolbox::fast_srand(finalSeed);

    g.safeMode = true;
  }

  if (isRestart && g.state == state::recording) {
#ifdef GEODE_IS_WINDOWS
    g.macro.seed = GameToolbox::getfast_srand();
#else
    g.macro.seed = 0;
#endif
  }

}

void Global::setAccuracy(std::string const& mode) {
  auto& g = Global::get();
  std::string value = mode;
  if (value != "Vanilla" && value != "Input Fixes" && value != "Frame Fixes") value = "Vanilla";

  g.frameFixes = value == "Frame Fixes";
  g.inputFixes = value == "Input Fixes";
  g.mod->setSavedValue("macro_accuracy", value);
}

$execute {
  // Settings that live in More Settings: keep the cached values in sync.
  geode::listenForSettingChanges<bool>("macro_lock_delta", [](bool v) { auto& g = Global::get(); g.lockDelta = v; g.leftOver = 0.0; });
  geode::listenForSettingChanges<bool>("macro_real_time", [](bool v) { auto& g = Global::get(); g.realTime = v; g.leftOver = 0.0; });
  geode::listenForSettingChanges<bool>("macro_auto_save", [](bool v) { Global::get().autosaveEnabled = v; });
  geode::listenForSettingChanges<bool>("macro_show_frame_label", [](bool v) { Global::get().frameLabel = v; Interface::updateLabels(); });
  geode::listenForSettingChanges<bool>("macro_hide_playing_label", [](bool) { Interface::updateLabels(); });
  geode::listenForSettingChanges<bool>("macro_hide_recording_label", [](bool) { Interface::updateLabels(); });
  geode::listenForSettingChanges<bool>("render_hide_labels", [](bool) { Interface::updateLabels(); });
}

float Global::getSpeed() {
  auto& g = Global::get();
  if (g.continuing && g.state == state::playing) return g.continueSpeed;
  if (g.state == state::none) return 1.f;
  return g.speed > 0.f ? g.speed : 1.f;
}

void Global::setTPS(float tps) {
  auto& g = Global::get();
  g.tps = std::max(240.f, tps);
  g.leftOver = 0.0;
  g.mod->setSavedValue("macro_tps", static_cast<double>(g.tps));
}

void Global::updatePitch(float value) {
  auto& g = Global::get();
  if (g.currentPitch == value) return;

  FMODAudioEngine* fmod = FMODAudioEngine::sharedEngine();
  if (!fmod || !fmod->m_system) return;

  FMOD::ChannelGroup* channel = nullptr;
  fmod->m_system->getMasterChannelGroup(&channel);

  if (channel) {
    channel->setPitch(value);
    g.currentPitch = value;
  }
}

PauseLayer* Global::getPauseLayer() {
  CCArray* children = CCDirector::sharedDirector()->getRunningScene()->getChildren();
  for (auto child : CCArrayExt<CCObject*>(children)) {
    if (PauseLayer* pauseLayer = typeinfo_cast<PauseLayer*>(child))
      return pauseLayer;
  }

  return nullptr;
}

$execute{
  auto & g = Global::get();

  if (!g.mod->setSavedValue("defaults_set_14", true)) {
    g.mod->setSavedValue("render_fade_in_video", std::to_string(2));
    g.mod->setSavedValue("render_fade_out_video", std::to_string(2));
  }

  if (!g.mod->setSavedValue("defaults_set_12", true)) {
    g.mod->setSettingValue<std::filesystem::path>("macros_folder", g.mod->getSaveDir() / "macros");
    g.mod->setSettingValue<std::filesystem::path>("autosaves_folder", g.mod->getSaveDir() / "autosaves");
  }

  #ifdef GEODE_IS_ANDROID
  
  if (!g.mod->setSavedValue("defaults_set_15", true))
    g.mod->setSavedValue("render_video_args", std::string(""));
  
  if (!g.mod->setSavedValue("defaults_set_11", true))
    g.mod->setSavedValue("render_codec", std::string("libx264"));
  
  #endif

  if (!g.mod->setSavedValue("defaults_set_10", true)) {
    g.mod->setSettingValue("restore_page", true);

    g.mod->setSavedValue("autosave_interval_enabled", false);
    g.mod->setSavedValue("autosave_interval", std::to_string(10));
    g.mod->setSavedValue("autosave_checkpoint_enabled", true);
    g.mod->setSavedValue("autosave_levelend_enabled", true);
    
    g.mod->setSavedValue("render_fade_in_video", std::to_string(2));
    g.mod->setSavedValue("render_fade_out_video", std::to_string(2));

    g.mod->setSavedValue("macro_auto_stop_playing", false);

    g.mod->setSavedValue("autoclicker_hold_for", 5);
    g.mod->setSavedValue("autoclicker_release_for", 5);
    g.mod->setSavedValue("autoclicker_hold_for2", 5);
    g.mod->setSavedValue("autoclicker_release_for2", 5);
    g.mod->setSavedValue("autoclicker_p1", true);
    g.mod->setSavedValue("autoclicker_p2", true);

    g.mod->setSavedValue("trajectory_color1", ccc3(74, 226, 85));
    g.mod->setSavedValue("trajectory_color2", ccc3(130, 8, 8));
    g.mod->setSavedValue("trajectory_length", std::to_string(240));

  }

  if (!g.mod->setSavedValue("defaults_set3", true)) {
    g.mod->setSettingValue<std::filesystem::path>("render_folder", g.mod->getSaveDir() / "renders");
    g.mod->setSavedValue("render_file_extension", std::string(".mp4"));
    g.mod->setSavedValue("render_sfx_volume", 1.f);
    g.mod->setSavedValue("render_music_volume", 1.f);
    g.mod->setSavedValue("render_seconds_after", std::to_string(2));
    g.mod->setSavedValue("render_record_audio", true);
    g.mod->setSavedValue("render_args", std::string("-pix_fmt yuv420p"));

    g.mod->setSavedValue("render_width2", std::to_string(1920));
    g.mod->setSavedValue("render_height", std::to_string(1080));
    g.mod->setSavedValue("render_bitrate", std::to_string(12));
    g.mod->setSavedValue("render_fps", std::to_string(60));
    g.mod->setSavedValue("render_video_args", std::string("colorspace=all=bt709:iall=bt470bg:fast=1"));

    g.mod->setSavedValue("render_codec", std::string("libx264"));
    #ifdef GEODE_IS_WINDOWS
    g.mod->setSettingValue("ffmpeg_path", geode::dirs::getGameDir() / "ffmpeg.exe");
    #endif

    g.mod->setSavedValue("render_record_audio", true);
    g.mod->setSavedValue("render_hide_labels", true);

    g.mod->setSavedValue("macro_seed", std::to_string(1));
    g.mod->setSavedValue("macro_fps", 3);

    g.mod->setSavedValue("macro_ignore_inputs", true);
    g.mod->setSavedValue("macro_auto_safe_mode", true);
    g.mod->setSavedValue("macro_show_frame_label", false);
    g.mod->setSavedValue("macro_hide_playing_label", true);

    g.mod->setSavedValue("menu_show_button", true);
    g.mod->setSavedValue("menu_pause_on_open", false);
    g.mod->setSavedValue("menu_show_cursor", true);

    #ifdef GEODE_IS_ANDROID
    g.mod->setSavedValue("menu_show_cursor", false);
    #endif

  }

  // These moved from the bot's menu to More Settings: carry old choices over once.
  if (!g.mod->hasSavedValue("settings_moved_8")) {
    for (auto key : { "macro_lock_delta", "macro_real_time", "macro_auto_safe_mode", "macro_always_practice_fixes",
                      "macro_auto_save", "macro_show_frame_label", "macro_hide_playing_label", "macro_hide_recording_label",
                      "render_hide_labels", "menu_show_button", "menu_pause_on_open", "menu_show_cursor" }) {
      if (g.mod->hasSavedValue(key))
        g.mod->setSettingValue<bool>(key, g.mod->getSavedValue<bool>(key));
    }
    g.mod->setSavedValue("settings_moved_8", true);
  }

  g.showTrajectory = g.mod->getSavedValue<bool>("macro_show_trajectory");
  g.coinFinder = g.mod->getSavedValue<bool>("macro_coin_finder");
  g.seedEnabled = g.mod->getSavedValue<bool>("macro_seed_enabled");
  g.frameLabel = g.mod->getSettingValue<bool>("macro_show_frame_label");
  g.trajectoryBothSides = g.mod->getSavedValue<bool>("macro_trajectory_both_sides");
  g.p2mirror = g.mod->getSavedValue<bool>("p2_input_mirror");
  g.autoclicker = g.mod->getSavedValue<bool>("autoclicker_enabled");
  g.autoclickerP1 = g.mod->getSavedValue<bool>("autoclicker_p1");
  g.autoclickerP2 = g.mod->getSavedValue<bool>("autoclicker_p2");
  g.autosaveIntervalEnabled = g.mod->getSavedValue<bool>("autosave_interval_enabled");
  g.autosaveEnabled = g.mod->getSettingValue<bool>("macro_auto_save");

  g.holdFor = g.mod->getSavedValue<int64_t>("autoclicker_hold_for");
  g.releaseFor = g.mod->getSavedValue<int64_t>("autoclicker_release_for");
  g.holdFor2 = g.mod->getSavedValue<int64_t>("autoclicker_hold_for2");
  g.releaseFor2 = g.mod->getSavedValue<int64_t>("autoclicker_release_for2");
  g.currentPage = g.mod->getSavedValue<int64_t>("current_page");

  g.autosaveInterval = (geode::utils::numFromString<float>(g.mod->getSavedValue<std::string>("autosave_interval")).unwrapOr(0.f) * 60);
  
  g.frameOffset = std::clamp<int>(static_cast<int>(g.mod->getSavedValue<int64_t>("macro_frame_offset", 0)), -8, 8);
  g.frameFixesLimit = g.mod->getSettingValue<int64_t>("frame_fixes_limit");
  g.lockDelta = g.mod->getSettingValue<bool>("macro_lock_delta");
  g.realTime = g.mod->getSettingValue<bool>("macro_real_time");
  g.recordDeaths = g.mod->getSavedValue<bool>("macro_record_deaths");
  if (!g.mod->hasSavedValue("macro_desync_check")) g.mod->setSavedValue("macro_desync_check", true);
  g.desyncCheck = g.mod->getSavedValue<bool>("macro_desync_check");
  g.noclipPlayback = g.mod->getSavedValue<bool>("macro_noclip_playback");
  g.tps = std::max(240.f, static_cast<float>(g.mod->getSavedValue<double>("macro_tps", 240.0)));
  g.speed = static_cast<float>(g.mod->getSavedValue<double>("macro_speed", 1.0));
  if (g.speed <= 0.f) g.speed = 1.f;
  g.stopPlaying = g.mod->getSettingValue<bool>("auto_stop_playing");

  Global::setAccuracy(g.mod->getSavedValue<std::string>("macro_accuracy", "Vanilla"));

  g.macro.author = "N/A";
  g.macro.description = "N/A";
  g.macro.gameVersion = 2.206;
};
