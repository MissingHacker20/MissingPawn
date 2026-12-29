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

class PawnEvaluation
{
public:
    static int evaluate(const Board &board, const Bitboards &bitboards, ChessColor color);
    static std::pair<int, int> evaluatePair(const Board &board, const Bitboards &bitboards, ChessColor color);

    // Texel feature trace: returns signed int16 coefficients for all pawn terms
    // (white minus black). Order matches the adapter's feature layout.
    static std::vector<int16_t> getTexelFeatureTrace(const Board &board,
                                                     const Bitboards &bitboards,
                                                     ChessColor color);
};
