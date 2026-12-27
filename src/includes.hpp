#pragma once

#include <Geode/Geode.hpp>
#include "Compat.hpp"
#include <Geode/utils/async.hpp>
// #include <Geode/loader/SettingEvent.hpp>

#include <string>
#include <thread>
#include <mutex>
#include <queue>
#include <cmath>
#include <vector>

#include "renderer/renderer.hpp"
#include "macro.hpp"

using namespace geode::prelude;


const int indexButton[6] = { 1, 2, 3, 1, 2, 3 };

const std::map<int, int> buttonIndex[2] = { { {1, 0}, {2, 1}, {3, 2} }, { {1, 3}, {2, 4}, {3, 5} } };

const int sidesButtons[4] = { 1, 2, 4, 5 };

#define STATIC_CREATE(class, width, height) \
    static class* create() { \
        class* ret = new class(); \
        if (ret->geode::Popup::init(width, height, Utils::getTexture().c_str()) && ret->setup()) { \
            ret->autorelease(); \
            ret->m_noElasticity = true; /* no pop-up animation, Speed would slow it down */ \
            return ret; \
        } \
        delete ret; \
        return nullptr; \
    }

class Global {

    Global() {}

public:

    static auto& get() {
        static Global instance;
        return instance;
    }

    static bool hasIncompatibleMods();

    // Physics tick rate set in the menu (hacks/physics.cpp runs the bypass).
    static float getTPS();

    // Game speed multiplier set in the menu (1 = normal).
    static float getSpeed();
    static void setAccuracy(std::string const& mode);

    // The text input that currently holds the keyboard. Kept alive so it can be
    // released if its screen goes away while it is still focused.
    CCTextInputNode* focusedInput = nullptr;
    static void setFocusedInput(CCTextInputNode* node);
    static void releaseInputFocus(bool onlyIfStale);

    // Click Between Frames style mods are switched off while a macro records or
    // plays, and put back afterwards. Called every frame; only acts on a change.
    static void syncInputMods();

    static void setTPS(float tps);

    static void updatePitch(float value);

    static int getCurrentFrame();

    // The layer a macro runs in: the level, or the editor while one of its
    // playtests plays the macro. nullptr when there is neither.
    static GJBaseGameLayer* activeLayer();

    static void updateKeybinds();

    static void updateSeed(bool isRestart = false);

    static PauseLayer* getPauseLayer();

    Mod* mod = Mod::get();
    geode::Popup* layer = nullptr;

    Macro macro;
    Renderer renderer;
    state state = none;

    std::unordered_map<CheckpointObject*, CheckpointData> checkpoints;
    std::unordered_set<int> allKeybinds;
    std::unordered_set<int> playedFrames;
    std::vector<int> keybinds[6];

    int lastAutoSaveFrame = 0;
    std::chrono::time_point<std::chrono::steady_clock> lastAutoSaveMS = std::chrono::steady_clock::now();
    int currentSession = 0;

    bool cancelCheckpoint = false;
    bool ignoreRecordAction = false;
    bool restart = false;
    bool restartLater = false;
    bool creatingTrajectory = false;
    bool firstAttempt = false;

    bool safeMode = false;
    bool layoutMode = false;
    bool showTrajectory = false;
    bool coinFinder = false;
    bool seedEnabled = false;
    bool frameLabel = false;
    bool trajectoryBothSides = false;
    bool p2mirror = false;
    bool lockDelta = true;
    bool realTime = true;
    bool recordDeaths = false;
    bool stopPlaying = false;
    // The editor playtest that is running was started to play the macro.
    bool editorRun = false;
    float tps = 240.f;
    float speed = 1.f;
    float currentPitch = 1.f;
    double leftOver = 0.0; // real-time accumulator for fixed ticks
    bool autoclicker = false;
    bool autoclickerP1 = false;
    bool autoclickerP2 = false;
    int holdFor = 0;
    int releaseFor = 0;
    int holdFor2 = 0;
    int releaseFor2 = 0;
    bool autosaveIntervalEnabled = false;
    int autosaveInterval = 600000;
    float autosaveCheck = 2.f;
    bool autosaveEnabled = false;

