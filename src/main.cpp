#include <climits>
#include "includes.hpp"
#include "hacks/frame_stepper.hpp"

#include "ui/record_layer.hpp"
#include "ui/game_ui.hpp"
#include "practice_fixes/practice_fixes.hpp"
#include "hacks/layout_mode.hpp"

#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>

$execute {

  geode::listenForSettingChanges<int64_t>("frame_fixes_limit", [](int64_t value) {
    Global::get().frameFixesLimit = value;
  });


  geode::listenForSettingChanges<bool>("auto_stop_playing", [](bool value) {
    Global::get().stopPlaying = value;
  });

};

namespace {
  // How far into a tick the game's clock is. A run from the level start sits
  // exactly on a step (0). A start position doesn't: the clock there is right
  // (x / speed), the player just isn't on a step boundary.
  double tickPhase(double levelTime) {
    double raw = levelTime * Global::getTPS();
    double phase = raw - std::floor(raw);
    return (phase < 1e-6 || phase > 1.0 - 1e-6) ? 0.0 : phase;
  }

  // One line per player: where it is and how it moves, enough to tell two starts
  // of the same level apart (a start position, a checkpoint, the level start).
  std::string playerState(PlayerObject* player) {
    auto pos = player->getPosition();
    return fmt::format("({:.4f}, {:.4f}) yVel {:.4f} rot {:.3f} ground {} holding {}{}{}",
      pos.x, pos.y, player->m_yVelocity, player->getRotation(), player->m_isOnGround ? 1 : 0,
      player->m_holdingButtons[1] ? 1 : 0, player->m_holdingButtons[2] ? 1 : 0, player->m_holdingButtons[3] ? 1 : 0);
  }
}

class $modify(PlayLayer) {

  struct Fields {
    int delayedLevelRestart = -1;
  };

  void postUpdate(float dt) { 
    PlayLayer::postUpdate(dt);
    auto& g = Global::get();

    if (m_fields->delayedLevelRestart != -1 && m_fields->delayedLevelRestart >= Global::getCurrentFrame()) {
      m_fields->delayedLevelRestart = -1;
      resetLevelFromStart();
    }

  }


  void pauseGame(bool b1) {
    Global::updateKeybinds();

    if (!Global::get().renderer.tryPause()) return;

    auto& g = Global::get();

    if (!m_player1 || !m_player2) return PlayLayer::pauseGame(b1);

    if (g.state != state::recording) return PlayLayer::pauseGame(b1);

    // Step timing: release held buttons through the queue, so the release is
    // applied and recorded at the next step like any other click.
    if (g.macro.xdBotMacro && g.macro.progressFrames) {
      bool platformer = m_levelSettings->m_platformerMode;
      bool twoPlayers = m_levelSettings->m_twoPlayerMode;

      for (int p = 0; p < (twoPlayers ? 2 : 1); p++) {
        PlayerObject* player = p == 0 ? m_player1 : m_player2;
        for (int b = 1; b <= (platformer ? 3 : 1); b++)
          if (player->m_holdingButtons[b])
            g.pendingInputs.push_back({ false, b, p == 1 });
      }

      return PlayLayer::pauseGame(b1);
    }

    g.ignoreRecordAction = true;
    int frame = Global::getCurrentFrame() + 1 + g.deathOffset;

    if (m_player1->m_holdingButtons[1]) {
      handleButton(false, 1, false);
      g.macro.inputs.push_back(input(frame, 1, false, false));
    }
    if (m_levelSettings->m_platformerMode) {
      if (m_player1->m_holdingButtons[2]) {
        handleButton(false, 2, false);
        g.macro.inputs.push_back(input(frame, 2, false, false));
      }
      if (m_player1->m_holdingButtons[3]) {
        handleButton(false, 3, false);
        g.macro.inputs.push_back(input(frame, 3, false, false));
      }
    }

    if (m_levelSettings->m_twoPlayerMode) {
      if (m_player2->m_holdingButtons[1]) {
        handleButton(false, 1, true);
        g.macro.inputs.push_back(input(frame, 1, true, false));
      }
      if (m_levelSettings->m_platformerMode) {
        if (m_player2->m_holdingButtons[2]) {
          handleButton(false, 2, false);
          g.macro.inputs.push_back(input(frame, 2, true, false));
        }
        if (m_player2->m_holdingButtons[3]) {
          handleButton(false, 3, false);
          g.macro.inputs.push_back(input(frame, 3, true, false));
        }
      }
    }

    g.ignoreRecordAction = false;

    PlayLayer::pauseGame(b1);
  }

  bool init(L1UP_PLAYLAYER_INIT_PARAMS) {
    auto& g = Global::get();
    g.firstAttempt = true;  
    g.attemptLogsLeft = 60;
    Macro::endContinue();
    g.pendingInputs.clear();
    g.lastStepFrame = -1;

    if (!PlayLayer::init(L1UP_PLAYLAYER_INIT_ARGS)) return false;

    Global::updateKeybinds();

    auto now = std::chrono::system_clock::now();
    g.currentSession = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
    g.lastAutoSaveFrame = 0;

    return true;
  }

