#pragma once

#include "includes.hpp"
#include "gdr/gdr.hpp"
#include "utils/utils.hpp"

#include <algorithm>

using namespace geode::prelude;

#define DIF(a, b) (std::fabs((a) - (b)) > 0.001f)

enum state {
    none,
    recording,
    playing
};

struct input : gdr::Input {
    input() = default;

    input(int frame, int button, bool player2, bool down)
        : Input(frame, button, player2, down) {}

    bool operator==(const input& other) const {
        return frame == other.frame &&
               player2 == other.player2 &&
               button == other.button &&
               down == other.down;
    }
};

struct Macro : gdr::Replay<Macro, input> {

    Macro() : Replay(l1upBotName.c_str(), l1upBotVersion.c_str()) {}

public:

    // Record Deaths: macro frames where the player died on purpose. Saved as
    // "deaths" in the file; bots that don't know it just ignore it.
    std::vector<int> deaths;

    // Timing 2: frames are GD's physics step counter and inputs are applied at
    // the start of their step, both when recording and playing. Older macros
    // (timing 1) use the level-time based frames and keep playing that way.
    bool progressFrames = false;

    // The random seed the macro was recorded with (Seed setting at that time).
    // Playback uses it, so a different Seed setting can't desync the macro.
    bool seeded = false;
    unsigned long long seedValue = 0;

    // How far into a tick the recording's first step was (0 from the level start,
    // more from a start position). Playback lines the player up with it.
    double startPhase = 0.0;

    // What the game makes of a jump button that is held down. The game can stop
    // counting it while it's still down (an S block ending a dash, an orb that
    // claims the touch), and a click can be used up. An entry is the state at the
    // start of that frame's step, saved when it changes; a press starts as fresh
    // and counting. Saved as "l1upHolds", which other bots ignore.
    struct HoldState {
        int frame;
        bool player2;  // same meaning as in the inputs
        bool counts;   // the game still takes the button as held
        bool fresh;    // the click can still set off an orb
    };
    std::vector<HoldState> holdStates;
    bool hasHoldStates = false; // recorded with them, even if there are none

    // The state of a hold that was pressed at frame `pressed`, at frame `frame`.
    HoldState holdStateAt(int frame, int pressed, bool player2, bool anyPlayer) const {
        HoldState state { pressed, player2, true, true };
        auto it = std::upper_bound(holdStates.begin(), holdStates.end(), frame,
            [](int f, HoldState const& s) { return f < s.frame; });

        while (it != holdStates.begin()) {
            --it;
            if (it->frame <= pressed) break;
            if (anyPlayer || it->player2 == player2) return *it;
        }
        return state;
    }

    void parseExtension(nlohmann::json::object_t const& obj) override {
        deaths.clear();
        progressFrames = false;
        seeded = false;
        seedValue = 0;
        startPhase = 0.0;
        holdStates.clear();
        hasHoldStates = false;
        if (auto h = obj.find("l1upHolds"); h != obj.end() && h->second.is_array()) {
            hasHoldStates = true;
            for (auto const& value : h->second) {
                if (!value.is_number_integer()) continue;
                long long v = value.get<long long>();
                if (v < 0) continue;
                holdStates.push_back({ static_cast<int>(v / 8), (v & 4) != 0, (v & 1) != 0, (v & 2) != 0 });
            }
            std::stable_sort(holdStates.begin(), holdStates.end(),
                [](HoldState const& a, HoldState const& b) { return a.frame < b.frame; });
        }
        if (auto sp = obj.find("start_phase"); sp != obj.end() && sp->second.is_number())
            startPhase = std::clamp(sp->second.get<double>(), 0.0, 1.0);
        if (auto t = obj.find("timing"); t != obj.end() && t->second.is_number_integer())
            progressFrames = t->second.get<int>() >= 2;
        if (auto s = obj.find("seed_value"); s != obj.end() && s->second.is_number_unsigned()) {
            seeded = true;
            seedValue = s->second.get<unsigned long long>();
        }

        auto it = obj.find("deaths");
        if (it == obj.end() || !it->second.is_array()) return;

        for (auto const& value : it->second)
            if (value.is_number_integer()) deaths.push_back(value.get<int>());

        std::sort(deaths.begin(), deaths.end());
    }

