#include "show_trajectory.hpp"
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <chrono>
#include <string_view>

#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/GameObject.hpp>
#include <Geode/modify/EffectGameObject.hpp>
#include <Geode/modify/RingObject.hpp>
#include <Geode/modify/EnhancedGameObject.hpp>
#include <Geode/modify/HardStreak.hpp>
#include <Geode/modify/CCKeyboardDispatcher.hpp>
#include <Geode/binding/CCCircleWave.hpp>
#include <Geode/modify/CCNode.hpp>
#include <Geode/modify/CCSprite.hpp>
#include <Geode/modify/CCSpriteBatchNode.hpp>
#include <Geode/modify/CCParticleSystem.hpp>
#include <Geode/modify/FMODAudioEngine.hpp>

ShowTrajectory& t = ShowTrajectory::get();

$execute {

    t.color1 = ccc4FFromccc3B(Mod::get()->getSavedValue<cocos2d::ccColor3B>("trajectory_color1"));
    t.color2 = ccc4FFromccc3B(Mod::get()->getSavedValue<cocos2d::ccColor3B>("trajectory_color2"));
    t.length = geode::utils::numFromString<int>(Mod::get()->getSavedValue<std::string>("trajectory_length")).unwrapOr(0);
    t.updateMergedColor();
    ShowTrajectory::loadSettings();

};

void ShowTrajectory::trajectoryOff() {
    if (t.trajectoryNode()) {
        t.trajectoryNode()->clear();
        t.trajectoryNode()->setVisible(false);
    }
}

void ShowTrajectory::loadSettings() {
    auto* mod = Mod::get();

    t.player1Enabled = mod->getSavedValue<bool>("trajectory_player1", true);
    t.player2Enabled = mod->getSavedValue<bool>("trajectory_player2", true);
    t.simPads = mod->getSavedValue<bool>("trajectory_pads", true);
    t.simOrbs = mod->getSavedValue<bool>("trajectory_orbs", true);
    t.simPortals = mod->getSavedValue<bool>("trajectory_portals", true);
    t.gameHazards = mod->getSavedValue<bool>("trajectory_game_hazards", true);
    t.debugLog = mod->getSavedValue<bool>("trajectory_debug_log", false);
}

namespace {

    // Draws a line as few capsules as possible: consecutive steps of the same
    // color that go the same way are merged into one segment. A flat run on the
    // ground or a wave diagonal turns hundreds of segments into one, which is
    // most of what the draw node costs every frame.
    struct SegmentBatcher {
        cocos2d::CCDrawNode* node = nullptr;
        cocos2d::CCPoint start = ccp(0, 0);
        cocos2d::CCPoint end = ccp(0, 0);
        cocos2d::CCPoint dir = ccp(0, 0);
        cocos2d::ccColor4F color = { 0.f, 0.f, 0.f, 0.f };
        bool open = false;
        int drawn = 0;

        static bool sameColor(const cocos2d::ccColor4F& a, const cocos2d::ccColor4F& b) {
            return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
        }

        void add(cocos2d::CCPoint from, cocos2d::CCPoint to, const cocos2d::ccColor4F& c) {
            float dx = to.x - from.x;
            float dy = to.y - from.y;
            float len2 = dx * dx + dy * dy;
            if (len2 < 1e-10f) return; // the player did not move

            if (open && sameColor(c, color) && from.x == end.x && from.y == end.y) {
                float cross = dir.x * dy - dir.y * dx;
                float dot = dir.x * dx + dir.y * dy;
                float dirLen2 = dir.x * dir.x + dir.y * dir.y;

                // Within ~0.01 degrees of the run's direction.
                if (dot > 0.f && cross * cross <= 4e-8f * dirLen2 * len2) {
                    end = to;
                    dir = ccp(end.x - start.x, end.y - start.y);
                    return;
                }
            }

            flush();
            start = from;
            end = to;
            dir = ccp(dx, dy);
            color = c;
            open = true;
        }

        void flush() {
            if (!open) return;
            node->drawSegment(start, end, 0.6f, color);
            drawn++;
            open = false;
        }
    };

    void restoreActivationFlags() {
        for (auto it = t.savedFlags.rbegin(); it != t.savedFlags.rend(); ++it) {
            it->object->m_activated = it->activated;
            it->object->m_activatedByPlayer1 = it->byPlayer1;
            it->object->m_activatedByPlayer2 = it->byPlayer2;
        }
        t.savedFlags.clear();
    }

    // Logs only while the debug log is on, and only a handful of lines per
    // second (the simulation runs every frame).
    #define L1_TRAJ_DBG(...) do { if (t.debugLog && t.debugEventsLeft > 0) { t.debugEventsLeft--; log::info(__VA_ARGS__); } } while (0)

    // One switch for every visual: while a line is simulated, nothing may be
    // added to the level or animated in it, whatever the game function that
    // asks for it (see the CCNode / CCSprite / ... hooks at the end of this
    // file). Only the fake players themselves, which are invisible, are exempt:
    // the game may have to build a robot or a spider on them.
    bool insideFake(cocos2d::CCNode* node) {
        for (; node; node = node->getParent())
            if (node == t.fakePlayer1 || node == t.fakePlayer2) return true;
        return false;
    }

    bool insideLevel(cocos2d::CCNode* node) {
        auto* pl = PlayLayer::get();
        for (; node; node = node->getParent())
            if (node == pl) return true;
        return false;
    }

    // A circle at the very spot where one was started a moment ago. Two are
    // normal (getting inside an orb, then clicking it), a stream of them is not.
    bool isRepeatedRipple(cocos2d::CCNode* node) {
        auto* wave = typeinfo_cast<CCCircleWave*>(node);
        auto* pl = PlayLayer::get();
        if (!wave || !pl || !Global::get().showTrajectory) return false;
        if (t.repeatedRing) return true;

        double now = pl->m_gameState.m_levelTime;
        if (t.ripples.size() > 256) t.ripples.clear();

        auto pos = wave->getPosition();
        auto& last = t.ripples[{ static_cast<int>(std::round(pos.x)), static_cast<int>(std::round(pos.y)) }];
        double gap = now - last.time;
        bool chained = last.count > 0 && gap >= 0.0 && gap < 0.15;

        last.time = now;
        last.count = chained ? last.count + 1 : 1;

        bool pressing = pl->m_player1 && pl->m_player1->m_jumpBuffered;
        if (pl->m_gameState.m_isDualMode && pl->m_player2) pressing = pressing || pl->m_player2->m_jumpBuffered;
        return last.count > (pressing ? 2 : 1);
    }

    // true: `child` must not be added to `parent`.
    bool swallowChild(cocos2d::CCNode* parent, cocos2d::CCNode* child) {
        // The real game: only a ripple that is a repeat is held back.
        if (!t.creatingTrajectory) {
            if (!t.watchRipples || !child || !isRepeatedRipple(child)) return false;

            t.swallowed.push_back(child);
            L1_TRAJ_DBG("Trajectory: dropped a repeated orb ripple (same contact {})", t.repeatedRing);
            return true;
        }

        if (!t.creatingTrajectory || !child) return false;
        if (insideFake(parent) || !insideLevel(parent)) return false;

        // The game keeps its particle systems and uses them again, so they do
        // have to be added. They are only stopped before they emit anything.
        if (typeinfo_cast<cocos2d::CCParticleSystem*>(child)) return false;

        t.mutedCount++;
        t.swallowed.push_back(child);
        return true;
    }

    void afterChild(cocos2d::CCNode* parent, cocos2d::CCNode* child) {
        if (!t.creatingTrajectory || !child || insideFake(parent)) return;

        if (auto* particles = typeinfo_cast<cocos2d::CCParticleSystem*>(child)) {
            t.mutedCount++;
            particles->stopSystem();
        }
    }

    // Not from the level: its player pointers may be swapped (see LinkScope).
    bool isRealPlayer(PlayerObject* player) {
        return player && (player == t.realPlayers[0] || player == t.realPlayers[1]);
    }

    // In a dual, a flip of one icon can flip the other one, and the game decides
    // that by comparing with the level's player 1 and 2. A simulated icon is
    // neither, so the flip went to a real player or got lost. While one flips, the
    // level's players are the two simulated ones.
    struct LinkScope {
        PlayLayer* swapped = nullptr;

        LinkScope() {
            t.linkDepth++;
            if (t.linkMuted || !t.pair[0] || !t.pair[1]) return;

            auto* pl = PlayLayer::get();
            if (!pl || pl->m_player1 != t.realPlayers[0]) return; // already swapped

            swapped = pl;
            pl->m_player1 = t.pair[0]->fake;
            pl->m_player2 = t.pair[1]->fake;
        }

        ~LinkScope() {
            if (swapped) {
                swapped->m_player1 = t.realPlayers[0];
                swapped->m_player2 = t.realPlayers[1];
            }
            t.linkDepth--;
        }

        LinkScope(LinkScope const&) = delete;
        LinkScope& operator=(LinkScope const&) = delete;
    };

    // Records that a real player is at this orb. true: it already was a moment
    // ago, so this is the same visit. A restart turns the time back, which
    // starts a new one.
    bool sameVisit(RingObject* ring) {
        auto* pl = PlayLayer::get();
        if (!pl || !Global::get().showTrajectory) return false;

        double now = pl->m_gameState.m_levelTime;
        auto [it, first] = t.ringContact.try_emplace(ring->m_uniqueID, now);
        if (first) return false;

        double gap = now - it->second;
        it->second = now;
        return gap >= 0.0 && gap < 0.15;
    }

    // Swallowed nodes may have started timers on themselves; without this the
    // scheduler would keep every one of them alive.
    void dropSwallowed() {
        for (auto& node : t.swallowed) node->cleanup();
        t.swallowed.clear();
    }

    // What a pad or an orb changes on the player; used to see whether the
    // game's own handling did anything.
    struct PlayerSig {
        double yVel;
        float x, y;
        float gravityMod;
        bool upsideDown;
        bool dashing;

        bool operator==(const PlayerSig&) const = default;
    };

    PlayerSig sigOf(PlayerObject* p) {
        return { p->m_yVelocity, p->getPositionX(), p->getPositionY(), p->m_gravityMod, p->m_isUpsideDown, p->m_isDashing };
    }

    const char* modeOf(PlayerObject* p) {
        if (p->m_isShip) return "ship";
        if (p->m_isBall) return "ball";
        if (p->m_isBird) return "ufo";
        if (p->m_isDart) return "wave";
        if (p->m_isRobot) return "robot";
        if (p->m_isSpider) return "spider";
        if (p->m_isSwing) return "swing";
        return "cube";
    }