  void resetLevel() {
    PlayLayer::resetLevel();

    auto& g = Global::get();
    g.pendingInputs.clear();
    g.lastStepFrame = -1;
    g.alignPending = false;

    // A practice checkpoint keeps the frames it was saved with.
    if (!(m_isPracticeMode && g.respawnFrame != -1)) g.startShift = 0;

    int frame = Global::getCurrentFrame();

    if (!m_isPracticeMode)
      g.renderer.levelStartFrame = frame;

    if (g.restart && m_levelSettings->m_platformerMode && g.state != state::none)
      m_fields->delayedLevelRestart = frame + 2;

    Global::updateSeed(true);

    // Diagnostics for resets that start somewhere other than the level start
    // (start positions, switching between them): what the game left us with.
    if (g.state != state::none && g.attemptLogsLeft > 0) {
      g.attemptLogsLeft--;
      g.stepLogsLeft = 3;

      std::string startPos = m_startPosObject
        ? fmt::format("({:.2f}, {:.2f})", m_startPosObject->getPositionX(), m_startPosObject->getPositionY())
        : std::string("none");

      log::info("Attempt start: startpos {} testMode {} practice {} frame {} levelTime {:.9f} progress {} extraDelta {:.9f} timeWarp {:.3f} resumeTimer {}",
        startPos, m_isTestMode ? 1 : 0, m_isPracticeMode ? 1 : 0, frame, m_gameState.m_levelTime,
        m_gameState.m_currentProgress, m_extraDelta, m_gameState.m_timeWarp, m_resumeTimer);
      log::info("  P1 {}", playerState(m_player1));
      if (m_levelSettings->m_twoPlayerMode)
        log::info("  P2 {}", playerState(m_player2));
    }

    g.safeMode = false;
    g.desyncWarned = false;
    g.startOffsetSet = false;
    g.startOffset = cocos2d::CCPoint(0.f, 0.f);
    g.startChecksLeft = 6;

    if (g.layoutMode)
      g.safeMode = true;

    // Record Deaths: a reset right after a recorded / intended death carries
    // on with the same macro, offset by the frame the death happened on.
    bool continueAfterDeath = g.deathRestart && !m_isPracticeMode && g.state != state::none
      && g.macro.xdBotMacro && g.currentDeath > 0 && g.currentDeath <= g.macro.deaths.size();
    g.deathRestart = false;

    // Continue (normal mode): a death or restart while recording replays the
    // macro up to where Continue left off, then goes back to recording.
    if (!continueAfterDeath && g.continueSession && g.state == state::recording && !m_isPracticeMode) {
      if (g.macro.inputs.size() > g.continueInputs) g.macro.inputs.resize(g.continueInputs);
      if (g.macro.frameFixes.size() > g.continueFrameFixes) g.macro.frameFixes.resize(g.continueFrameFixes);
      if (g.macro.deaths.size() > g.continueDeaths) g.macro.deaths.resize(g.continueDeaths);
      if (g.macro.holdStates.size() > g.continueHoldStates)
        g.macro.holdStates.erase(g.macro.holdStates.begin() + g.continueHoldStates, g.macro.holdStates.end());

      g.continueSession = false;
      g.state = state::playing;
      g.continuing = true;
      Macro::resetVariables();

      if (g.layer) {
        static_cast<RecordLayer*>(g.layer)->recording->toggle(false);
        static_cast<RecordLayer*>(g.layer)->playing->toggle(true);
      }
      Interface::updateLabels();
    }

    if (continueAfterDeath) {
      g.deathOffset = g.macro.deaths[g.currentDeath - 1];
      g.attemptFirstStep = false; // the macro carries on from where it was
    } else {
      g.currentAction = 0;
      g.currentFrameFix = 0;
      Macro::resetDeathState();
      g.attemptFirstStep = g.state == state::playing;
    }

    g.restart = false;

    if (g.state == state::recording)
      Macro::updateInfo(this);

    // Practice respawn while recording: once the checkpoint is loaded the game
    // decides which buttons are held; the first step checks the macro agrees.
    bool practiceRespawn = g.state == state::recording && g.macro.xdBotMacro && g.macro.progressFrames
      && m_isPracticeMode && frame > 1 && !g.checkpoints.empty();

    if (continueAfterDeath && g.state == state::recording) {
      Macro::resetVariables();

      m_player1->m_holdingRight = false;
      m_player1->m_holdingLeft = false;
      m_player2->m_holdingRight = false;
      m_player2->m_holdingLeft = false;
    }
    else if ((!m_isPracticeMode || frame <= 1 || g.checkpoints.empty()) && g.state == state::recording) {
      g.macro.inputs.clear();
      g.macro.frameFixes.clear();
      g.macro.deaths.clear();
      g.macro.holdStates.clear();
      g.macro.hasHoldStates = true;
      g.checkpoints.clear();
      g.respawnLogsLeft = 20;
      g.macro.progressFrames = true;

      // The macro keeps the seed it's recorded with.
      g.macro.seeded = g.seedEnabled;
      g.macro.seedValue = 0;
      if (g.seedEnabled)
        g.macro.seedValue = std::stoull(g.mod->getSavedValue<std::string>("macro_seed"), nullptr, 0);

      g.macro.framerate = Global::getTPS();
      if (g.layer) static_cast<RecordLayer*>(g.layer)->updateTPS();

      // Where this recording sits against the step grid (0 from the level start).
      g.macro.startPhase = tickPhase(m_gameState.m_levelTime);

      PlayerData p1Data = PlayerPracticeFixes::saveData(m_player1);
      PlayerData p2Data = PlayerPracticeFixes::saveData(m_player2);

      InputPracticeFixes::applyFixes(this, p1Data, p2Data, frame);
      Macro::resetVariables();

      m_player1->m_holdingRight = false;
      m_player1->m_holdingLeft = false;
      m_player2->m_holdingRight = false;
      m_player2->m_holdingLeft = false;

      m_player1->m_holdingButtons[2] = false;
      m_player1->m_holdingButtons[3] = false;
      m_player2->m_holdingButtons[2] = false;
      m_player2->m_holdingButtons[3] = false;
    }

    g.syncHeldNext = practiceRespawn;

    if (!m_levelSettings->m_platformerMode || (!g.mod->getSettingValue<bool>("macro_always_practice_fixes") && g.state != state::recording)) return;

    g.ignoreRecordAction = true;
    for (int i = 0; i < 4; i++) {
      bool player2 = !(sidesButtons[i] > 2);
      bool rightKey = sidesButtons[i] == 5 || sidesButtons[i] == 2;
      if (g.heldButtons[sidesButtons[i]])
        handleButton(true, indexButton[sidesButtons[i]], player2);
    }
    g.ignoreRecordAction = false;
  }

};

class $modify(BGLHook, GJBaseGameLayer) {

  struct Fields {
    bool macroInput = false;
  };

  void processCommands(float dt, bool isHalfTick, bool isLastTick) {
    auto& g = Global::get();

    PlayLayer* pl = PlayLayer::get();

    if (!pl) {
      if (Global::activeLayer() == this) return editorStep(dt, isHalfTick, isLastTick);
      return GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
    }

    Global::updateSeed();

    bool rendering = g.renderer.recording || g.renderer.recordingAudio;

    if (g.state != state::none || rendering) {

      if (!g.firstAttempt) {
        g.renderer.dontRender = false;
        g.renderer.dontRecordAudio = false;
      }

      int frame = Global::getCurrentFrame();
      if (frame > 2 && g.firstAttempt && g.macro.xdBotMacro) {
        g.firstAttempt = false;

        if ((m_levelSettings->m_platformerMode || rendering) && !m_levelEndAnimationStarted)
          return pl->resetLevelFromStart();
        else if (!m_levelEndAnimationStarted)
          return pl->resetLevel();
      }

      if (g.previousFrame == frame && frame != 0 && g.macro.xdBotMacro && !stepTiming())
        return GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);

    }

