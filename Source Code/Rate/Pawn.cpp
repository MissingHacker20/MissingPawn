/*
 * MissingPawn
 * Copyright (C) 2026 Kacper Wieczorek
 *
 * This file is part of MissingPawn.
 *
 * Licensed under the GNU General Public License v3 or later.
 * See LICENSE for details.
 */

#include "Rate/Pawn.h"
#include "Rate/Evaluation.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "Foundation/Bitboard.h"
#include "Foundation/Bitboards.h"

namespace
{
constexpr Bitboard fileA = 0x0101010101010101ULL;

inline Bitboard fileMaskBB(int file)
{
    return fileA << file;
}

inline int pawnProgress(ChessColor color, Square square)
{
    const int rank = static_cast<int>(square) / 8;
    return color == ChessColor::White ? rank : 7 - rank;
}

inline int fileOf(Square square)
{
    return static_cast<int>(square) % 8;
}

inline int rankOf(Square square)
{
    return static_cast<int>(square) / 8;
}

// Maski pól przed pionkiem (w kierunku promocji) na liniach file-1..file+1
inline Bitboard forwardMask(ChessColor color, int file, int rank)
{
    Bitboard mask = 0;
    const int step = (color == ChessColor::White) ? 1 : -1;

    for (int r = rank + step; r >= 0 && r < 8; r += step)
    {
        if (file > 0)     mask |= 1ULL << (r * 8 + file - 1);
        mask |= 1ULL << (r * 8 + file);
        if (file < 7)     mask |= 1ULL << (r * 8 + file + 1);
    }

    return mask;
}

// Pionki przeciwnika przed podanym pionkiem (na liniach bocznych i własnej)
inline Bitboard enemyPawnsAhead(const Bitboards& bitboards, ChessColor color, Square square)
{
    const int file = fileOf(square);
    const int rank = rankOf(square);
    return bitboards.pawns[1 - Bitboards::indexOf(color)] & forwardMask(color, file, rank);
}

bool isPassedPawn(const Bitboards& bitboards, ChessColor color, Square square)
{
    return enemyPawnsAhead(bitboards, color, square) == 0;
}

bool isCandidatePassedPawn(const Bitboards& bitboards, ChessColor color, Square square)
{
    // Kandydat musi mieć konkretną drogę do przełamania: liczymy wyłącznie
    // piony przeciwnika przed nim oraz własne piony na sąsiednich liniach,
    // które mogą wesprzeć marsz lub wymianę pionową. Sama liczba pionów na
    // trzech kolumnach nie jest wystarczającym warunkiem.
    if (isPassedPawn(bitboards, color, square)) return false;

    const int idx = Bitboards::indexOf(color);
    const int file = fileOf(square);
    const int rank = rankOf(square);
    const int step = color == ChessColor::White ? 1 : -1;
    const Bitboard ownPawns = bitboards.pawns[idx];
    const Bitboard enemyPawns = bitboards.pawns[1 - idx];

    int enemyBlockers = 0;
    int usableHelpers = 0;
    for (int f = std::max(0, file - 1); f <= std::min(7, file + 1); ++f)
    {
        for (int r = rank + step; r >= 0 && r < 8; r += step)
        {
            if (getBit(enemyPawns, static_cast<Square>(r * 8 + f)))
            {
                ++enemyBlockers;
                break;
            }
        }

        if (f == file) continue;
        for (int r = rank - step; r >= 0 && r < 8; r -= step)
        {
            if (getBit(ownPawns, static_cast<Square>(r * 8 + f)))
            {
                ++usableHelpers;
                break;
            }
        }
    }

    return enemyBlockers > 0 && usableHelpers >= enemyBlockers;
}

bool isPawnProtected(const Bitboards& bitboards, ChessColor color, Square square)
{
    const int idx = Bitboards::indexOf(color);
    const int file = fileOf(square);
    const int rank = rankOf(square);
    const int protectRank = rank + ((color == ChessColor::White) ? -1 : 1);

    if (protectRank < 0 || protectRank >= 8) return false;

    for (int f = file - 1; f <= file + 1; f += 2)
    {
        if (f >= 0 && f < 8 &&
            getBit(bitboards.pawns[idx], static_cast<Square>(protectRank * 8 + f)))
        {
            return true;
        }
    }
    return false;
}

bool hasNeighborPawn(const Bitboards& bitboards, ChessColor color, int file, int rank)
{
    const Bitboard ownPawns = bitboards.pawns[Bitboards::indexOf(color)];

    for (int f = file - 1; f <= file + 1; f += 2)
    {
        if (f >= 0 && f < 8)
        {
            for (int dr = -1; dr <= 1; ++dr)
            {
                const int r = rank + dr;
                if (r >= 0 && r < 8 &&
                    getBit(ownPawns, static_cast<Square>(r * 8 + f)))
                {
                    return true;
                }
            }
        }
    }
    return false;
}

bool isPhalanxPawn(const Bitboards& bitboards, ChessColor color, int file, int rank)
{
    const Bitboard ownPawns = bitboards.pawns[Bitboards::indexOf(color)];

    for (int f = file - 1; f <= file + 1; f += 2)
    {
        if (f >= 0 && f < 8 &&
            getBit(ownPawns, static_cast<Square>(rank * 8 + f)))
        {
            return true;
        }
    }
    return false;
}

bool isBackwardPawn(const Bitboards& bitboards, ChessColor color, Square square)
{
    const int idx = Bitboards::indexOf(color);
    const int file = fileOf(square);
    const int rank = rankOf(square);
    const int step = (color == ChessColor::White) ? 1 : -1;

    const Bitboard ownPawns = bitboards.pawns[idx];
    const Bitboard enemyPawns = bitboards.pawns[1 - idx];

    // Brak własnych pionków "wstecz" na liniach bocznych
    for (int f = file - 1; f <= file + 1; f += 2)
    {
        if (f < 0 || f > 7) continue;
        for (int r = rank; r >= 0 && r < 8; r -= step)
        {
            if (getBit(ownPawns, static_cast<Square>(r * 8 + f)))
            {
                return false;
            }
        }
    }

    // Pionek przeciwnika kontroluje pole stopu
    const int stopRank = rank + step;
    if (stopRank >= 0 && stopRank < 8)
    {
        for (int f = file - 1; f <= file + 1; f += 2)
        {
            if (f >= 0 && f < 8 &&
                getBit(enemyPawns, static_cast<Square>(stopRank * 8 + f)))
            {
                return true;
            }
        }
    }

    return false;
}

bool isCentralPawn(Square square)
{
    const int file = fileOf(square);
    const int rank = rankOf(square);
    return (file >= 2 && file <= 5) && (rank >= 2 && rank <= 5);
}

bool isLockedPawn(const Bitboards& bitboards, ChessColor color, Square square)
{
    const int file = fileOf(square);
    const int rank = rankOf(square);
    const int step = (color == ChessColor::White) ? 1 : -1;
    const int frontRank = rank + step;

    if (frontRank >= 0 && frontRank < 8)
    {
        return getBit(bitboards.pawns[1 - Bitboards::indexOf(color)],
                      static_cast<Square>(frontRank * 8 + file));
    }
    return false;
}

bool isPawnLever(const Bitboards& bitboards, ChessColor color, Square square)
{
    const int file = fileOf(square);
    const int rank = rankOf(square);
    const int step = (color == ChessColor::White) ? 1 : -1;
    const int targetRank = rank + step;

    if (targetRank < 0 || targetRank >= 8) return false;

    for (int f = file - 1; f <= file + 1; f += 2)
    {
        if (f >= 0 && f < 8 &&
            getBit(bitboards.pawns[1 - Bitboards::indexOf(color)],
                   static_cast<Square>(targetRank * 8 + f)))
        {
            return true;
        }
    }
    return false;
}

bool isIsolatedPawnOnFile(const Bitboards& bitboards, ChessColor color, int file)
{
    // Izolacja pionków przeciwnika (używane w leverOpportunityScore)
    const int enemyIdx = 1 - Bitboards::indexOf(color);
    const Bitboard enemyPawns = bitboards.pawns[enemyIdx];

    const bool leftEmpty = file == 0 || (enemyPawns & fileMaskBB(file - 1)) == 0;
    const bool rightEmpty = file == 7 || (enemyPawns & fileMaskBB(file + 1)) == 0;

    return leftEmpty && rightEmpty && (enemyPawns & fileMaskBB(file)) != 0;
}

int leverOpportunityScore(const Bitboards& bitboards, ChessColor color, Square square)
{
    const int file = fileOf(square);
    const int rank = rankOf(square);
    const int step = (color == ChessColor::White) ? 1 : -1;
    const int targetRank = rank + step;

    if (targetRank < 0 || targetRank >= 8) return 0;

    const int idx = Bitboards::indexOf(color);
    const Bitboard enemyPawns = bitboards.pawns[1 - idx];

    int score = 0;

    for (int f = file - 1; f <= file + 1; f += 2)
    {
        if (f < 0 || f > 7) continue;

        const Square leverSq = static_cast<Square>(targetRank * 8 + f);

        if (getBit(enemyPawns, leverSq))
        {
            const int enemyProgress = pawnProgress(color, leverSq);
            score += 60 + enemyProgress * 20;

            if (isBackwardPawn(bitboards, color, leverSq))
            {
                score += 80;
            }

            if (isIsolatedPawnOnFile(bitboards, color, f))
            {
                score += 50;
            }
        }
    }

    return score;
}

bool isIsolatedPawn(const int* fileCounts, int file)
{
    const bool leftEmpty = file == 0 || fileCounts[file - 1] == 0;
    const bool rightEmpty = file == 7 || fileCounts[file + 1] == 0;
    return leftEmpty && rightEmpty;
}

int countPawnIslands(const int* fileCounts)
{
    int islands = 0;
    bool inIsland = false;
    for (int f = 0; f < 8; ++f)
    {
        if (fileCounts[f] > 0)
        {
            if (!inIsland)
            {
                islands++;
                inIsland = true;
            }
        }
        else
        {
            inIsland = false;
        }
    }
    return islands;
}

int countPawnMajority(const Bitboards& bitboards, ChessColor color)
{
    const int own = Bitboards::indexOf(color);
    const int enemy = 1 - own;
    int bestMajority = 0;

    for (int firstFile : {0, 4})
    {
        int ownCount = 0;
        int enemyCount = 0;
        for (int file = firstFile; file < firstFile + 4; ++file)
        {
            ownCount += countBits(bitboards.pawns[own] & fileMaskBB(file));
            enemyCount += countBits(bitboards.pawns[enemy] & fileMaskBB(file));
        }
        bestMajority = std::max(bestMajority, ownCount - enemyCount);
    }
    return std::max(0, bestMajority);
}

bool hasConnectedPassedPawn(const Bitboards& bitboards, ChessColor color, Square square)
{
    if (!isPassedPawn(bitboards, color, square)) return false;

    const int file = fileOf(square);
    const int rank = rankOf(square);
    const int own = Bitboards::indexOf(color);
    // Liczymy parę tylko od jej lewej strony, aby nie nagradzać jej dwa razy.
    for (int adjacentFile : {file + 1})
    {
        if (adjacentFile < 0 || adjacentFile > 7) continue;
        for (int adjacentRank = rank - 1; adjacentRank <= rank + 1; ++adjacentRank)
        {
            if (adjacentRank >= 0 && adjacentRank < 8 &&
                getBit(bitboards.pawns[own], static_cast<Square>(adjacentRank * 8 + adjacentFile)) &&
                isPassedPawn(bitboards, color,
                    static_cast<Square>(adjacentRank * 8 + adjacentFile)))
            {
                return true;
            }
        }
    }
    return false;
}

} // namespace