    // The level owns the simulated players too and deletes them when it goes. If
    // it's already gone they stay: deleting one reaches into its level.
    void letGo(PlayerObject*& fake) {
        if (fake && fake->getParent()) {
            if (fake->m_touchingRings) fake->m_touchingRings->removeAllObjects();
            fake->m_dashRing = nullptr; // may be one of the copies
            fake->release();
        }
        fake = nullptr;
    }

    void resetSimState() {
        if (t.trajectoryNode())
            t.trajectoryNode()->clear();

        letGo(t.fakePlayer1);
        letGo(t.fakePlayer2);
        t.idle = {};
        t.line = &t.idle;
        t.pair[0] = nullptr;
        t.pair[1] = nullptr;
        t.realPlayers[0] = nullptr;
        t.realPlayers[1] = nullptr;
        t.predicted = {};
        t.heldBefore = false;
        t.predictionLogs = 20;
        t.linkMuted = false;
        t.linkDepth = 0;
        t.link[0] = ShowTrajectory::Link::Unknown;
        t.link[1] = ShowTrajectory::Link::Unknown;
        t.linkWatching = false;
        t.leakLogsLeft = 10;
        t.creatingTrajectory = false;
        t.firingSpecial = false;
        t.firedRing = nullptr;
        t.usedOrbs.clear();
        t.probing = false;
        t.savedFlags.clear();

        t.learnedBounds.clear();
        t.lastRealPortal = nullptr;
        t.lastRealPortalLearned = true;
        t.boundsSaved = false;
        t.boundsActive = false;
        t.scratchSpecials.clear();
        t.touchedPortals.clear();
        t.ringCopies.clear();
        t.ringContact.clear();
        t.repeatedRing = false;
        t.ripples.clear();
        t.watchRipples = false;
        t.swallowed.clear();
    }

}

void ShowTrajectory::updateTrajectory(PlayLayer* pl) {
    if (!t.fakePlayer1 || !t.fakePlayer2) return;

    // Nothing useful to predict once the player is dead or the level is over.
    if (!pl->m_player1 || pl->m_player1->m_isDead || pl->m_levelEndAnimationStarted) {
        trajectoryOff();
        return;
    }

    auto& g = Global::get();

    std::chrono::steady_clock::time_point started;
    if (t.debugLog) started = std::chrono::steady_clock::now();

    g.safeMode = true;

    learnBounds(pl);

    t.realPlayers[0] = pl->m_player1;
    t.realPlayers[1] = pl->m_player2;
    t.predicted.ready = false;

    t.creatingTrajectory = true;
    g.creatingTrajectory = true;
    t.watchRipples = true;
    t.mutedCount = 0;

    // The game remembers which player touches which object, and plays an orb's
    // ripple when a touch is new. The simulation gets an empty list of its own:
    // it used to wipe the real player's touches, which replayed the ripple on
    // every frame spent inside an orb.
    // (Copied by hand: Geode 5's Android map can't be swapped.)
    auto& touches = pl->m_gameState.m_activatedObjectIDs;
    t.realTouches.clear();
    for (auto const& el : touches)
        t.realTouches.push_back({ el.first, el.second });
    touches.clear();

    if (t.debugLog && (t.debugFrameCounter++ % 90) == 0)
        t.debugEventsLeft = 40;

    t.trajectoryNode()->setVisible(true);
    t.trajectoryNode()->clear();
    t.debugSegments = 0;

    // The first lines are what happens with the direction keys as they are. Both
    // Sides adds walking to each side the player isn't going to already. That only
    // exists in platformer levels.
    std::vector<Walk> walks = { Walk::AsNow };
    if (g.trajectoryBothSides && pl->m_levelSettings->m_platformerMode) {
        bool left = pl->m_player1->m_holdingLeft;
        bool right = pl->m_player1->m_holdingRight;
        if (!left || right) walks.push_back(Walk::Left);
        if (!right || left) walks.push_back(Walk::Right);
    }

    // The state of each real player is saved once and shared by all its lines.
    bool dual = pl->m_gameState.m_isDualMode && pl->m_player2;
    bool draw1 = t.player1Enabled;
    bool draw2 = t.player2Enabled && dual;

    if (draw1 || draw2) {
        PlayerData data1 = PlayerPracticeFixes::saveData(pl->m_player1);

        if (!dual) {
            for (Walk walk : walks) {
                for (bool hold : { true, false }) {
                    Line line;
                    line.fake = hold ? t.fakePlayer1 : t.fakePlayer2;
                    line.real = pl->m_player1;
                    line.data = &data1;
                    line.press = hold ? Press::Hold : Press::Release;
                    simulate(pl, &line, nullptr, walk);
                }
            }
        }
        else {
            PlayerData data2 = PlayerPracticeFixes::saveData(pl->m_player2);

            auto both = [&](Press press1, Press press2, bool show1, bool show2, Walk walk) {
                Line line1;
                line1.fake = t.fakePlayer1;
                line1.real = pl->m_player1;
                line1.data = &data1;
                line1.press = press1;
                line1.draw = show1;

                Line line2;
                line2.fake = t.fakePlayer2;
                line2.real = pl->m_player2;
                line2.data = &data2;
                line2.press = press2;
                line2.draw = show2;

                simulate(pl, &line1, &line2, walk);
            };

            for (Walk walk : walks) {
                // One button for both icons, or one each.
                if (!pl->m_levelSettings->m_twoPlayerMode) {
                    both(Press::Hold, Press::Hold, draw1, draw2, walk);
                    both(Press::Release, Press::Release, draw1, draw2, walk);
                    continue;
                }
                if (draw1) {
                    both(Press::Hold, Press::Keep, true, false, walk);
                    both(Press::Release, Press::Keep, true, false, walk);
                }
                if (draw2) {
                    both(Press::Keep, Press::Hold, false, true, walk);
                    both(Press::Keep, Press::Release, false, true, walk);
                }
            }

            checkReal(pl->m_player2, data2, 2);
        }

        checkReal(pl->m_player1, data1, 1);
    }

    restoreBounds(pl);
    touches.clear();
    for (auto const& el : t.realTouches)
        touches[el.first] = el.second;
    dropSwallowed();
    hideFakeVisuals(t.fakePlayer1);
    hideFakeVisuals(t.fakePlayer2);

    t.creatingTrajectory = false;
    g.creatingTrajectory = false;

    if (t.mutedCount > 0)
        L1_TRAJ_DBG("Trajectory: kept {} effect(s) of the simulation off the screen", t.mutedCount);

    if (t.debugLog) {
        t.debugAccumMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
        if (++t.debugFrames >= 240) {
            log::info("Trajectory: {:.3f} ms per frame over {} frames, {} segments drawn in the last frame (length {}).",
                t.debugAccumMs / t.debugFrames, t.debugFrames, t.debugSegments, t.length);
            t.debugAccumMs = 0.0;
            t.debugFrames = 0;
        }
    }
}
float ShowTrajectory::tickDelta(PlayLayer* pl) {
    // One physics tick in GD's player units (0.25 at 240 TPS), shortened by
    // time warp below 1 like the real step.
    float warp = std::min(1.f, pl->m_gameState.m_timeWarp);
    return 60.f / Global::getTPS() * warp;
}

void ShowTrajectory::copyTouchingRings(PlayerObject* fake, PlayerObject* real) {
    auto* own = fake->m_touchingRings;
    own->removeAllObjects();

    if (auto* rings = real->m_touchingRings) {
        for (unsigned i = 0; i < rings->count(); i++) {
            auto* ring = typeinfo_cast<RingObject*>(rings->objectAtIndex(i));
            if (auto* copy = ringCopy(ring)) own->addObject(copy);
        }
    }
}

RingObject* ShowTrajectory::ringCopy(RingObject* ring) {
    if (!ring) return nullptr;

    RingObject* copy = nullptr;
    auto it = t.ringCopies.find(ring);

    if (it != t.ringCopies.end()) copy = it->second;
    else {
        // The game's own factory: right class, type and defaults for the id.
        copy = typeinfo_cast<RingObject*>(GameObject::createWithKey(ring->m_objectID));
        if (!copy) return nullptr;
        t.ringCopies.emplace(ring, copy);
    }

    copy->m_uniqueID = ring->m_uniqueID;
    copy->m_objectType = ring->m_objectType;
    copy->m_objectRadius = ring->m_objectRadius;

    copy->setPosition(ring->getPosition());
    copy->setRotationX(ring->getRotationX());
    copy->setRotationY(ring->getRotationY());
    copy->m_startRotationX = ring->m_startRotationX;
    copy->m_startRotationY = ring->m_startRotationY;
    copy->m_rotationXOffset = ring->m_rotationXOffset;
    copy->m_rotationYOffset = ring->m_rotationYOffset;
    if (copy->m_isFlipX != ring->m_isFlipX) copy->setFlipX(ring->m_isFlipX);
    if (copy->m_isFlipY != ring->m_isFlipY) copy->setFlipY(ring->m_isFlipY);
    copy->m_isObjectRectDirty = true;
    copy->m_isOrientedBoxDirty = true;

    copy->m_isReverse = ring->m_isReverse;
    copy->m_isMultiActivate = ring->m_isMultiActivate;
    copy->m_isTouchTriggered = ring->m_isTouchTriggered;
    copy->m_isSpawnOnly = ring->m_isSpawnOnly;
    copy->m_claimTouch = ring->m_claimTouch;
    copy->m_activated = ring->m_activated;
    copy->m_activatedByPlayer1 = ring->m_activatedByPlayer1;
    copy->m_activatedByPlayer2 = ring->m_activatedByPlayer2;

    auto* dash = typeinfo_cast<DashRingObject*>(ring);
    auto* dashCopy = typeinfo_cast<DashRingObject*>(copy);
    if (dash && dashCopy) {
        dashCopy->m_dashSpeed = dash->m_dashSpeed;
        dashCopy->m_endBoost = dash->m_endBoost;
        dashCopy->m_maxDuration = dash->m_maxDuration;
        dashCopy->m_allowCollide = dash->m_allowCollide;
        dashCopy->m_stopSlide = dash->m_stopSlide;
    }

    // "No effects" is an option every object has; nobody should see this one.
    copy->m_hasNoEffects = true;
    copy->m_hasNoParticles = true;
    return copy;
}

