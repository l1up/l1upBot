#pragma once

#include "../includes.hpp"

class InputPracticeFixes {
public:
    static void applyFixes(PlayLayer* pl, PlayerData const& p1Data, PlayerData const& p2Data, int frame);

    static void eraseActions(int frame);

    static std::vector<button> findButtons();

    static std::vector<int> fixInputs(std::vector<button> const& foundButtons, PlayLayer* pl, PlayerData const& p1Data, PlayerData const& p2Data, int frame);

};

class PlayerPracticeFixes {
public:

    static void applyData(PlayerObject* player, const PlayerData& data, bool isPlayer2, bool isFakePlayer = false);

    static PlayerData saveData(PlayerObject* player);

};