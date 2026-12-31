#include "../includes.hpp"

#include <Geode/modify/PlayLayer.hpp>

// Record Deaths.
// Recording (normal mode, option on): a real death is saved as a macro frame,
// and the restart that follows keeps the macro going instead of clearing it.
// Playing: dying at a saved frame (by the level, or forced by handlePlaying)
// moves on to the next attempt of the macro.

namespace {

    // How far off (in frames) a level-caused death may be from the recorded one.
    constexpr int deathTolerance = 2;

    void releaseHeld(PlayLayer* pl, int frame) {
        auto& g = Global::get();
        bool twoPlayers = pl->m_levelSettings->m_twoPlayerMode;

        for (int button = 1; button <= 3; button++) {
            if (button != 1 && !pl->m_levelSettings->m_platformerMode) continue;

            if (pl->m_player1 && pl->m_player1->m_holdingButtons[button])
                g.macro.inputs.push_back(input(frame, button, Macro::playerFlag(true, twoPlayers), false));

            if (twoPlayers && pl->m_player2 && pl->m_player2->m_holdingButtons[button])
                g.macro.inputs.push_back(input(frame, button, Macro::playerFlag(false, twoPlayers), false));
        }
    }

}

class $modify(RecordDeathsPL, PlayLayer) {

    // Early, so Playback Noclip blocks deaths before other mods count them.
    static void onModify(auto& self) {
        (void)self.setHookPriority("PlayLayer::destroyPlayer", Priority::First - 1000);
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        auto& g = Global::get();

        // Playback Noclip: ignore deaths while a macro plays. Recorded deaths
        // still happen (they're forced at their frame), and GD's anticheat
        // spike still goes through.
        if (g.noclipPlayback && g.state == state::playing && !g.forcingDeath && !g.creatingTrajectory
            && object != m_anticheatSpike && (player == m_player1 || player == m_player2)) {
            g.safeMode = true;
            return;
        }

        bool wasDead = m_player1 && m_player1->m_isDead;

        PlayLayer::destroyPlayer(player, object);

        // Only real deaths of the real player (not the trajectory, not noclip).
        if (g.creatingTrajectory || wasDead || !m_player1 || !m_player1->m_isDead) return;
        if (player != m_player1 && player != m_player2) return;
        if (m_isPracticeMode || !g.macro.xdBotMacro) return;

        int macroFrame = Global::getCurrentFrame() + g.deathOffset;

        if (g.state == state::recording && g.recordDeaths) {
            releaseHeld(this, macroFrame);
            g.macro.deaths.push_back(macroFrame);
            g.currentDeath = g.macro.deaths.size();
            g.deathRestart = true;
            return;
        }

        if (g.state == state::playing && g.currentDeath < g.macro.deaths.size()) {
            int target = g.macro.deaths[g.currentDeath];

            if (g.forcingDeath || std::abs(macroFrame - target) <= deathTolerance) {
                g.currentDeath++;
                g.deathRestart = true;
            }
        }
    }

};
