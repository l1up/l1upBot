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

    // Anything the game spawns while a pad or an orb is simulated (circle
    // waves, particles) is taken out again before the frame is drawn, so the
    // real level never shows the trajectory's "touches".
    struct EffectGuard {
        cocos2d::CCNode* parents[4] = {};
        unsigned before[4] = {};
        int count = 0;

        void add(cocos2d::CCNode* node) {
            if (!node || count >= 4) return;
            for (int i = 0; i < count; i++)
                if (parents[i] == node) return;

            parents[count] = node;
            before[count] = node->getChildrenCount();
            count++;
        }

        void arm(PlayLayer* pl) {
            count = 0;
            add(pl->m_objectLayer);
            add(pl->m_inShaderObjectLayer);
            add(pl->m_aboveShaderObjectLayer);
            add(pl->m_objectParent);
        }

        // New children are always appended, and nothing sorts the child list
        // while the simulation runs, so the extra ones are the last ones.
        int release() {
            int removed = 0;

            for (int i = 0; i < count; i++) {
                while (parents[i]->getChildrenCount() > before[i]) {
                    auto* last = static_cast<cocos2d::CCNode*>(parents[i]->getChildren()->lastObject());
                    if (!last) break;

                    parents[i]->removeChild(last, true);
                    removed++;
                }
            }

            count = 0;
            return removed;
        }
    };

    EffectGuard effectGuard;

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

    // Logs only while the debug log is on, and only a handful of lines per
    // second (the simulation runs every frame).
    #define L1_TRAJ_DBG(...) do { if (t.debugLog && t.debugEventsLeft > 0) { t.debugEventsLeft--; log::info(__VA_ARGS__); } } while (0)

    void resetSimState() {
        if (t.trajectoryNode())
            t.trajectoryNode()->clear();

        t.fakePlayer1 = nullptr;
        t.fakePlayer2 = nullptr;
        t.cancelTrajectory = false;
        t.creatingTrajectory = false;
        t.firingSpecial = false;
        t.seeding = false;
        t.effectsMayLeak = false;
        t.contactPrev.clear();
        t.contactNow.clear();
        t.savedFlags.clear();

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

    t.creatingTrajectory = true;
    g.creatingTrajectory = true;
    t.effectsMayLeak = false;
    effectGuard.arm(pl);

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

    int removedEffects = t.effectsMayLeak ? effectGuard.release() : 0;
    effectGuard.count = 0;
    t.effectsMayLeak = false;

    if (removedEffects > 0)
        L1_TRAJ_DBG("Trajectory: removed {} effect node(s) a simulated pad/orb tried to show", removedEffects);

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

    t.cancelTrajectory = false;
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

void ShowTrajectory::touchSpecials(GJBaseGameLayer* layer, PlayerObject* fake) {
    fake->m_isObjectRectDirty = true;
    cocos2d::CCRect playerRect = fake->GameObject::getObjectRect();

    for (GameObject* obj : t.scratchSpecials) {
        int type = static_cast<int>(obj->m_objectType);
        bool orb = trajtype::isOrb(type);

        // Orbs use the game's own circle test, pads and portals the box.
        bool touching = orb
            ? layer->playerCircleCollision(fake, obj)
            : playerRect.intersectsRect(obj->getObjectRect());
        if (!touching) continue;

        // Fire once per touch: not while the player stays inside, and not for
        // an object the real game already handled before the first sub-step.
        bool wasTouching = t.contactPrev.count(obj) != 0;
        bool firstThisStep = t.contactNow.insert(obj).second;
        if (wasTouching || !firstThisStep) continue;
        if (t.seeding && !orb) continue;

        if (orb) {
            auto* ring = typeinfo_cast<RingObject*>(obj);
            if (!ring) continue;

            // Already used during this press (the real game recorded it).
            if (compat::usedRings(fake).count(ring->m_uniqueID)) continue;

            t.savedFlags.push_back({ ring, ring->m_activated, ring->m_activatedByPlayer1, ring->m_activatedByPlayer2 });
            t.effectsMayLeak = true;
            t.firingSpecial = true;

            // 1. Let the game register the touch like it does for a player.
            PlayerSig before = sigOf(fake);
            layer->playerTouchedRing(fake, ring);
            bool byTouch = !(sigOf(fake) == before);
            bool byClick = false;
            bool byForce = false;

            if (!byTouch) {
                // 2. A click at the orb: let go and press again while touching it.
                fake->releaseButton(static_cast<PlayerButton>(1));
                fake->pushButton(static_cast<PlayerButton>(1));
                byClick = !(sigOf(fake) == before);

                // 3. Still nothing (the game's one-ring-per-press rules):
                //    force it, the hold line clicks every orb it passes.
                if (!byClick) {
                    fake->ringJump(ring, true);
                    byForce = !(sigOf(fake) == before);
                }
            }

            t.firingSpecial = false;

            L1_TRAJ_DBG("Trajectory: orb id {} type {} | {} line | touch {} click {} force {} | yVel {:.2f} -> {:.2f} dash {}",
                ring->m_objectID, type, t.holdLine ? "hold" : "release", byTouch, byClick, byForce, before.yVel, fake->m_yVelocity, fake->m_isDashing);
        }
        else if (trajtype::isPad(type)) {
            auto* pad = typeinfo_cast<EffectGameObject*>(obj);
            if (!pad) continue;

            t.savedFlags.push_back({ pad, pad->m_activated, pad->m_activatedByPlayer1, pad->m_activatedByPlayer2 });
            t.effectsMayLeak = true;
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

            L1_TRAJ_DBG("Trajectory: mode portal id {} type {} | {} line | {} -> {} | yVel {:.2f} upsideDown {} onGround {} speed {:.2f}",
                obj->m_objectID, type, t.holdLine ? "hold" : "release", from, modeOf(fake), fake->m_yVelocity, fake->m_isUpsideDown, fake->m_isOnGround, fake->m_playerSpeed);
        }

        // The player may have changed size or position.
        fake->m_isObjectRectDirty = true;
        playerRect = fake->GameObject::getObjectRect();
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

        PlayLayer::destroyPlayer(player, gameObject);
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
            // (a click at the orb); the release line flies past them.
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

                    // Pads, orbs and mode portals stay disabled for GD too and
                    // are handled by hand after the real check.
                    else if ((wantPads && trajtype::isPad(type)) || (wantOrbs && trajtype::isOrb(type)) || (wantPortals && trajtype::isModePortal(type)))
                        specials.push_back(obj);
                }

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