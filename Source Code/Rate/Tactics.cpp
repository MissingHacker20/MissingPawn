/*
 * MissingPawn
 * Copyright (C) 2026 Kacper Wieczorek
 *
 * This file is part of MissingPawn.
 *
 * Licensed under the GNU General Public License v3 or later.
 * See LICENSE for details.
 */

#include "Rate/Tactics.h"
#include "Move/MoveValidator.h"
#include "Move/AttackTables.h"

namespace
{
    Bitboard forkAttacks(const Board& board, Piece piece, Square square)
    {
        const Bitboard occupancy = board.getAllOccupancy();
        switch (piece)
        {
        case Piece::WhiteKnight:
        case Piece::BlackKnight:
            return AttackTables::knightAttacks(square);
        case Piece::WhiteBishop:
        case Piece::BlackBishop:
            return AttackTables::bishopAttacks(square, occupancy);
        case Piece::WhiteRook:
        case Piece::BlackRook:
            return AttackTables::rookAttacks(square, occupancy);
        case Piece::WhiteQueen:
        case Piece::BlackQueen:
            return AttackTables::queenAttacks(square, occupancy);
        default:
            return 0;
        }
    }

    // Zlicza wiszące figury danego koloru (SEE > 0) oraz atakowane ale bezpieczne figury (SEE <= 0).
    void countPieceThreats(const Board &board, ChessColor color, int &hangingCount, int &attackedCount)
    {
        hangingCount = 0;
        attackedCount = 0;
        const ChessColor enemy = (color == ChessColor::White) ? ChessColor::Black : ChessColor::White;

        for (int index = 0; index < 64; ++index)
        {
            const Square square = static_cast<Square>(index);
            const Piece piece = board.pieceAt(square);
            if (piece == Piece::None || getPieceColor(piece) != color)
                continue;
            if (piece == Piece::WhiteKing || piece == Piece::BlackKing)
                continue;

            if (MoveValidator::isSquareAttacked(board, square, enemy))
            {
                const int seeScore = MoveValidator::see(board, square);
                if (seeScore > 0)
                    ++hangingCount;
                else
                    ++attackedCount;
            }
        }
    }
}

int TacticsEvaluation::evaluate(const Board &board)
{
    // Centralny punkt dla taktyki: istniejÄ…cy SEE/hanging-piece scan pozostaje
    // jedynym kosztownym przejĹ›ciem, wiÄ™c nie dublujemy go w evaluatorze.
    return MoveValidator::evaluateTactics(board);
}

int TacticsEvaluation::countHangingPieces(const Board &board, ChessColor color)
{
    int hanging = 0, attacked = 0;
    countPieceThreats(board, color, hanging, attacked);
    return hanging;
}

int TacticsEvaluation::countAttackedPieces(const Board &board, ChessColor color)
{
    int hanging = 0, attacked = 0;
    countPieceThreats(board, color, hanging, attacked);
    return attacked;
}

int TacticsEvaluation::countForks(const Board &board, ChessColor color)
{
    const ChessColor victim = (color == ChessColor::White) ? ChessColor::Black : ChessColor::White;
    const Bitboard attackers = board.getOccupancy(color);
    int forkCount = 0;

    Bitboard pieces = attackers;
    while (pieces)
    {
        const Square square = popLeastSignificantBit(pieces);
        const Piece attacker = board.pieceAt(square);
        if (attacker == Piece::WhitePawn || attacker == Piece::BlackPawn ||
            attacker == Piece::WhiteKing || attacker == Piece::BlackKing)
        {
            continue;
        }

        Bitboard targets = forkAttacks(board, attacker, square) & board.getOccupancy(victim);
        int targetCount = 0;
        while (targets)
        {
            const Square target = popLeastSignificantBit(targets);
            const Piece victimPiece = board.pieceAt(target);
            if (victimPiece != Piece::WhiteKing && victimPiece != Piece::BlackKing &&
                !MoveValidator::isSquareAttacked(board, target, victim))
            {
                ++targetCount;
            }
        }

        if (targetCount >= 2)
            ++forkCount;
    }
    return forkCount;
}