PlayerObject* ShowTrajectory::partnerOf(PlayerObject* fake) {
    if (!t.pair[0] || !t.pair[1]) return nullptr;

    Line* other = fake == t.pair[0]->fake ? t.pair[1] : fake == t.pair[1]->fake ? t.pair[0] : nullptr;
    return other && !other->cancelled ? other->fake : nullptr;
}

bool ShowTrajectory::gravityLinked(PlayLayer* pl, PlayerObject* a, PlayerObject* b) {
    // Set by a trigger in the level.
    if (!pl->m_gameState.m_isDualMode || pl->m_gameState.m_unlinkDualGravity) return false;

    bool sameMode = std::string_view(modeOf(a)) == modeOf(b);
    Link seen = t.link[sameMode];

    // Until the real icons have shown it: linked while they share a gamemode.
    return seen == Link::Unknown ? sameMode : seen == Link::Linked;
}

void ShowTrajectory::linkPartner(PlayerObject* fake) {
    if (t.linkMuted) return;

    auto* pl = PlayLayer::get();
    auto* partner = partnerOf(fake);
    if (!pl || !partner) return;

    // Linked icons have opposite gravity.
    if (partner->m_isUpsideDown != fake->m_isUpsideDown || !gravityLinked(pl, fake, partner)) return;

    L1_TRAJ_DBG("Trajectory: gravity link, partner {} upside down {} -> {} (by the bot)", modeOf(partner), partner->m_isUpsideDown, !fake->m_isUpsideDown);
    partner->flipGravity(!fake->m_isUpsideDown, true);
}

void ShowTrajectory::comparePrediction(PlayLayer* pl) {
    bool held = pl->m_player1->m_holdingButtons[1];
    bool pressed = held && !t.heldBefore;
    t.heldBefore = held;

    // One prediction, from the picture right before the click.
    if (!pressed || !t.predicted.ready || t.predictionLogs <= 0) return;
    auto p = t.predicted;
    t.predicted.ready = false;

    double age = pl->m_gameState.m_levelTime - p.time;
    if (!pl->m_player2 || !pl->m_gameState.m_isDualMode || age < 0.0 || age > 0.1) return;

    bool up1 = pl->m_player1->m_isUpsideDown;
    bool up2 = pl->m_player2->m_isUpsideDown;
    t.predictionLogs--;

    log::info("Trajectory: click in a dual, {} | upside down P1 {} P2 {}, predicted {} {} | orb P1 {} P2 {} | {} and {} | was {} {} | hold line flips again after {} ticks | age {:.4f}",
        up1 == p.up1 && up2 == p.up2 ? "as predicted" : "NOT as predicted", up1, up2, p.up1, p.up2, p.orb1, p.orb2,
        modeOf(pl->m_player1), modeOf(pl->m_player2), t.linkWas1, t.linkWas2, p.nextFlip, age);
}

void ShowTrajectory::learnLink(PlayLayer* pl) {
    if (!pl->m_player2 || !pl->m_gameState.m_isDualMode || pl->m_gameState.m_unlinkDualGravity) {
        t.linkWatching = false;
        return;
    }

    // A restart or a checkpoint puts both back; that isn't a flip.
    double time = pl->m_gameState.m_levelTime;
    if (time < t.linkTime) t.linkWatching = false;
    t.linkTime = time;

    bool now1 = pl->m_player1->m_isUpsideDown;
    bool now2 = pl->m_player2->m_isUpsideDown;
    bool flipped1 = now1 != t.linkWas1;
    bool flipped2 = now2 != t.linkWas2;

    // From the same gravity a single flip makes them opposite either way, so it
    // says nothing.
    if (t.linkWatching && t.linkWas1 != t.linkWas2 && (flipped1 || flipped2)) {
        bool sameMode = std::string_view(modeOf(pl->m_player1)) == modeOf(pl->m_player2);
        Link seen = flipped1 && flipped2 ? Link::Linked : Link::Separate;

        if (t.link[sameMode] != seen) {
            t.link[sameMode] = seen;
            log::info("Trajectory: gravity of the dual is {} ({} and {})", seen == Link::Linked ? "linked" : "separate",
                modeOf(pl->m_player1), modeOf(pl->m_player2));
        }
    }

    t.linkWatching = true;
    t.linkWas1 = now1;
    t.linkWas2 = now2;
}

ShowTrajectory::BeforeClick ShowTrajectory::snapshot(PlayerObject* player) {
    player->m_isObjectRectDirty = true;
    return {
        player->GameObject::getObjectRect(), player->getPosition(), player->m_position,
        player->m_yVelocity, player->m_isUpsideDown, player->m_isOnGround
    };
}

void ShowTrajectory::restoreSnapshot(PlayerObject* player, BeforeClick const& old) {
    // Its partner is put back on its own.
    bool muted = t.linkMuted;
    t.linkMuted = true;
    if (player->m_isUpsideDown != old.upsideDown) player->flipGravity(old.upsideDown, true);
    t.linkMuted = muted;

    player->setPosition(old.position);
    player->m_position = old.absolute;
    player->m_yVelocity = old.yVelocity;
    player->m_isOnGround = old.onGround;
}

void ShowTrajectory::checkReal(PlayerObject* real, const PlayerData& data, int number) {
    bool same = real->m_isUpsideDown == data.m_isUpsideDown && real->m_yVelocity == data.m_yVelocity
        && real->m_isOnGround == data.m_isOnGround && real->m_jumpBuffered == data.m_jumpBuffered
        && real->m_stateRingJump == data.m_stateRingJump && real->m_isGoingLeft == data.m_isGoingLeft
        && real->m_isDashing == data.m_isDashing && real->m_playerSpeed == data.m_playerSpeed
        && real->getPositionX() == data.position.x && real->getPositionY() == data.position.y;
    if (same) return;

    if (t.leakLogsLeft > 0) {
        t.leakLogsLeft--;
        log::warn("Trajectory: the simulation changed the real player {} (yVel {:.4f} -> {:.4f}, upside down {} -> {}, y {:.4f} -> {:.4f}, on ground {} -> {}), put back",
            number, data.m_yVelocity, real->m_yVelocity, data.m_isUpsideDown, real->m_isUpsideDown,
            data.position.y, real->getPositionY(), data.m_isOnGround, real->m_isOnGround);
    }

    real->m_isUpsideDown = data.m_isUpsideDown;
    real->m_yVelocity = data.m_yVelocity;
    real->m_isOnGround = data.m_isOnGround;
    real->m_jumpBuffered = data.m_jumpBuffered;
    real->m_stateRingJump = data.m_stateRingJump;
    real->m_isGoingLeft = data.m_isGoingLeft;
    real->m_isDashing = data.m_isDashing;
    real->m_playerSpeed = data.m_playerSpeed;
    if (real->getPositionX() != data.position.x || real->getPositionY() != data.position.y)
        real->setPosition(data.position);
    real->m_position = data.m_position;
}