std::pair<int, int> PawnEvaluation::evaluatePair(const Board& /*board*/, const Bitboards& bitboards, ChessColor color)
{
    constexpr int PassedBonusBaseMG = 74;
    constexpr int PassedBonusBaseEG = 355;
    constexpr int CandidatePassedBonusBaseMG = 2;
    constexpr int CandidatePassedBonusBaseEG = 24;
    constexpr int PawnMaterialMG = 693;
    constexpr int PawnMaterialEG = 890;
    constexpr int PassedProgressBonusMG[4] = {148, 7, 159, 750};
    constexpr int PassedProgressBonusEG[4] = {320, 789, 1082, 820};
    constexpr int PawnProgressPerRankMG = 46;
    constexpr int PawnProgressPerRankEG = 51;
    constexpr int CandidatePassedProgressBaseMG = -46;
    constexpr int CandidatePassedProgressBaseEG = -46;
    constexpr int PassedPawnLockedPenaltyMG = -120;
    constexpr int PassedPawnLockedPenaltyEG = -150;
    constexpr int PassedPawnBlockedPenaltyMG = -109;
    constexpr int PassedPawnBlockedPenaltyEG = -241;
    constexpr int ProtectedBonusMG = 119;
    constexpr int ProtectedBonusEG = 70;
    constexpr int ConnectedBonusMG = 41;
    constexpr int ConnectedBonusEG = -9;
    constexpr int LeverOpportunityWeightMG = 16;
    constexpr int LeverOpportunityWeightEG = -2;
    constexpr int PhalanxBonusMG = 106;
    constexpr int PhalanxBonusEG = 19;
    constexpr int IsolatedPenaltyMG = -97;
    constexpr int IsolatedPenaltyEG = 20;
    constexpr int DoubledPenaltyMG = -36;
    constexpr int DoubledPenaltyEG = -247;
    constexpr int TripledPenaltyMG = -259;
    constexpr int TripledPenaltyEG = -206;
    constexpr int BackwardPenaltyMG = -131;
    constexpr int BackwardPenaltyEG = -350;
    constexpr int IslandPenaltyMG = -62;
    constexpr int IslandPenaltyEG = -54;
    constexpr int MajorityBonusMG = -255;
    constexpr int MajorityBonusEG = -430;
    constexpr int LeverBonusMG = 236;
    constexpr int LeverBonusEG = 298;
    constexpr int CentralBonusMG = 87;
    constexpr int CentralBonusEG = -56;
    constexpr int ConnectedPassedBonusMG = 152;
    constexpr int ConnectedPassedBonusEG = 91;
    constexpr int MutualDefenseBonusMG = 36;
    constexpr int MutualDefenseBonusEG = 133;

    const int idx = Bitboards::indexOf(color);
    int mgScore = 0;
    int egScore = 0;
    std::array<int, 8> pawnsOnFile{};
    int connectedPassedCount = 0;

    Bitboard pawns = bitboards.pawns[idx];
    while (pawns)
    {
        const Square square = popLeastSignificantBit(pawns);

        const int file = fileOf(square);
        const int rank = rankOf(square);
        const int progress = pawnProgress(color, square);

        pawnsOnFile[file]++;
        const bool protectedPawn = isPawnProtected(bitboards, color, square);
        const bool passedPawn   = isPassedPawn(bitboards, color, square);

        // Materiał pionka jest stały; zaawansowanie samo w sobie ma tylko
        // niewielką wartość i nie może być doliczane ponownie jako passed pawn.
        mgScore += PawnMaterialMG + progress * PawnProgressPerRankMG;
        egScore += PawnMaterialEG + progress * PawnProgressPerRankEG;

        if (isCentralPawn(square)) { mgScore += CentralBonusMG; egScore += CentralBonusEG; }
        if (protectedPawn) { mgScore += ProtectedBonusMG; egScore += ProtectedBonusEG; }
        // Phalanx i connected opisują w dużej mierze ten sam układ. Premia
        // jest celowo mała, aby nie sumować kilku nazw dla jednego faktu.
        if (isPhalanxPawn(bitboards, color, file, rank)) { mgScore += PhalanxBonusMG / 2; egScore += PhalanxBonusEG / 2; }
        else if (hasNeighborPawn(bitboards, color, file, rank)) { mgScore += ConnectedBonusMG / 2; egScore += ConnectedBonusEG / 2; }

        if (passedPawn)
        {
            const int progressIndex = std::min(progress, 7);
            mgScore += PassedBonusBaseMG;
            egScore += PassedBonusBaseEG;
            if (progressIndex >= 4)
            {
                mgScore += PassedProgressBonusMG[progressIndex - 4];
                egScore += PassedProgressBonusEG[progressIndex - 4];
            }
            // Zablokowany wolny pion jest znacznie mniej praktycznie wart.
            if (isLockedPawn(bitboards, color, square)) { mgScore += PassedPawnLockedPenaltyMG; egScore += PassedPawnLockedPenaltyEG; }
            // A blocker or an unsafe promotion route reduces practical value.
            const int forward = color == ChessColor::White ? 1 : -1;
            const int nextRank = rank + forward;
            if (nextRank >= 0 && nextRank < 8 &&
                getBit(bitboards.allOccupied, static_cast<Square>(nextRank * 8 + file)))
            {
                mgScore += PassedPawnBlockedPenaltyMG;
                egScore += PassedPawnBlockedPenaltyEG;
            }
        }

        if (isCandidatePassedPawn(bitboards, color, square))
        {
            mgScore += CandidatePassedBonusBaseMG + std::max(0, progress - 2) * CandidatePassedProgressBaseMG;
            egScore += CandidatePassedBonusBaseEG + std::max(0, progress - 2) * CandidatePassedProgressBaseEG;
        }

        if (isPawnLever(bitboards, color, square)) { mgScore += LeverBonusMG; egScore += LeverBonusEG; }
        const int leverOpp = leverOpportunityScore(bitboards, color, square);
        if (leverOpp > 0)
        {
            mgScore += leverOpp * LeverOpportunityWeightMG;
            egScore += leverOpp * LeverOpportunityWeightEG;
        }

        if (isBackwardPawn(bitboards, color, square)) { mgScore += BackwardPenaltyMG; egScore += BackwardPenaltyEG; }

        if (hasConnectedPassedPawn(bitboards, color, square))
        {
            ++connectedPassedCount;
        }
    }

    for (int file = 0; file < 8; ++file)
    {
        if (pawnsOnFile[file] > 0 && isIsolatedPawn(pawnsOnFile.data(), file))
        {
            mgScore += IsolatedPenaltyMG * pawnsOnFile[file];
            egScore += IsolatedPenaltyEG * pawnsOnFile[file];
        }

        if (pawnsOnFile[file] > 1)
        {
            mgScore += DoubledPenaltyMG * (pawnsOnFile[file] - 1);
            egScore += DoubledPenaltyEG * (pawnsOnFile[file] - 1);
        }

        if (pawnsOnFile[file] >= 3)
        {
            mgScore += TripledPenaltyMG;
            egScore += TripledPenaltyEG;
        }
    }

    mgScore += connectedPassedCount * (ConnectedPassedBonusMG / 2);
    egScore += connectedPassedCount * (ConnectedPassedBonusEG / 2);
    const int majority = countPawnMajority(bitboards, color);
    if (majority > 0)
    {
        mgScore += MajorityBonusMG * std::min(3, majority);
        egScore += MajorityBonusEG * std::min(3, majority);
    }

    const int islands = countPawnIslands(pawnsOnFile.data());
    if (islands > 1)
    {
        mgScore += (islands - 1) * IslandPenaltyMG;
        egScore += (islands - 1) * IslandPenaltyEG;
    }

    // Ochrona i połączenie są już uwzględnione przy konkretnych pionach;
    // nie doliczamy drugiego bonusu za ten sam fakt strukturalny.
    if (majority > 1) { mgScore += MutualDefenseBonusMG / 2; egScore += MutualDefenseBonusEG / 2; }

    return {mgScore, egScore};
}

