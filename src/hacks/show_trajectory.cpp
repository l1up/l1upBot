#include "show_trajectory.hpp"
#include <cfloat>

#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/GameObject.hpp>
#include <Geode/modify/EffectGameObject.hpp>
#include <Geode/modify/HardStreak.hpp>
#include <Geode/modify/CCKeyboardDispatcher.hpp>

ShowTrajectory& t = ShowTrajectory::get();

$execute {

    t.color1 = ccc4FFromccc3B(Mod::get()->getSavedValue<cocos2d::ccColor3B>("trajectory_color1"));
    t.color2 = ccc4FFromccc3B(Mod::get()->getSavedValue<cocos2d::ccColor3B>("trajectory_color2"));
    t.length = geode::utils::numFromString<int>(Mod::get()->getSavedValue<std::string>("trajectory_length")).unwrapOr(0);
    t.updateMergedColor();

};

void ShowTrajectory::trajectoryOff() {
    if (t.trajectoryNode()) {
        t.trajectoryNode()->clear();
        t.trajectoryNode()->setVisible(false);
    }
}

void ShowTrajectory::updateTrajectory(PlayLayer* pl) {
    if (!t.fakePlayer1 || !t.fakePlayer2) return;

    auto& g = Global::get();

    g.safeMode = true;

    t.creatingTrajectory = true;
    g.creatingTrajectory = true;

    t.trajectoryNode()->setVisible(true);
    t.trajectoryNode()->clear();

    if (t.fakePlayer1 && pl->m_player1) {
        createTrajectory(pl, t.fakePlayer1, pl->m_player1, true);
        createTrajectory(pl, t.fakePlayer2, pl->m_player1, false);

        if (g.trajectoryBothSides) {
            createTrajectory(pl, t.fakePlayer1, pl->m_player1, true, true);
            createTrajectory(pl, t.fakePlayer2, pl->m_player1, false, true);
        }
    }

    if (pl->m_gameState.m_isDualMode && pl->m_player2) {
        createTrajectory(pl, t.fakePlayer2, pl->m_player2, true);
        createTrajectory(pl, t.fakePlayer1, pl->m_player2, false);

        if (g.trajectoryBothSides) {
            createTrajectory(pl, t.fakePlayer2, pl->m_player2, true, true);
            createTrajectory(pl, t.fakePlayer1, pl->m_player2, false, true);
        }
    }

    t.creatingTrajectory = false;
    g.creatingTrajectory = false;
}
float ShowTrajectory::tickDelta(PlayLayer* pl) {
    // One physics tick in GD's player units (0.25 at 240 TPS), shortened by
    // time warp below 1 like the real step.
    float warp = std::min(1.f, pl->m_gameState.m_timeWarp);
    return 60.f / Global::getTPS() * warp;
}

