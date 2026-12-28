#include "frame_stepper.hpp"
#include "show_trajectory.hpp"
#include "../ui/record_layer.hpp"

#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/CCParticleSystem.hpp>

#include <algorithm>
#include <chrono>

namespace {

    using Clock = std::chrono::steady_clock;

    // More than this per rendered frame isn't stepping any more, and it keeps a
    // lag spike from releasing a pile of steps at once.
    constexpr int maxTicksPerFrame = 8;

    struct State {
        bool active = false;
        bool holding = false;
        int ticks = 0;

        // Step key / button.
        int pending = 0;
        bool pressed = false;
        Clock::time_point pressedAt;
        int repeats = 0;

        // An attempt runs its first step by itself, so the level is on screen
        // and set up before it is held.
        PlayLayer* layer = nullptr;
        bool leadIn = false;
        double leadInTime = 0.0;

        // Music position when the level was held, and the steps run since.
        bool audioHeld = false;
        unsigned int musicTime = 0;
        double heldTime = 0.0;

        bool playersPaused = false;
        bool trajectoryShown = false;

        cocos2d::CCLabelBMFont* label = nullptr;
        cocos2d::CCNode* stepButton = nullptr;
        cocos2d::CCNode* offButton = nullptr;
        int labelFrame = -1;
    };

    State s;

    void resetPress() {
        s.pending = 0;
        s.pressed = false;
        s.repeats = 0;
    }

    double levelTime(PlayLayer* pl) {
        return pl->m_gameState.m_levelTime;
    }

    bool levelEnded(PlayLayer* pl) {
        return pl->m_levelEndAnimationStarted || pl->m_hasCompletedLevel;
    }

    bool canHold(PlayLayer* pl) {
        auto& g = Global::get();
        if (!s.active || g.renderer.recording || g.renderer.recordingAudio || g.continuing) return false;
        if (!pl->m_started || levelEnded(pl)) return false;

        // The respawn has to be able to happen.
        return pl->m_player1 && !pl->m_player1->m_isDead;
    }

    // Robot and spider animations run on their own clock, not the level's.
    void pauseNode(cocos2d::CCNode* node, bool pause) {
        if (!node) return;

        if (pause) node->pauseSchedulerAndActions();
        else node->resumeSchedulerAndActions();

        if (auto* children = node->getChildren())
            for (unsigned i = 0; i < children->count(); i++)
                pauseNode(static_cast<cocos2d::CCNode*>(children->objectAtIndex(i)), pause);
    }

    void pausePlayers(PlayLayer* pl, bool pause) {
        if (!pause && !s.playersPaused) return;
        s.playersPaused = pause;
        pauseNode(pl->m_player1, pause);
        pauseNode(pl->m_player2, pause);
    }

    void holdAudio(PlayLayer* pl) {
        auto* fmod = FMODAudioEngine::sharedEngine();

        if (!s.audioHeld) {
            s.audioHeld = true;
            s.musicTime = fmod->getMusicTimeMS(0);
            s.heldTime = 0.0;
        }

        // Does nothing when it is paused already. Asked for on every frame
        // because closing the pause menu starts the audio again.
        fmod->pauseAllAudio();
    }

    // resync: put the music where the level is now.
    void releaseAudio(bool resync) {
        if (!s.audioHeld) return;
        s.audioHeld = false;

        auto* fmod = FMODAudioEngine::sharedEngine();
        fmod->resumeAllAudio();

        if (resync && s.musicTime > 0 && s.heldTime > 0.0)
            fmod->setMusicTimeMS(s.musicTime + static_cast<unsigned int>(s.heldTime * 1000.0), true, 0);
    }

    // On-screen step button: a press steps, holding it repeats.
    class StepButton : public CCMenuItemSpriteExtra {
    public:
        static StepButton* create(cocos2d::CCNode* sprite) {
            auto* ret = new StepButton();
            if (ret->init(sprite, nullptr, nullptr, nullptr)) {
                ret->autorelease();
                return ret;
            }
            delete ret;
            return nullptr;
        }

