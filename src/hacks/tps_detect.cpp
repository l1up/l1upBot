#include "../includes.hpp"
#include "../ui/record_layer.hpp"

#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>

// l1upBot doesn't change the tick rate itself. Whatever TPS the game is running
// at (vanilla 240, or a mod menu's TPS bypass) is measured here, and every
// frame calculation uses that value through Global::getTPS().
//
// m_currentProgress counts physics ticks and m_levelTime counts level seconds,
// so ticks / seconds between two updates is the tick rate.

namespace {

    constexpr double minTPS = 1.0;
    constexpr double maxTPS = 100000.0;

    unsigned int lastProgress = 0;
    double lastLevelTime = 0.0;
    bool hasSample = false;

    void resetSample() {
        hasSample = false;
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

    void update(float dt) {
        GJBaseGameLayer::update(dt);

        PlayLayer* pl = PlayLayer::get();
        if (!pl || static_cast<GJBaseGameLayer*>(pl) != this) return;

        unsigned int progress = m_gameState.m_currentProgress;
        double levelTime = m_gameState.m_levelTime;

        // Time warp below 1 makes ticks shorter than 1/TPS, so those
        // stretches are skipped and the last value is kept.
        bool usable = std::abs(m_gameState.m_timeWarp - 1.f) < 0.0001f && !pl->m_isPaused;

        if (hasSample && usable && progress > lastProgress && levelTime > lastLevelTime) {
            double ticks = static_cast<double>(progress - lastProgress);
            double tps = ticks / (levelTime - lastLevelTime);

            if (tps >= minTPS && tps <= maxTPS) {
                // Rounded to 2 decimals so float error in the step size
                // (e.g. 239.99998) doesn't keep nudging the value.
                float rounded = static_cast<float>(std::round(tps * 100.0) / 100.0);
                setDetectedTPS(rounded);
            }
        }

        lastProgress = progress;
        lastLevelTime = levelTime;
        hasSample = true;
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
