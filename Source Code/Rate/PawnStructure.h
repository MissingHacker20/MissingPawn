/*
 * MissingPawn
 * Copyright (C) 2026 Kacper Wieczorek
 *
 * This file is part of MissingPawn.
 *
 * Licensed under the GNU General Public License v3 or later.
 * See LICENSE for details.
 */

#pragma once

#include "Foundation/Bitboards.h"

#include <cstdint>
#include <utility>
#include <vector>

class PawnStructureEvaluation
{
public:
    static int evaluate(const Board& board, const Bitboards& bitboards, ChessColor color);
    static std::pair<int, int> evaluatePair(const Board& board, const Bitboards& bitboards, ChessColor color);

    static int PieceBlocker(const Board& board, const Bitboards& bitboards, ChessColor color);
    static int PieceSpace(const Board& board, const Bitboards& bitboards, ChessColor color);

    static Bitboard getAffectedPawns(const Board& board, const Move& move);

    static std::vector<int16_t> getTexelFeatureTrace(const Board& board,
                                                     const Bitboards& bitboards,
                                                     ChessColor color);
};
