#include "practice_fixes.hpp"

PlayerData PlayerPracticeFixes::saveData(PlayerObject* player) {
    PlayerData data;

    compat::copyAll(data.m_rotateObjectsRelated, player->m_rotateObjectsRelated);
    compat::copyAll(data.m_potentialSlopeMap, player->m_potentialSlopeMap);
    compat::copyAll(data.m_touchedRings, player->m_touchedRings);
    compat::copyAll(data.m_usedRings, compat::usedRings(player));
    compat::copyAll(data.m_touchedForceIds, compat::touchedForceIds(player));
    compat::copyAll(data.m_holdingButtons, player->m_holdingButtons);

    for (float value : player->m_playerFollowFloats)
        data.m_playerFollowFloats.push_back(value);

    data.position = player->getPosition();
    data.rotation = player->getRotation();

#define X(name) data.name = player->name;
    L1UP_PLAYER_FIELDS(X)
    L1UP_PLAYER_OWN_FIELDS(X)
    L1UP_PLAYER_OTHER_FIELDS(X)
    L1UP_PLAYER_2081_FIELDS(X)
#undef X

    return data;
}

void PlayerPracticeFixes::applyData(PlayerObject* player, PlayerData const& data, bool isPlayer2, bool isFakePlayer) {
    if (isPlayer2 && !PlayLayer::get()->m_gameState.m_isDualMode)
        return;

    if (Global::get().addSideHoldingMembers[isPlayer2] && !isFakePlayer) {
        player->m_holdingLeft = data.m_holdingLeft;
        player->m_holdingRight = data.m_holdingRight;
    }

    compat::copyAll(player->m_rotateObjectsRelated, data.m_rotateObjectsRelated);
    compat::copyAll(player->m_potentialSlopeMap, data.m_potentialSlopeMap);
    compat::copyAll(player->m_touchedRings, data.m_touchedRings);
    compat::copyAll(compat::usedRings(player), data.m_usedRings);
    compat::copyAll(compat::touchedForceIds(player), data.m_touchedForceIds);
    compat::copyAll(player->m_holdingButtons, data.m_holdingButtons);

    player->m_playerFollowFloats.clear();
    for (float value : data.m_playerFollowFloats)
        player->m_playerFollowFloats.push_back(value);

#define X(name) player->name = data.name;
    L1UP_PLAYER_FIELDS(X)
    L1UP_PLAYER_2081_FIELDS(X)
    if (!isFakePlayer) {
        L1UP_PLAYER_OWN_FIELDS(X)
        X(m_isDashing)
    }
#undef X

    player->setPosition(data.position);
    player->setRotation(data.rotation);
}
