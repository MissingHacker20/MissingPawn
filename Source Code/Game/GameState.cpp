/*
 * MissingPawn
 * Copyright (C) 2026 Kacper Wieczorek
 *
 * This file is part of MissingPawn.
 *
 * Licensed under the GNU General Public License v3 or later.
 * See LICENSE for details.
 */

#include "Game/GameState.h"

#include "Foundation/Board.h"
#include "Game/GameHistory.h"
#include "Move/MoveGenerator.h"
#include "Move/MoveValidator.h"

GameResult GameState::getResult(const Board& board)
{
    if (board.getHalfmoveClock() >= 100)
    {
        return GameResult::FiftyMoveRule;
    }

    if (GameHistory::hasRepeatedThreeTimes(board.getZobristKey()))
    {
        return GameResult::ThreefoldRepetition;
    }

    const ChessColor side = board.getSideToMove();
    const MoveValidator::CheckInfo checkInfo =
        MoveValidator::computeCheckInfo(board, side);
    MoveList legalMoves;
    MoveGenerator::generateMoves(board, legalMoves, checkInfo);

    if (legalMoves.size() != 0)
    {
        return GameResult::Playing;
    }

    if (!checkInfo.inCheck)
    {
        return GameResult::Stalemate;
    }

    return side == ChessColor::White
        ? GameResult::BlackWin
        : GameResult::WhiteWin;
}
