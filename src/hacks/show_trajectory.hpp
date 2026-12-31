#pragma once

#include "../includes.hpp"
#include "../practice_fixes/practice_fixes.hpp"
#include "layout_mode.hpp"

#include <chrono>
#include <map>
#include <set>
#include <unordered_map>
#include <unordered_set>

const std::unordered_set<int> portalIDs = { 101, 99, 11, 10, 200, 201, 202, 203, 1334 };
const std::unordered_set<int> collectibleIDs = { 1329,1275,1587,1589,1598,1614,3601,4401,4402,4403,4404,4405,4406,4407,4408,4409,4410,4411,4412,4413,4414,4415,4416,4417,4418,4419,4420,4421,4422,4423,4424,4425,4426,4427,4428,4429,4430,4431,4432,4433,4434,4435,4436,4437,4438,4439,4440,4441,4442,4443,4444,4445,4446,4447,4448,4449,4450,4451,4452,4453,4454,4455,4456,4457,4458,4459,4460,4461,4462,4463,4464,4465,4466,4467,4468,4469,4470,4471,4472,4473,4474,4475,4476,4477,4478,4479,4480,4481,4482,4483,4484,4485,4486,4487,4488,4538,4489,4490,4491,4492,4493,4494,4495,4496,4497,4537,4498,4499,4500,4501,4502,4503,4504,4505,4506,4507,4508,4509,4510,4511,4512,4513,4514,4515,4516,4517,4518,4519,4520,4521,4522,4523,4524,4525,4526,4527,4528,4529,4530,4531,4532,4533,4534,4535,4536,4539 };
const std::unordered_set<int> objectTypes = { 0, 2, 47, 25 };

// GameObjectType values the simulation reacts to. Kept as plain ints so the
// header does not depend on the enum being visible everywhere.
namespace trajtype {

    // Pads: yellow, pink, gravity, red, spider.
    inline bool isPad(int type) {
        return type == 8 || type == 9 || type == 10 || type == 34 || type == 44;
    }

    // Orbs: yellow, pink, gravity, green, drop, red, dash, gravity dash, spider.
    // (Custom orbs only trigger groups, they never move the player.)
    inline bool isOrb(int type) {
        return type == 11 || type == 12 || type == 13 || type == 29 || type == 32
            || type == 35 || type == 37 || type == 38 || type == 43;
    }

    // Game-mode portals: ship, cube, ball, ufo, wave, robot, spider, swing.
    inline bool isModePortal(int type) {
        return type == 5 || type == 6 || type == 16 || type == 19
            || type == 26 || type == 27 || type == 33 || type == 41;
    }

}

class TrajectoryNode : public cocos2d::CCDrawNode {
public:
    static TrajectoryNode* create() {
        TrajectoryNode* ret = new TrajectoryNode();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }

        delete ret;
        return nullptr;

    }
};

class ShowTrajectory {

public:

    static auto& get() {
        // Never destroyed: it holds game objects, and at exit the game that
        // would have to free them is already gone.
        static ShowTrajectory* instance = new ShowTrajectory();
        return *instance;
    }


    void updateMergedColor();

    void setColor1(cocos2d::ccColor3B color);

    void setColor2(cocos2d::ccColor3B color);

    static void trajectoryOff();

    static cocos2d::CCDrawNode* trajectoryNode();

    static void updateTrajectory(PlayLayer* pl);

    static CCDrawNode* createNode();

    // What a line does with the button.
    enum class Press {
        Hold,
        Release,
        Keep // whatever the real player is doing (the partner in a two-player level)
    };

    // The player as it was before a click. An orb takes the click away from the
    // gamemode, so whatever the gamemode did with it is undone.
    struct BeforeClick {
        cocos2d::CCRect rect;
        cocos2d::CCPoint position;
        cocos2d::CCPoint absolute; // the player's own m_position
        double yVelocity = 0.0;
        bool upsideDown = false;
        bool onGround = false;
    };

    // One simulated player.
    struct Line {
        PlayerObject* fake = nullptr;
        PlayerObject* real = nullptr;
        const PlayerData* data = nullptr; // the real player's state, saved once per frame
        Press press = Press::Release;
        bool draw = true;

        bool cancelled = false; // died, or left the simulation
        bool orbFired = false;  // already clicked its one orb
        bool seeding = false;
        bool dashing = false;   // the real player is in a dash
        RingObject* startOrb = nullptr;
        BeforeClick beforeClick;

        // Objects the fake player overlapped on the previous / current physics
        // sub-step, so a pad or portal fires once per touch, not every tick.
        std::unordered_set<GameObject*> contactPrev;
        std::unordered_set<GameObject*> contactNow;
    };

    // Simulates the line, or in a dual both icons side by side: the game links
    // their gravity, so one can't be predicted without the other.
    static void simulate(PlayLayer* pl, Line* first, Line* second, bool inverted);