void ShowTrajectory::simulate(PlayLayer* pl, Line* first, Line* second, Walk walk) {
    int length = std::clamp(t.length, 0, 5000);

    Line* lines[2] = { first, second };
    int count = second ? 2 : 1;

    t.pair[0] = second ? first : nullptr;
    t.pair[1] = second;

    auto pointsOf = [&](Line* line) -> std::vector<cocos2d::CCPoint>& {
        return line->real == pl->m_player2 ? t.player2Trajectory : t.player1Trajectory;
    };

    // Copies the real player onto the fake one.
    auto sync = [&](Line* line) {
        PlayerObject* fakePlayer = line->fake;
        PlayerObject* realPlayer = line->real;

        // The copy only adds to these, so start from nothing.
        fakePlayer->m_touchedRings.clear();
        compat::usedRings(fakePlayer).clear();
        compat::touchedForceIds(fakePlayer).clear();
        fakePlayer->m_holdingButtons.clear();
        fakePlayer->m_potentialSlopeMap.clear();
        fakePlayer->m_rotateObjectsRelated.clear();

        PlayerPracticeFixes::applyData(fakePlayer, *line->data, false, true);
        copyTouchingRings(fakePlayer, realPlayer);

        // Not part of the copy, and left over from the last line.
        fakePlayer->m_holdingLeft = realPlayer->m_holdingLeft;
        fakePlayer->m_holdingRight = realPlayer->m_holdingRight;

        // Same size as the real player (mini, gamemode size), otherwise the line
        // collides and the hitbox is drawn as a full-size cube.
        fakePlayer->m_vehicleSize = realPlayer->m_vehicleSize;
        fakePlayer->setScaleX(realPlayer->getScaleX());
        fakePlayer->setScaleY(realPlayer->getScaleY());
        fakePlayer->m_width = realPlayer->m_width;
        fakePlayer->m_height = realPlayer->m_height;
        fakePlayer->m_scaleX = realPlayer->m_scaleX;
        fakePlayer->m_scaleY = realPlayer->m_scaleY;
        fakePlayer->m_isObjectRectDirty = true;
    };

    // The real player may be moved in more than one sub-step per tick; copy
    // that so the line follows the same path.
    float tick = tickDelta(pl);
    float sub = t.realDelta > 0.f ? t.realDelta : tick;
    int subSteps = std::clamp(static_cast<int>(std::round(tick / sub)), 1, 4);
    float stepDelta = tick / subSteps;

    t.firingSpecial = false;
    pl->m_gameState.m_activatedObjectIDs.clear();

    // Everyone in place first. A flip in here only corrects the fake player.
    t.linkMuted = true;

    for (int l = 0; l < count; l++) {
        Line* line = t.line = lines[l];
        PlayerObject* fakePlayer = line->fake;
        PlayerObject* realPlayer = line->real;

        auto& points = pointsOf(line);
        if (static_cast<int>(points.size()) < length) points.resize(length);

        alignFake(fakePlayer, realPlayer);
        sync(line);

        // "Is dashing" is not part of the copy. The hold line follows a dash for as
        // long as the real player is in it; the moment the button is let go the
        // real player stops dashing, and so does the line. A running dash is started
        // through the game, then the real player's numbers are put back over it.
        line->dashing = realPlayer->m_isDashing && realPlayer->m_dashRing;
        if (line->dashing) {
            // The real orb: starting a dash only reads its direction.
            fakePlayer->startDashing(realPlayer->m_dashRing);
            sync(line);
            fakePlayer->m_isDashing = true;
        }

        line->cancelled = false;
        // A held button is not a new click.
        line->orbFired = line->dashing || line->press == Press::Keep;

        // Pads and portals the real player is already inside have been handled by
        // the real game; the first sub-step only records them as "already touched".
        line->seeding = true;
        line->beforeClick = snapshot(fakePlayer);

        // The orb the player is inside of takes the click. Looking for it runs a
        // collision check, so the fake player is put back afterwards.
        if (line->press == Press::Hold && !line->dashing && t.simOrbs) {
            line->startOrb = orbAtStart(pl, fakePlayer, realPlayer, stepDelta);
            sync(line);
        }
    }

    t.linkMuted = false;

    // Same order as a real tick: input, move, collide, rotate.
    for (int l = 0; l < count; l++) {
        Line* line = t.line = lines[l];
        PlayerObject* fakePlayer = line->fake;

        if (line->press == Press::Hold) {
            if (line->startOrb) clickOrb(pl, fakePlayer, line->startOrb);
            // Already held in a dash; another press could end it.
            else if (!line->dashing) fakePlayer->pushButton(static_cast<PlayerButton>(1));
        }
        else if (line->press == Press::Release) {
            fakePlayer->releaseButton(static_cast<PlayerButton>(1));
            if (fakePlayer->m_isDashing) fakePlayer->stopDashing();
        }

        if (walk != Walk::AsNow) {
            fakePlayer->m_holdingLeft = false;
            fakePlayer->m_holdingRight = false;
            fakePlayer->m_holdingButtons[2] = false;
            fakePlayer->m_holdingButtons[3] = false;
            fakePlayer->pushButton(static_cast<PlayerButton>(walk == Walk::Left ? 2 : 3));
        }
    }

    // Right after the click, before anyone moves.
    bool predicting = count == 2 && first->press == Press::Hold && second->press == Press::Hold;
    if (predicting) {
        t.predicted = {
            true, first->fake->m_isUpsideDown, second->fake->m_isUpsideDown,
            first->startOrb ? first->startOrb->m_objectID : 0, second->startOrb ? second->startOrb->m_objectID : 0,
            0, pl->m_gameState.m_levelTime
        };
    }

    SegmentBatcher batches[2];
    cocos2d::CCPoint prevPos[2];
    bool finished[2] = { false, false };
    for (auto& batch : batches) batch.node = t.trajectoryNode();

    // The click itself can move the player (a spider jumps to the other side):
    // connect the line with where the player is.
    for (int l = 0; l < count; l++)
        if (length > 0 && lines[l]->draw && lines[l]->press == Press::Hold)
            batches[l].add(lines[l]->beforeClick.position, lines[l]->fake->getPosition(), t.color1);

    for (int i = 0; i < length; i++) {
        // Only the lines that are shown matter for when to stop.
        bool any = false;
        for (int l = 0; l < count; l++) any = any || (!finished[l] && lines[l]->draw);
        if (!any) break;

        for (int l = 0; l < count; l++) {
            if (finished[l]) continue;
            prevPos[l] = lines[l]->fake->getPosition();
            if (lines[l]->press == Press::Hold) pointsOf(lines[l])[i] = prevPos[l];
        }

        for (int s = 0; s < subSteps; s++) {
            for (int l = 0; l < count; l++) {
                if (lines[l]->cancelled) continue;
                Line* line = t.line = lines[l];
                PlayerObject* fakePlayer = line->fake;

                // What the player touched on the last sub-step is "already touched".
                line->contactPrev.swap(line->contactNow);
                line->contactNow.clear();

                fakePlayer->m_collisionLogTop->removeAllObjects();
                fakePlayer->m_collisionLogBottom->removeAllObjects();
                fakePlayer->m_collisionLogLeft->removeAllObjects();
                fakePlayer->m_collisionLogRight->removeAllObjects();

                fakePlayer->update(stepDelta);

                // Pads, orbs and portals are collected during the check and handled
                // after it, all against the same player box.
                t.scratchSpecials.clear();
                t.touchedPortals.clear();
                pl->checkCollisions(fakePlayer, stepDelta, false);

                if (!line->cancelled && !(t.scratchSpecials.empty() && t.touchedPortals.empty()))
                    touchSpecials(pl, fakePlayer);
                line->seeding = false;
            }

            // Both have moved before either one rotates.
            for (int l = 0; l < count; l++)
                if (!lines[l]->cancelled) lines[l]->fake->updateRotation(stepDelta);
        }

        if (predicting && t.predicted.nextFlip == 0
            && (first->fake->m_isUpsideDown != t.predicted.up1 || second->fake->m_isUpsideDown != t.predicted.up2))
            t.predicted.nextFlip = i + 1;

        for (int l = 0; l < count; l++) {
            if (finished[l]) continue;
            Line* line = lines[l];
            PlayerObject* fakePlayer = line->fake;
            bool hold = line->press == Press::Hold;

            fakePlayer->updatePlayerScale();

            if (line->cancelled) {
                finished[l] = true;
                if (!line->draw) continue;

                batches[l].add(prevPos[l], fakePlayer->getPosition(), hold ? t.color1 : t.color2);
                batches[l].flush();
                drawPlayerHitbox(fakePlayer, t.trajectoryNode());
                continue;
            }
            if (!line->draw) continue;

            cocos2d::ccColor4F color = hold ? t.color1 : t.color2;

            if (!hold && pointsOf(line)[i] == prevPos[l])
                color = t.color3;

            if (i >= length - 40)
                color.a = (length - i) / 40.f;

            batches[l].add(prevPos[l], fakePlayer->getPosition(), color);
        }
    }

    for (auto& batch : batches) {
        batch.flush();
        t.debugSegments += batch.drawn;
    }

    t.firingSpecial = false;
    t.line = &t.idle;
    t.pair[0] = nullptr;
    t.pair[1] = nullptr;
    restoreActivationFlags();
    restoreBounds(pl);
}

namespace {

    bool separatedOnAxes(const std::vector<cocos2d::CCPoint>& a, const std::vector<cocos2d::CCPoint>& b) {
        for (size_t i = 0; i < a.size(); i++) {
            cocos2d::CCPoint p1 = a[i];
            cocos2d::CCPoint p2 = a[(i + 1) % a.size()];
            cocos2d::CCPoint axis = ccp(p1.y - p2.y, p2.x - p1.x);
            if (axis.x == 0.f && axis.y == 0.f) continue;

            float minA = FLT_MAX, maxA = -FLT_MAX, minB = FLT_MAX, maxB = -FLT_MAX;
            for (auto& v : a) { float d = v.x * axis.x + v.y * axis.y; minA = std::min(minA, d); maxA = std::max(maxA, d); }
            for (auto& v : b) { float d = v.x * axis.x + v.y * axis.y; minB = std::min(minB, d); maxB = std::max(maxB, d); }

            if (maxA <= minB || maxB <= minA) return true;
        }
        return false;
    }

    bool polygonsOverlap(const std::vector<cocos2d::CCPoint>& a, const std::vector<cocos2d::CCPoint>& b) {
        return !separatedOnAxes(a, b) && !separatedOnAxes(b, a);
    }

    std::vector<cocos2d::CCPoint> rectCorners(const cocos2d::CCRect& r) {
        return {
            ccp(r.getMinX(), r.getMinY()), ccp(r.getMaxX(), r.getMinY()),
            ccp(r.getMaxX(), r.getMaxY()), ccp(r.getMinX(), r.getMaxY())
        };
    }

}

// Does the player's box touch this object's real hitbox? Same rules as the
// game: round objects by their circle, tilted ones by their tilted box, and
// everything else by the plain box.
static bool touchesHitbox(GJBaseGameLayer* layer, PlayerObject* player, const cocos2d::CCRect& playerRect, GameObject* obj) {
    if (obj->m_objectRadius > 0.f) return layer->playerCircleCollision(player, obj);

    cocos2d::CCRect rect = obj->getObjectRect();
    if (rect.size.width <= 0.f || rect.size.height <= 0.f) return false;
    if (!playerRect.intersectsRect(rect)) return false;

    // The plain box of a tilted object is the box around it, corners included.
    float tilt = std::fmod(std::abs(obj->getObjectRotation()), 90.f);
    if (tilt > 0.01f && tilt < 89.99f) {
        if (OBB2D* box = obj->getOrientedBox()) {
            std::vector<cocos2d::CCPoint> corners(box->m_corners.begin(), box->m_corners.end());
            return polygonsOverlap(rectCorners(playerRect), corners);
        }
    }

    return true;
}

bool ShowTrajectory::touchesHazard(GJBaseGameLayer* layer, PlayerObject* player, const std::vector<GameObject*>& hazards) {
    if (hazards.empty()) return false;

    player->m_isObjectRectDirty = true;
    cocos2d::CCRect playerRect = player->GameObject::getObjectRect();

    for (GameObject* obj : hazards) {
        if (!obj) continue;

        if (!touchesHitbox(layer, player, playerRect, obj)) continue;

        L1_TRAJ_DBG("Trajectory: hazard id {} type {} kills", obj->m_objectID, static_cast<int>(obj->m_objectType));
        return true;
    }

    return false;
}

void ShowTrajectory::applyModePortal(PlayerObject* p, int type) {
    bool inMode = p->m_isShip || p->m_isBall || p->m_isBird || p->m_isDart
        || p->m_isRobot || p->m_isSpider || p->m_isSwing;

    // A portal for the mode the player is already in does nothing.
    switch (type) {
    case 5:  if (p->m_isShip) return; break;
    case 6:  if (!inMode) return; break;
    case 16: if (p->m_isBall) return; break;
    case 19: if (p->m_isBird) return; break;
    case 26: if (p->m_isDart) return; break;
    case 27: if (p->m_isRobot) return; break;
    case 33: if (p->m_isSpider) return; break;
    case 41: if (p->m_isSwing) return; break;
    default: return;
    }

    // Leave the current mode first so two modes are never on at once. The
    // second argument (no effects) keeps particles and sounds out of it.
    if (p->m_isShip) p->toggleFlyMode(false, true);
    if (p->m_isBall) p->toggleRollMode(false, true);
    if (p->m_isBird) p->toggleBirdMode(false, true);
    if (p->m_isDart) p->toggleDartMode(false, true);
    if (p->m_isRobot) p->toggleRobotMode(false, true);
    if (p->m_isSpider) p->toggleSpiderMode(false, true);
    if (p->m_isSwing) p->toggleSwingMode(false, true);

    switch (type) {
    case 5:  p->toggleFlyMode(true, true); break;
    case 16: p->toggleRollMode(true, true); break;
    case 19: p->toggleBirdMode(true, true); break;
    case 26: p->toggleDartMode(true, true); break;
    case 27: p->toggleRobotMode(true, true); break;
    case 33: p->toggleSpiderMode(true, true); break;
    case 41: p->toggleSwingMode(true, true); break;
    default: break; // cube: everything is already off
    }

    p->m_isObjectRectDirty = true;
}

