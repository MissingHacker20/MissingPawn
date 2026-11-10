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

#include "Color.h"
#include "Square.h"
#include "Piece.h"

#include <cstdint>
#include <string>

struct UndoInfo
{
    Piece capturedPiece = Piece::None;
    uint8_t castlingRights = 0;
    Square enPassantSquare = Square::None;
    ChessColor sideToMove = ChessColor::White;
    int halfmoveClock = 0;
    int fullmoveNumber = 0;
    bool wasNullMove = false;
    uint64_t zobristKey = 0;
    int evalScore = 0;
    bool evalValid = false;
};

enum class MoveFlag : std::uint8_t
{
    Quiet,

    Capture,

    DoublePawnPush,

    KingCastle,
    QueenCastle,

    EnPassant,

    PromotionKnight,
    PromotionBishop,
    PromotionRook,
    PromotionQueen,

    PromotionCaptureKnight,
    PromotionCaptureBishop,
    PromotionCaptureRook,
    PromotionCaptureQueen
};

class Move
{
public:

    Square from = Square::None;
    Square to = Square::None;

    Piece piece = Piece::None;

    Piece capturedPiece = Piece::None;

    MoveFlag flag = MoveFlag::Quiet;

    Move() = default;

    Move(
    Square from,
    Square to,
    Piece piece,
    MoveFlag flag,
    Piece capturedPiece = Piece::None)
    :
    from(from),
    to(to),
    piece(piece),
    capturedPiece(capturedPiece),
    flag(flag)
    {
    }

    std::string toUCI() const
    {
        // Wynik to zawsze 4 lub 5 znaków — rezerwa jednorazowo
        // eliminuje jakiekolwiek realokacje.
        std::string text;
        text.reserve(5);

        const int fromIndex = static_cast<int>(from);
        const int toIndex = static_cast<int>(to);

        text += static_cast<char>('a' + (fromIndex % 8));
        text += static_cast<char>('1' + (fromIndex / 8));
        text += static_cast<char>('a' + (toIndex % 8));
        text += static_cast<char>('1' + (toIndex / 8));

        switch (flag)
        {
            case MoveFlag::PromotionKnight:
            case MoveFlag::PromotionCaptureKnight:
                text += 'n';
                break;

            case MoveFlag::PromotionBishop:
            case MoveFlag::PromotionCaptureBishop:
                text += 'b';
                break;

            case MoveFlag::PromotionRook:
            case MoveFlag::PromotionCaptureRook:
                text += 'r';
                break;

            case MoveFlag::PromotionQueen:
            case MoveFlag::PromotionCaptureQueen:
                text += 'q';
                break;

            default:
                break;
        }

        return text;
    }

    bool operator==(const Move& other) const
    {
        return from == other.from &&
               to == other.to &&
               piece == other.piece &&
               capturedPiece == other.capturedPiece &&
               flag == other.flag;
    }
};