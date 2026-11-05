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
#include <string>
#include <vector>

#include "Engine/Search.h"
#include "Foundation/Board.h"
#include "Foundation/Move.h"
#include "Others/EngineState.h"

class EngineController
{
public:
    static EngineController& instance();

    Board& board();
    const Board& board() const;

    std::string initialize();
    void newGame();
    void clearMoveHistory();
    bool setFen(const std::string& fen);
    bool playUciMove(const std::string& text, Move* played = nullptr);
    bool undoTurn();
    Move findBestMove(int depth = 4);
    Move findBestMove(int depth, const Search::InfoCallback& callback);
    Move findBestMove(
        int depth,
        int timeLimitMilliseconds,
        const Search::InfoCallback& callback);
    EngineState::LastSearchResult lastSearchResult() const;
    bool startSearch(
        int depth,
        const Search::InfoCallback& callback,
        const std::vector<Move>& rootMoves = {});
    void stopSearch();
    bool isSearchActive() const;
    uint64_t perft(const Board& position, int depth) const;

    bool isOpeningBookEnabled() const;
    void setOpeningBookEnabled(bool enabled);
    int openingBookDepth() const;
    bool setOpeningBookDepth(int fullmoves);
    int openingBookPhysicalDepth() const;
    size_t openingBookEntries() const;

private:
    EngineController() = default;
};
