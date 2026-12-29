/*
 * MissingPawn
 * Copyright (C) 2026 Kacper Wieczorek
 *
 * This file is part of MissingPawn.
 *
 * Licensed under the GNU General Public License v3 or later.
 * See LICENSE for details.
 */

#include "Rate/Bishop.h"
#include "Rate/Evaluation.h"

#include <cstdlib>
#include <algorithm>

#include "Move/AttackTables.h"
#include "Foundation/Bitboard.h"
#include "Foundation/Board.h"

namespace
{
int countBishopMobility(const Bitboards& bitboards, ChessColor color, Square from)
{
    Bitboard attacks = AttackTables::bishopAttacks(from, bitboards.allOccupied);
    attacks &= ~bitboards.occupied[Bitboards::indexOf(color)];
    return countBits(attacks);
}

// Sprawdza czy goniec jest "fianchetto" - na b7/g7/b2/g2 z własnym pionem przed
bool isFianchetto(const Bitboards& bitboards, ChessColor color, int file, int rank)
{
    if (!(file == 1 || file == 6)) return false; // b lub g

    const int expectedRank = (color == ChessColor::White) ? 1 : 6;
    if (rank != expectedRank) return false;

    // Sprawdź czy pion przed gońcem
    const int pawnRank = rank + ((color == ChessColor::White) ? 1 : -1);
    if (pawnRank >= 0 && pawnRank < 8)
    {
        return getBit(bitboards.pawns[Bitboards::indexOf(color)],
                      static_cast<Square>(pawnRank * 8 + file));
    }
    return false;
}

// Sprawdza czy goniec jest "wielkim" (długi diagonale)
bool isLongDiagonalBishop(int file, int rank)
{
    return (file == rank) || (file + rank == 7);
}

bool bishopQueenBattery(const Bitboards& b, ChessColor color, Square bishop)
{
    const int idx = Bitboards::indexOf(color);
    Bitboard queens = b.queens[idx];
    while (queens)
    {
        const Square queen = popLeastSignificantBit(queens);
        const int bf = static_cast<int>(bishop) % 8, br = static_cast<int>(bishop) / 8;
        const int qf = static_cast<int>(queen) % 8, qr = static_cast<int>(queen) / 8;
        if (std::abs(bf - qf) == std::abs(br - qr))
        {
            const int sf = qf > bf ? 1 : -1, sr = qr > br ? 1 : -1;
            bool clear = true;
            for (int f = bf + sf, r = br + sr; f != qf; f += sf, r += sr)
                if (getBit(b.allOccupied, static_cast<Square>(r * 8 + f))) clear = false;
            if (clear) return true;
        }
    }
    return false;
}
}

