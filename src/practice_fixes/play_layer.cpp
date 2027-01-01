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

    PlayLayer* pl = PlayLayer::get();
    if (!pl) return ret;

    auto& g = Global::get();
    g.checkpoints[cp] = {
      Global::getCurrentFrame(),
      PlayerPracticeFixes::saveData(pl->m_player1),
      PlayerPracticeFixes::saveData(pl->m_player2),
      #ifdef GEODE_IS_WINDOWS
      static_cast<uintptr_t>(GameToolbox::getfast_srand()),
      #else
      0,
      #endif
      g.previousFrame
    };

    return ret;

  }
};

class $modify(PlayLayer) {

  void storeCheckpoint(CheckpointObject * cp) {
    if (!cp) return PlayLayer::storeCheckpoint(cp);

    auto& g = Global::get();

    if (!g.cancelCheckpoint) PlayLayer::storeCheckpoint(cp);
    g.cancelCheckpoint = false;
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

      auto it = g.checkpoints.find(cp);
      if (it == g.checkpoints.end() || it->second.frame <= 1) return;

      auto const& saved = it->second;
      g.respawnFrame = saved.frame;
      g.previousFrame = saved.previousFrame;
      PlayerPracticeFixes::applyData(m_player1, saved.p1, false);
      PlayerPracticeFixes::applyData(m_player2, saved.p2, true);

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

    // A copy: loading the checkpoint could change the list.
    CheckpointData saved = g.checkpoints[cp];
    int frame = saved.frame;
    auto const& p1Data = saved.p1;
    auto const& p2Data = saved.p2;

    g.ignoreJumpButton = frame + 1;
    g.previousFrame = saved.previousFrame;

    #ifdef GEODE_IS_WINDOWS

    if (g.seedEnabled) {
      GameToolbox::fast_srand(saved.seed);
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

    if (g.state != state::recording) {
      this->m_player1->releaseButton(static_cast<PlayerButton>(1));
      this->m_player2->releaseButton(static_cast<PlayerButton>(1));
    }

  }

};
