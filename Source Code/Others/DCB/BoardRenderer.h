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

#include <array>
#include <string>

class Board;
using BoardFrame = std::array<std::array<char, 8>, 8>;

class BoardRenderer
{
public:
    static BoardFrame makeFrame(const Board& board);
    static std::string render(const BoardFrame& frame);
};