bool ShowTrajectory::isBoundedMode(int portalType) {
    // Cube and robot have no ceiling; every other mode is boxed in by the
    // floor and ceiling the portal sets.
    return portalType == 5 || portalType == 16 || portalType == 19
        || portalType == 26 || portalType == 33 || portalType == 41;
}

// Called when a line passes a portal of a mode that has a floor and a ceiling.
void ShowTrajectory::applyBounds(GJBaseGameLayer* layer, PlayerObject* fake, GameObject* portal, int type) {
    auto& state = layer->m_gameState;
    float& cachedMax = compat::cachedMaxPortalY(layer);

    if (!t.boundsSaved) {
        t.savedPortalY = state.m_portalY;
        t.savedModeHeight = state.m_lastModeHeight;
        t.savedCachedMaxY = cachedMax;
        t.savedFreeMode = state.m_isFreeMode;
        t.boundsSaved = true;
    }

    t.boundsActive = false;

    // "Free mode" portals set no floor or ceiling at all.
    auto* effect = typeinfo_cast<EffectGameObject*>(portal);
    state.m_isFreeMode = effect && effect->m_cameraIsFreeMode;

    if (state.m_isFreeMode) {
        cachedMax = layer->getMaxPortalY();
        return;
    }

    float portalPosY = portal->getPositionY();
    auto it = t.learnedBounds.find(portal);

    if (it != t.learnedBounds.end() && std::abs(it->second.portalPosY - portalPosY) < 0.5f) {
        t.boundsFloor = it->second.floor;
        t.boundsCeiling = it->second.ceiling;
        state.m_portalY = it->second.portalY;
        state.m_lastModeHeight = it->second.modeHeight;
    }
    else {
        // Never passed: a box as high as the mode, centered on the portal,
        // lined up with the grid and never below the ground.
        // (In a dual it also depends on the mode of the other icon.)
        LinkScope scope;
        float height = state.m_isDualMode ? layer->getGroundHeight(fake, type) : layer->getGroundHeightForMode(type);
        if (!(height >= 60.f && height <= 900.f)) height = 300.f;

        t.boundsFloor = std::max(90.f, std::floor((portalPosY - height / 2.f) / 30.f) * 30.f);
        t.boundsCeiling = t.boundsFloor + height;

        // Make the game's own numbers agree, whatever its "portal Y" is
        // measured from: see what floor a value gives and shift it.
        state.m_lastModeHeight = height;
        state.m_portalY = t.boundsFloor;
        state.m_portalY += t.boundsFloor - layer->getMinPortalY();
    }

    cachedMax = t.boundsCeiling;
    t.boundsActive = true;
}

void ShowTrajectory::restoreBounds(GJBaseGameLayer* layer) {
    t.boundsActive = false;
    if (!t.boundsSaved) return;

    layer->m_gameState.m_portalY = t.savedPortalY;
    layer->m_gameState.m_lastModeHeight = t.savedModeHeight;
    layer->m_gameState.m_isFreeMode = t.savedFreeMode;
    compat::cachedMaxPortalY(layer) = t.savedCachedMaxY;
    t.boundsSaved = false;
}

// Runs once per frame before the lines. A real player passed a game-mode
// portal a moment ago: once the game has moved the floor and ceiling there
// (about a second), what it uses is exactly right for that portal.
void ShowTrajectory::learnBounds(PlayLayer* pl) {
    if (!t.lastRealPortal || t.lastRealPortalLearned) return;

    using namespace std::chrono_literals;
    if (std::chrono::steady_clock::now() - t.lastRealPortalTime < 1500ms) return;

    t.lastRealPortalLearned = true;

    int type = static_cast<int>(t.lastRealPortal->m_objectType);
    if (!isBoundedMode(type) || pl->m_gameState.m_isFreeMode) return;

    // Only if the player is still in a mode the floor and ceiling apply to.
    auto bounded = [](PlayerObject* p) {
        return p && (p->m_isShip || p->m_isBall || p->m_isBird || p->m_isDart || p->m_isSpider || p->m_isSwing);
    };
    if (!bounded(pl->m_player1) && !(pl->m_gameState.m_isDualMode && bounded(pl->m_player2))) return;

    Bounds bounds;
    bounds.portalPosY = t.lastRealPortal->getPositionY();
    bounds.floor = pl->getMinPortalY();
    bounds.ceiling = pl->getMaxPortalY();
    bounds.portalY = pl->m_gameState.m_portalY;
    bounds.modeHeight = pl->m_gameState.m_lastModeHeight;

    L1_TRAJ_DBG("Trajectory: learned portal id {} type {} at y {:.1f}: floor {:.1f} ceiling {:.1f} | portal Y {:.1f} mode height {:.1f} cached max {:.1f}",
        t.lastRealPortal->m_objectID, type, bounds.portalPosY, bounds.floor, bounds.ceiling, bounds.portalY, bounds.modeHeight, compat::cachedMaxPortalY(pl));

    if (bounds.ceiling - bounds.floor < 60.f) return; // not a usable pair
    t.learnedBounds[t.lastRealPortal] = bounds;
}

void ShowTrajectory::alignFake(PlayerObject* fake, PlayerObject* real) {
    if (fake->m_isDashing) fake->stopDashing();
    fake->m_isDashing = false;

    if (fake->m_vehicleSize != real->m_vehicleSize) {
        fake->togglePlayerScale(real->m_vehicleSize < 0.9f, true);
        fake->updatePlayerScale();
    }

    // Leave the modes the real player is not in, then enter the one it is in.
    if (fake->m_isShip && !real->m_isShip) fake->toggleFlyMode(false, true);
    if (fake->m_isBall && !real->m_isBall) fake->toggleRollMode(false, true);
    if (fake->m_isBird && !real->m_isBird) fake->toggleBirdMode(false, true);
    if (fake->m_isDart && !real->m_isDart) fake->toggleDartMode(false, true);
    if (fake->m_isRobot && !real->m_isRobot) fake->toggleRobotMode(false, true);
    if (fake->m_isSpider && !real->m_isSpider) fake->toggleSpiderMode(false, true);
    if (fake->m_isSwing && !real->m_isSwing) fake->toggleSwingMode(false, true);

    if (real->m_isShip && !fake->m_isShip) fake->toggleFlyMode(true, true);
    if (real->m_isBall && !fake->m_isBall) fake->toggleRollMode(true, true);
    if (real->m_isBird && !fake->m_isBird) fake->toggleBirdMode(true, true);
    if (real->m_isDart && !fake->m_isDart) fake->toggleDartMode(true, true);
    if (real->m_isRobot && !fake->m_isRobot) fake->toggleRobotMode(true, true);
    if (real->m_isSpider && !fake->m_isSpider) fake->toggleSpiderMode(true, true);
    if (real->m_isSwing && !fake->m_isSwing) fake->toggleSwingMode(true, true);

    if (fake->m_isUpsideDown != real->m_isUpsideDown)
        fake->flipGravity(real->m_isUpsideDown, true);
}

void ShowTrajectory::hideFakeVisuals(PlayerObject* fake) {
    cocos2d::CCNode* nodes[] = {
        fake->m_playerGroundParticles, fake->m_trailingParticles, fake->m_shipClickParticles,
        fake->m_vehicleGroundParticles, fake->m_ufoClickParticles, fake->m_robotBurstParticles,
        fake->m_dashParticles, fake->m_swingBurstParticles1, fake->m_swingBurstParticles2,
        fake->m_landParticles0, fake->m_landParticles1,
        fake->m_regularTrail, fake->m_shipStreak, fake->m_waveTrail
    };

    for (auto* node : nodes)
        if (node) node->setVisible(false);

    fake->setVisible(false);
}

bool ShowTrajectory::orbUsable(PlayerObject* fake, RingObject* ring) {
    if (ring->m_isMultiActivate) return true;

    auto* pl = PlayLayer::get();
    bool player2 = pl && t.line->real == pl->m_player2;
    return !t.usedOrbs.contains({ ring->m_uniqueID, player2 });
}

RingObject* ShowTrajectory::orbAtStart(PlayLayer* pl, PlayerObject* fake, PlayerObject* real, float dt) {
    t.scratchSpecials.clear();

    // Orbs around the player, as the game's own check would go through them.
    t.probing = true;
    pl->checkCollisions(fake, dt, false);
    t.probing = false;
    t.line->cancelled = false;

    // And the ones the game says the player is touching.
    if (auto* rings = real->m_touchingRings)
        for (unsigned i = 0; i < rings->count(); i++)
            if (auto* ring = typeinfo_cast<RingObject*>(rings->objectAtIndex(i)))
                t.scratchSpecials.push_back(ring);

    RingObject* best = nullptr;
    float bestDist = FLT_MAX;
    auto const& rect = t.line->beforeClick.rect;

    for (GameObject* obj : t.scratchSpecials) {
        if (!trajtype::isOrb(static_cast<int>(obj->m_objectType))) continue;

        auto* ring = typeinfo_cast<RingObject*>(obj);
        if (!ring || !orbUsable(fake, ring) || !touchesHitbox(pl, real, rect, ring)) continue;

        float dx = ring->getPositionX() - rect.getMidX();
        float dy = ring->getPositionY() - rect.getMidY();
        float dist = dx * dx + dy * dy;
        if (dist < bestDist) {
            bestDist = dist;
            best = ring;
        }
    }

    t.scratchSpecials.clear();
    return best;
}

