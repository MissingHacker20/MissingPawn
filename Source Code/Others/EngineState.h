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

#include <vector>
#include <atomic>
#include <thread>

#include "Foundation/Board.h"
#include "Foundation/Move.h"
#include "OpeningBooks/PolyglotBook.h"

struct EngineState
{
    struct PlayedMove
    {
        Move move;
        UndoInfo undo;
    };

    struct LastSearchResult
    {
        Move bestMove;
        uint64_t nodes = 0;
        int64_t elapsedMilliseconds = 0;
        int depth = 0;
        int score = 0;
        bool scoreAvailable = false;
        bool available = false;
        bool fromOpeningBook = false;
    };

    static EngineState& instance();

    Board board;
    std::vector<PlayedMove> playedMoves;
    std::vector<PolyglotBookEntry> openingBook;
    bool openingBookEnabled = true;
    bool openingBookLoaded = false;
    int openingBookMaxPly = 0;
    int openingBookPhysicalMaxPly = 0;
    bool debugMode = false;
    LastSearchResult lastSearchResult;
    std::thread searchThread;
    std::atomic<bool> searchActive{false};
    std::atomic<bool> searchStarted{false};
};
