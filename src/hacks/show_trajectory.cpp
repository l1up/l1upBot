#include "show_trajectory.hpp"
#include <cfloat>
#include <chrono>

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

    // Name of a node the guard took out (for the debug log).
    #define L1_TRAJ_DBG_NODE(child, parent) L1_TRAJ_DBG("Trajectory: removed {} from {}", geode::cocos::getObjectName(child), geode::cocos::getObjectName(parent))

    // Anything the game does to the real level while a pad or an orb is
    // simulated (circle waves and particles it adds, a pulse on the object
    // itself) is undone before the frame is drawn, so the real level never
    // shows the trajectory's "touches". It is armed only when something is
    // about to fire, so frames without pads or orbs pay nothing.
    struct SceneGuard {
        struct Parent {
            cocos2d::CCNode* node;
            unsigned before;
        };

        struct Touched {
            GameObject* object;
            unsigned children;
            float scaleX;
            float scaleY;
            unsigned actions;
        };

        std::vector<Parent> parents;
        std::vector<Touched> touched;
        bool armed = false;
        int kept = 0; // new nodes that were left alone (particle systems)

        // Child counts of the scene down a few levels. Sprites and batch nodes
        // are not entered: they hold the level's objects, which do not change.
        void collect(cocos2d::CCNode* node, int depth) {
            if (!node || parents.size() >= 2048) return;

            parents.push_back({ node, node->getChildrenCount() });

            if (depth <= 0) return;
            if (typeinfo_cast<cocos2d::CCSprite*>(node) || typeinfo_cast<cocos2d::CCSpriteBatchNode*>(node)) return;

            auto* children = node->getChildren();
            if (!children) return;

            for (unsigned i = 0; i < children->count(); i++)
                collect(static_cast<cocos2d::CCNode*>(children->objectAtIndex(i)), depth - 1);
        }

        void arm(cocos2d::CCNode* root) {
            if (armed || !root) return;

            parents.clear();
            touched.clear();
            kept = 0;
            collect(root, 5);
            armed = true;
        }

        // The object the game is about to fire on (an orb or a pad).
        void watch(GameObject* object) {
            if (!armed || !object) return;

            for (auto& el : touched)
                if (el.object == object) return;

            touched.push_back({ object, object->getChildrenCount(), object->getScaleX(), object->getScaleY(), object->numberOfRunningActions() });
        }

        // New children are appended, and nothing sorts a child list while the
        // simulation runs, so the extra ones are the last ones. Particle
        // systems are pooled by the game and are never removed from here.
        int trim(cocos2d::CCNode* node, unsigned before) {
            int removed = 0;

            while (node->getChildrenCount() > before) {
                auto* children = node->getChildren();
                auto* last = children ? static_cast<cocos2d::CCNode*>(children->lastObject()) : nullptr;
                if (!last) break;

                if (typeinfo_cast<cocos2d::CCParticleSystem*>(last)) {
                    kept++;
                    break;
                }

                L1_TRAJ_DBG_NODE(last, node);
                node->removeChild(last, true);
                removed++;
            }

            return removed;
        }

        int release() {
            int removed = 0;

            if (!armed) return 0;

            for (auto& el : parents)
                removed += trim(el.node, el.before);

            for (auto& el : touched) {
                removed += trim(el.object, el.children);

                // A pulse on the orb or pad is an action that was not there before.
                if (el.object->numberOfRunningActions() > el.actions)
                    el.object->stopAllActions();

                if (el.object->getScaleX() != el.scaleX) el.object->setScaleX(el.scaleX);
                if (el.object->getScaleY() != el.scaleY) el.object->setScaleY(el.scaleY);
            }

            parents.clear();
            touched.clear();
            armed = false;
            return removed;
        }
    };

    SceneGuard sceneGuard;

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

    void resetSimState() {
        if (t.trajectoryNode())
            t.trajectoryNode()->clear();

        t.fakePlayer1 = nullptr;
        t.fakePlayer2 = nullptr;
        t.cancelTrajectory = false;
        t.creatingTrajectory = false;
        t.firingSpecial = false;
        t.seeding = false;
        t.orbFired = false;
        t.contactPrev.clear();
        t.contactNow.clear();
        t.savedFlags.clear();

        t.learnedPortalY.clear();
        t.lastRealPortal = nullptr;
        t.lastRealPortalLearned = true;
        t.portalYOverridden = false;
        sceneGuard.parents.clear();
        sceneGuard.touched.clear();
        sceneGuard.armed = false;

        // Let go of the rings the fake players were holding.
        if (t.ringsFake1) t.ringsFake1->removeAllObjects();
        if (t.ringsFake2) t.ringsFake2->removeAllObjects();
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

    calibratePortalY(pl);

    t.creatingTrajectory = true;
    g.creatingTrajectory = true;

    if (t.debugLog && (t.debugFrameCounter++ % 90) == 0)
        t.debugEventsLeft = 40;

    t.trajectoryNode()->setVisible(true);
    t.trajectoryNode()->clear();
    t.debugSegments = 0;

    // The state of each real player is saved once and shared by all its lines.
    if (t.player1Enabled && pl->m_player1) {
        PlayerData data = PlayerPracticeFixes::saveData(pl->m_player1);

        createTrajectory(pl, t.fakePlayer1, pl->m_player1, data, true);
        createTrajectory(pl, t.fakePlayer2, pl->m_player1, data, false);

        if (g.trajectoryBothSides) {
            createTrajectory(pl, t.fakePlayer1, pl->m_player1, data, true, true);
            createTrajectory(pl, t.fakePlayer2, pl->m_player1, data, false, true);
        }
    }

    if (t.player2Enabled && pl->m_gameState.m_isDualMode && pl->m_player2) {
        PlayerData data = PlayerPracticeFixes::saveData(pl->m_player2);

        createTrajectory(pl, t.fakePlayer2, pl->m_player2, data, true);
        createTrajectory(pl, t.fakePlayer1, pl->m_player2, data, false);

        if (g.trajectoryBothSides) {
            createTrajectory(pl, t.fakePlayer2, pl->m_player2, data, true, true);
            createTrajectory(pl, t.fakePlayer1, pl->m_player2, data, false, true);
        }
    }

    t.creatingTrajectory = false;
    g.creatingTrajectory = false;

    restorePortalY(pl);

    int removedEffects = sceneGuard.release();

    if (removedEffects > 0 || sceneGuard.kept > 0)
        L1_TRAJ_DBG("Trajectory: took out {} effect node(s) a simulated pad/orb added, left {} particle system(s)", removedEffects, sceneGuard.kept);
    sceneGuard.kept = 0;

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

void ShowTrajectory::ownTouchingRings(PlayerObject* fake, PlayerObject* real) {
    cocos2d::CCArray*& own = fake == t.fakePlayer1 ? t.ringsFake1 : t.ringsFake2;

    if (!own) {
        own = cocos2d::CCArray::create();
        own->retain();
    }

    own->removeAllObjects();
    if (real->m_touchingRings) own->addObjectsFromArray(real->m_touchingRings);

    fake->m_touchingRings = own;
}

void ShowTrajectory::createTrajectory(PlayLayer* pl, PlayerObject* fakePlayer, PlayerObject* realPlayer, const PlayerData& playerData, bool hold, bool inverted) {

    bool player2 = pl->m_player2 == realPlayer;
    int length = std::clamp(t.length, 0, 5000);

    auto& points = player2 ? t.player2Trajectory : t.player1Trajectory;
    if (static_cast<int>(points.size()) < length) points.resize(length);

    // Copies the real player onto the fake one.
    auto syncFake = [&]() {
        PlayerPracticeFixes::applyData(fakePlayer, playerData, false, true);
        ownTouchingRings(fakePlayer, realPlayer);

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

    syncFake();

    // "Is dashing" is not part of the copy, so the fake player keeps whatever
    // its last line ended with. Make it match the real player: a dash that is
    // running now is started through the game (it sets up the dash art), then
    // the real player's numbers are put back over it.
    if (realPlayer->m_isDashing && realPlayer->m_dashRing) {
        fakePlayer->startDashing(realPlayer->m_dashRing);
        syncFake();
    }
    else fakePlayer->m_isDashing = false;

    t.cancelTrajectory = false;
    t.orbFired = false;
    t.holdLine = hold;
    t.firingSpecial = false;

    // Pads and portals the real player is already inside have been handled by
    // the real game; the first sub-step only records them as "already touched".
    t.seeding = true;
    t.contactPrev.clear();
    t.contactNow.clear();

    // The real player may be moved in more than one sub-step per tick; copy
    // that so the line follows the same path.
    float tick = tickDelta(pl);
    float sub = t.realDelta > 0.f ? t.realDelta : tick;
    int subSteps = std::clamp(static_cast<int>(std::round(tick / sub)), 1, 4);
    float stepDelta = tick / subSteps;

    // Same order as a real tick: input, move, collide, rotate.
    if (hold) fakePlayer->pushButton(static_cast<PlayerButton>(1));
    else fakePlayer->releaseButton(static_cast<PlayerButton>(1));

    if (pl->m_levelSettings->m_platformerMode)
        (inverted ? !realPlayer->m_isGoingLeft : realPlayer->m_isGoingLeft)
            ? fakePlayer->pushButton(static_cast<PlayerButton>(2))
            : fakePlayer->pushButton(static_cast<PlayerButton>(3));

    SegmentBatcher batch;
    batch.node = t.trajectoryNode();

    // Holding never ends a dash, so a held line after a dash orb would run
    // straight along the dash for the rest of its length. Let go after a short
    // dash (a quarter of the line, at least 24 ticks) and carry on as a fall.
    int dashLimit = std::max(24, length / 4);
    int dashTicks = 0;

    for (int i = 0; i < length; i++) {
        CCPoint prevPos = fakePlayer->getPosition();

        if (hold) points[i] = prevPos;

        for (int s = 0; s < subSteps && !t.cancelTrajectory; s++) {
            // What the player touched on the last sub-step is "already touched".
            t.contactPrev.swap(t.contactNow);
            t.contactNow.clear();

            fakePlayer->m_collisionLogTop->removeAllObjects();
            fakePlayer->m_collisionLogBottom->removeAllObjects();
            fakePlayer->m_collisionLogLeft->removeAllObjects();
            fakePlayer->m_collisionLogRight->removeAllObjects();

            fakePlayer->update(stepDelta);
            pl->checkCollisions(fakePlayer, stepDelta, false);
            t.seeding = false;
            if (t.cancelTrajectory) break;
            fakePlayer->updateRotation(stepDelta);
        }

        fakePlayer->updatePlayerScale();

        if (hold && fakePlayer->m_isDashing) {
            if (++dashTicks > dashLimit) {
                fakePlayer->releaseButton(static_cast<PlayerButton>(1));
                dashTicks = 0;
            }
        }
        else dashTicks = 0;

        if (t.cancelTrajectory) {
            batch.add(prevPos, fakePlayer->getPosition(), hold ? t.color1 : t.color2);
            batch.flush();
            drawPlayerHitbox(fakePlayer, t.trajectoryNode());
            break;
        }

        cocos2d::ccColor4F color = hold ? t.color1 : t.color2;

        if (!hold && points[i] == prevPos)
            color = t.color3;

        if (i >= length - 40)
            color.a = (length - i) / 40.f;

        batch.add(prevPos, fakePlayer->getPosition(), color);
    }

    batch.flush();
    t.debugSegments += batch.drawn;

    t.seeding = false;
    t.firingSpecial = false;
    restoreActivationFlags();
    restorePortalY(pl);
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

bool ShowTrajectory::touchesHazard(GJBaseGameLayer* layer, PlayerObject* player, const std::vector<GameObject*>& hazards) {
    if (hazards.empty()) return false;

    player->m_isObjectRectDirty = true;
    std::vector<cocos2d::CCPoint> playerBox = getVertices(player, player->GameObject::getObjectRect(), 0.f);

    float minX = FLT_MAX, minY = FLT_MAX, maxX = -FLT_MAX, maxY = -FLT_MAX;
    for (auto& v : playerBox) {
        minX = std::min(minX, v.x); maxX = std::max(maxX, v.x);
        minY = std::min(minY, v.y); maxY = std::max(maxY, v.y);
    }
    cocos2d::CCRect playerRect(minX, minY, maxX - minX, maxY - minY);

    for (GameObject* obj : hazards) {
        if (!obj) continue;

        // Round hazards (saws) have a circular hitbox: use the game's own
        // circle test, not the box around the circle.
        if (obj->m_objectRadius > 0.f) {
            if (layer->playerCircleCollision(player, obj)) {
                L1_TRAJ_DBG("Trajectory: round hazard id {} radius {:.1f} kills", obj->m_objectID, obj->m_objectRadius);
                return true;
            }
            continue;
        }

        cocos2d::CCRect rect = obj->getObjectRect();
        if (rect.size.width <= 0.f || rect.size.height <= 0.f) continue;
        if (!playerRect.intersectsRect(rect)) continue;

        // Rotated hazards: test their real rotated box, not the bounding rect.
        float rot = std::fmod(std::abs(obj->getObjectRotation()), 90.f);
        if (rot > 0.01f && rot < 89.99f) {
            if (OBB2D* box = obj->getOrientedBox()) {
                std::vector<cocos2d::CCPoint> corners(box->m_corners.begin(), box->m_corners.end());
                if (!polygonsOverlap(playerBox, corners)) continue;
            }
        }

        L1_TRAJ_DBG("Trajectory: box hazard id {} type {} kills", obj->m_objectID, static_cast<int>(obj->m_objectType));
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

float ShowTrajectory::portalYFor(GameObject* portal) {
    auto it = t.learnedPortalY.find(portal);
    if (it != t.learnedPortalY.end())
        return it->second;

    // Not passed yet: the game stores a height next to the portal's own, and
    // the gap has been the same for every portal passed so far.
    return portal->getPositionY() + t.portalYDelta;
}

void ShowTrajectory::overridePortalY(GJBaseGameLayer* layer, float portalY) {
    auto& state = layer->m_gameState;

    if (!t.portalYOverridden) {
        t.savedPortalY = state.m_portalY;

        if (auto* cached = compat::cachedMaxPortalY(layer))
            t.savedCachedMaxY = *cached;

        t.portalYOverridden = true;
    }

    state.m_portalY = portalY;

    // 2.2091 reads the ceiling from a copy made at the start of every step.
    if (auto* cached = compat::cachedMaxPortalY(layer))
        *cached = layer->getMaxPortalY();
}

void ShowTrajectory::restorePortalY(GJBaseGameLayer* layer) {
    if (!t.portalYOverridden) return;

    layer->m_gameState.m_portalY = t.savedPortalY;

    if (auto* cached = compat::cachedMaxPortalY(layer))
        *cached = t.savedCachedMaxY;

    t.portalYOverridden = false;
}

// Runs once per frame before the lines. A real player passed a game-mode
// portal a moment ago: once the game has moved the floor and ceiling there
// (about a second), what it stored is exactly right for that portal.
void ShowTrajectory::calibratePortalY(PlayLayer* pl) {
    if (!t.lastRealPortal || t.lastRealPortalLearned) return;

    using namespace std::chrono_literals;
    if (std::chrono::steady_clock::now() - t.lastRealPortalTime < 1500ms) return;

    t.lastRealPortalLearned = true;

    int type = static_cast<int>(t.lastRealPortal->m_objectType);
    if (!isBoundedMode(type)) return;

    // Only if the player is still in a mode the floor and ceiling apply to.
    auto bounded = [](PlayerObject* p) {
        return p && (p->m_isShip || p->m_isBall || p->m_isBird || p->m_isDart || p->m_isSpider || p->m_isSwing);
    };
    if (!bounded(pl->m_player1) && !(pl->m_gameState.m_isDualMode && bounded(pl->m_player2))) return;

    float stored = pl->m_gameState.m_portalY;
    t.learnedPortalY[t.lastRealPortal] = stored;
    t.portalYDelta = stored - t.lastRealPortal->getPositionY();

    L1_TRAJ_DBG("Trajectory: learned portal id {} type {} at y {:.1f}: the game stores {:.1f} (gap {:.1f}), floor {:.1f} ceiling {:.1f}",
        t.lastRealPortal->m_objectID, type, t.lastRealPortal->getPositionY(), stored, t.portalYDelta, pl->getMinPortalY(), pl->getMaxPortalY());
}

// Ring touch test: the orb's hitbox is a circle that fits its box. Taken from
// the box instead of the game's own radius so the line starts the moment the
// player's box meets the orb, not when the middle of it does.
static bool orbTouches(const cocos2d::CCRect& player, GameObject* orb, float& dist2) {
    cocos2d::CCRect box = orb->getObjectRect();
    float radius = std::min(box.size.width, box.size.height) * 0.5f;
    float cx = box.getMidX();
    float cy = box.getMidY();

    float dx = std::max({ player.getMinX() - cx, 0.f, cx - player.getMaxX() });
    float dy = std::max({ player.getMinY() - cy, 0.f, cy - player.getMaxY() });

    dist2 = dx * dx + dy * dy;
    return dist2 <= radius * radius;
}

void ShowTrajectory::touchSpecials(GJBaseGameLayer* layer, PlayerObject* fake) {
    fake->m_isObjectRectDirty = true;
    cocos2d::CCRect playerRect = fake->GameObject::getObjectRect();

    // The orb the player is inside of (the closest one), fired after the rest.
    GameObject* bestOrb = nullptr;
    float bestDist = FLT_MAX;

    for (GameObject* obj : t.scratchSpecials) {
        int type = static_cast<int>(obj->m_objectType);
        bool orb = trajtype::isOrb(type);

        // Size, gravity and speed portals only set a value, so they are applied
        // by hand every step the player overlaps them: the game's own code for
        // them also lights up the real portal.
        if (portalIDs.contains(obj->m_objectID)) {
            if (playerRect.intersectsRect(obj->getObjectRect())) {
                handlePortal(fake, obj->m_objectID);
                fake->m_isObjectRectDirty = true;
                playerRect = fake->GameObject::getObjectRect();
            }
            continue;
        }

        // An orb needs a click, and the line only "clicks" the one the player
        // is inside right now. An orb further along is passed without it, so a
        // jump that has to skip an orb still shows.
        if (orb && !t.seeding) continue;

        float dist2 = 0.f;
        bool touching = orb
            ? (orbTouches(playerRect, obj, dist2) || layer->playerCircleCollision(fake, obj))
            : playerRect.intersectsRect(obj->getObjectRect());
        if (!touching) continue;

        // Fire once per touch: not while the player stays inside, and not for
        // a pad or portal the real game already handled before the first sub-step.
        bool wasTouching = t.contactPrev.count(obj) != 0;
        bool firstThisStep = t.contactNow.insert(obj).second;
        if (wasTouching || !firstThisStep) continue;
        if (t.seeding && !orb) continue;

        if (orb) {
            if (t.orbFired) continue;

            auto* ring = typeinfo_cast<RingObject*>(obj);
            if (!ring) continue;

            // Already used during this press (the real game recorded it).
            if (compat::usedRings(fake).count(ring->m_uniqueID)) continue;

            if (dist2 < bestDist) {
                bestDist = dist2;
                bestOrb = ring;
            }
        }
        else if (trajtype::isPad(type)) {
            auto* pad = typeinfo_cast<EffectGameObject*>(obj);
            if (!pad) continue;

            t.savedFlags.push_back({ pad, pad->m_activated, pad->m_activatedByPlayer1, pad->m_activatedByPlayer2 });
            sceneGuard.arm(PlayLayer::get());
            sceneGuard.watch(pad);
            t.firingSpecial = true;

            PlayerSig before = sigOf(fake);
            layer->bumpPlayer(fake, pad);
            bool changed = !(sigOf(fake) == before);

            t.firingSpecial = false;

            L1_TRAJ_DBG("Trajectory: pad id {} type {} | {} line | changed {} | yVel {:.2f} -> {:.2f} gravity flipped {}",
                pad->m_objectID, type, t.holdLine ? "hold" : "release", changed, before.yVel, fake->m_yVelocity, before.upsideDown != fake->m_isUpsideDown);
        }
        else {
            const char* from = modeOf(fake);
            applyModePortal(fake, type);

            // A portal that sets the floor and ceiling: use its height from here on.
            if (isBoundedMode(type)) overridePortalY(layer, portalYFor(obj));
            else restorePortalY(layer);

            L1_TRAJ_DBG("Trajectory: mode portal id {} type {} at y {:.1f} | {} line | {} -> {} | portal Y {:.1f} ({}) floor {:.1f} ceiling {:.1f} | yVel {:.2f} upsideDown {} onGround {} speed {:.2f}",
                obj->m_objectID, type, obj->getPositionY(), t.holdLine ? "hold" : "release", from, modeOf(fake),
                layer->m_gameState.m_portalY, t.learnedPortalY.count(obj) ? "learned" : "estimated", layer->getMinPortalY(), layer->getMaxPortalY(),
                fake->m_yVelocity, fake->m_isUpsideDown, fake->m_isOnGround, fake->m_playerSpeed);
        }

        // The player may have changed size or position.
        fake->m_isObjectRectDirty = true;
        playerRect = fake->GameObject::getObjectRect();
    }

    if (bestOrb) {
        auto* ring = static_cast<RingObject*>(bestOrb);
        int type = static_cast<int>(ring->m_objectType);

        t.orbFired = true;
        t.savedFlags.push_back({ ring, ring->m_activated, ring->m_activatedByPlayer1, ring->m_activatedByPlayer2 });
        sceneGuard.arm(PlayLayer::get());
        sceneGuard.watch(ring);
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

        t.firingSpecial = false;

        L1_TRAJ_DBG("Trajectory: orb id {} type {} | {} line | force {} touch {} click {} | yVel {:.2f} -> {:.2f} dash {} | box {:.1f}x{:.1f} radius {:.1f} gameCircle {}",
            ring->m_objectID, type, t.holdLine ? "hold" : "release", byForce, byTouch, byClick, before.yVel, fake->m_yVelocity, fake->m_isDashing,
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
        if (!player->m_isUpsideDown) player->flipGravity(true, true);
        break;
    case 10:
        if (player->m_isUpsideDown) player->flipGravity(false, true);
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

        if (Global::get().showTrajectory) {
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
            if (gameObject)
                L1_TRAJ_DBG("Trajectory: the game killed the simulated player on object id {} type {}", gameObject->m_objectID, static_cast<int>(gameObject->m_objectType));

            t.deathRotation = player->getRotation();
            t.cancelTrajectory = true;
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
            auto& disabledObjects = t.scratchDisabled;
            auto& hazards = t.scratchHazards;
            auto& specials = t.scratchSpecials;
            disabledObjects.clear();
            hazards.clear();
            specials.clear();

            // Pads and portals fire on both lines, orbs only on the hold line
            // (a click at the orb the player is inside); the release line
            // flies past them.
            bool wantPads = t.simPads;
            bool wantOrbs = t.simOrbs && t.holdLine;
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

                    // Pads, orbs and portals stay disabled for GD too and are
                    // handled by hand after the real check, so the game never
                    // runs its own code (and its visuals) on the real objects.
                    // Size, gravity and speed portals are always on: the line
                    // is wrong without them.
                    else if (portalIDs.contains(obj->m_objectID)
                        || (wantPads && trajtype::isPad(type))
                        || (wantOrbs && trajtype::isOrb(type))
                        || (wantPortals && trajtype::isModePortal(type)))
                        specials.push_back(obj);
                }

                if (handHazard || !objectTypes.contains(type) || collectibleIDs.contains(obj->m_objectID)) {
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

            if (!t.cancelTrajectory && !hazards.empty() && ShowTrajectory::touchesHazard(this, p0, hazards)) {
                t.deathRotation = p0->getRotation();
                t.cancelTrajectory = true;
            }

            if (!t.cancelTrajectory && !specials.empty())
                ShowTrajectory::touchSpecials(this, p0);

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

            ShowTrajectory::handlePortal(p0, p1->m_objectID);

            return false;
        }

        return GJBaseGameLayer::canBeActivatedByPlayer(p0, p1);
    }

    // A real player is passing a game-mode portal: remember which one, so the
    // floor and ceiling the game sets for it can be learned (calibratePortalY).
    void playerWillSwitchMode(PlayerObject * p0, GameObject * p1) {
        GJBaseGameLayer::playerWillSwitchMode(p0, p1);

        if (!t.creatingTrajectory && p1) {
            t.lastRealPortal = p1;
            t.lastRealPortalTime = std::chrono::steady_clock::now();
            t.lastRealPortalLearned = false;
        }
    }

    void playerTouchedRing(PlayerObject * p0, RingObject * p1) {
        if (!t.creatingTrajectory || t.firingSpecial)
            GJBaseGameLayer::playerTouchedRing(p0, p1);
    }

    void playerTouchedTrigger(PlayerObject * p0, EffectGameObject * p1) {
        if (!t.creatingTrajectory)
            GJBaseGameLayer::playerTouchedTrigger(p0, p1);
        else
            ShowTrajectory::handlePortal(p0, p1->m_objectID);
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
        PlayerObject::update(dt);

        if (t.creatingTrajectory) return;
        PlayLayer* pl = PlayLayer::get();
        if (pl && (this == pl->m_player1 || this == pl->m_player2))
            t.realDelta = dt;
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
        if (!t.creatingTrajectory || t.firingSpecial)
            PlayerObject::ringJump(p0, p1);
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