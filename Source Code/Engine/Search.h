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
#include "Foundation/Bitboards.h"
#include "Move/MoveList.h"
#include "Engine/TranspositionTable.h"

#include <vector>
#include <functional>

class Search
{
public:
    static constexpr int MaxPly = 128;
    static constexpr int MateScore = 300000;

    struct SearchInfo
    {
        Move bestMove;
        int depth = 0;
        int score = 0;
        bool scoreAvailable = false;
        uint64_t nodes = 0;
        int64_t elapsedMilliseconds = 0;
        std::vector<Move> principalVariation;
        bool finished = false;
        bool fromOpeningBook = false;
    };

    using InfoCallback = std::function<void(const SearchInfo&)>;

    // depth jest liczbą półruchów analizowanych od bieżącej pozycji.
    static Move findBestMove(Board& board, int depth = 4);
    static Move findBestMove(
        Board& board,
        int depth,
        InfoCallback callback,
        std::function<void()> startedCallback = {},
        const std::vector<Move>& rootMoves = {});
    static void setPonder(bool enabled);
    static bool isPondering();

    // PV table - zapamiętuje główną linię wyszukiwania
    static Move pvTable[MaxPly][MaxPly];
    static int pvLength[MaxPly];

    // PV z ostatniej w pełni ukończonej iteracji IDDFS
    static Move completedPvTable[MaxPly][MaxPly];
    static int completedPvLength[MaxPly];

    // Transposition Table
    static void initTranspositionTable(size_t sizeMB = 64);
    static void clearTranspositionTable();

    // Repetition history contains game positions before the current root;
    // repetitionPath starts with the root and tracks the active search line.
    static bool enterNode(uint64_t zobristKey);
    static void exitNode(uint64_t zobristKey);

    static std::vector<uint64_t> repetitionHistory;
    static std::vector<uint64_t> repetitionPath;

private:
    static int negamax(Board& board, int depth, int alpha, int beta, int ply);
    static int terminalScore(
        const Board& board,
        const MoveList& moves,
        int ply);
    static int quiesce(Board& board, int alpha, int beta, int ply);
    static bool shouldStopSearch();

    static bool ponderEnabled;


};
