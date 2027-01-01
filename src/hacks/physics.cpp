#include "../includes.hpp"
#include "frame_stepper.hpp"
#include "../ui/game_ui.hpp"

#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/CCScheduler.hpp>

// TPS bypass, Lock Delta, Real Time and Speed.
//
// Lock Delta: every physics update gets exactly 1/TPS seconds, so inputs land
//   on the same tick every run (no float drift from GD's m_extraDelta rounding).
// Real Time: with Lock Delta on, run as many fixed ticks per rendered frame as
//   real time needs, so the game plays at normal speed. Off means exactly one
//   tick per frame (game speed then follows your FPS).
// Frame Stepper: holds the clock and runs single steps (frame_stepper.cpp).
// Speed: scales time before it reaches the game (and pitches the music).

namespace {

    // Without fixed steps (Lock Delta off, 240 TPS) the game rounds dt * speed to
    // steps itself; snapping the fractional part of the speed to these keeps that
    // clean while a macro is running.
    const std::vector<float> safeSpeedFractions = {
        0.f, 1.0f / 240, 1.0f / 120, 1.0f / 80, 1.0f / 60, 1.0f / 48,
        1.0f / 40, 1.0f / 30, 1.0f / 24, 1.0f / 20, 1.0f / 16,
        1.0f / 15, 1.0f / 12, 1.0f / 10, 1.0f / 8, 1.0f / 6,
        1.0f / 5, 1.0f / 4, 1.0f / 3, 1.0f / 2, 1.0f
    };

    float effectiveSpeed() {
        auto& g = Global::get();
        float speed = Global::getSpeed();
        if (speed == 1.f || g.state == state::none) return speed;

        // Fixed steps: the speed only decides how many run, not how long they are.
        if (g.lockDelta || g.continuing || Global::getTPS() != 240.f) return speed;

        float whole = std::floor(speed);
        float fraction = speed - whole;
        float closest = 0.f;

        for (float value : safeSpeedFractions)
            if (std::abs(fraction - value) < std::abs(fraction - closest))
                closest = value;

        float snapped = whole + closest;
        return snapped > 0.f ? snapped : 1.f / 240;
    }

    bool isPlayLayer(GJBaseGameLayer* layer) {
        PlayLayer* pl = PlayLayer::get();
        return pl && static_cast<GJBaseGameLayer*>(pl) == layer;
    }

    // A level, or an editor playtest that plays a macro.
    bool isActiveLayer(GJBaseGameLayer* layer) {
        return layer == Global::activeLayer();
    }

    // Paused, or an editor playtest that ended: no more steps this frame.
    bool stoppedRunning(GJBaseGameLayer* layer) {
        if (isPlayLayer(layer)) return static_cast<PlayLayer*>(layer)->m_isPaused;
        return !isActiveLayer(layer);
    }

    // GD 2.208 has a "Click Between Steps" option: a click that lands in the
    // second half of a step makes the game split that step in two. A macro
    // only stores whole steps, so a recording made with the option on would
    // contain split steps that playback never reproduces. While a macro is
    // recording or playing, both run whole steps; the option is put back after.
    void pinWholeSteps(GJBaseGameLayer* layer) {
        auto& g = Global::get();

        if (g.state != state::none) {
            if (g.pinnedLayer != layer) {
                g.pinnedLayer = layer;
                g.savedClickBetween = layer->m_clickBetweenSteps;
                geode::log::info(
                    "Click Between Steps was {}, Click On Steps is {}; running whole steps while a macro is active",
                    layer->m_clickBetweenSteps ? "on" : "off",
                    layer->m_clickOnSteps ? "on" : "off");
            }
            layer->m_clickBetweenSteps = false;
        }
        else if (g.pinnedLayer) {
            if (g.pinnedLayer == layer) layer->m_clickBetweenSteps = g.savedClickBetween;
            g.pinnedLayer = nullptr;
        }
    }

    // Only while recording or playing a macro; otherwise the game is vanilla.
    // The Frame Stepper needs exact single steps with or without a macro.
    bool bypassActive() {
        if (FrameStepper::holding()) return true;

        auto& g = Global::get();
        if (g.state == state::none) return false;
        return g.lockDelta || g.continuing || Global::getTPS() != 240.f;
    }

    // Without a macro the game keeps its own 240 steps per second.
    double tickLength() {
        return 1.0 / (Global::get().state == state::none ? 240.0 : Global::getTPS());
    }

}

class $modify(PhysicsBGL, GJBaseGameLayer) {

