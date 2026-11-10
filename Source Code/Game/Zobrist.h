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

#include <cstdint>

#include "Foundation/Piece.h"
#include "Foundation/Square.h"
#include "Foundation/Color.h"
#include "Foundation/Board.h"

namespace Zobrist
{
// Tablice są zainicjalizowane przed pierwszym użyciem (statyczny
// inicjalizator w Zobrist.cpp), dlatego lekkie odczyty nie muszą
// sprawdzać żadnej flagi przy każdym dostępie.
extern uint64_t zobristPiece[13][64];
extern uint64_t zobristSide[2];
extern uint64_t zobristCastling[16];
extern uint64_t zobristEnPassant[64];

void initializeTables();

inline uint64_t getPieceKey(Piece piece, Square square)
{
    return zobristPiece[static_cast<int>(piece)][static_cast<int>(square)];
}

inline uint64_t getSideKey(ChessColor side)
{
    return zobristSide[static_cast<int>(side)];
}

inline uint64_t getCastlingKey(uint8_t rights)
{
    return zobristCastling[rights];
}

inline uint64_t getEnPassantKey(Square square)
{
    return zobristEnPassant[static_cast<int>(square)];
}

bool isEnPassantValid(const Board& board, Square epSquare);

uint64_t calculateHash(const Board& board);
}