    nlohmann::json::object_t saveExtension() const override {
        nlohmann::json::object_t obj;
        if (!deaths.empty()) obj["deaths"] = deaths;
        if (progressFrames) obj["timing"] = 2;
        if (seeded) obj["seed_value"] = seedValue;
        if (startPhase > 0.0) obj["start_phase"] = startPhase;
        if (hasHoldStates) {
            // One number each: the frame, and three bits.
            std::vector<long long> values;
            values.reserve(holdStates.size());
            for (auto const& s : holdStates)
                values.push_back(static_cast<long long>(s.frame) * 8 + (s.player2 ? 4 : 0) + (s.fresh ? 2 : 0) + (s.counts ? 1 : 0));
            obj["l1upHolds"] = values;
        }
        return obj;
    }

    // Clears inputs, frame fixes and deaths, plus the playback/recording
    // position used by Record Deaths.
    static void resetDeathState();
    uintptr_t seed = 0;
    bool xdBotMacro = true;

    static void recordAction(int frame, int button, bool player2, bool hold);

    static void recordFrameFix(int frame, PlayerObject* p1, PlayerObject* p2);

    static int save(std::string author, std::string desc, std::string path, bool json = false, bool overwrite = false);

    static void autoSave(GJGameLevel* level, int number, bool overwrite = false);

    static void tryAutosave(GJGameLevel* level, CheckpointObject* cp);

    static void updateInfo(PlayLayer* pl);

    // Warns when a macro's TPS doesn't match the TPS the game is running at.
    static void updateTPS();

    // Reads a macro of any kind (.gdr, .gdr.json, .xd). False if the file can't be
    // read or has no inputs in it; `macro` is left alone then.
    static bool readFile(std::filesystem::path const& path, Macro& macro);

    static Macro XDtoGDR(std::string const& text);

    static void resetVariables();

    static void resetState(bool cp = false);

    static void togglePlaying();

    static bool startContinue();
    static void finishContinue(PlayLayer* pl);
    static void endContinue();

    static void toggleRecording();

    static bool flipControls();

    // An input's `player2` is what the game's own click function gets, and there
    // true means player 1. One-player levels ignore it (false in the macro).
    static bool playerFlag(bool player1, bool twoPlayers) {
        return twoPlayers && player1;
    }

    // What to give the game's click function for a macro's flag, and back.
    static bool liveFlag(bool flag) {
        return Macro::flipControls() ? !flag : flag;
    }

    // Only for showing inputs: is this macro for a two-player level, and whose
    // input is it.
    static bool usesTwoPlayers(std::vector<input> const& inputs);
    static bool isPlayerTwo(input const& in, bool twoPlayers) {
        return twoPlayers ? !in.player2 : in.player2;
    }

};

struct button {
    int button;
    bool player2;
    bool down;
};