        void selected() override {
            CCMenuItemSpriteExtra::selected();
            if (FrameStepper::active()) FrameStepper::press();
            else FrameStepper::setActive(true);
        }

        void unselected() override {
            CCMenuItemSpriteExtra::unselected();
            FrameStepper::release();
        }

        void activate() override {
            FrameStepper::release();
        }
    };

    class OffButton : public CCMenuItemSpriteExtra {
    public:
        static OffButton* create(cocos2d::CCNode* sprite) {
            auto* ret = new OffButton();
            if (ret->init(sprite, nullptr, nullptr, nullptr)) {
                ret->autorelease();
                return ret;
            }
            delete ret;
            return nullptr;
        }

        void activate() override {
            CCMenuItemSpriteExtra::activate();
            FrameStepper::setActive(false);
        }
    };

    void addInterface(PlayLayer* pl) {
        auto winSize = CCDirector::sharedDirector()->getWinSize();

        s.label = CCLabelBMFont::create("", "chatFont.fnt");
        s.label->setPosition({ winSize.width / 2.f, 12.f });
        s.label->setScale(0.625f);
        s.label->setZOrder(300);
        s.label->setID("frame-stepper-label"_spr);
        s.label->setVisible(false);
        pl->addChild(s.label);
        s.labelFrame = -1;

        auto* menu = CCMenu::create();
        menu->setPosition({ 0.f, 0.f });
        menu->setZOrder(300);
        menu->setID("frame-stepper-menu"_spr);
        pl->addChild(menu);

        // Right edge, above the platformer jump button. The off button is kept away
        // from the step button so one isn't hit for the other.
        auto* arrow = CCSprite::createWithSpriteFrameName("GJ_arrow_02_001.png");
        arrow->setFlipX(true);
        arrow->setOpacity(150);
        if (auto* step = StepButton::create(arrow)) {
            step->setPosition({ winSize.width - 38.f, winSize.height / 2.f });
            step->setID("step-button"_spr);
            step->setVisible(false);
            menu->addChild(step);
            s.stepButton = step;
        }

        auto* cross = CCSprite::createWithSpriteFrameName("GJ_deleteIcon_001.png");
        cross->setOpacity(150);
        if (auto* off = OffButton::create(cross)) {
            off->setPosition({ winSize.width - 38.f, winSize.height / 2.f + 62.f });
            off->setID("off-button"_spr);
            off->setVisible(false);
            menu->addChild(off);
            s.offButton = off;
        }
    }

    void updateInterface(PlayLayer* pl) {
        auto& g = Global::get();
        // Nothing to step through once the level is complete.
        bool rendering = g.renderer.recording || g.renderer.recordingAudio || levelEnded(pl);

        bool buttons = !rendering && FrameStepper::showButtons();

        if (s.stepButton) s.stepButton->setVisible(buttons && (s.active || g.state == state::recording));
        if (s.offButton) s.offButton->setVisible(buttons && s.active);
        if (!s.label) return;

        s.label->setVisible(!rendering && s.active && FrameStepper::showLabel());
        if (!s.label->isVisible()) return;

        // The last frame that ran, with and without a macro. getCurrentFrame is the
        // one that comes next.
        int frame = g.state == state::none
            ? static_cast<int>(std::nearbyint(levelTime(pl) * 240.0))
            : std::max(Global::getCurrentFrame() - 1, 0);

        if (frame == s.labelFrame) return;
        s.labelFrame = frame;
        s.label->setString(fmt::format("Frame Stepper: {}", frame).c_str());
    }

    int takeTicks() {
        int size = FrameStepper::stepSize();

        if (s.pressed) {
            auto* mod = Mod::get();
            double delay = mod->getSettingValue<int64_t>("frame_stepper_hold_delay") / 1000.0;
            double rate = static_cast<double>(mod->getSettingValue<int64_t>("frame_stepper_speed"));
            double held = std::chrono::duration<double>(Clock::now() - s.pressedAt).count() - delay;

            if (held > 0.0) {
                int due = 1 + static_cast<int>(held * rate);
                s.pending += (due - s.repeats) * size;
                s.repeats = due;

                // Slower than asked for: keep one press waiting, not a queue
                // that goes on after letting go.
                s.pending = std::min(s.pending, std::max(size, maxTicksPerFrame));
            }
        }

        // A big press is spread over a few frames.
        int ticks = std::clamp(s.pending, 0, maxTicksPerFrame);
        s.pending -= ticks;
        return ticks;
    }

}