    bool ignoreStopDashing[2] = { false, false };
    bool addSideHoldingMembers[2] = { false, false };
    bool wasHolding[6] = { false, false, false, false, false, false };
    bool heldButtons[6] = { false, false, false, false, false, false };

    int delayedFrameRelease[2][2] = { { -1, -1 }, { -1, -1 } };
    int delayedFrameReleaseMain[2] = { -1, -1 };
    int delayedFrameInput[2] = { -1, -1 };
    int ignoreFrame = -1;
    int respawnFrame = -1;
    // Set on every attempt reset while playing; the first step consumes it. If that
    // step isn't the level start or a practice checkpoint (a start position, say),
    // midStartFrame holds its macro frame for the rest of that step.
    bool attemptFirstStep = false;
    int midStartFrame = -1;

    // Start alignment (Vanilla): measured over the first step, applied on the second.
    bool alignPending = false;
    int alignFrame = 0;
    double alignTicks = 0.0;
    float alignX = 0.f;

    // Added to the frame while playing: a start position's clock can be wrong by
    // whole frames, so the first step finds the frame from the player's x instead.
    int startShift = 0;
    int ignoreJumpButton = -1;
    int frameOffset = 0;
    int previousFrame = 0;

    size_t currentAction = 0;
    size_t currentFrameFix = 0;

    // Record Deaths: frame offset of the current attempt inside the macro,
    // index of the next death to play, and whether the coming reset follows
    // a recorded / intended death.
    int deathOffset = 0;
    size_t currentDeath = 0;
    bool deathRestart = false;
    bool forcingDeath = false;

    // Continue: play the macro fast, then switch to recording at its end.
    bool continuing = false;
    bool continueSession = false;
    size_t continueInputs = 0;
    size_t continueFrameFixes = 0;
    size_t continueDeaths = 0;
    size_t continueHoldStates = 0;
    float continueSpeed = 10.f;

    // Step-based recording: live clicks wait here and are applied (and
    // recorded) at the start of the next physics step, the same point where
    // playback applies its inputs.
    struct PendingInput { bool hold; int button; bool player2; };
    std::vector<PendingInput> pendingInputs;
    int lastStepFrame = -1;
    // Between stepRecording and the player moving in that step. The game hands its
    // queued clicks over in here; they still belong to this step.
    bool stepOpen = false;
    // Steps still to log after a reset while a macro is active (see logAttemptStart).
    int stepLogsLeft = 0;
    int attemptLogsLeft = 0;
    bool applyingLive = false;
    bool syncHeldNext = false;
    // True while the bot itself is sending a delayed press or release, so the
    // held-button tracker doesn't mistake it for the player's own click.
    bool delayedCall = false;
    // Respawn-fix decisions still to log (see InputPracticeFixes::applyFixes).
    int respawnLogsLeft = 20;

    // The game's own "Click Between Steps" option, remembered while a macro is
    // recording or playing so it can be put back afterwards.
    GJBaseGameLayer* pinnedLayer = nullptr;
    bool savedClickBetween = false;

    bool noclipPlayback = false;
    bool desyncCheck = true;
    bool desyncWarned = false;
    // A start position never begins in the recorded state, so its check measures
    // how far playback drifts from the offset it started with, not the offset.
    bool midStartRun = false;
    // Buttons the macro was holding where a start position begins, that aren't
    // pressed yet (see resumeHolds in main.cpp).
    struct ResumedHold {
        int button;
        bool player2;
        int pressed;  // frame of the press in the macro
        int released; // and of the release
    };
    std::vector<ResumedHold> resumedHolds;
    bool startOffsetSet = false;
    cocos2d::CCPoint startOffset = {0.f, 0.f};
    int startChecksLeft = 0;
    int frameFixesLimit = 240;
    bool frameFixes = false;
    bool inputFixes = false;

    int currentPage = 0;
    uintptr_t latestSeed = 0;
};