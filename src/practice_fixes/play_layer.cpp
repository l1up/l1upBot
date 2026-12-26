#include "practice_fixes.hpp"

#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/CheckpointObject.hpp>
#include <Geode/modify/PlayLayer.hpp>

class $modify(GJBaseGameLayer) {

  void toggleFlipped(bool p0, bool p1) {
    // Instant flip while recording keeps the mirror transition out of the macro's timing.
    if (Global::get().state == state::recording)
      p1 = true;

    GJBaseGameLayer::toggleFlipped(p0, p1);
  }

  void checkpointActivated(CheckpointGameObject * cp) {

    // In the editor there are no practice fixes to look after.
    if (Global::get().state == state::none || !PlayLayer::get())
      GJBaseGameLayer::checkpointActivated(cp);
    else
      Global::get().cancelCheckpoint = true;
  }

};

class $modify(CheckpointObject) {
  #ifdef GEODE_IS_WINDOWS
  bool init() {
    bool ret = CheckpointObject::init();
    CheckpointObject* cp = this;
  #else
  static CheckpointObject* create() {
    CheckpointObject* ret = CheckpointObject::create();
    CheckpointObject* cp = ret;
  #endif

    if (!cp) return ret;

    auto& g = Global::get();
    PlayLayer* pl = PlayLayer::get();
    if (!pl) return ret;

    PlayerData p1Data = PlayerPracticeFixes::saveData(pl->m_player1);
    PlayerData p2Data = PlayerPracticeFixes::saveData(pl->m_player2);

    Global::get().checkpoints[cp] = {
      Global::getCurrentFrame(),
      p1Data,
      p2Data,
      #ifdef GEODE_IS_WINDOWS
      static_cast<uintptr_t>(GameToolbox::getfast_srand()),
      #else
      0,
      #endif
      Global::get().previousFrame
    };

    return ret;

  }
};

class $modify(PlayLayer) {

  void storeCheckpoint(CheckpointObject * cp) {
    if (!cp) return PlayLayer::storeCheckpoint(cp);

    auto& g = Global::get();

    if (!g.cancelCheckpoint)
      PlayLayer::storeCheckpoint(cp);
    else {
      g.cancelCheckpoint = false;
      return;
    }

  }

  void loadFromCheckpoint(CheckpointObject* cp) {
    
    if (!cp) return PlayLayer::loadFromCheckpoint(cp);

    auto& g = Global::get();
    g.pendingInputs.clear();
    g.lastStepFrame = -1;

  if (g.mod->getSavedValue<bool>("autosave_checkpoint_enabled"))
    Macro::tryAutosave(m_level, cp);

    if (g.state == state::playing) {
      PlayLayer::loadFromCheckpoint(cp);

      if (!g.checkpoints.contains(cp)) return;
      if (g.checkpoints[cp].frame <= 1) return;

      PlayerData p1Data = g.checkpoints[cp].p1;
      PlayerData p2Data = g.checkpoints[cp].p2;

      g.respawnFrame = g.checkpoints[cp].frame;
      g.previousFrame = g.checkpoints[cp].previousFrame;
      PlayerPracticeFixes::applyData(this->m_player1, p1Data, false);
      PlayerPracticeFixes::applyData(this->m_player2, p2Data, true);

      return;
    }

    if ((g.state != state::recording && !Mod::get()->getSettingValue<bool>("macro_always_practice_fixes")))
      return PlayLayer::loadFromCheckpoint(cp);

    if (!g.checkpoints.contains(cp)) {
      if (g.state == state::recording && g.respawnLogsLeft > 0) {
        g.respawnLogsLeft--;
        log::warn("Checkpoint loaded at frame {} but the bot has no saved state for it ({} saved); the game's own restore is used",
          Global::getCurrentFrame(), g.checkpoints.size());
      }
      return PlayLayer::loadFromCheckpoint(cp);
    }

    Macro::resetVariables();

    int frame = g.checkpoints[cp].frame;
    PlayerData p1Data = g.checkpoints[cp].p1;
    PlayerData p2Data = g.checkpoints[cp].p2;

    g.ignoreJumpButton = frame + 1;
    g.previousFrame = g.checkpoints[cp].previousFrame;

    #ifdef GEODE_IS_WINDOWS

    if (g.seedEnabled) {
      uintptr_t seed = g.checkpoints[cp].seed;
      GameToolbox::fast_srand(seed);
    }

    #endif

    if (g.state == state::recording)
      InputPracticeFixes::applyFixes(this, p1Data, p2Data, frame);

    PlayLayer::loadFromCheckpoint(cp);

    PlayerPracticeFixes::applyData(this->m_player1, p1Data, false);
    PlayerPracticeFixes::applyData(this->m_player2, p2Data, true);

    // The first few respawns say what the checkpoint carried and what the
    // player has now, so a desync after one can be traced to its state.
    static int checkpointLogsLeft = 20;
    if (checkpointLogsLeft > 0 && g.state == state::recording) {
      checkpointLogsLeft--;

      auto held = [](PlayerObject* player, int button) {
        auto it = player->m_holdingButtons.find(button);
        return it != player->m_holdingButtons.end() && it->second ? 1 : 0;
      };

      log::info("Checkpoint load at frame {}: saved rings {} used {} pads {} held {}/{}/{}; P1 now rings {} used {} pads {} held {}/{}/{} pos ({:.3f}, {:.3f})",
        frame,
        p1Data.m_touchedRings.size(), p1Data.m_usedRings.size(), p1Data.m_touchedForceIds.size(),
        p1Data.m_holdingButtons.contains(1) && p1Data.m_holdingButtons.at(1) ? 1 : 0,
        p1Data.m_holdingButtons.contains(2) && p1Data.m_holdingButtons.at(2) ? 1 : 0,
        p1Data.m_holdingButtons.contains(3) && p1Data.m_holdingButtons.at(3) ? 1 : 0,
        m_player1->m_touchedRings.size(), compat::usedRings(m_player1).size(), compat::touchedForceIds(m_player1).size(),
        held(m_player1, 1), held(m_player1, 2), held(m_player1, 3),
        m_player1->getPositionX(), m_player1->getPositionY());
    }

    if (g.state != state::recording && g.mod->getSettingValue<bool>("macro_always_practice_fixes")) {
      this->m_player1->releaseButton(static_cast<PlayerButton>(1));
      this->m_player2->releaseButton(static_cast<PlayerButton>(1));
    }

  }

};