void ShowTrajectory::createTrajectory(PlayLayer* pl, PlayerObject* fakePlayer, PlayerObject* realPlayer, bool hold, bool inverted) {

    bool player2 = pl->m_player2 == realPlayer;
    int length = std::clamp(t.length, 0, 5000);

    auto& points = player2 ? t.player2Trajectory : t.player1Trajectory;
    if (static_cast<int>(points.size()) < length) points.resize(length);

    PlayerData playerData = PlayerPracticeFixes::saveData(realPlayer);
    PlayerPracticeFixes::applyData(fakePlayer, playerData, false, true);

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

    for (int i = 0; i < length; i++) {
        CCPoint prevPos = fakePlayer->getPosition();

        if (hold) points[i] = prevPos;

        for (int s = 0; s < subSteps && !t.cancelTrajectory; s++) {
            fakePlayer->m_collisionLogTop->removeAllObjects();
            fakePlayer->m_collisionLogBottom->removeAllObjects();
            fakePlayer->m_collisionLogLeft->removeAllObjects();
            fakePlayer->m_collisionLogRight->removeAllObjects();

            fakePlayer->update(stepDelta);
            pl->checkCollisions(fakePlayer, stepDelta, false);
            if (t.cancelTrajectory) break;
            fakePlayer->updateRotation(stepDelta);
        }

        fakePlayer->updatePlayerScale();

        if (t.cancelTrajectory) {
            t.trajectoryNode()->drawSegment(prevPos, fakePlayer->getPosition(), 0.6f, hold ? t.color1 : t.color2);
            drawPlayerHitbox(fakePlayer, t.trajectoryNode());
            break;
        }

        cocos2d::ccColor4F color = hold ? t.color1 : t.color2;

        if (!hold && points[i] == prevPos)
            color = t.color3;

        if (i >= length - 40)
            color.a = (length - i) / 40.f;

        t.trajectoryNode()->drawSegment(prevPos, fakePlayer->getPosition(), 0.6f, color);
    }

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

bool ShowTrajectory::touchesHazard(PlayerObject* player, const std::vector<GameObject*>& hazards) {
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

        return true;
    }

    return false;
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

        t.fakePlayer1 = nullptr;
        t.fakePlayer2 = nullptr;
        t.cancelTrajectory = false;
        t.creatingTrajectory = false;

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
            t.deathRotation = player->getRotation();
            t.cancelTrajectory = true;
            return;
        }

        PlayLayer::destroyPlayer(player, gameObject);
    }

    void onQuit() {
        if (t.trajectoryNode())
            t.trajectoryNode()->clear();

        t.fakePlayer1 = nullptr;
        t.fakePlayer2 = nullptr;
        t.cancelTrajectory = false;
        t.creatingTrajectory = false;

        PlayLayer::onQuit();
    }

    void playEndAnimationToPos(cocos2d::CCPoint p0) {
        if (!t.creatingTrajectory)
            PlayLayer::playEndAnimationToPos(p0);
    }

};

class $modify(PauseLayer) {
    void goEdit() {
        if (t.trajectoryNode())
            t.trajectoryNode()->clear();

        t.fakePlayer1 = nullptr;
        t.fakePlayer2 = nullptr;
        t.cancelTrajectory = false;
        t.creatingTrajectory = false;

        PauseLayer::goEdit();
    }
};

class $modify(GJBaseGameLayer) {

    void collisionCheckObjects(PlayerObject * p0, compat::Vector<GameObject*>*objects, int p2, float p3) {
        if (t.creatingTrajectory) {
            std::vector<GameObject*> disabledObjects;
            std::vector<GameObject*> hazards;

            for (const auto& obj : *objects) {
                if (!obj) continue;
                if (obj->m_isDisabled || obj->m_isDisabled2) continue;

                int type = static_cast<int>(obj->m_objectType);
                bool hazard = type == static_cast<int>(GameObjectType::Hazard) || type == static_cast<int>(GameObjectType::AnimatedHazard);

                // Hazards are checked by hand below, so GD never calls
                // destroyPlayer for the fake player (noclip / death mods
                // would count that as a death).
                if (hazard) hazards.push_back(obj);

                if (hazard || (!objectTypes.contains(type) && !portalIDs.contains(obj->m_objectID)) || collectibleIDs.contains(obj->m_objectID)) {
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

            if (!t.cancelTrajectory && ShowTrajectory::touchesHazard(p0, hazards)) {
                t.deathRotation = p0->getRotation();
                t.cancelTrajectory = true;
            }

            return;
        }

        GJBaseGameLayer::collisionCheckObjects(p0, objects, p2, p3);
    }

    bool canBeActivatedByPlayer(PlayerObject * p0, EffectGameObject * p1) {
        if (t.creatingTrajectory) {

            ShowTrajectory::handlePortal(p0, p1->m_objectID);

            return false;
        }

        return GJBaseGameLayer::canBeActivatedByPlayer(p0, p1);
    }

    void playerTouchedRing(PlayerObject * p0, RingObject * p1) {
        if (!t.creatingTrajectory)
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

    void ringJump(RingObject * p0, bool p1) {
        if (!t.creatingTrajectory)
            PlayerObject::ringJump(p0, p1);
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