#include "../includes.hpp"
#include "../ui/record_layer.hpp"

#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>

// l1upBot doesn't change the tick rate itself. Whatever TPS the game is running
// at (vanilla 240, or a mod menu's TPS bypass) is measured here, and every
// frame calculation uses that value through Global::getTPS().
//
// GD 2.2081 runs extra "half ticks" on top of the normal ones, and
// m_currentProgress counts both (vanilla 240 TPS reads as 480). So only full
// ticks are counted, by watching processCommands' isHalfTick flag, and divided
// by the level time that passed.

namespace {

    constexpr double minTPS = 1.0;
    constexpr double maxTPS = 100000.0;

    unsigned int lastProgress = 0;
    double lastLevelTime = 0.0;
    bool hasSample = false;

    // processCommands calls since the last update() finished.
    unsigned int fullTicks = 0;
    unsigned int halfTicks = 0;

    void resetSample() {
        hasSample = false;
        fullTicks = 0;
        halfTicks = 0;
    }

    void setDetectedTPS(float tps) {
        auto& g = Global::get();
        if (g.tps == tps) return;

        float old = g.tps;
        g.tps = tps;
        g.mod->setSavedValue("detected_tps", static_cast<double>(tps));

        log::info("Detected TPS changed: {} -> {}", old, tps);

        if (g.state == state::recording && !g.macro.inputs.empty())
            Notification::create(
                fmt::format("TPS changed to {} while recording", Utils::getSimplifiedString(fmt::format("{:.2f}", tps))),
                NotificationIcon::Warning
            )->show();

        if (g.layer) static_cast<RecordLayer*>(g.layer)->updateTPS();
    }

}

class $modify(TPSDetectBGL, GJBaseGameLayer) {

    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);

        if (isHalfTick) halfTicks++;
        else fullTicks++;
    }

    void update(float dt) {
        GJBaseGameLayer::update(dt);

        PlayLayer* pl = PlayLayer::get();
        if (!pl || static_cast<GJBaseGameLayer*>(pl) != this) {
            fullTicks = 0;
            halfTicks = 0;
            return;
        }

        unsigned int progress = m_gameState.m_currentProgress;
        double levelTime = m_gameState.m_levelTime;

        // Time warp below 1 makes ticks shorter than 1/TPS, so those
        // stretches are skipped and the last value is kept.
        bool usable = std::abs(m_gameState.m_timeWarp - 1.f) < 0.0001f && !pl->m_isPaused;

        if (hasSample && usable && progress > lastProgress && levelTime > lastLevelTime) {
            double elapsed = levelTime - lastLevelTime;
            unsigned int progressDelta = progress - lastProgress;

            // Prefer the full-tick count. If processCommands somehow didn't
            // fire, fall back to the progress counter minus the half ticks.
            double ticks = fullTicks > 0
                ? static_cast<double>(fullTicks)
                : static_cast<double>(progressDelta > halfTicks ? progressDelta - halfTicks : progressDelta);

            double tps = ticks / elapsed;

            if (tps >= minTPS && tps <= maxTPS) {
                // Rounded to 2 decimals so float error in the step size
                // (e.g. 239.99998) doesn't keep nudging the value.
                float rounded = static_cast<float>(std::round(tps * 100.0) / 100.0);

                if (rounded != Global::get().tps)
                    log::debug("TPS sample: full {} half {} progress +{} time +{:.6f} -> {}", fullTicks, halfTicks, progressDelta, elapsed, rounded);

                setDetectedTPS(rounded);
            }
        }

        lastProgress = progress;
        lastLevelTime = levelTime;
        hasSample = true;
        fullTicks = 0;
        halfTicks = 0;
    }

};

class $modify(TPSDetectPL, PlayLayer) {

    bool init(GJGameLevel* level, bool p1, bool p2) {
        resetSample();
        return PlayLayer::init(level, p1, p2);
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        resetSample();
    }

    void onQuit() {
        resetSample();
        PlayLayer::onQuit();
    }

};

$execute {
    auto& g = Global::get();
    double saved = g.mod->getSavedValue<double>("detected_tps", 240.0);
    g.tps = (saved >= minTPS && saved <= maxTPS) ? static_cast<float>(saved) : 240.f;
}