bool FrameStepper::active() { return s.active; }
bool FrameStepper::holding() { return s.holding; }
int FrameStepper::ticks() { return s.ticks; }

int FrameStepper::stepSize() {
    return std::clamp(Mod::get()->getSavedValue<int>("frame_stepper_step_size", 1), 1, maxStepSize);
}

bool FrameStepper::showLabel() {
    return Mod::get()->getSavedValue<bool>("frame_stepper_label", true);
}

bool FrameStepper::showButtons() {
    return Mod::get()->getSavedValue<bool>("frame_stepper_buttons", buttonsByDefault);
}

void FrameStepper::setActive(bool on, bool updateMenu) {
    auto& g = Global::get();

    // Not during the level complete animation (key or button).
    auto* pl = PlayLayer::get();
    if (on && updateMenu && pl && levelEnded(pl)) return;

    s.active = on;
    resetPress();
    g.mod->setSavedValue("macro_frame_stepper", on);

    if (updateMenu && g.layer)
        if (auto* toggle = static_cast<RecordLayer*>(g.layer)->frameStepperToggle)
            toggle->toggle(on);
}

void FrameStepper::press() {
    if (!s.active || !PlayLayer::get()) return;

    s.pending = std::min(s.pending + stepSize(), std::max(stepSize(), maxTicksPerFrame));
    s.pressed = true;
    s.pressedAt = Clock::now();
    s.repeats = 0;
}

void FrameStepper::release() {
    s.pressed = false;
}

void FrameStepper::beginFrame() {
    auto& g = Global::get();
    auto* pl = PlayLayer::get();

    s.holding = false;
    s.ticks = 0;

    if (pl != s.layer) {
        // The old level's nodes are gone, only the audio is still there.
        releaseAudio(false);
        s.playersPaused = false;
        s.label = nullptr;
        s.stepButton = nullptr;
        s.offButton = nullptr;

        if (s.layer) setActive(false);
        s.layer = pl;

        if (pl) {
            s.leadIn = true;
            s.leadInTime = levelTime(pl);
            addInterface(pl);
        }
    }

    if (!pl) return;

    if (pl->m_isPaused) {
        resetPress();
        return;
    }

    updateInterface(pl);

    if (s.leadIn && levelTime(pl) > s.leadInTime) s.leadIn = false;

    if (!canHold(pl)) {
        resetPress();
        pausePlayers(pl, false);

        // After a death or a restart the game places the music itself.
        bool dead = pl->m_player1 && pl->m_player1->m_isDead;
        releaseAudio(!dead && !s.leadIn);
        return;
    }

    s.holding = true;
    g.safeMode = true;

    if (s.leadIn) {
        s.ticks = 1;
        pausePlayers(pl, false);
        releaseAudio(false);
        return;
    }

    holdAudio(pl);

    s.ticks = takeTicks();
    double rate = g.state == state::none ? 240.0 : Global::getTPS();
    s.heldTime += s.ticks / rate;

    pausePlayers(pl, s.ticks == 0);

    // The trajectory is drawn after a step. Switched on while the level is
    // held, it would otherwise stay empty until the next one.
    if (g.showTrajectory && !s.trajectoryShown && s.ticks == 0)
        ShowTrajectory::updateTrajectory(pl);
    s.trajectoryShown = g.showTrajectory;
}

class $modify(PlayLayer) {

    void resetLevel() {
        PlayLayer::resetLevel();

        s.leadIn = true;
        s.leadInTime = m_gameState.m_levelTime;
        resetPress();
    }

};

class $modify(cocos2d::CCParticleSystem) {

    void update(float dt) {
        if (s.holding && s.ticks == 0) return;
        CCParticleSystem::update(dt);
    }

};
