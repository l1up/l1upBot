#pragma once

#include "../Compat.hpp"

#include <map>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// The fields of a player that a checkpoint (and the trajectory) brings back. Listed
// once: PlayerData gets a member for each, saveData fills them and applyData puts
// them back.

#define L1UP_PLAYER_FIELDS(X) \
    X(m_wasTeleported) X(m_fixGravityBug) X(m_reverseSync) X(m_yVelocityBeforeSlope) X(m_dashX) \
    X(m_dashY) X(m_dashAngle) X(m_dashStartTime) X(m_dashRing) X(m_slopeStartTime) \
    X(m_justPlacedStreak) X(m_maybeLastGroundObject) X(m_lastCollisionBottom) X(m_lastCollisionTop) \
    X(m_lastCollisionLeft) X(m_lastCollisionRight) X(m_unk50C) X(m_unk510) X(m_currentSlope2) \
    X(m_preLastGroundObject) X(m_slopeAngle) X(m_slopeSlidingMaybeRotated) X(m_quickCheckpointMode) \
    X(m_collidedObject) X(m_lastGroundObject) X(m_collidingWithLeft) X(m_collidingWithRight) \
    X(m_maybeSavedPlayerFrame) X(m_scaleXRelated2) X(m_groundYVelocity) X(m_yVelocityRelated) \
    X(m_scaleXRelated3) X(m_scaleXRelated4) X(m_scaleXRelated5) X(m_isCollidingWithSlope) \
    X(m_isBallRotating) X(m_unk669) X(m_currentPotentialSlope) X(m_currentSlope) X(unk_584) \
    X(m_collidingWithSlopeId) X(m_slopeFlipGravityRelated) X(m_slopeAngleRadians) X(m_rotationSpeed) \
    X(m_rotateSpeed) X(m_isRotating) X(m_isBallRotating2) X(m_speedMultiplier) X(m_yStart) \
    X(m_gravity) X(m_unk648) X(m_gameModeChangedTime) X(m_padRingRelated) X(m_maybeReducedEffects) \
    X(m_maybeIsFalling) X(m_shouldTryPlacingCheckpoint) X(m_maybeCanRunIntoBlocks) X(m_isOnGround3) \
    X(m_checkpointTimeout) X(m_lastCheckpointTime) X(m_lastJumpTime) X(m_lastFlipTime) \
    X(m_lastSpiderFlipTime) X(m_unkBool5) X(m_accelerationOrSpeed) X(m_snapDistance) \
    X(m_ringJumpRelated) X(m_objectSnappedTo) X(m_onFlyCheckpointTries) X(m_maybeSpriteRelated) \
    X(m_useLandParticles0) X(m_landParticlesAngle) X(m_landParticleRelatedY) X(m_playerStreak) \
    X(m_slopeRotation) X(m_currentSlopeYVelocity) X(m_unk3d0) X(m_blackOrbRelated) X(m_unk3e0) \
    X(m_unk3e1) X(m_isAccelerating) X(m_isCurrentSlopeTop) X(m_collidedTopMinY) \
    X(m_collidedBottomMaxY) X(m_collidedLeftMaxX) X(m_collidedRightMinX) X(m_canPlaceCheckpoint) \
    X(m_maybeIsColliding) X(m_jumpBuffered) X(m_stateRingJump) X(m_wasJumpBuffered) \
    X(m_wasRobotJump) X(m_stateJumpBuffered) X(m_stateRingJump2) X(m_touchedRing) \
    X(m_touchedCustomRing) X(m_touchedGravityPortal) X(m_maybeTouchedBreakableBlock) \
    X(m_jumpRelatedAC2) X(m_touchedPad) X(m_yVelocity) X(m_fallSpeed) X(m_isOnSlope) X(m_wasOnSlope) \
    X(m_slopeVelocity) X(m_maybeUpsideDownSlope) X(m_isShip) X(m_isBird) X(m_isBall) X(m_isDart) \
    X(m_isRobot) X(m_isSpider) X(m_isUpsideDown) X(m_isDead) X(m_isOnGround) X(m_isGoingLeft) \
    X(m_isSideways) X(m_isSwing) X(m_reverseRelated) X(m_maybeReverseSpeed) \
    X(m_maybeReverseAcceleration) X(m_xVelocityRelated2) X(m_dashFireFrame) \
    X(m_groundObjectMaterial) X(m_vehicleSize) X(m_playerSpeed) X(m_shipRotation) X(m_lastPortalPos) \
    X(m_unkUnused3) X(m_isOnGround2) X(m_lastLandTime) X(m_platformerVelocityRelated) \
    X(m_maybeIsBoosted) X(m_scaleXRelatedTime) X(m_decreaseBoostSlide) X(m_unkA29) X(m_isLocked) \
    X(m_controlsDisabled) X(m_lastGroundedPos) X(m_lastActivatedPortal) X(m_hasEverJumped) \
    X(m_hasEverHitRing) X(m_position) X(m_isSecondPlayer) X(m_unkA99) X(m_totalTime) \
    X(m_isBeingSpawnedByDualPortal) X(m_audioScale) X(m_unkAngle1) X(m_yVelocityRelated3) \
    X(m_defaultMiniIcon) X(m_swapColors) X(m_switchDashFireColor) X(m_followRelated) X(m_unk838) \
    X(m_stateOnGround) X(m_stateUnk) X(m_stateBoostX) X(m_stateBoostY) X(m_maybeStateForce2) \
    X(m_stateScale) X(m_platformerXVelocity) X(m_leftPressedFirst) X(m_scaleXRelated) \
    X(m_maybeHasStopped) X(m_xVelocityRelated) X(m_maybeGoingCorrectSlopeDirection) X(m_isSliding) \
    X(m_maybeSlopeForce) X(m_isOnIce) X(m_physDeltaRelated) X(m_isOnGround4) X(m_maybeSlidingTime) \
    X(m_maybeSlidingStartTime) X(m_changedDirectionsTime) X(m_slopeEndTime) X(m_isMoving) \
    X(m_platformerMovingLeft) X(m_platformerMovingRight) X(m_isSlidingRight) \
    X(m_maybeChangedDirectionAngle) X(m_unkUnused2) X(m_isPlatformer) X(m_stateNoAutoJump) \
    X(m_stateDartSlide) X(m_stateHitHead) X(m_stateFlipGravity) X(m_gravityMod) X(m_stateForce) \
    X(m_stateForceVector) X(m_affectedByForces) X(m_somethingPlayerSpeedTime) X(m_playerSpeedAC) \
    X(m_fixRobotJump) X(m_inputsLocked) X(m_unkUnused) X(m_isOutOfBounds) X(m_fallStartY) \
    X(m_disablePlayerSqueeze) X(m_robotAnimation1Enabled) X(m_robotAnimation2Enabled) \
    X(m_spiderAnimationEnabled) X(m_ignoreDamage) X(m_enable22Changes)

