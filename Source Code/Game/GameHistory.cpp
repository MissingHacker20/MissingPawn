/*
 * MissingPawn
 * Copyright (C) 2026 Kacper Wieczorek
 *
 * This file is part of MissingPawn.
 *
 * Licensed under the GNU General Public License v3 or later.
 * See LICENSE for details.
 */

#include "Game/GameHistory.h"

std::vector<uint64_t> GameHistory::positions;
std::unordered_map<uint64_t, int> GameHistory::positionCounts;

void GameHistory::clear()
{
    positions.clear();
    positionCounts.clear();
}

void GameHistory::pushPosition(uint64_t zobristKey)
{
    positions.push_back(zobristKey);
    positionCounts[zobristKey]++;
}

void GameHistory::popPosition()
{
    if (positions.empty())
        return;

    const uint64_t key = positions.back();
    positions.pop_back();
    auto it = positionCounts.find(key);
    if (it != positionCounts.end() && --it->second == 0)
        positionCounts.erase(it);
}

bool GameHistory::hasRepeatedThreeTimes(uint64_t zobristKey)
{
    auto it = positionCounts.find(zobristKey);
    return it != positionCounts.end() && it->second >= 3;
}

int GameHistory::getPositionCount(uint64_t zobristKey)
{
    auto it = positionCounts.find(zobristKey);
    return (it != positionCounts.end()) ? it->second : 0;
}

const std::vector<uint64_t>& GameHistory::getPositions()
{
    return positions;
}
