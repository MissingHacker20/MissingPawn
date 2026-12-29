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

#include <vector>

class Evaluation
{
public:
    // Dodatni wynik oznacza przewagę białych, ujemny — czarnych.
    static int evaluate(const Board& board);

    // Wariant z gotowym zestawem Bitboards (bez ponownego liczenia).
    static int evaluate(const Board& board, const Bitboards& bitboards);

    // Wspólna faza taperowania: 24 = pełny middlegame, 0 = pełny endgame.
    static int gamePhase(const Bitboards& bitboards);

    // Exact feature-trace hook used by Texel integration and parity tests.
    // It decomposes the current evaluator without changing active parameters.
    static bool getTexelTrace(const Board& board, int& scoreWithoutTactics,
                              int& tacticalScore, int& phase);

    // Texel feature trace: returns one signed int16 coefficient per tunable
    // evaluation term (white minus black). The tuner learns one MG and one EG
    // weight per coefficient. Order matches get_initial_parameters() in the adapter.
    static std::vector<int16_t> getTexelFeatureTrace(const Board& board,
                                                     const Bitboards& bitboards);
    static int getTexelFeatureCount();
};