// The game deletes these along with a player, so a simulated one keeps its own.
#define L1UP_PLAYER_OWN_FIELDS(X) \
    X(m_mainLayer) X(m_collisionLogTop) X(m_collisionLogBottom) X(m_collisionLogLeft) \
    X(m_collisionLogRight) X(m_particleSystems) X(m_touchingRings) X(m_iconRequestID) X(m_unk958)

// Put back only in some cases (see applyData).
#define L1UP_PLAYER_OTHER_FIELDS(X) X(m_holdingLeft) X(m_holdingRight) X(m_isDashing)

#if L1UP_GD_2091
    #define L1UP_PLAYER_2081_FIELDS(X)
#else
    #define L1UP_PLAYER_2081_FIELDS(X) X(m_stateNoStickX) X(m_stateNoStickY) X(m_stateUnk2)
#endif

struct PlayerData {
    std::unordered_map<int, GJPointDouble> m_rotateObjectsRelated;
    std::unordered_map<int, GameObject*> m_potentialSlopeMap;
    std::unordered_set<int> m_touchedRings;
    std::unordered_set<int> m_usedRings;
    std::map<int, bool> m_touchedForceIds;
    std::map<int, bool> m_holdingButtons;
    std::vector<float> m_playerFollowFloats;
    cocos2d::CCPoint position;
    float rotation = 0.f;

#define X(name) decltype(PlayerObject::name) name;
    L1UP_PLAYER_FIELDS(X)
    L1UP_PLAYER_OWN_FIELDS(X)
    L1UP_PLAYER_OTHER_FIELDS(X)
    L1UP_PLAYER_2081_FIELDS(X)
#undef X
};
