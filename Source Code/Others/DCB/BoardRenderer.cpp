/*
 * MissingPawn
 * Copyright (C) 2026 Kacper Wieczorek
 *
 * This file is part of MissingPawn.
 *
 * Licensed under the GNU General Public License v3 or later.
 * See LICENSE for details.
 */

#include "Others/DCB/BoardRenderer.h"

#include <sstream>

#include "Foundation/Board.h"
#include "Foundation/Piece.h"

namespace
{
char pieceCharacter(Piece piece)
{
    char result = '.';
    switch (piece)
    {
    case Piece::WhitePawn: result = 'P'; break;
    case Piece::WhiteKnight: result = 'N'; break;
    case Piece::WhiteBishop: result = 'B'; break;
    case Piece::WhiteRook: result = 'R'; break;
    case Piece::WhiteQueen: result = 'Q'; break;
    case Piece::WhiteKing: result = 'K'; break;
    case Piece::BlackPawn: result = 'p'; break;
    case Piece::BlackKnight: result = 'n'; break;
    case Piece::BlackBishop: result = 'b'; break;
    case Piece::BlackRook: result = 'r'; break;
    case Piece::BlackQueen: result = 'q'; break;
    case Piece::BlackKing: result = 'k'; break;
    default: break;
    }
    return result;
}
}

BoardFrame BoardRenderer::makeFrame(const Board& board)
{
    BoardFrame frame{};
    for (int rank = 7; rank >= 0; --rank)
        for (int file = 0; file < 8; ++file)
            frame[7 - rank][file] = pieceCharacter(
                board.pieceAt(static_cast<Square>(rank * 8 + file)));
    return frame;
}

std::string BoardRenderer::render(const BoardFrame& frame)
{
    std::ostringstream output;
    output << "  +-----------------+\n";
    for (int row = 0; row < 8; ++row)
    {
        output << 8 - row << " |";
        for (int file = 0; file < 8; ++file)
            output << ' ' << frame[row][file];
        output << " |\n";
    }
    output << "  +-----------------+\n"
           << "    a b c d e f g h\n";
    return output.str();
}