void ShowTrajectory::clickOrb(PlayLayer* pl, PlayerObject* fake, RingObject* ring) {
    auto* copy = ringCopy(ring);
    if (!copy) {
        fake->pushButton(static_cast<PlayerButton>(1));
        return;
    }

    copy->m_activated = false;
    copy->m_activatedByPlayer1 = false;
    copy->m_activatedByPlayer2 = false;
    compat::usedRings(fake).erase(copy->m_uniqueID); // a new press starts with none
    if (!fake->m_touchingRings->containsObject(copy)) fake->m_touchingRings->addObject(copy);
    pl->m_gameState.m_activatedObjectIDs.clear(); // always a new touch

    // The fake player holds the copy, so the game's own press can give the
    // click to it.
    PlayerSig before = sigOf(fake);
    BeforeClick own = snapshot(fake);
    PlayerObject* partner = partnerOf(fake);
    BeforeClick others = partner ? snapshot(partner) : BeforeClick{};

    t.firedRing = nullptr;
    t.firingSpecial = true;
    fake->pushButton(static_cast<PlayerButton>(1));

    bool byPress = t.firedRing != nullptr;
    if (!byPress) {
        // The gamemode took the click instead (ball, swing and spider flip
        // gravity on one). Undo that, also for the partner a flip was passed on
        // to, and click the orb directly.
        restoreSnapshot(fake, own);
        if (partner) restoreSnapshot(partner, others);

        fake->ringJump(copy, true);
        t.firedRing = copy;
    }

    aimDash(fake, t.firedRing);
    if (fake->m_isUpsideDown != own.upsideDown) linkPartner(fake);
    t.firingSpecial = false;
    t.line->orbFired = true;
    fake->m_isObjectRectDirty = true;

    L1_TRAJ_DBG("Trajectory: orb id {} type {} clicked at the start | by the game's press {} | yVel {:.4f} -> {:.4f} dash {} upsideDown {} -> {}",
        ring->m_objectID, static_cast<int>(ring->m_objectType), byPress, before.yVel, fake->m_yVelocity, fake->m_isDashing, before.upsideDown, fake->m_isUpsideDown);
}

void ShowTrajectory::aimDash(PlayerObject* fake, RingObject* ring) {
    if (!fake->m_isDashing) return;

    for (auto& [real, copy] : t.ringCopies) {
        if (copy.data() != ring) continue;

        // This only reads the real orb, it is not a touch.
        if (auto* dash = typeinfo_cast<DashRingObject*>(real)) {
            fake->m_isDashing = false;
            fake->startDashing(dash);
            fake->m_isDashing = true;
        }
        return;
    }
}

void ShowTrajectory::touchSpecials(GJBaseGameLayer* layer, PlayerObject* fake) {
    fake->m_isObjectRectDirty = true;
    cocos2d::CCRect playerRect = fake->GameObject::getObjectRect();

    // The orb the player is inside of (the closest one), fired after the rest.
    GameObject* bestOrb = nullptr;
    float bestDist = FLT_MAX;

    // Pads first: a size portal touched on the same step would shrink the
    // player off a pad it is standing on.
    std::stable_partition(t.scratchSpecials.begin(), t.scratchSpecials.end(), [](GameObject* obj) {
        return trajtype::isPad(static_cast<int>(obj->m_objectType));
    });

    // Every object is tested against the box the player had on this step.
    for (GameObject* obj : t.scratchSpecials) {
        int type = static_cast<int>(obj->m_objectType);
        bool orb = trajtype::isOrb(type);

        // An orb needs a click, and the line only "clicks" the one the player
        // is inside right now (see clickOrb) or gets inside on its first step,
        // when the press is still fresh. An orb further along is passed without it, so a
        // jump that has to skip an orb still shows.
        if (orb && !t.line->seeding) continue;

        if (!touchesHitbox(layer, fake, playerRect, obj)) continue;

        // Fire once per touch: not while the player stays inside, and not for
        // a pad or portal the real game already handled before the first sub-step.
        bool wasTouching = t.line->contactPrev.count(obj) != 0;
        bool firstThisStep = t.line->contactNow.insert(obj).second;
        if (wasTouching || !firstThisStep) continue;
        if (t.line->seeding && !orb) continue;

        if (orb) {
            if (t.line->orbFired) continue;

            auto* ring = typeinfo_cast<RingObject*>(obj);
            if (!ring) continue;

            if (!orbUsable(fake, ring)) continue;

            float dx = obj->getPositionX() - playerRect.getMidX();
            float dy = obj->getPositionY() - playerRect.getMidY();
            float dist2 = dx * dx + dy * dy;
            if (dist2 < bestDist) {
                bestDist = dist2;
                bestOrb = ring;
            }
        }
        else if (trajtype::isPad(type)) {
            auto* pad = typeinfo_cast<EffectGameObject*>(obj);
            if (!pad) continue;

            t.savedFlags.push_back({ pad, pad->m_activated, pad->m_activatedByPlayer1, pad->m_activatedByPlayer2 });
            layer->m_gameState.m_activatedObjectIDs.clear(); // always a new touch
            t.firingSpecial = true;

            PlayerSig before = sigOf(fake);
            layer->bumpPlayer(fake, pad);
            bool changed = !(sigOf(fake) == before);
            if (fake->m_isUpsideDown != before.upsideDown) linkPartner(fake);

            t.firingSpecial = false;

            L1_TRAJ_DBG("Trajectory: pad id {} type {} | {} line | changed {} | yVel {:.2f} -> {:.2f} gravity flipped {}",
                pad->m_objectID, type, (t.line->press == ShowTrajectory::Press::Hold) ? "hold" : "release", changed, before.yVel, fake->m_yVelocity, before.upsideDown != fake->m_isUpsideDown);
        }
        else {
            const char* from = modeOf(fake);
            applyModePortal(fake, type);

            // A portal that sets the floor and ceiling: use its height from here on.
            // The two icons of a dual share it: it stays while the other one needs it.
            auto* partner = partnerOf(fake);
            bool shared = partner && (partner->m_isShip || partner->m_isBall || partner->m_isBird
                || partner->m_isDart || partner->m_isSpider || partner->m_isSwing);

            if (isBoundedMode(type)) applyBounds(layer, fake, obj, type);
            else if (!shared) restoreBounds(layer);

            L1_TRAJ_DBG("Trajectory: mode portal id {} type {} at y {:.1f} | {} line | {} -> {} | portal Y {:.1f} ({}) floor {:.1f} ceiling {:.1f} | yVel {:.2f} upsideDown {} onGround {} speed {:.2f}",
                obj->m_objectID, type, obj->getPositionY(), (t.line->press == ShowTrajectory::Press::Hold) ? "hold" : "release", from, modeOf(fake),
                layer->m_gameState.m_portalY, t.learnedBounds.count(obj) ? "learned" : "estimated", layer->getMinPortalY(), layer->getMaxPortalY(),
                fake->m_yVelocity, fake->m_isUpsideDown, fake->m_isOnGround, fake->m_playerSpeed);
        }

        // The player may have changed size or position.
        fake->m_isObjectRectDirty = true;
    }

    // Size, gravity and speed portals the game reported. They only set a value,
    // so they are applied on every step the player is inside.
    for (GameObject* portal : t.touchedPortals)
        handlePortal(fake, portal->m_objectID);
    if (!t.touchedPortals.empty()) fake->m_isObjectRectDirty = true;

    // Only the copy is clicked. The real orb would take this for a player
    // touching it on every frame.
    if (auto* ring = ringCopy(static_cast<RingObject*>(bestOrb))) {
        int type = static_cast<int>(ring->m_objectType);

        t.line->orbFired = true;
        ring->m_activated = false;
        ring->m_activatedByPlayer1 = false;
        ring->m_activatedByPlayer2 = false;
        compat::usedRings(fake).erase(ring->m_uniqueID);
        if (!fake->m_touchingRings->containsObject(ring)) fake->m_touchingRings->addObject(ring);
        layer->m_gameState.m_activatedObjectIDs.clear(); // always a new touch

        t.firingSpecial = true;

        // 1. The game's own click on a ring, without its touch checks.
        PlayerSig before = sigOf(fake);
        fake->ringJump(ring, true);
        bool byForce = !(sigOf(fake) == before);
        bool byTouch = false;
        bool byClick = false;

        if (!byForce) {
            // 2. Let the game register the touch like it does for a player.
            layer->playerTouchedRing(fake, ring);
            byTouch = !(sigOf(fake) == before);

            if (!byTouch) {
                // 3. A click at the orb: let go and press again while touching it.
                fake->releaseButton(static_cast<PlayerButton>(1));
                fake->pushButton(static_cast<PlayerButton>(1));
                byClick = !(sigOf(fake) == before);
            }
        }

        aimDash(fake, ring);
        if (fake->m_isUpsideDown != before.upsideDown) linkPartner(fake);

        t.firingSpecial = false;

        L1_TRAJ_DBG("Trajectory: orb id {} type {} | {} line | reached on the first step | force {} touch {} click {} | yVel {:.2f} -> {:.2f} dash {} | box {:.1f}x{:.1f} radius {:.1f} gameCircle {}",
            ring->m_objectID, type, (t.line->press == ShowTrajectory::Press::Hold) ? "hold" : "release", byForce, byTouch, byClick, before.yVel, fake->m_yVelocity, fake->m_isDashing,
            ring->getObjectRect().size.width, ring->getObjectRect().size.height, ring->m_objectRadius, layer->playerCircleCollision(fake, ring));

        fake->m_isObjectRectDirty = true;
    }
}

void ShowTrajectory::drawPlayerHitbox(PlayerObject* player, CCDrawNode* drawNode) {
    // Outer box: what hazards hit. GD keeps it axis-aligned, it doesn't spin.
    player->m_isObjectRectDirty = true;
    cocos2d::CCRect bigRect = player->GameObject::getObjectRect();
    std::vector<cocos2d::CCPoint> vertices = ShowTrajectory::getVertices(player, bigRect, 0.f);
    drawNode->drawPolygon(&vertices[0], 4, ccc4f(t.color2.r, t.color2.g, t.color2.b, 0.2f), 0.5, t.color2);

    // Inner box: GD's own rotated box for the player (solid collisions).
    ccColor4F innerFill = ccc4f(t.color3.r, t.color3.g, t.color3.b, 0.2f);
    ccColor4F innerLine = ccc4f(t.color3.r, t.color3.g, t.color3.b, 0.55f);

    if (OBB2D* box = player->getOrientedBox()) {
        cocos2d::CCPoint corners[4] = { box->m_corners[0], box->m_corners[1], box->m_corners[2], box->m_corners[3] };
        bool valid = false;
        for (auto& c : corners) if (c.x != 0.f || c.y != 0.f) valid = true;

        if (valid) {
            drawNode->drawPolygon(corners, 4, innerFill, 0.35, innerLine);
            return;
        }
    }

    cocos2d::CCRect smallRect = player->GameObject::getObjectRect(0.3, 0.3);
    vertices = ShowTrajectory::getVertices(player, smallRect, t.deathRotation);
    drawNode->drawPolygon(&vertices[0], 4, innerFill, 0.35, innerLine);
}

