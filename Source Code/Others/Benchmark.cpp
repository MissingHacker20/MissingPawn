/*
 * MissingPawn
 * Copyright (C) 2026 Kacper Wieczorek
 *
 * This file is part of MissingPawn.
 *
 * Licensed under the GNU General Public License v3 or later.
 * See LICENSE for details.
 */

#include "Benchmark.h"

#include "Foundation/Board.h"
#include "Foundation/Move.h"
#include "Game/Fen.h"
#include "Game/Zobrist.h"
#include "Move/AttackTables.h"
#include "Move/MoveGenerator.h"
#include "Move/MoveParser.h"
#include "Move/MoveList.h"
#include "Move/MoveValidator.h"
#include "Others/EngineController.h"

namespace
{
    // Pozycje testowe wraz z referencyjnymi wartościami perft
    // (wymiary znane z literatury silników szachowych).
    struct PerftCase
    {
        const char *fen;
        int depth;
        unsigned long long expected;
    };

    const PerftCase perftCases[] =
        {
            // Pozycja startowa
            {
                "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/"
                "RNBQKBNR w KQkq - 0 1",
                4, 197281},

            // Kiwipete - roszady, bicia, szpile
            {
                "r3k2r/p1ppqpb1/bn2pnp1/3PN3/"
                "1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
                2, 2039},

            // Pozycja z en passant
            {
                "8/2p5/3p4/KP5r/1R3p1k/8/"
                "4P1P1/8 w - - 0 1",
                3, 2812},

            // Pozycja z promocjami
            {
                "r3k2r/Pppp1ppp/1b3nbN/nP6/"
                "BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1",
                3, 9467},
    };

    bool perftCase(const PerftCase &testCase)
    {
        Board board;
        if (!Fen::load(board, testCase.fen))
        {
            return false;
        }

        return EngineController::instance().perft(board, testCase.depth) ==
               testCase.expected;
    }

    // Po makeMove/undoMove inkrementalny hash Zobrista musi być równy
    // hashowi przeliczonemu od zera, a undoMove ma przywrócić hash wyjściowy.
    bool incrementalHashConsistent(const Board &position)
    {
        MoveList moves;
        MoveGenerator::generateMoves(
            position, moves, MoveValidator::CheckInfo{});

        Board board = position;

        for (int i = 0; i < moves.size(); ++i)
        {
            UndoInfo undo;
            board.makeMove(moves[i], undo);

            const bool ok =
                board.getZobristKey() == Zobrist::calculateHash(board);

            board.undoMove(moves[i], undo);

            if (!ok || board.getZobristKey() != undo.zobristKey)
            {
                return false;
            }
        }

        return true;
    }

    bool moveSerializationWorks()
    {
        // Promocja: parsowanie i serializacja muszą się zgadzać
        Board board;
        if (!Fen::load(board, "4k3/P7/8/8/8/8/p3K3/8 w - - 0 1"))
        {
            return false;
        }

        Move promotion;
        if (!MoveParser::parseMove(board, "a7a8q", promotion) ||
            promotion.toUCI() != "a7a8q")
        {
            return false;
        }

        Board start;
        start.setStartPosition();

        Move quiet;
        return MoveParser::parseMove(start, "e2e4", quiet) &&
               quiet.toUCI() == "e2e4";
    }
}

namespace Benchmark
{
    bool runSelfCheck()
    {
        AttackTables::initAttackTables();
        Zobrist::initializeTables();

        for (const PerftCase &testCase : perftCases)
        {
            if (!perftCase(testCase))
            {
                return false;
            }
        }

        Board start;
        start.setStartPosition();
        if (!incrementalHashConsistent(start))
        {
            return false;
        }

        Board kiwipete;
        if (!Fen::load(kiwipete,
                       "r3k2r/p1ppqpb1/bn2pnp1/3PN3/"
                       "1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1") ||
            !incrementalHashConsistent(kiwipete))
        {
            return false;
        }

        if (!moveSerializationWorks())
        {
            return false;
        }

        return true;
    }
}