    // The other icon of a simulated dual, or nullptr.
    static PlayerObject* partnerOf(PlayerObject* fake);

    // Whether a gravity flip of one icon flips the other one too.
    static bool gravityLinked(PlayLayer* pl, PlayerObject* a, PlayerObject* b);

    // `fake` has just flipped: its partner follows if they are linked and the
    // game hasn't done it already.
    static void linkPartner(PlayerObject* fake);

    static void comparePrediction(PlayLayer* pl);

    // Watches the real icons of a dual, once per step.
    static void learnLink(PlayLayer* pl);

    static BeforeClick snapshot(PlayerObject* player);
    static void restoreSnapshot(PlayerObject* player, BeforeClick const& old);

    // Nothing the simulation does may reach the real players. Puts them back
    // (and logs it) if something did.
    static void checkReal(PlayerObject* real, const PlayerData& data, int number);

    static void loadSettings();

    static void drawPlayerHitbox(PlayerObject* player, CCDrawNode* drawNode);

    static std::vector<cocos2d::CCPoint> getVertices(PlayerObject* player, cocos2d::CCRect rect, float rotation);

    static void handlePortal(PlayerObject* player, int id);

    static bool touchesHazard(GJBaseGameLayer* layer, PlayerObject* player, const std::vector<GameObject*>& hazards);

    // Simulated interactions with pads, orbs and game-mode portals. Called
    // from the collision hook for the fake player only.
    static void touchSpecials(GJBaseGameLayer* layer, PlayerObject* fake);

    static void applyModePortal(PlayerObject* player, int type);

    // Game-mode portals that change the height of the floor and ceiling (ship,
    // ball, ufo, wave, spider, swing).
    static bool isBoundedMode(int portalType);

    // Floor and ceiling. The game keeps one pair for the whole level, and it
    // only changes when a real player passes a game-mode portal. A line that
    // passes one uses the pair that portal would set.
    struct Bounds {
        float portalPosY; // where the portal was; a moved portal is worked out again
        float floor;
        float ceiling;
        float portalY;    // what the game itself stores
        float modeHeight;
    };

    static void learnBounds(PlayLayer* pl);
    static void applyBounds(GJBaseGameLayer* layer, PlayerObject* fake, GameObject* portal, int type);
    static void restoreBounds(GJBaseGameLayer* layer);

    // Puts the fake player back in the real player's mode, size and gravity
    // through the game's own functions (its last line may have changed them).
    static void alignFake(PlayerObject* fake, PlayerObject* real);

    // The fake players' own particles and trails live in the real level.
    static void hideFakeVisuals(PlayerObject* fake);

    // Gives each fake player its own "touching rings" list, with copies of the
    // orbs in it (the practice-fix data copy points it at the real list).
    static void ownTouchingRings(PlayerObject* fake, PlayerObject* real);

    // The simulation's own copy of an orb, brought up to date. nullptr if the
    // game can't make one.
    static RingObject* ringCopy(RingObject* ring);

    // Could the real player click this orb now (not used up yet)?
    static bool orbUsable(PlayerObject* fake, RingObject* ring);

    // The orb the player is inside of before the line starts, or nullptr.
    static RingObject* orbAtStart(PlayLayer* pl, PlayerObject* fake, PlayerObject* real, float dt);

    // Presses the button inside that orb: the orb gets the click right away,
    // before the player moves, like in the real game.
    static void clickOrb(PlayLayer* pl, PlayerObject* fake, RingObject* ring);

    // A dash started by an orb's copy takes its direction from the real orb.
    static void aimDash(PlayerObject* fake, RingObject* ring);

    static float tickDelta(PlayLayer* pl);

    static cocos2d::ccColor3B ccc3BFromccc4F(cocos2d::ccColor4F color) {
        return ccc3((int)(color.r * 255), (int)(color.g * 255), (int)(color.b * 255));
    }

    PlayerObject* fakePlayer1 = nullptr;
    PlayerObject* fakePlayer2 = nullptr;

    bool creatingTrajectory = false;
    bool miniScale = false;

    float deathRotation = 0.f;
    float delta = 0.25f;

    int length = 312;

    cocos2d::ccColor4F color1;
    cocos2d::ccColor4F color2;
    cocos2d::ccColor4F color3;

    // Per-tick delta of the real player's last PlayerObject::update, in GD's
    // units (60 = one second). Only the real players write this.
    float realDelta = 0.25f;

    std::vector<cocos2d::CCPoint> player1Trajectory;
    std::vector<cocos2d::CCPoint> player2Trajectory;

    // Settings (Show Trajectory popup). All default to on.
    bool player1Enabled = true;
    bool player2Enabled = true;
    bool simPads = true;
    bool simOrbs = true;
    bool simPortals = true;