    void update(float dt) {
        auto& g = Global::get();

        // Clicks made between updates never belong to a step that has run.
        struct CloseStep { ~CloseStep() { Global::get().stepOpen = false; } } closeStep;

        if (isActiveLayer(this)) pinWholeSteps(this);
        else if (g.pinnedLayer == this) {
            // The editor again, in a playtest without a macro.
            m_clickBetweenSteps = g.savedClickBetween;
            g.pinnedLayer = nullptr;
        }

        if (!isActiveLayer(this) || !bypassActive())
            return GJBaseGameLayer::update(dt);

        double tick = tickLength();

        if (g.renderer.recording && g.renderer.together > 1) {
            g.leftOver = 0.0;
            return GJBaseGameLayer::update(static_cast<float>(tick * g.renderer.together));
        }

        if (FrameStepper::holding()) {
            g.leftOver = 0.0;

            for (int i = 0; i < FrameStepper::ticks(); i++) {
                // Clicks made while the level was held all belong to this step,
                // whatever the real time between them was.
                bool onSteps = m_clickOnSteps;
                bool betweenSteps = m_clickBetweenSteps;
                m_clickOnSteps = false;
                m_clickBetweenSteps = false;
                m_resumeTimer = 0;

                GJBaseGameLayer::update(static_cast<float>(tick));

                m_clickOnSteps = onSteps;
                m_clickBetweenSteps = betweenSteps;

                if (static_cast<PlayLayer*>(static_cast<GJBaseGameLayer*>(this))->m_isPaused || m_player1->m_isDead) break;
            }
            return;
        }

        // Lock Delta without Real Time: one tick per rendered frame.
        if (g.lockDelta && !g.realTime && !g.continuing) {
            g.leftOver = 0.0;
            return GJBaseGameLayer::update(static_cast<float>(tick));
        }

        // Fixed ticks at real-time speed.
        g.leftOver += dt;

        // Don't try to catch up more than a quarter second after a lag spike.
        double maxBacklog = std::max(0.25, tick);
        if (g.leftOver > maxBacklog) g.leftOver = maxBacklog;

        int ticks = static_cast<int>(std::floor(g.leftOver / tick + 1e-7));
        if (ticks <= 0) return;

        auto start = std::chrono::steady_clock::now();
        int done = 0;

        for (; done < ticks; done++) {
            GJBaseGameLayer::update(static_cast<float>(tick));

            // Paused mid-frame (e.g. Continue finished): don't run past it.
            if (stoppedRunning(this)) {
                g.leftOver = 0.0;
                return;
            }

            // Too slow to keep up: drop the rest instead of freezing the game.
            if (std::chrono::steady_clock::now() - start > std::chrono::milliseconds(33)) {
                done++;
                g.leftOver = 0.0;
                return;
            }
        }

        g.leftOver -= done * tick;
        if (g.leftOver < 0.0) g.leftOver = 0.0;
    }

    double getModifiedDelta(float dt) {
        auto& g = Global::get();
        if (!isActiveLayer(this) || !bypassActive())
            return GJBaseGameLayer::getModifiedDelta(dt);

        double tick = tickLength();

        if (m_resumeTimer > 0) {
            m_resumeTimer--;
            dt = 0.f;
        }

        // Time warp below 1 shortens each tick, like vanilla does with 1/240.
        double warp = m_gameState.m_timeWarp <= 1.f ? m_gameState.m_timeWarp : 1.0;
        double step = warp * tick;

        // Lock Delta: every update is exactly one step (or nothing while resuming), a
        // render can ask for more.
        // No remainder is carried, so an attempt, a checkpoint load or a pause can't
        // leave the next step with a different size.
        if (g.lockDelta || FrameStepper::holding()) {
            m_extraDelta = 0.0;
            return dt > 0.f ? step * (g.renderer.recording ? g.renderer.together : 1) : 0.0;
        }

        double total = dt + m_extraDelta;
        double rounded = std::round(total / step) * step;
        m_extraDelta = total - rounded;

        return rounded;
    }

};

class $modify(PhysicsScheduler, cocos2d::CCScheduler) {

    void update(float dt) {
        updateGame(dt);

        // A render does this for every picture it takes.
        if (!Global::get().renderer.recording) Interface::updateOverlays();
    }

    void updateGame(float dt) {
        auto& g = Global::get();

        // Runs every frame, in menus too: a focused text input whose screen
        // closed must not keep the keyboard.
        Global::releaseInputFocus(true);

        // Click Between Frames and similar mods are off while a macro runs.
        Global::syncInputMods();

        FrameStepper::beginFrame();

        // The renderer drives time itself.
        if (g.renderer.recording || g.renderer.recordingAudio || !Global::activeLayer()) {
            if (!g.renderer.recording) Global::updatePitch(1.f); // it sets its own
            return CCScheduler::update(dt);
        }

        float speed = g.state == state::none ? 1.f : effectiveSpeed();
        // No 10x chipmunk music while Continue fast-forwards.
        Global::updatePitch(g.continuing ? 1.f : speed);

        if (speed != 1.f)
            g.safeMode = true;

        // Everything on the game's clock moves as far as the steps do. Without a
        // step only menus and the like see time pass; the level gets none.
        if (FrameStepper::holding())
            return CCScheduler::update(FrameStepper::ticks() > 0 ? static_cast<float>(FrameStepper::ticks() * tickLength()) : dt);

        CCScheduler::update(dt * speed);
    }

};
