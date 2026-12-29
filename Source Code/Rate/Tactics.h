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
#include "Foundation/Board.h"

class TacticsEvaluation
{
public:
    // Wynik netto w milipionach (biały - czarny).
    static int evaluate(const Board &board);

    // Liczba wiszących figur dla danego koloru (SEE > 0).
    static int countHangingPieces(const Board &board, ChessColor color);

    // Liczba atakowanych ale bezpiecznych figur dla danego koloru (SEE <= 0).
    static int countAttackedPieces(const Board &board, ChessColor color);

    // Liczba widełek dla danego koloru.
    static int countForks(const Board &board, ChessColor color);
};