std::pair<int, int> BishopEvaluation::evaluatePair(const Board& /*board*/, const Bitboards& bitboards, ChessColor color)
{
    constexpr int MaterialMG = 4006;
    constexpr int MaterialEG = 3285;
    constexpr int BishopPairBonusMG = 329;
    constexpr int BishopPairBonusEG = 114;
    constexpr int BishopPairOpenSquareBonusMG = 31;
    constexpr int BishopPairOpenSquareBonusEG = 12;
    constexpr int FianchettoBonusMG = 144;
    constexpr int FianchettoBonusEG = 24;
    constexpr int LongDiagBonusMG = 123;
    constexpr int LongDiagBonusEG = 131;
    constexpr int CenterBonusMG = 198;
    constexpr int CenterBonusEG = 162;
    constexpr int CenterDistanceWeightMG = 2;
    constexpr int CenterDistanceWeightEG = -2;
    constexpr int BishopBatteryBonusMG = 22;
    constexpr int BishopBatteryBonusEG = 144;
    constexpr int BishopMobilityMaxMG = 13;
    constexpr int BishopMobilityMaxEG = 13;
    // Mobility is tuned independently for middlegame and endgame.
    static constexpr int mobilityMG[14] = {-104,-94,-51,-29,62,114,132,160,183,203,216,238,216,249};
    static constexpr int mobilityEG[14] = {-72,-74,-66,-55,-37,79,101,138,146,169,175,198,161,197};

    const int idx = Bitboards::indexOf(color);
    int mgScore = 0;
    int egScore = 0;
    int count = 0;

    Bitboard bishops = bitboards.bishops[idx];
    while (bishops)
    {
        const Square square = popLeastSignificantBit(bishops);

        ++count;
        const int index = static_cast<int>(square);
        const int file = index % 8;
        const int rank = index / 8;

        mgScore += MaterialMG;
        egScore += MaterialEG;

        // Aktywność zależy od faktycznej mobilności, a nie samej geometrii.
        const int mobility = countBishopMobility(bitboards, color, square);
        const int mobilityMGIndex = std::min(mobility, BishopMobilityMaxMG);
        const int mobilityEGIndex = std::min(mobility, BishopMobilityMaxEG);
        mgScore += mobilityMG[mobilityMGIndex];
        egScore += mobilityEG[mobilityEGIndex];

        // Fianchetto
        if (isFianchetto(bitboards, color, file, rank))
        {
            mgScore += FianchettoBonusMG;
            egScore += FianchettoBonusEG;
        }

        // Długa diagonala
        if (isLongDiagonalBishop(file, rank))
        {
            mgScore += LongDiagBonusMG;
            egScore += LongDiagBonusEG;
        }

        // Centrum - delikatny bonus za bliskość centrum
        const double centerDist = std::abs(file - 3.5) + std::abs(rank - 3.5);
        const int centerMG = CenterBonusMG - static_cast<int>(centerDist * CenterDistanceWeightMG);
        const int centerEG = CenterBonusEG - static_cast<int>(centerDist * CenterDistanceWeightEG);
        if (centerMG > 0)
        {
            mgScore += centerMG;
            egScore += centerEG;
        }

        // Fianchetto i długa przekątna są tylko potencjałem; mobility powyżej
        // pokazuje, czy goniec rzeczywiście jest aktywny.
        if (bishopQueenBattery(bitboards, color, square) && mobility >= 5)
        {
            mgScore += BishopBatteryBonusMG;
            egScore += BishopBatteryBonusEG;
        }
    }

    // Para gońców
    if (count >= 2)
    {
        // Para jest silniejsza w otwartej pozycji.
        const int openSquares = 64 - countBits(bitboards.allOccupied);
        const int pairMG = BishopPairBonusMG + std::min(120, openSquares * BishopPairOpenSquareBonusMG);
        const int pairEG = BishopPairBonusEG + std::min(160, openSquares * BishopPairOpenSquareBonusEG);
        mgScore += pairMG;
        egScore += pairEG;
    }

    return {mgScore, egScore};
}

std::vector<int16_t> BishopEvaluation::getTexelFeatureTrace(const Board& /*board*/, const Bitboards& bitboards, ChessColor color)
{
    const int idx = Bitboards::indexOf(color);
    std::vector<int16_t> trace;
    trace.reserve(8);

    int bishopCount = 0;
    int mobilitySum = 0;
    int fianchettoCount = 0;
    int longDiagCount = 0;
    int centerDistSum = 0;
    int batteryCount = 0;

    Bitboard bishops = bitboards.bishops[idx];
    while (bishops)
    {
        const Square square = popLeastSignificantBit(bishops);
        const int index = static_cast<int>(square);
        const int file = index % 8;
        const int rank = index / 8;

        ++bishopCount;

        const int mobility = countBishopMobility(bitboards, color, square);
        mobilitySum += mobility;

        if (isFianchetto(bitboards, color, file, rank)) ++fianchettoCount;
        if (isLongDiagonalBishop(file, rank)) ++longDiagCount;

        const double centerDist = std::abs(file - 3.5) + std::abs(rank - 3.5);
        centerDistSum += static_cast<int>(centerDist * 10);

        if (bishopQueenBattery(bitboards, color, square) && mobility >= 5) ++batteryCount;
    }

    const int hasPair = bishopCount >= 2 ? 1 : 0;
    const int openSquares = 64 - countBits(bitboards.allOccupied);
    const int pairOpenSquares = hasPair ? std::min(120, openSquares) : 0;

    trace.push_back(static_cast<int16_t>(bishopCount));
    trace.push_back(static_cast<int16_t>(mobilitySum));
    trace.push_back(static_cast<int16_t>(fianchettoCount));
    trace.push_back(static_cast<int16_t>(longDiagCount));
    trace.push_back(static_cast<int16_t>(centerDistSum));
    trace.push_back(static_cast<int16_t>(hasPair));
    trace.push_back(static_cast<int16_t>(pairOpenSquares));
    trace.push_back(static_cast<int16_t>(batteryCount));

    return trace;
}

int BishopEvaluation::evaluate(const Board& board, const Bitboards& bitboards, ChessColor color)
{
    const auto [mg, eg] = evaluatePair(board, bitboards, color);
    const int phase = Evaluation::gamePhase(bitboards);
    return (mg * phase + eg * (24 - phase)) / 24;
}