struct PlayerData {
    // GD 2.2091's bindings use plain std containers on every platform, so these
    // are saved and restored everywhere (older builds skipped them off Windows).
    std::unordered_map<int, GJPointDouble> m_rotateObjectsRelated;
    std::unordered_map<int, GameObject*> m_potentialSlopeMap;
    std::unordered_set<int> m_touchedRings;
    std::unordered_set<int> m_usedRings;
    std::map<int, bool> m_touchedForceIds;
    std::map<int, bool> m_holdingButtons;
    std::vector<float> m_playerFollowFloats;
    cocos2d::CCPoint position;
    float rotation;
    bool m_holdingRight;
    bool m_holdingLeft;
    cocos2d::CCNode* m_mainLayer;
    bool m_wasTeleported;
    bool m_fixGravityBug;
    bool m_reverseSync;
    double m_yVelocityBeforeSlope;
    double m_dashX;
    double m_dashY;
    double m_dashAngle;
    double m_dashStartTime;
    DashRingObject* m_dashRing;
    double m_slopeStartTime;
    bool m_justPlacedStreak;
    GameObject* m_maybeLastGroundObject;
    cocos2d::CCDictionary* m_collisionLogTop;
    cocos2d::CCDictionary* m_collisionLogBottom;
    cocos2d::CCDictionary* m_collisionLogLeft;
    cocos2d::CCDictionary* m_collisionLogRight;
    int m_lastCollisionBottom;
    int m_lastCollisionTop;
    int m_lastCollisionLeft;
    int m_lastCollisionRight;
    int m_unk50C;
    int m_unk510;
    GameObject* m_currentSlope2;
    GameObject* m_preLastGroundObject;
    float m_slopeAngle;
    bool m_slopeSlidingMaybeRotated;
    bool m_quickCheckpointMode;
    GameObject* m_collidedObject;
    GameObject* m_lastGroundObject;
    GameObject* m_collidingWithLeft;
    GameObject* m_collidingWithRight;
    int m_maybeSavedPlayerFrame;
    double m_scaleXRelated2;
    double m_groundYVelocity;
    double m_yVelocityRelated;
    double m_scaleXRelated3;
    double m_scaleXRelated4;
    double m_scaleXRelated5;
    bool m_isCollidingWithSlope;
    bool m_isBallRotating;
    bool m_unk669;
    GameObject* m_currentPotentialSlope;
    GameObject* m_currentSlope;
    double unk_584;
    int m_collidingWithSlopeId;
    bool m_slopeFlipGravityRelated;
    cocos2d::CCArray* m_particleSystems;
    float m_slopeAngleRadians;
    float m_rotationSpeed;
    float m_rotateSpeed;
    bool m_isRotating;
    bool m_isBallRotating2;
    bool m_hasGlow;
    bool m_isHidden;
    double m_speedMultiplier;
    double m_yStart;
    double m_gravity;
    float m_trailingParticleLife;
    float m_unk648;
    double m_gameModeChangedTime;
    bool m_padRingRelated;
    bool m_maybeReducedEffects;
    bool m_maybeIsFalling;
    bool m_shouldTryPlacingCheckpoint;
    bool m_playEffects;
    bool m_maybeCanRunIntoBlocks;
    bool m_hasGroundParticles;
    bool m_hasShipParticles;
    bool m_isOnGround3;
    bool m_checkpointTimeout;
    double m_lastCheckpointTime;
    double m_lastJumpTime;
    double m_lastFlipTime;
    double m_flashTime;
    float m_flashDuration;
    float m_flashDelay;
    double m_lastSpiderFlipTime;
    bool m_unkBool5;
    bool m_maybeIsVehicleGlowing;
    bool m_switchWaveTrailColor;
    bool m_practiceDeathEffect;
    double m_accelerationOrSpeed;
    double m_snapDistance;
    bool m_ringJumpRelated;
    GameObject* m_objectSnappedTo;
    CheckpointObject* m_pendingCheckpoint;
    int m_onFlyCheckpointTries;
    bool m_maybeSpriteRelated;
    bool m_useLandParticles0;
    float m_landParticlesAngle;
    float m_landParticleRelatedY;
    int m_playerStreak;
    double m_slopeRotation;
    double m_currentSlopeYVelocity;
    double m_unk3d0;
    double m_blackOrbRelated;
    bool m_unk3e0;
    bool m_unk3e1;
    bool m_isAccelerating;
    bool m_isCurrentSlopeTop;
    double m_collidedTopMinY;
    double m_collidedBottomMaxY;
    double m_collidedLeftMaxX;
    double m_collidedRightMinX;
    bool m_canPlaceCheckpoint;
    bool m_maybeIsColliding;
    bool m_jumpBuffered;
    bool m_stateRingJump;
    bool m_wasJumpBuffered;
    bool m_wasRobotJump;
    unsigned char m_stateJumpBuffered;
    bool m_stateRingJump2;
    bool m_touchedRing;
    bool m_touchedCustomRing;
    bool m_touchedGravityPortal;
    bool m_maybeTouchedBreakableBlock;
    geode::SeedValueRSV m_jumpRelatedAC2;
    bool m_touchedPad;
    double m_yVelocity;
    double m_fallSpeed;
    bool m_isOnSlope;
    bool m_wasOnSlope;
    float m_slopeVelocity;
    bool m_maybeUpsideDownSlope;
    bool m_isShip;
    bool m_isBird;
    bool m_isBall;
    bool m_isDart;
    bool m_isRobot;
    bool m_isSpider;
    bool m_isUpsideDown;
    bool m_isDead;
    bool m_isOnGround;
    bool m_isGoingLeft;
    bool m_isSideways;
    bool m_isSwing;
    int m_reverseRelated;
    double m_maybeReverseSpeed;
    double m_maybeReverseAcceleration;
    float m_xVelocityRelated2;
    bool m_isDashing;
    int m_dashFireFrame;
    int m_groundObjectMaterial;
    float m_vehicleSize;
    float m_playerSpeed;
    cocos2d::CCPoint m_shipRotation;
    cocos2d::CCPoint m_lastPortalPos;
    float m_unkUnused3;
    bool m_isOnGround2;
    double m_lastLandTime;
    float m_platformerVelocityRelated;
    bool m_maybeIsBoosted;
    double m_scaleXRelatedTime;
    bool m_decreaseBoostSlide;
    bool m_unkA29;
    bool m_isLocked;
    bool m_controlsDisabled;
    cocos2d::CCPoint m_lastGroundedPos;
    cocos2d::CCArray* m_touchingRings;
    GameObject* m_lastActivatedPortal;
    bool m_hasEverJumped;
    bool m_hasEverHitRing;
    cocos2d::CCPoint m_position;
    bool m_isSecondPlayer;
    bool m_unkA99;
    double m_totalTime;
    bool m_isBeingSpawnedByDualPortal;
    float m_audioScale;
    float m_unkAngle1;
    float m_yVelocityRelated3;
    bool m_defaultMiniIcon;
    bool m_swapColors;
    bool m_switchDashFireColor;
    int m_followRelated;
    float m_unk838;
    int m_stateOnGround;
#if L1UP_GD_2091
    float m_stateUnk;
#else
    unsigned char m_stateUnk;
    unsigned char m_stateNoStickX;
    unsigned char m_stateNoStickY;
    unsigned char m_stateUnk2;
#endif
    int m_stateBoostX;
    int m_stateBoostY;
    int m_maybeStateForce2;
    int m_stateScale;
    double m_platformerXVelocity;
    bool m_leftPressedFirst;
    double m_scaleXRelated;
    bool m_maybeHasStopped;
    float m_xVelocityRelated;
    bool m_maybeGoingCorrectSlopeDirection;
    bool m_isSliding;
    double m_maybeSlopeForce;
    bool m_isOnIce;
    double m_physDeltaRelated;
    bool m_isOnGround4;
    int m_maybeSlidingTime;
    double m_maybeSlidingStartTime;
    double m_changedDirectionsTime;
    double m_slopeEndTime;
    bool m_isMoving;
    bool m_platformerMovingLeft;
    bool m_platformerMovingRight;
    bool m_isSlidingRight;
    double m_maybeChangedDirectionAngle;
    double m_unkUnused2;
    bool m_isPlatformer;
    int m_stateNoAutoJump;
    int m_stateDartSlide;
    int m_stateHitHead;
    int m_stateFlipGravity;
    float m_gravityMod;
    int m_stateForce;
    cocos2d::CCPoint m_stateForceVector;
    bool m_affectedByForces;
    float m_somethingPlayerSpeedTime;
    float m_playerSpeedAC;
    bool m_fixRobotJump;
    bool m_inputsLocked;
    bool m_gv0123;
    int m_iconRequestID;
    cocos2d::CCArray* m_unk958;
    int m_unkUnused;
    bool m_isOutOfBounds;
    float m_fallStartY;
    bool m_disablePlayerSqueeze;
    bool m_robotAnimation1Enabled;
    bool m_robotAnimation2Enabled;
    bool m_spiderAnimationEnabled;
    bool m_ignoreDamage;
    bool m_enable22Changes;
};

struct CheckpointData {
    int frame;
    PlayerData p1;
    PlayerData p2;
    uintptr_t seed;
    int previousFrame;
};