    // Step timing: everything happens at the start of the step, before
    // physics, once per step counter value. Recording and playback share
    // this exact point, so a macro plays back the way it was recorded.
    if (g.state != state::none && stepTiming()) {
      int frame = Global::getCurrentFrame();

      if (frame != g.lastStepFrame) {
        g.lastStepFrame = frame;
        g.previousFrame = frame;

        if (g.stepLogsLeft > 0) {
          g.stepLogsLeft--;
          log::info("  Step {} ({}) levelTime {:.9f} P1 {}", frame, g.state == state::playing ? "playing" : "recording",
            m_gameState.m_levelTime, playerState(m_player1));
        }

        if (g.restart && !m_levelEndAnimationStarted) {
          if ((m_levelSettings->m_platformerMode && g.state != state::none) || g.renderer.recording || g.renderer.recordingAudio)
            return pl->resetLevelFromStart();
          else
            return pl->resetLevel();
        }

        if (g.state == state::recording)
          stepRecording(frame);
        else if (g.state == state::playing)
          handlePlaying(frame);
      }

      return GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
    }

    GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);

    if (g.state == state::none)
      return;

    int frame = Global::getCurrentFrame();
    g.previousFrame = frame;

    if (g.macro.xdBotMacro && g.restart && !m_levelEndAnimationStarted) {
      if ((m_levelSettings->m_platformerMode && g.state != state::none) || g.renderer.recording || g.renderer.recordingAudio)
        return pl->resetLevelFromStart();
      else
        return pl->resetLevel();
    }

    if (g.state == state::recording)
      handleRecording(frame);

    if (g.state == state::playing)
      handlePlaying(Global::getCurrentFrame());

  }

  // One step of an editor playtest that plays the macro (editor_play.cpp). The
  // same as in a level, without the parts that restart one.
  void editorStep(float dt, bool isHalfTick, bool isLastTick) {
    auto& g = Global::get();
    Global::updateSeed();

    int frame = Global::getCurrentFrame();

    if (stepTiming()) {
      if (frame != g.lastStepFrame) {
        g.lastStepFrame = frame;
        g.previousFrame = frame;

        if (g.stepLogsLeft > 0) {
          g.stepLogsLeft--;
          log::info("  Step {} (editor) levelTime {:.9f} P1 {}", frame, m_gameState.m_levelTime, playerState(m_player1));
        }

        handlePlaying(frame);
      }

      return GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
    }

    // Older macros and other bots': inputs go in after the step.
    bool sameFrame = g.previousFrame == frame && frame != 0 && g.macro.xdBotMacro;
    GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
    if (sameFrame || Global::activeLayer() != this) return;

    g.previousFrame = Global::getCurrentFrame();
    handlePlaying(g.previousFrame);
  }

  static bool stepTiming() {
    auto& g = Global::get();
    return g.macro.xdBotMacro && g.macro.progressFrames;
  }

  // Applies a click the player made (queued until this step) and records it.
  void applyLiveInput(Global::PendingInput const& in, int frame) {
    auto& g = Global::get();
    bool hold = in.hold;
    int button = in.button;
    bool player2 = in.player2;
    bool inverted = g.mod->getSavedValue<bool>("p2_input_mirror_inverted");

    bool recordIt = !g.ignoreRecordAction && !m_player1->m_isDead;

    // Shows how many steps a click takes to move the player: always while stepping,
    // and for a few wave clicks at normal speed to compare with.
    static int waveLogs = 12;
    bool logClick = button == 1 && (FrameStepper::active() || (m_player1->m_isDart && waveLogs > 0));
    if (logClick) {
      if (!FrameStepper::active()) waveLogs--;
      log::info("  {} in step {} ({}, {}), before: P1 {}", hold ? "Press" : "Release", frame,
        FrameStepper::active() ? "stepping" : "normal speed", m_player1->m_isDart ? "wave" : "not wave", playerState(m_player1));
    }

    g.applyingLive = true;
    if (g.p2mirror && m_gameState.m_isDualMode && !g.autoclicker)
      GJBaseGameLayer::handleButton(inverted ? !hold : hold, button, !player2);
    GJBaseGameLayer::handleButton(hold, button, player2);
    g.applyingLive = false;

    if (logClick) {
      log::info("  Right after: P1 {}", playerState(m_player1));
      g.stepLogsLeft = std::max(g.stepLogsLeft, 3);
    }

    if (!m_levelSettings->m_twoPlayerMode)
      player2 = false;

    if (recordIt) {
      g.macro.recordAction(frame, button, player2, hold);
      if (g.p2mirror && m_gameState.m_isDualMode)
        g.macro.recordAction(frame, button, !player2, inverted ? !hold : hold);
    }
  }

  // While the macro holds the jump button: saves when the game stops counting it
  // as held, or when its click is used up (see Macro::HoldState).
  void recordHoldStates(int frame) {
    auto& g = Global::get();
    if (!g.macro.hasHoldStates) return;

    int macroFrame = frame + g.deathOffset;
    bool twoPlayers = m_levelSettings->m_twoPlayerMode;
    bool flip = Macro::flipControls();

    for (int p = 0; p < (twoPlayers ? 2 : 1); p++) {
      PlayerObject* player = p == 0 ? m_player1 : m_player2;

      for (auto it = g.macro.inputs.rbegin(); it != g.macro.inputs.rend(); ++it) {
        if (it->button != 1) continue;
        // In two-player levels the live flag means player 1; the macro has it flipped
        // when the controls are.
        if (twoPlayers && (flip ? !it->player2 : it->player2) != (p == 0)) continue;
        if (!it->down) break;

        // One button drives both icons in a one-player dual: it counts while it does
        // for either of them.
        bool both = !twoPlayers && m_gameState.m_isDualMode;
        bool counts = player->m_jumpBuffered || (both && m_player2->m_jumpBuffered);
        bool fresh = player->m_stateRingJump || (both && m_player2->m_stateRingJump);

        auto last = g.macro.holdStateAt(macroFrame, static_cast<int>(it->frame), it->player2, !twoPlayers);
        if (last.counts && !counts)
          log::info("Frame {}: the level cancelled the held jump button (pressed at frame {})", macroFrame, it->frame);
        if (last.counts != counts || last.fresh != fresh)
          g.macro.holdStates.push_back({ macroFrame, it->player2, counts, fresh });
        break;
      }
    }
  }

  void stepRecording(int frame) {
    auto& g = Global::get();

    recordHoldStates(frame);

    runDelayedInputs(frame);

    bool hasPending = !g.pendingInputs.empty();

    // Fix = state at the start of this step, before its clicks. One is saved
    // on every step with a click (input fix) and at the frame fixes rate.
    // From the very first step, so a start position before the first click can
    // be located in the recording too (locateStart).
    {
      // Whole ticks since the last fix, compared without float rounding.
      bool due = g.macro.frameFixes.empty()
        || static_cast<double>(frame + g.deathOffset - g.macro.frameFixes.back().frame) * g.frameFixesLimit + 1e-6 >= Global::getTPS();

      if ((hasPending || due) && (g.macro.frameFixes.empty() || g.macro.frameFixes.back().frame != frame + g.deathOffset))
        g.macro.recordFrameFix(frame, m_player1, m_player2);
    }

    if (hasPending) {
      std::vector<Global::PendingInput> pending;
      pending.swap(g.pendingInputs);

      for (auto const& in : pending)
        applyLiveInput(in, frame);
    }

    // First step after a practice respawn, with this step's inputs applied.
    if (g.syncHeldNext) {
      g.syncHeldNext = false;
      syncHeldButtons(frame);
    }

    g.stepOpen = true;
  }

  // After a practice respawn the game decides which buttons count as held, and
  // that can differ from what the macro's presses and releases add up to (some
  // builds restore the checkpoint's holds, others release everything). Whatever
  // the game ends up doing, the macro has to say the same from this step on, or
  // playback starts the segment holding when the recording wasn't (or the other
  // way round). Only differences are recorded, so nothing extra is added when
  // they already agree.
  void syncHeldButtons(int frame) {
    auto& g = Global::get();

    // Input mirror records the second icon with its own rules; leave it alone.
    if (g.p2mirror) return;

    bool platformer = m_levelSettings->m_platformerMode;
    bool twoPlayers = m_levelSettings->m_twoPlayerMode;
    bool added = false;

    for (int p = 0; p < (twoPlayers ? 2 : 1); p++) {
      PlayerObject* player = p == 0 ? m_player1 : m_player2;
      // The flag handleButton gets: true means player 1. One-player levels
      // ignore it, so any input for the button counts there.
      bool isPlayer1 = p == 0;

      for (int b = 1; b <= (platformer ? 3 : 1); b++) {
        bool held = player->m_holdingButtons[b];
        bool macroHeld = false;

        for (auto it = g.macro.inputs.rbegin(); it != g.macro.inputs.rend(); ++it) {
          if (it->button != b) continue;
          if (twoPlayers && it->player2 != isPlayer1) continue;
          macroHeld = it->down;
          break;
        }

        if (macroHeld == held) continue;

        log::info("Respawn at frame {}: button {} is {} in the game but {} in the macro, recording it", frame, b, held ? "held" : "released", macroHeld ? "held" : "released");
        g.macro.inputs.push_back(input(frame, b, twoPlayers ? isPlayer1 : false, held));
        added = true;
      }
    }

    if (added && (g.macro.frameFixes.empty() || g.macro.frameFixes.back().frame != frame + g.deathOffset))
      g.macro.recordFrameFix(frame, m_player1, m_player2);
  }

  void runDelayedInputs(int frame) {
    auto& g = Global::get();

    if (g.ignoreFrame != -1) {
      if (g.ignoreFrame < frame) g.ignoreFrame = -1;
    }

    bool twoPlayers = m_levelSettings->m_twoPlayerMode;

    g.delayedCall = true;

    if (g.delayedFrameInput[0] == frame) {
      g.delayedFrameInput[0] = -1;
      // if ((g.heldButtons[0] && twoPlayers) || (!twoPlayers && (g.heldButtons[0] || g.heldButtons[3])))
        GJBaseGameLayer::handleButton(true, 1, true);
    }

    if (g.delayedFrameInput[1] == frame) {
      g.delayedFrameInput[1] = -1;
      // if ((g.heldButtons[3] && twoPlayers) || (!twoPlayers && (g.heldButtons[0] || g.heldButtons[3])))
        GJBaseGameLayer::handleButton(true, 1, false);
    }

    if (frame > g.ignoreJumpButton && g.ignoreJumpButton != -1)
      g.ignoreJumpButton = -1;

    for (int x = 0; x < 2; x++) {
      if (g.delayedFrameReleaseMain[x] == frame) {
        bool player2 = x == 0;
        g.delayedFrameReleaseMain[x] = -1;
        GJBaseGameLayer::handleButton(false, 1, twoPlayers ? player2 : false);
      }

      if (!m_levelSettings->m_platformerMode)
        continue;

      for (int y = 0; y < 2; y++) {
        if (g.delayedFrameRelease[x][y] == frame) {
          int button = y == 0 ? 2 : 3;
          bool player2 = x == 0;
          g.delayedFrameRelease[x][y] = -1;
          GJBaseGameLayer::handleButton(false, button, player2);
        }
      }
    }

    g.delayedCall = false;
  }

  void handleRecording(int frame) {
    auto& g = Global::get();

    runDelayedInputs(frame);

    // Fixes are always recorded; the accuracy setting only picks what playback uses.
    if (g.macro.inputs.empty()) return;

    if (!g.macro.frameFixes.empty())
      if (1.f / Global::getTPS() * (frame + g.deathOffset - g.macro.frameFixes.back().frame) < 1.f / g.frameFixesLimit)
        return;
 
    g.macro.recordFrameFix(frame, m_player1, m_player2);

  }

  static void applyFixData(PlayerObject* player, gdr::FrameData const& data, bool platformer) {
    if (data.pos.x != 0.f && data.pos.y != 0.f)
      player->setPosition(data.pos);

    if (data.rotate && data.rotation != 0.f)
      player->setRotation(data.rotation);

    if (data.hasVel) {
      player->m_yVelocity = data.yVel;
      if (platformer) player->m_platformerXVelocity = data.xVel;
    }
  }

  // Every macro carries input fixes (one per press) and frame fixes; the
  // accuracy setting picks which get applied. Vanilla applies none and can
  // report where playback drifts from the recording instead.
  void applyFixes(int macroFrame) {
    auto& g = Global::get();
    PlayLayer* pl = PlayLayer::get(); // nullptr in the editor
    if (g.macro.frameFixes.empty()) return;

    bool applyAll = g.frameFixes || g.continuing;
    bool applyInputs = g.inputFixes && !applyAll;
    bool check = g.desyncCheck && !applyAll && !g.desyncWarned;

    // Inputs are stored in frame order, so "does this frame have an input" is a lookup.
    auto hasInputAt = [&](int frame) {
      auto it = std::lower_bound(g.macro.inputs.begin(), g.macro.inputs.end(), frame,
        [](auto const& input, int f) { return static_cast<int>(input.frame) < f; });
      return it != g.macro.inputs.end() && static_cast<int>(it->frame) == frame;
    };

    bool platformer = m_levelSettings->m_platformerMode;

    // First step after a checkpoint load: fixes from before it describe a state that
    // is already restored; applying the newest of them would drag the player back.
    // The same goes for a start that isn't the level start (a start position): only
    // the fix for the start frame itself describes a state worth restoring.
    bool atMidStart = macroFrame == g.midStartFrame;
    int minFixFrame = (macroFrame == g.respawnFrame) ? g.respawnFrame : (atMidStart ? macroFrame : INT_MIN);

    while (g.currentFrameFix < g.macro.frameFixes.size() && macroFrame >= g.macro.frameFixes[g.currentFrameFix].frame) {
      auto& fix = g.macro.frameFixes[g.currentFrameFix];
      g.currentFrameFix++;

      if (static_cast<int>(fix.frame) < minFixFrame) continue;

      // Fixes modes restore the recorded state on the first step of a start position
      // too. Vanilla only gets its x aligned (alignStartX).
      bool startFix = atMidStart && static_cast<int>(fix.frame) == macroFrame;

      if (applyAll || (applyInputs && (startFix || hasInputAt(static_cast<int>(fix.frame))))) {
        applyFixData(m_player1, fix.p1, platformer);
        if (m_gameState.m_isDualMode)
          applyFixData(m_player2, fix.p2, platformer);
        continue;
      }

      // A start position is never the exact state the macro was recorded in; the
      // start log line says how far apart they are, that isn't a desync.
      if (!check || g.desyncWarned || fix.frame != macroFrame || atMidStart) continue;
      if (fix.p1.pos.x == 0.f || fix.p1.pos.y == 0.f) continue;

      cocos2d::CCPoint diff = m_player1->getPosition() - fix.p1.pos;

      // From a start position the first compared frame sets the offset to measure from.
      if (g.midStartRun && !g.startOffsetSet) {
        g.startOffset = diff;
        g.startOffsetSet = true;
      }

      float off = g.midStartRun ? ccpDistance(diff, g.startOffset) : ccpLength(diff);

      if (g.startChecksLeft > 0) {
        g.startChecksLeft--;
        log::info("  Check at frame {}: P1 off ({:.4f}, {:.4f}) from the recording{}, drift {:.4f}",
          fix.frame, diff.x, diff.y, g.midStartRun ? " (start position)" : "", off);
      }

      if (off > 0.5f) {
        g.desyncWarned = true;
        // The editor has no percentage; the x position says where to look there.
        std::string where = pl ? fmt::format("{:.1f}%", pl->getCurrentPercent()) : fmt::format("x {:.0f}", m_player1->getPositionX());
        log::info("Desync at frame {} ({}), off by {:.3f} (P1 off ({:.4f}, {:.4f}), started {:.4f}, {:.4f})",
          fix.frame, where, off, diff.x, diff.y, g.startOffset.x, g.startOffset.y);
        Notification::create(fmt::format("Desynced at {} (off by {:.2f})", where, off), NotificationIcon::Warning, 2.f)->show();
      }
    }
  }

  // What a start away from the level start looks like next to the recording:
  // how far into a tick the game's clock is, and the recorded state of that frame.
  void logMidStart(int macroFrame) {
    auto& g = Global::get();

    double raw = m_gameState.m_levelTime * Global::getTPS();
    double phase = raw - std::floor(raw);

    auto pos = m_player1->getPosition();
    log::info("Start at macro frame {} ({:.3f} of a tick into it): P1 ({:.4f}, {:.4f}) yVel {:.4f}, {} earlier inputs not replayed",
      macroFrame, phase, pos.x, pos.y, m_player1->m_yVelocity,
      std::count_if(g.macro.inputs.begin(), g.macro.inputs.end(), [&](auto const& in) { return static_cast<int>(in.frame) < macroFrame; }));

    auto it = std::lower_bound(g.macro.frameFixes.begin(), g.macro.frameFixes.end(), macroFrame,
      [](auto const& fix, int f) { return fix.frame < f; });

    if (it == g.macro.frameFixes.end() || it->frame != macroFrame) {
      log::info("  The macro has no fix for this frame");
      return;
    }

    log::info("  Recorded at this frame: ({:.4f}, {:.4f}) yVel {:.4f}, off by ({:.4f}, {:.4f})",
      it->p1.pos.x, it->p1.pos.y, it->p1.yVel, pos.x - it->p1.pos.x, pos.y - it->p1.pos.y);
  }

  // The game's clock at a start position is an estimate from the speed portals in
  // the level by x, whether or not the player would touch them, so a level with
  // portals off the player's path starts the clock wrong by whole frames and the
  // macro plays from the wrong place. The recording knows where the player was on
  // every frame instead: find the frame whose x the player is at, and the fraction
  // of a step it is past it, then take the frame from that.
  // Returns true when the start was placed that way.
  bool locateStart(int clockFrame, int& macroFrame) {
    auto& g = Global::get();

    if (!g.mod->getSettingValue<bool>("macro_align_start")) return false;
    if (m_levelSettings->m_platformerMode || !g.macro.xdBotMacro || !g.macro.progressFrames) return false;
    if (!g.macro.deaths.empty() || g.continuing) return false; // several attempts in one macro, x isn't in order

    auto const& fixes = g.macro.frameFixes;
    if (fixes.size() < 2) return false;

    float x = m_player1->getPositionX();

    // The first fix further along than the player; the one before it is behind.
    auto hi = std::upper_bound(fixes.begin(), fixes.end(), x,
      [](float v, auto const& fix) { return v < fix.p1.pos.x; });

    if (hi == fixes.begin() || hi == fixes.end()) {
      log::info("  Start not located by position: x {:.4f} is outside the recording ({:.4f} to {:.4f})",
        x, fixes.front().p1.pos.x, fixes.back().p1.pos.x);
      return false;
    }

    auto lo = hi - 1;
    float span = hi->p1.pos.x - lo->p1.pos.x;
    int frames = hi->frame - lo->frame;
    if (span < 0.01f || frames < 1) return false;

    double real = lo->frame + static_cast<double>(x - lo->p1.pos.x) / span * frames;
    double nearest = std::nearbyint(real);
    int frame = static_cast<int>(std::abs(real - nearest) < 1e-3 ? nearest : std::floor(real));

    float perTick = span / static_cast<float>(frames);
    float target = lo->p1.pos.x + span * static_cast<float>(frame - lo->frame) / static_cast<float>(frames);
    float shift = target - x;

    log::info("  Start located by position: the clock says frame {}, the recording has x {:.4f} at frame {} ({:.3f} of a step of {:.4f} in)",
      clockFrame, x, frame, real - frame, perTick);

    g.startShift = frame - clockFrame;
    macroFrame = frame;
    g.midStartFrame = frame;
    g.lastStepFrame = frame;
    g.previousFrame = frame;

    // Frame Fixes and Input Fixes restore the whole state at this frame themselves.
    if (g.frameFixes || g.inputFixes) return true;

    if (std::abs(shift) >= 0.005f && std::abs(shift) <= perTick * 1.5f) {
      m_player1->setPositionX(target);
      if (m_levelSettings->m_twoPlayerMode || m_gameState.m_isDualMode)
        m_player2->setPositionX(m_player2->getPositionX() + shift);

      log::info("  Start aligned: moved {:.4f} along x to {:.4f}", shift, target);
    }

    return true;
  }

  // Put the player on the recording's step grid. Both runs are a whole number of
  // steps from their own start, so what has to match is the phase: the recording
  // was `startPhase` of a tick ahead of the level's grid (0 from the level start),
  // this start is `tickPhase` ahead. The distance of a tick comes from the game
  // itself, so the level can have been changed since (other speeds, say). It is
  // measured over the first step, so the shift lands at the start of the second.
  void beginStartAlign(int macroFrame) {
    auto& g = Global::get();
    g.alignPending = false;

    if (!g.mod->getSettingValue<bool>("macro_align_start")) return;
    if (g.frameFixes || g.inputFixes || g.continuing) return; // those restore the state themselves
    if (m_levelSettings->m_platformerMode || !g.macro.xdBotMacro || !g.macro.progressFrames) return;

    double phase = tickPhase(m_gameState.m_levelTime);
    double ticks = g.macro.startPhase - phase;

    log::info("Start phase {:.4f} of a tick, the recording's is {:.4f}", phase, g.macro.startPhase);
    if (std::abs(ticks) < 1e-4) return;

    g.alignPending = true;
    g.alignFrame = macroFrame;
    g.alignTicks = ticks;
    g.alignX = m_player1->getPositionX();
  }

  void finishStartAlign() {
    auto& g = Global::get();
    g.alignPending = false;

    float perTick = m_player1->getPositionX() - g.alignX;
    if (perTick < 0.01f) {
      log::info("  Start not aligned: the player moved {:.4f} in its first step", perTick);
      return;
    }

    float shift = static_cast<float>(g.alignTicks) * perTick;

    m_player1->setPositionX(m_player1->getPositionX() + shift);
    if (m_levelSettings->m_twoPlayerMode || m_gameState.m_isDualMode)
      m_player2->setPositionX(m_player2->getPositionX() + shift);

    log::info("  Start aligned: a step is {:.4f} long, moved {:.4f} along x ({:.4f} of a step)", perTick, shift, g.alignTicks);
  }

  // What a button the macro is holding does at this frame, from the recording.
  enum class HoldEffect { None, Steady, Acts };

  HoldEffect holdEffect(PlayerObject* player, bool secondIcon, int macroFrame) {
    // These follow the button all the time.
    if (player->m_isShip || player->m_isDart) return HoldEffect::Steady;

    // For the others a hold only shows when it makes the player jump, or sets off
    // an orb: the vertical speed changes at once instead of bit by bit.
    auto const& fixes = Global::get().macro.frameFixes;
    auto hi = std::upper_bound(fixes.begin(), fixes.end(), macroFrame,
      [](int f, auto const& fix) { return f < static_cast<int>(fix.frame); });
    if (hi == fixes.begin() || hi == fixes.end()) return HoldEffect::None;

    auto const& now = secondIcon ? (hi - 1)->p2 : (hi - 1)->p1;
    auto const& next = secondIcon ? hi->p2 : hi->p1;

    double change = std::abs(next.yVel - now.yVel);
    double byGravity = 2.0 + 0.3 * (static_cast<int>(hi->frame) - static_cast<int>((hi - 1)->frame));
    bool landed = std::abs(next.yVel) < 1.0;

    return change > byGravity && !landed ? HoldEffect::Acts : HoldEffect::None;
  }

  // Pressing a button the moment a start position begins is a new click for the
  // game, while in the recording that click was used up earlier (by a dash orb,
  // say) and the button was only still down. So the press waits until the hold
  // does something in the recording, or is dropped when it's released first.
  void resumeHolds(int macroFrame) {
    auto& g = Global::get();
    bool twoPlayers = m_levelSettings->m_twoPlayerMode;

    for (size_t i = 0; i < g.resumedHolds.size();) {
      auto hold = g.resumedHolds[i];
      bool flag = Macro::flipControls() ? !hold.player2 : hold.player2;
      bool done = false;

      // From the recording; for older macros this is always "counts, fresh".
      auto recorded = g.macro.holdStateAt(macroFrame, hold.pressed, hold.player2, !twoPlayers);
      auto after = g.macro.holdStateAt(macroFrame + 1, hold.pressed, hold.player2, !twoPlayers);

      // Cancelled during this very step. If its click was used in the same step it
      // set something off first (an orb that claims the touch), so it's needed.
      bool cancelledNow = recorded.counts && !after.counts && !(recorded.fresh && !after.fresh);

      if (macroFrame >= hold.released) {
        log::info("  Held button {} was released at frame {} without doing anything, not pressed", hold.button, hold.released);
        done = true;
      }
      else if (!recorded.counts || cancelledNow) {
        log::info("  Held button {} was cancelled by the level at frame {}, not pressed", hold.button, cancelledNow ? after.frame : recorded.frame);
        done = true;
      }
      else {
        // The flag means player 1; one-player levels ignore it.
        bool second = twoPlayers && !flag;
        PlayerObject* player = second ? m_player2 : m_player1;
        HoldEffect effect = holdEffect(player, second, macroFrame);

        if (effect == HoldEffect::None && !twoPlayers && m_gameState.m_isDualMode)
          effect = holdEffect(m_player2, true, macroFrame);

        if (effect != HoldEffect::None) {
          log::info("  Held button {} pressed at frame {} ({})", hold.button, macroFrame, effect == HoldEffect::Steady ? "ship or wave" : "it acts here in the recording");

          // In these modes a click does something of its own (flips gravity, flaps),
          // which the recorded hold didn't: keep the button down, undo the rest.
          // Not inside an orb, there the click goes to the orb.
          bool clicks = player->m_isBall || player->m_isBird || player->m_isSpider || player->m_isSwing;
          bool inOrb = player->m_touchingRings && player->m_touchingRings->count() > 0;
          bool undo = clicks && (!inOrb || !recorded.fresh);

          auto position = player->getPosition();
          auto absolute = player->m_position;
          double yVelocity = player->m_yVelocity;
          bool upsideDown = player->m_isUpsideDown;
          bool onGround = player->m_isOnGround;

          // The recorded click was used up before this point: it can't set off another
          // orb, so the press mustn't see the ones the player is touching.
          auto* rings = player->m_touchingRings;
          Ref<CCArray> noRings = CCArray::create();
          if (!recorded.fresh && rings) player->m_touchingRings = noRings;

          GJBaseGameLayer::handleButton(true, hold.button, flag);

          player->m_touchingRings = rings;

          if (undo) {
            if (player->m_isUpsideDown != upsideDown) player->flipGravity(upsideDown, true);
            player->setPosition(position);
            player->m_position = absolute;
            player->m_yVelocity = yVelocity;
            player->m_isOnGround = onGround;
          }

          if (!recorded.fresh) player->m_stateRingJump = false;

          g.safeMode = true;
          done = true;
        }
      }

      if (done) g.resumedHolds.erase(g.resumedHolds.begin() + i);
      else i++;
    }
  }

  void handlePlaying(int frame) {
    auto& g = Global::get();
    if (m_levelEndAnimationStarted) {
      if (g.continuing) {
        g.continuing = false;
        Notification::create("The macro completes the level, nothing to continue", NotificationIcon::Info)->show();
      }
      return;
    }

    if (m_player1->m_isDead) {
      m_player1->releaseAllButtons();
      m_player2->releaseAllButtons();
      return;
    }

    // Macro frames run on across recorded deaths (see Record Deaths).
    int macroFrame = frame + g.deathOffset;

    // Recorded death reached and the level didn't kill us itself: die now.
    if (g.macro.xdBotMacro && g.currentDeath < g.macro.deaths.size() && macroFrame >= g.macro.deaths[g.currentDeath]) {
      // A playtest is a single attempt, what comes after belongs to the next one.
      if (!PlayLayer::get()) {
        m_player1->releaseAllButtons();
        m_player2->releaseAllButtons();
        return;
      }

      g.forcingDeath = true;
      if (PlayLayer* pl = PlayLayer::get()) pl->destroyPlayer(m_player1, nullptr);
      g.forcingDeath = false;
      if (m_player1->m_isDead) return;
    }

    // First step of an attempt that starts somewhere other than the level start or
    // a practice checkpoint (the checkpoint case is handled below by respawnFrame).
    // Outside practice mode the game never has a real checkpoint to load, so what
    // it loads there is just the start position again (after a death, say).
    // A fresh attempt also reaches step 2 first now and then, so that isn't one.
    bool firstStep = g.attemptFirstStep;
    if (firstStep) g.resumedHolds.clear();
    bool midStart = firstStep && macroFrame > 2 && !(m_isPracticeMode && g.respawnFrame != -1);
    g.attemptFirstStep = false;

    bool located = false;
    if (midStart) {
      g.respawnFrame = -1;
      logMidStart(macroFrame);
      located = locateStart(frame, macroFrame);
    }

    g.midStartFrame = midStart ? macroFrame : -1;
    if (firstStep) g.midStartRun = midStart;

    // Any fresh attempt (level start or start position, not a practice checkpoint):
    // the first step measures, the second one moves the player onto the grid.
    bool freshStart = firstStep && !(m_isPracticeMode && g.respawnFrame != -1);
    if (freshStart && !located) beginStartAlign(macroFrame);
    else if (g.alignPending && macroFrame > g.alignFrame) finishStartAlign();
    else if (firstStep && macroFrame > 2 && g.attemptLogsLeft > 0) {
      log::info("First step at macro frame {} is a practice checkpoint respawn (respawnFrame {})", macroFrame, g.respawnFrame);
    }

    // Fixes for this frame go first: they were recorded right before that
    // frame's presses, and restoring velocity after a press would undo it.
    applyFixes(macroFrame);

    m_fields->macroInput = true;

    // Every input before this frame belongs to the run the macro was recorded in.
    // Replaying them all in this one step would fire each press's own effect again
    // (a ball flips gravity, a UFO flaps, a cube jumps) once per press, so they are
    // skipped, and only the buttons the macro is holding at this frame get pressed.
    if (midStart) {
      struct Held { int button; bool player2; bool down; int frame; };
      std::vector<Held> held;

      // In a one-player level either side's button is the same button.
      bool twoPlayers = m_levelSettings->m_twoPlayerMode;
      auto same = [&](auto const& in, int button, bool player2) {
        return in.button == button && (!twoPlayers || in.player2 == player2);
      };

      while (g.currentAction < g.macro.inputs.size() && static_cast<int>(g.macro.inputs[g.currentAction].frame) < macroFrame) {
        auto const& in = g.macro.inputs[g.currentAction];

        auto it = std::find_if(held.begin(), held.end(), [&](Held const& h) { return same(h, in.button, in.player2); });
        if (it == held.end()) held.push_back({ in.button, in.player2, in.down, static_cast<int>(in.frame) });
        else {
          it->down = in.down;
          it->frame = static_cast<int>(in.frame);
        }

        g.currentAction++;
      }

      for (auto const& h : held) {
        if (!h.down) continue;

        int released = INT_MAX;
        for (size_t i = g.currentAction; i < g.macro.inputs.size(); i++) {
          if (!same(g.macro.inputs[i], h.button, h.player2)) continue;
          released = static_cast<int>(g.macro.inputs[i].frame);
          break;
        }

        log::info("  Button {} is held here in the macro: pressed at frame {}, released at {}", h.button, h.frame, released);

        // The jump button is pressed when it matters (resumeHolds). Left and right
        // have no click to waste, and without recorded speeds there's no telling.
        if (h.button == 1 && stepTiming() && !g.macro.frameFixes.empty() && g.macro.frameFixes.front().p1.hasVel) {
          g.resumedHolds.push_back({ h.button, h.player2, h.frame, released });
          continue;
        }

        if (h.button == 1 && !g.macro.holdStateAt(macroFrame, h.frame, h.player2, !twoPlayers).counts) {
          log::info("  It was cancelled by the level before this point, not pressed");
          continue;
        }

        bool flag = Macro::flipControls() ? !h.player2 : h.player2;
        GJBaseGameLayer::handleButton(true, h.button, flag);
        g.safeMode = true;
      }
    }

    if (!g.resumedHolds.empty()) resumeHolds(macroFrame);

    while (g.currentAction < g.macro.inputs.size() && macroFrame >= g.macro.inputs[g.currentAction].frame) {
      auto input = g.macro.inputs[g.currentAction];

      // First step after loading a checkpoint: inputs from before it are already part
      // of the saved state, so they're skipped. Step timing applies a frame's inputs
      // at the start of its step, so inputs ON the checkpoint's frame still run.
      bool stale = frame == g.respawnFrame && (!stepTiming() || static_cast<int>(input.frame) < g.respawnFrame);

      if (!stale) {
        if (Macro::flipControls())
          input.player2 = !input.player2;

        GJBaseGameLayer::handleButton(input.down, input.button, input.player2);
      }

      g.currentAction++;
      g.safeMode = true;
    }

    g.respawnFrame = -1;
    g.midStartFrame = -1;
    m_fields->macroInput = false;

    // Continue: macro done, hand over to recording.
    if (g.continuing && g.currentAction >= g.macro.inputs.size() && g.currentDeath >= g.macro.deaths.size()) {
      if (PlayLayer* pl = PlayLayer::get()) Macro::finishContinue(pl);
      return;
    }

    if (g.currentAction == g.macro.inputs.size()) {
      // In the editor Play stays on, so every playtest plays the macro again.
      if (g.stopPlaying && PlayLayer::get()) {
        Macro::togglePlaying();
        Macro::resetState(true);

        return;
      }
    }

  }

  void handleButton(bool hold, int button, bool player2) {
    auto& g = Global::get();

    // A queued click being applied by stepRecording: straight to the game,
    // no queueing, mirroring or recording (stepRecording does those itself).
    if (g.applyingLive)
      return GJBaseGameLayer::handleButton(hold, button, player2);

    #ifdef GEODE_IS_MOBILE
    // There are no keyboard events on a phone, so heldButtons (which the
    // practice respawn fixes read to learn whether the player is still holding
    // a button) would never leave "released". Follow the player's own clicks.
    if (g.state != state::playing && !g.ignoreRecordAction && !g.delayedCall && button >= 1 && button <= 3)
      g.heldButtons[(button - 1) + (player2 ? 0 : 3)] = hold;
    #endif

    bool queueIt = g.state == state::recording && stepTiming() && !g.creatingTrajectory && !g.ignoreRecordAction && PlayLayer::get();

    if (!queueIt && g.p2mirror && m_gameState.m_isDualMode && !g.autoclicker) {
      GJBaseGameLayer::handleButton(g.mod->getSavedValue<bool>("p2_input_mirror_inverted") ? !hold : hold, button, !player2);
    }

    // An editor playtest that doesn't play the macro is the player's own.
    if (g.state == state::none || !Global::activeLayer())
      return GJBaseGameLayer::handleButton(hold, button, player2);

    if (g.state == state::playing) {
      if (g.mod->getSavedValue<bool>("macro_ignore_inputs") && !m_fields->macroInput)
        return;
      else return GJBaseGameLayer::handleButton(hold, button, player2);

    }
    else if (g.ignoreFrame != -1 && hold)
      return;

    int frame = Global::getCurrentFrame();

    if (frame >= 10 && hold)
      Global::hasIncompatibleMods();

    bool isDelayedInput = g.delayedFrameInput[(m_levelSettings->m_twoPlayerMode ? static_cast<int>(!player2) : 0)] != -1;
    bool isDelayedRelease = g.delayedFrameReleaseMain[(m_levelSettings->m_twoPlayerMode ? static_cast<int>(!player2) : 0)] != -1;

    if ((isDelayedInput || g.ignoreJumpButton == frame || isDelayedRelease) && button == 1) {
      if (g.ignoreJumpButton >= frame)
        g.delayedFrameInput[(m_levelSettings->m_twoPlayerMode ? static_cast<int>(!player2) : 0)] = g.ignoreJumpButton + 1;

      return;
    }

    if (g.state != state::recording) return GJBaseGameLayer::handleButton(hold, button, player2);

    // The game hands over its queued clicks after stepRecording, but before the
    // player moves: they count for this step, like they do without the bot.
    if (queueIt && g.stepOpen && g.lastStepFrame != -1) {
      int step = g.lastStepFrame;
      if (g.macro.frameFixes.empty() || g.macro.frameFixes.back().frame != step + g.deathOffset)
        g.macro.recordFrameFix(step, m_player1, m_player2);
      applyLiveInput({ hold, button, player2 }, step);
      return;
    }

    // Step timing: don't touch the player now; apply and record it at the
    // start of the next step (stepRecording), like playback does.
    if (queueIt) {
      if (button == 1 && FrameStepper::active())
        log::info("  {} came in outside of a step, waiting for the one after {}", hold ? "Press" : "Release", g.lastStepFrame);
      g.pendingInputs.push_back({ hold, button, player2 });
      return;
    }

    if (stepTiming())
      return GJBaseGameLayer::handleButton(hold, button, player2);

    bool recordIt = !g.ignoreRecordAction && !g.creatingTrajectory && !m_player1->m_isDead;

    // Input fix: state right before the press (always recorded).
    if (recordIt)
      g.macro.recordFrameFix(frame, m_player1, m_player2);

    GJBaseGameLayer::handleButton(hold, button, player2);

    if (!m_levelSettings->m_twoPlayerMode)
      player2 = false;

    if (recordIt) {
      g.macro.recordAction(frame, button, player2, hold);
      if (g.p2mirror && m_gameState.m_isDualMode)
        g.macro.recordAction(frame, button, !player2, g.mod->getSavedValue<bool>("p2_input_mirror_inverted") ? !hold : hold);
    }

  }
};

class $modify(PauseLayer) {

  void onPracticeMode(CCObject * sender) {
    PauseLayer::onPracticeMode(sender);
    if (Global::get().state != state::none) PlayLayer::get()->resetLevel();
  }

  void onNormalMode(CCObject * sender) {
    PauseLayer::onNormalMode(sender);
    auto& g = Global::get();

    g.checkpoints.clear();

    if (g.restart) {
      if (PlayLayer* pl = PlayLayer::get())
        pl->resetLevel();
    }

  }

  void onQuit(CCObject * sender) {
    PauseLayer::onQuit(sender);

    Macro::resetState();

    Loader::get()->queueInMainThread([] {
      auto& g = Global::get();
      if (g.renderer.recording) g.renderer.stop();
      if (g.renderer.recordingAudio) g.renderer.stopAudio();
    });
  }

  void goEdit() {
    PauseLayer::goEdit();

    Macro::resetState();
    
    Loader::get()->queueInMainThread([] {
      auto& g = Global::get();
      if (g.renderer.recording) g.renderer.stop();
      if (g.renderer.recordingAudio) g.renderer.stopAudio();
    });
  }

};