std::vector<cocos2d::CCPoint> ShowTrajectory::getVertices(PlayerObject* player, cocos2d::CCRect rect, float rotation) {
    std::vector<cocos2d::CCPoint> vertices = {
        ccp(rect.getMinX(), rect.getMaxY()),
        ccp(rect.getMaxX(), rect.getMaxY()),
        ccp(rect.getMaxX(), rect.getMinY()),
        ccp(rect.getMinX(), rect.getMinY())
    };

    cocos2d::CCPoint center = ccp(
        (rect.getMinX() + rect.getMaxX()) / 2.f,
        (rect.getMinY() + rect.getMaxY()) / 2.f
    );

    float size = static_cast<int>(rect.getMaxX() - rect.getMinX());

    if ((size == 18 || size == 5) && player->getScale() == 1) {
        for (auto& vertex : vertices) {
            vertex.x = center.x + (vertex.x - center.x) / 0.6f;
            vertex.y = center.y + (vertex.y - center.y) / 0.6f;
        }
    }

    if ((size == 7 || size == 30 || size == 29 || size == 9) && player->getScale() != 1) {
        for (auto& vertex : vertices) {
            vertex.x = center.x + (vertex.x - center.x) * 0.6;
            vertex.y = center.y + (vertex.y - center.y) * 0.6f;
        }
    }

    if (player->m_isDart) {
        for (auto& vertex : vertices) {
            vertex.x = center.x + (vertex.x - center.x) * 0.3f;
            vertex.y = center.y + (vertex.y - center.y) * 0.3f;
        }
    }

    float angle = CC_DEGREES_TO_RADIANS(rotation * -1.f);
    for (auto& vertex : vertices) {
        float x = vertex.x - center.x;
        float y = vertex.y - center.y;

        float xNew = center.x + (x * cos(angle)) - (y * sin(angle));
        float yNew = center.y + (x * sin(angle)) + (y * cos(angle));

        vertex.x = xNew;
        vertex.y = yNew;
    }

    return vertices;
}

void ShowTrajectory::updateMergedColor() {
    cocos2d::ccColor4F newColor = { 0.f, 0.f, 0.f, 1.f };

    newColor.r = (color1.r + color2.r) / 2;
    newColor.b = (color1.b + color2.b) / 2;
    newColor.g = (color1.g + color2.g) / 2;

    newColor.r = std::min(1.f, newColor.r + 0.45f);
    newColor.g = std::min(1.f, newColor.g + 0.45f);
    newColor.b = std::min(1.f, newColor.b + 0.45f);

    color3 = newColor;
}

void ShowTrajectory::handlePortal(PlayerObject* player, int id) {
    if (!portalIDs.contains(id)) return;

    // In a dual through the level, which is what passes a flip on to the partner.
    auto flip = [&](bool upsideDown) {
        auto* pl = PlayLayer::get();
        if (pl && partnerOf(player)) pl->flipGravity(player, upsideDown, true);
        else player->flipGravity(upsideDown, true);
    };

    switch (id) {
    case 101:
        player->togglePlayerScale(true, true);
        player->updatePlayerScale();
        break;
    case 99:
        player->togglePlayerScale(false, true);
        player->updatePlayerScale();
        break;
    // Gravity portals set gravity (not toggle), so only flip when it differs;
    // they're touched every tick while overlapping.
    case 11:
        if (!player->m_isUpsideDown) flip(true);
        break;
    case 10:
        if (player->m_isUpsideDown) flip(false);
        break;
    case 200: player->m_playerSpeed = 0.7f; break;
    case 201: player->m_playerSpeed = 0.9f; break;
    case 202: player->m_playerSpeed = 1.1f; break;
    case 203: player->m_playerSpeed = 1.3f; break;
    case 1334: player->m_playerSpeed = 1.6f; break;
    }
}

cocos2d::CCDrawNode* ShowTrajectory::trajectoryNode() {

    static TrajectoryNode* instance = nullptr;

    if (!instance) {
        instance = TrajectoryNode::create();
        instance->retain();

        cocos2d::_ccBlendFunc  blendFunc;
        blendFunc.src = GL_SRC_ALPHA;
        blendFunc.dst = GL_ONE_MINUS_SRC_ALPHA;

        instance->setBlendFunc(blendFunc);
    }

    return instance;
}

class $modify(PlayLayer) {

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);

        if (!t.trajectoryNode() || t.creatingTrajectory) return;

        if (Global::get().showTrajectory && !Global::get().renderer.soundOnly()) {
            ShowTrajectory::updateTrajectory(this);
        }

    }

    void setupHasCompleted() {
        PlayLayer::setupHasCompleted();

        resetSimState();

        t.fakePlayer1 = PlayerObject::create(1, 1, this, this, true);
        t.fakePlayer1->retain();
        t.fakePlayer1->setPosition({ 0, 105 });
        t.fakePlayer1->setVisible(false);
        m_objectLayer->addChild(t.fakePlayer1);

        t.fakePlayer2 = PlayerObject::create(1, 1, this, this, true);
        t.fakePlayer2->retain();
        t.fakePlayer2->setPosition({ 0, 105 });
        t.fakePlayer2->setVisible(false);
        m_objectLayer->addChild(t.fakePlayer2);

        for (auto* fake : { t.fakePlayer1, t.fakePlayer2 }) {
            if (fake->m_touchingRings) continue;
            fake->m_touchingRings = cocos2d::CCArray::create();
            fake->m_touchingRings->retain();
        }

        m_objectLayer->addChild(t.trajectoryNode(), 500);
    }

    // Runs before every other mod's destroyPlayer hook (even ones using
    // Priority::First), so noclip / death indicator mods never see the
    // trajectory's fake deaths from blocks. Hazards never get here at all.
    static void onModify(auto& self) {
        (void)self.setHookPriority("PlayLayer::destroyPlayer", Priority::First - 1000000);
    }

    void destroyPlayer(PlayerObject * player, GameObject * gameObject) {
        if (t.creatingTrajectory || (player == t.fakePlayer1 || player == t.fakePlayer2)) {
            // For the first ticks of an attempt the game "kills" the player on
            // this object to see if noclip is on. It is not a death.
            if (gameObject && gameObject == m_anticheatSpike) return;

            if (gameObject)
                L1_TRAJ_DBG("Trajectory: the game killed the simulated player on object id {} type {}", gameObject->m_objectID, static_cast<int>(gameObject->m_objectType));

            t.deathRotation = player->getRotation();
            for (auto* line : t.pair)
                if (line && line->fake == player && line != t.line) {
                    line->cancelled = true;
                    return;
                }
            t.line->cancelled = true;
            return;
        }

        // Dying moves the floor and ceiling back; what was stored then is not
        // the portal's.
        t.lastRealPortalLearned = true;

        PlayLayer::destroyPlayer(player, gameObject);
    }

    // A restart or respawn puts the floor and ceiling back, so a portal that
    // was still waiting to be learned no longer matches what the game stores.
    void resetLevel() {
        t.lastRealPortalLearned = true;
        t.usedOrbs.clear();

        PlayLayer::resetLevel();
    }

    void onQuit() {
        resetSimState();

        PlayLayer::onQuit();
    }

    void playEndAnimationToPos(cocos2d::CCPoint p0) {
        if (!t.creatingTrajectory)
            PlayLayer::playEndAnimationToPos(p0);
    }

};

class $modify(PauseLayer) {
    void goEdit() {
        resetSimState();

        PauseLayer::goEdit();
    }
};

class $modify(GJBaseGameLayer) {

    void collisionCheckObjects(PlayerObject * p0, compat::Vector<GameObject*>*objects, int p2, float p3) {
        if (t.creatingTrajectory) {
            // Looking for the orb a line starts in: only take note of them.
            if (t.probing) {
                for (int i = 0; i < p2 && i < static_cast<int>(objects->size()); i++) {
                    GameObject* obj = (*objects)[i];
                    if (obj && !obj->m_isDisabled && !obj->m_isDisabled2 && trajtype::isOrb(static_cast<int>(obj->m_objectType)))
                        t.scratchSpecials.push_back(obj);
                }
                return;
            }

            auto& disabledObjects = t.scratchDisabled;
            auto& hazards = t.scratchHazards;
            auto& specials = t.scratchSpecials; // cleared before every check
            disabledObjects.clear();
            hazards.clear();

            // Pads and portals fire on both lines, orbs only on the hold line
            // (a click at the orb the player is inside); the release line
            // flies past them.
            bool wantPads = t.simPads;
            bool wantOrbs = t.simOrbs && (t.line->press == ShowTrajectory::Press::Hold);
            bool wantPortals = t.simPortals;

            // The game reuses these lists: only the first p2 entries belong to
            // this check, the rest are left over from earlier ones.
            size_t total = objects->size();
            size_t valid = (p2 > 0 && static_cast<size_t>(p2) < total) ? static_cast<size_t>(p2) : total;

            for (size_t i = 0; i < total; i++) {
                GameObject* obj = (*objects)[i];
                if (!obj) continue;
                if (obj->m_isDisabled || obj->m_isDisabled2) continue;

                int type = static_cast<int>(obj->m_objectType);
                bool hazard = type == static_cast<int>(GameObjectType::Hazard) || type == static_cast<int>(GameObjectType::AnimatedHazard);

                // With "Game Hazards" on, hazards go through GD's own check and
                // the death is swallowed in destroyPlayer. Off: they are checked
                // by hand below, so GD never calls destroyPlayer for the fake
                // player at all (for noclip / death mods that object to it).
                bool handHazard = hazard && !t.gameHazards;

                if (i < valid) {
                    if (handHazard) hazards.push_back(obj);

                    // Pads, orbs and game-mode portals stay disabled for GD too
                    // and are handled by hand after the real check.
                    else if ((wantPads && trajtype::isPad(type))
                        || (wantOrbs && trajtype::isOrb(type))
                        || (wantPortals && trajtype::isModePortal(type)))
                        specials.push_back(obj);
                }

                // Size, gravity and speed portals stay on: the game decides if
                // the player touches them, with its exact hitboxes, and asks
                // canBeActivatedByPlayer, which only takes note of it.
                if (handHazard || (!objectTypes.contains(type) && !portalIDs.contains(obj->m_objectID)) || collectibleIDs.contains(obj->m_objectID)) {
                    disabledObjects.push_back(obj);
                    obj->m_isDisabled = true;
                    obj->m_isDisabled2 = true;
                }
            }

            GJBaseGameLayer::collisionCheckObjects(p0, objects, p2, p3);

            for (const auto& obj : disabledObjects) {
                if (!obj) continue;

                obj->m_isDisabled = false;
                obj->m_isDisabled2 = false;
            }

            if (!t.line->cancelled && !hazards.empty() && ShowTrajectory::touchesHazard(this, p0, hazards)) {
                t.deathRotation = p0->getRotation();
                t.line->cancelled = true;
            }

            return;
        }

        GJBaseGameLayer::collisionCheckObjects(p0, objects, p2, p3);
    }