    // true: hazards go through the game's own collision code (exact for every
    // hitbox shape; deaths are swallowed in destroyPlayer). false: the older
    // hand-made box test, kept for setups where a noclip mod objects.
    bool gameHazards = true;

    // Bounds the game really used for the portals a player has passed.
    std::unordered_map<GameObject*, Bounds> learnedBounds;
    GameObject* lastRealPortal = nullptr;
    std::chrono::steady_clock::time_point lastRealPortalTime;
    bool lastRealPortalLearned = true;

    // Bounds of the line being simulated. While boundsActive is set, the game's
    // own getMinPortalY / getMaxPortalY answer with these.
    bool boundsSaved = false;
    bool boundsActive = false;
    float boundsFloor = 0.f;
    float boundsCeiling = 0.f;
    float savedPortalY = 0.f;
    float savedModeHeight = 0.f;
    float savedCachedMaxY = 0.f;
    bool savedFreeMode = false;

    // The real players' "is touching" list while the simulation runs.
    std::vector<std::pair<std::pair<int, int>, int>> realTouches;

    // Everything the game tried to show during the simulation (see swallowChild).
    std::vector<geode::Ref<cocos2d::CCNode>> swallowed;
    int mutedCount = 0;

    // The line whose player is being simulated right now, and the dual's pair.
    Line idle; // stands in when nothing is simulated
    Line* line = &idle;
    Line* pair[2] = { nullptr, nullptr };

    bool firingSpecial = false; // the simulation itself is activating a pad / orb

    // Gravity link of a dual (see LinkScope in the .cpp).
    PlayerObject* realPlayers[2] = { nullptr, nullptr };
    bool linkMuted = false; // setting up: a flip is only a correction
    int linkDepth = 0;

    // What the real icons did the last time one of them flipped, for icons in
    // [0] different and [1] the same gamemode. Kept for the whole level.
    enum class Link { Unknown, Linked, Separate };
    Link link[2] = { Link::Unknown, Link::Unknown };
    // What the hold lines of a dual say about a click made now, compared with
    // what the real icons do when it comes (log only).
    struct Prediction {
        bool ready = false;
        bool up1 = false, up2 = false;
        int orb1 = 0, orb2 = 0;  // the orb each icon would click
        int nextFlip = 0;        // ticks until the hold line flips again, 0: it doesn't
        double time = 0.0;
    } predicted;
    bool heldBefore = false;
    int predictionLogs = 20;

    bool linkWatching = false;
    double linkTime = 0.0;
    bool linkWas1 = false;
    bool linkWas2 = false;
    int leakLogsLeft = 10;

    // Orbs the real players used in this attempt (unique ID, is player 2). The
    // game's own marks can outlive a restart: its "used rings" list, for one,
    // is only emptied by the next press.
    std::set<std::pair<int, bool>> usedOrbs;

    RingObject* firedRing = nullptr; // the copy a simulated ringJump worked on
    bool probing = false; // only looking for orbs, nothing is simulated

    // Reused buffers for the collision hook (it runs thousands of times per frame).
    std::vector<GameObject*> scratchDisabled;
    std::vector<GameObject*> scratchHazards;
    std::vector<GameObject*> scratchSpecials;

    // Own "touching rings" lists for the two fake players.
    cocos2d::CCArray* ringsFake1 = nullptr;
    cocos2d::CCArray* ringsFake2 = nullptr;

    // Saved activation flags of objects the fake player touched, restored
    // after each line so the real level never sees them change.
    struct ActivationFlags {
        EffectGameObject* object;
        bool activated;
        bool byPlayer1;
        bool byPlayer2;
    };
    std::vector<ActivationFlags> savedFlags;

    // The simulation never touches a real orb. Each one it needs is copied
    // (an orb of its own that is not part of the level) and the copy is used.
    std::unordered_map<RingObject*, geode::Ref<RingObject>> ringCopies;

    // Size, gravity and speed portals the game itself says the fake player
    // touches on this step.
    std::vector<GameObject*> touchedPortals;

    // An orb ripples once, when a player gets inside it. Level time of the last
    // contact per orb; a ripple during an unbroken contact is a repeat.
    std::unordered_map<int, double> ringContact;
    bool repeatedRing = false; // the game is handling such a contact right now

    // The same by position, for circles the game draws from anywhere else.
    struct Ripple {
        double time;
        int count;
    };
    std::map<std::pair<int, int>, Ripple> ripples;
    bool watchRipples = false; // the trajectory is being drawn in this level

    // Optional frame-time log (saved value "trajectory_debug_log").
    bool debugLog = false;
    int debugEventsLeft = 0;
    int debugFrameCounter = 0;
    double debugAccumMs = 0.0;
    int debugFrames = 0;
    int debugSegments = 0;

};