std::vector<int16_t> PawnEvaluation::getTexelFeatureTrace(const Board& /*board*/, const Bitboards& bitboards, ChessColor color)
{
    const int idx = Bitboards::indexOf(color);
    std::vector<int16_t> trace;
    trace.reserve(25);

    std::array<int, 8> pawnsOnFile{};
    int connectedPassedCount = 0;
    int passedProgressBonus[4] = {0, 0, 0, 0};
    int candidatePassedProgressSum = 0;
    int leverOpportunitySum = 0;
    int isolatedWeighted = 0;
    int doubledWeighted = 0;

    Bitboard pawns = bitboards.pawns[idx];
    while (pawns)
    {
        const Square square = popLeastSignificantBit(pawns);

        const int file = fileOf(square);

        pawnsOnFile[file]++;
        const bool protectedPawn = isPawnProtected(bitboards, color, square);
        const bool passedPawn   = isPassedPawn(bitboards, color, square);

        trace.push_back(static_cast<int16_t>(1)); // placeholder, will be replaced below
        (void)protectedPawn;
        (void)passedPawn;
    }
    (void)trace;

    // Recompute cleanly: count each term separately
    trace.clear();
    int pawnCount = 0;
    int progressSum = 0;
    int centralCount = 0;
    int protectedCount = 0;
    int phalanxCount = 0;
    int connectedCount = 0;
    int passedCount2 = 0;
    int passedLockedCount = 0;
    int passedBlockedCount = 0;
    int candidatePassedCount = 0;
    int pawnLeverCount = 0;
    int backwardCount = 0;

    pawns = bitboards.pawns[idx];
    while (pawns)
    {
        const Square square = popLeastSignificantBit(pawns);
        const int file = fileOf(square);
        const int rank = rankOf(square);
        const int progress = pawnProgress(color, square);

        const bool protectedPawn = isPawnProtected(bitboards, color, square);
        const bool passedPawn   = isPassedPawn(bitboards, color, square);

        ++pawnCount;
        progressSum += progress;

        if (isCentralPawn(square)) ++centralCount;
        if (protectedPawn) ++protectedCount;
        if (isPhalanxPawn(bitboards, color, file, rank)) ++phalanxCount;
        else if (hasNeighborPawn(bitboards, color, file, rank)) ++connectedCount;

        if (passedPawn)
        {
            ++passedCount2;
            const int progressIndex = std::min(progress, 7);
            if (progressIndex >= 4)
                ++passedProgressBonus[progressIndex - 4];
            if (isLockedPawn(bitboards, color, square)) ++passedLockedCount;
            const int forward = color == ChessColor::White ? 1 : -1;
            const int nextRank = rank + forward;
            if (nextRank >= 0 && nextRank < 8 &&
                getBit(bitboards.allOccupied, static_cast<Square>(nextRank * 8 + file)))
                ++passedBlockedCount;
        }

        if (isCandidatePassedPawn(bitboards, color, square))
        {
            ++candidatePassedCount;
            candidatePassedProgressSum += std::max(0, progress - 2);
        }

        if (isPawnLever(bitboards, color, square)) ++pawnLeverCount;
        leverOpportunitySum += leverOpportunityScore(bitboards, color, square);

        if (isBackwardPawn(bitboards, color, square)) ++backwardCount;

        if (hasConnectedPassedPawn(bitboards, color, square))
            ++connectedPassedCount;
    }

    for (int file = 0; file < 8; ++file)
    {
        if (pawnsOnFile[file] > 0 && isIsolatedPawn(pawnsOnFile.data(), file))
            isolatedWeighted += pawnsOnFile[file];
        if (pawnsOnFile[file] > 1)
            doubledWeighted += pawnsOnFile[file] - 1;
    }

    const int majority = countPawnMajority(bitboards, color);
    const int islands = countPawnIslands(pawnsOnFile.data());

    trace.push_back(static_cast<int16_t>(pawnCount));           // 0: pawn material count
    trace.push_back(static_cast<int16_t>(progressSum));         // 1: pawn progress sum
    trace.push_back(static_cast<int16_t>(centralCount));        // 2: central pawn count
    trace.push_back(static_cast<int16_t>(protectedCount));      // 3: protected pawn count
    trace.push_back(static_cast<int16_t>(phalanxCount));        // 4: phalanx count
    trace.push_back(static_cast<int16_t>(connectedCount));      // 5: connected pawn count
    trace.push_back(static_cast<int16_t>(passedCount2));        // 6: passed pawn count
    trace.push_back(static_cast<int16_t>(passedProgressBonus[0])); // 7: passed progress rank 4
    trace.push_back(static_cast<int16_t>(passedProgressBonus[1])); // 8: passed progress rank 5
    trace.push_back(static_cast<int16_t>(passedProgressBonus[2])); // 9: passed progress rank 6
    trace.push_back(static_cast<int16_t>(passedProgressBonus[3])); // 10: passed progress rank 7
    trace.push_back(static_cast<int16_t>(passedLockedCount));   // 11: passed locked penalty
    trace.push_back(static_cast<int16_t>(passedBlockedCount));  // 12: passed blocked penalty
    trace.push_back(static_cast<int16_t>(candidatePassedCount)); // 13: candidate passed (was 14)
    trace.push_back(static_cast<int16_t>(candidatePassedProgressSum)); // 15: candidate passed progress sum
    trace.push_back(static_cast<int16_t>(pawnLeverCount));      // 16: pawn lever count
    trace.push_back(static_cast<int16_t>(leverOpportunitySum)); // 17: lever opportunity sum
    trace.push_back(static_cast<int16_t>(backwardCount));       // 18: backward pawn count
    trace.push_back(static_cast<int16_t>(connectedPassedCount)); // 19: connected passed count
    trace.push_back(static_cast<int16_t>(isolatedWeighted));    // 20: isolated weighted
    trace.push_back(static_cast<int16_t>(doubledWeighted));     // 21: doubled weighted
    trace.push_back(static_cast<int16_t>(pawnsOnFile[0] >= 3 ? 1 : 0) +
                    (pawnsOnFile[1] >= 3 ? 1 : 0) +
                    (pawnsOnFile[2] >= 3 ? 1 : 0) +
                    (pawnsOnFile[3] >= 3 ? 1 : 0) +
                    (pawnsOnFile[4] >= 3 ? 1 : 0) +
                    (pawnsOnFile[5] >= 3 ? 1 : 0) +
                    (pawnsOnFile[6] >= 3 ? 1 : 0) +
                    (pawnsOnFile[7] >= 3 ? 1 : 0));            // 22: tripled count
    trace.push_back(static_cast<int16_t>(std::min(3, majority))); // 23: majority bonus
    trace.push_back(static_cast<int16_t>(islands > 1 ? islands - 1 : 0)); // 25: island penalty
    trace.push_back(static_cast<int16_t>(majority > 1 ? 1 : 0)); // 26: mutual defense

    return trace;
}

int PawnEvaluation::evaluate(const Board& board, const Bitboards& bitboards, ChessColor color)
{
    const auto [mg, eg] = evaluatePair(board, bitboards, color);
    const int phase = Evaluation::gamePhase(bitboards);
    return (mg * phase + eg * (24 - phase)) / 24;
}