    bool canBeActivatedByPlayer(PlayerObject * p0, EffectGameObject * p1) {
        if (t.creatingTrajectory) {

            // The simulation is activating a pad or an orb: let the game
            // answer, otherwise it would refuse every one of them.
            if (t.firingSpecial)
                return GJBaseGameLayer::canBeActivatedByPlayer(p0, p1);

            if (portalIDs.contains(p1->m_objectID)) t.touchedPortals.push_back(p1);

            return false;
        }

        return GJBaseGameLayer::canBeActivatedByPlayer(p0, p1);
    }

    // See LinkScope.
    void flipGravity(PlayerObject * p0, bool p1, bool p2) {
        if (!t.creatingTrajectory) return GJBaseGameLayer::flipGravity(p0, p1, p2);

        // Never the real ones, whoever asks.
        if (!p0 || isRealPlayer(p0) || t.linkDepth > 8) return;

        bool was = p0->m_isUpsideDown;
        {
            LinkScope scope;
            GJBaseGameLayer::flipGravity(p0, p1, true);
        }
        if (t.linkDepth == 0 && p0->m_isUpsideDown != was) ShowTrajectory::linkPartner(p0);
    }

    // Floor and ceiling of the line being simulated.
    float getMinPortalY() {
        if (t.creatingTrajectory && t.boundsActive) return t.boundsFloor;
        return GJBaseGameLayer::getMinPortalY();
    }

    float getMaxPortalY() {
        if (t.creatingTrajectory && t.boundsActive) return t.boundsCeiling;
        return GJBaseGameLayer::getMaxPortalY();
    }

    void shakeCamera(float p0, float p1, float p2) {
        if (!t.creatingTrajectory)
            GJBaseGameLayer::shakeCamera(p0, p1, p2);
    }

    // A real player is passing a game-mode portal: remember which one, so the
    // floor and ceiling the game sets for it can be learned (learnBounds).
    void playerWillSwitchMode(PlayerObject * p0, GameObject * p1) {
        GJBaseGameLayer::playerWillSwitchMode(p0, p1);

        if (!t.creatingTrajectory && p1) {
            t.lastRealPortal = p1;
            t.lastRealPortalTime = std::chrono::steady_clock::now();
            t.lastRealPortalLearned = false;
        }
    }

    void playerTouchedRing(PlayerObject * p0, RingObject * p1) {
        if (t.creatingTrajectory) {
            if (t.firingSpecial) GJBaseGameLayer::playerTouchedRing(p0, p1);
            return;
        }

        bool before = t.repeatedRing;
        t.repeatedRing = sameVisit(p1);
        GJBaseGameLayer::playerTouchedRing(p0, p1);
        t.repeatedRing = before;
    }

    void playerTouchedTrigger(PlayerObject * p0, EffectGameObject * p1) {
        if (!t.creatingTrajectory)
            GJBaseGameLayer::playerTouchedTrigger(p0, p1);
        else if (portalIDs.contains(p1->m_objectID))
            t.touchedPortals.push_back(p1);
    }

    void activateSFXTrigger(SFXTriggerGameObject * p0) {
        if (!t.creatingTrajectory)
            GJBaseGameLayer::activateSFXTrigger(p0);

    }
    void activateSongEditTrigger(SongTriggerGameObject * p0) {
        if (!t.creatingTrajectory)
            GJBaseGameLayer::activateSongEditTrigger(p0);

    }
    // void activateSongTrigger(SongTriggerGameObject * p0) {
    //     if (!t.creatingTrajectory)
    //         GJBaseGameLayer::activateSongTrigger(p0);
    // }

    void gameEventTriggered(GJGameEvent p0, int p1, int p2) {
        if (!t.creatingTrajectory)
            GJBaseGameLayer::gameEventTriggered(p0, p1, p2);
    }

};

class $modify(PlayerObject) {

    void update(float dt) {
        // The player moves now: later clicks belong to the next step.
        if (!t.creatingTrajectory) {
            auto& g = Global::get();
            g.stepOpen = false;

            if (g.showTrajectory && !g.renderer.soundOnly()) {
                auto* pl = PlayLayer::get();
                if (pl && this == pl->m_player1) {
                    ShowTrajectory::comparePrediction(pl);
                    ShowTrajectory::learnLink(pl);
                }
            }
        }

        PlayerObject::update(dt);

        if (t.creatingTrajectory) return;
        PlayLayer* pl = PlayLayer::get();
        if (pl && (this == pl->m_player1 || this == pl->m_player2))
            t.realDelta = dt;
    }

    // See LinkScope.
    void flipGravity(bool p0, bool p1) {
        if (!t.creatingTrajectory) return PlayerObject::flipGravity(p0, p1);

        // Never the real ones, whoever asks.
        if (isRealPlayer(this) || t.linkDepth > 8) return;

        bool was = m_isUpsideDown;
        {
            LinkScope scope;
            PlayerObject::flipGravity(p0, p1);
        }
        // Only once the game is done with both.
        if (t.linkDepth == 0 && m_isUpsideDown != was) ShowTrajectory::linkPartner(this);
    }

    void playSpiderDashEffect(cocos2d::CCPoint p0, cocos2d::CCPoint p1) {
        if (!t.creatingTrajectory)
            PlayerObject::playSpiderDashEffect(p0, p1);
    }

    void incrementJumps() {
        if (!t.creatingTrajectory)
            PlayerObject::incrementJumps();
    }

    // Only the simulation itself (touchSpecials) may fire an orb.
    void ringJump(RingObject * p0, bool p1) {
        if (t.creatingTrajectory) {
            if (!t.firingSpecial) return;

            // Did this orb do anything? (See clickOrb.)
            PlayerSig before = sigOf(this);
            PlayerObject::ringJump(p0, p1);
            if (!(sigOf(this) == before)) t.firedRing = p0;
            return;
        }

        // A click may show its own circle, even during the same visit.
        bool before = t.repeatedRing;
        if (m_jumpBuffered || m_stateRingJump) t.repeatedRing = false;
        PlayerSig was = sigOf(this);
        PlayerObject::ringJump(p0, p1);
        t.repeatedRing = before;

        // This orb is spent for this player until the next attempt.
        auto* pl = PlayLayer::get();
        if (p0 && pl && (this == pl->m_player1 || this == pl->m_player2) && !(sigOf(this) == was))
            t.usedOrbs.insert({ p0->m_uniqueID, this == pl->m_player2 });
    }

    // Pads are bumped by the game's own function during the simulation; this
    // keeps its sounds, particles and animations out of it.
    void bumpPlayer(float p0, int p1, bool p2, GameObject * p3) {
        PlayerObject::bumpPlayer(p0, p1, t.creatingTrajectory ? true : p2, p3);
    }

    void spawnCircle() {
        if (!t.creatingTrajectory)
            PlayerObject::spawnCircle();
    }

};

class $modify(HardStreak) {

    void addPoint(cocos2d::CCPoint p0) {
        if (!t.creatingTrajectory)
            HardStreak::addPoint(p0);
    }
};

class $modify(GameObject) {

    void playShineEffect() {
        if (!t.creatingTrajectory)
            GameObject::playShineEffect();
    }
};

class $modify(EffectGameObject) {

    void triggerObject(GJBaseGameLayer * p0, int p1, const compat::Vector<int>*p2) {
        if (!t.creatingTrajectory)
            EffectGameObject::triggerObject(p0, p1, p2);
    }
};

// Pad / orb glow: the simulated player must not light up real objects.
class $modify(EnhancedGameObject) {

    void powerOnObject(int p0) {
        if (!t.creatingTrajectory)
            EnhancedGameObject::powerOnObject(p0);
    }
};

class $modify(RingObject) {

    void powerOnObject(int p0) {
        if (!t.creatingTrajectory)
            RingObject::powerOnObject(p0);
    }

    void spawnCircle() {
        if (!t.creatingTrajectory)
            RingObject::spawnCircle();
    }
};

// ---------------------------------------------------------------------------
// The one switch that keeps the simulation invisible (see swallowChild).
// These are called for everything in the game, so outside of a simulation they
// cost a bool or two.
// ---------------------------------------------------------------------------

class $modify(cocos2d::CCNode) {

    void addChild(cocos2d::CCNode* child, int zOrder, int tag) {
        if (!t.creatingTrajectory && !t.watchRipples) return CCNode::addChild(child, zOrder, tag);
        if (swallowChild(this, child)) return;

        CCNode::addChild(child, zOrder, tag);
        afterChild(this, child);
    }

    // The action is simply never started. Fading, pulsing and scaling of real
    // objects all go through here.
    cocos2d::CCAction* runAction(cocos2d::CCAction* action) {
        if (!t.creatingTrajectory || insideFake(this)) return CCNode::runAction(action);

        t.mutedCount++;
        return action;
    }
};

class $modify(cocos2d::CCSprite) {

    void addChild(cocos2d::CCNode* child, int zOrder, int tag) {
        if (!swallowChild(this, child)) CCSprite::addChild(child, zOrder, tag);
    }
};

class $modify(cocos2d::CCSpriteBatchNode) {

    void addChild(cocos2d::CCNode* child, int zOrder, int tag) {
        if (!swallowChild(this, child)) CCSpriteBatchNode::addChild(child, zOrder, tag);
    }
};

class $modify(cocos2d::CCParticleSystem) {

    void resetSystem() {
        if (!t.creatingTrajectory) CCParticleSystem::resetSystem();
    }
};

class $modify(FMODAudioEngine) {

    int playEffect(compat::String path, float speed, float unknown, float volume) {
        if (t.creatingTrajectory) return 0;
        return FMODAudioEngine::playEffect(path, speed, unknown, volume);
    }
};
