/*
 * MissingPawn
 * Copyright (C) 2026 Kacper Wieczorek
 *
 * This file is part of MissingPawn.
 *
 * Licensed under the GNU General Public License v3 or later.
 * See LICENSE for details.
 */

#include "Others/EngineController.h"

#include <algorithm>
#include <chrono>
#include <stdexcept>
#include <thread>

#include "Engine/Search.h"
#include "Engine/HistoryHeuristic.h"
#include "Engine/KillerMoves.h"
#include "Game/Fen.h"
#include "Game/GameHistory.h"
#include "Move/MoveGenerator.h"
#include "Move/MoveList.h"
#include "Move/MoveParser.h"
#include "Move/MoveValidator.h"
#include "OpeningBooks/OpeningBooks.h"
#include "Others/EngineState.h"
#include "Others/TimeManager.h"
#include "Others/UCI/UCIOptions.h"

#ifdef _WIN32
#include <windows.h>
#endif

namespace
{
uint64_t perftRecursive(Board& board, int depth)
{
    if (depth == 0)
        return 1;

    MoveList moves;
    MoveGenerator::generateMoves(board, moves, MoveValidator::CheckInfo{});
    uint64_t nodes = 0;
    for (int i = 0; i < moves.size(); ++i)
    {
        UndoInfo undo;
        board.makeMove(moves[i], undo);
        nodes += perftRecursive(board, depth - 1);
        board.undoMove(moves[i], undo);
    }
    return nodes;
}

bool loadEmbeddedOpeningBook(std::vector<PolyglotBookEntry>& book)
{
#ifdef _WIN32
    HMODULE module = GetModuleHandleW(nullptr);
    HRSRC resource = FindResourceW(
        module, MAKEINTRESOURCEW(101), MAKEINTRESOURCEW(10));
    if (!resource)
        return false;

    HGLOBAL loadedResource = LoadResource(module, resource);
    const void* data = loadedResource ? LockResource(loadedResource) : nullptr;
    const DWORD size = SizeofResource(module, resource);
    return data && PolyglotBook::load(
        static_cast<const unsigned char*>(data), size, book);
#else
    (void)book;
    return false;
#endif
}
}

EngineState& EngineState::instance()
{
    static EngineState state;
    return state;
}

EngineController& EngineController::instance()
{
    static EngineController controller;
    return controller;
}

Board& EngineController::board()
{
    return EngineState::instance().board;
}

const Board& EngineController::board() const
{
    return EngineState::instance().board;
}

std::string EngineController::initialize()
{
    EngineState& state = EngineState::instance();
    UCIOptions::initialize();
    std::string error;
    if (!state.openingBookLoaded)
    {
        if (!loadEmbeddedOpeningBook(state.openingBook) &&
            !loadOpeningBook("Source Code/OpeningBooks/DCbook_large.bin", state.openingBook) &&
            !loadOpeningBook("OpeningBooks/DCbook_large.bin", state.openingBook))
        {
            state.openingBook.clear();
            error = "Could not load opening book DCbook_large.bin.";
        }
        state.openingBookPhysicalMaxPly = getOpeningBookMaxFullmove(state.openingBook);
        state.openingBookMaxPly = state.openingBookPhysicalMaxPly;
        state.openingBookLoaded = true;
    }

    if (GameHistory::getPositions().empty())
        GameHistory::pushPosition(state.board.getZobristKey());
    return error;
}

void EngineController::newGame()
{
    EngineState& state = EngineState::instance();
    state.board.setStartPosition();
    state.playedMoves.clear();
    state.lastSearchResult = {};
    KillerMoves::clear();
    HistoryHeuristic::clear();
    GameHistory::clear();
    GameHistory::pushPosition(state.board.getZobristKey());
}

void EngineController::clearMoveHistory()
{
    EngineState::instance().playedMoves.clear();
}

bool EngineController::setFen(const std::string& fen)
{
    EngineState& state = EngineState::instance();
    Board candidate = state.board;
    if (!Fen::load(candidate, fen))
        return false;

    state.board = candidate;
    state.playedMoves.clear();
    state.lastSearchResult = {};
    GameHistory::clear();
    GameHistory::pushPosition(state.board.getZobristKey());
    return true;
}

bool EngineController::playUciMove(const std::string& text, Move* played)
{
    EngineState& state = EngineState::instance();
    Move move;
    if (!MoveParser::parseMove(state.board, text, move) ||
        !MoveValidator::isMoveLegal(state.board, move))
        return false;

    EngineState::PlayedMove entry;
    entry.move = move;
    state.board.makeMove(move, entry.undo);
    state.playedMoves.push_back(entry);
    GameHistory::pushPosition(state.board.getZobristKey());
    if (played)
        *played = move;
    return true;
}

bool EngineController::undoTurn()
{
    EngineState& state = EngineState::instance();
    if (state.playedMoves.empty())
        return false;

    const size_t count = std::min<size_t>(2, state.playedMoves.size());
    for (size_t i = 0; i < count; ++i)
    {
        const EngineState::PlayedMove& entry = state.playedMoves.back();
        state.board.undoMove(entry.move, entry.undo);
        state.playedMoves.pop_back();
        GameHistory::popPosition();
    }
    return true;
}

Move EngineController::findBestMove(int depth)
{
    static const Search::InfoCallback noOutput = [](const Search::SearchInfo&) {};
    return findBestMove(depth, noOutput);
}

Move EngineController::findBestMove(
    int depth,
    const Search::InfoCallback& callback)
{
    return findBestMove(depth, 0, callback);
}

Move EngineController::findBestMove(
    int depth,
    int timeLimitMilliseconds,
    const Search::InfoCallback& callback)
{
    EngineState& state = EngineState::instance();
    const Search::InfoCallback report = callback
        ? callback
        : Search::InfoCallback([](const Search::SearchInfo&) {});
    if (depth < 1)
        depth = 1;

    if (state.openingBookEnabled &&
        state.openingBookMaxPly > 0 &&
        state.board.getFullmoveNumber() - 1 < state.openingBookMaxPly)
    {
        const Move bookMove = getOpeningBookMove(
            state.openingBook, state.board, state.openingBookMaxPly);
        if (bookMove.from != Square::None)
        {
            Search::SearchInfo info;
            info.bestMove = bookMove;
            info.finished = true;
            info.fromOpeningBook = true;
            state.lastSearchResult = {
                bookMove, 0, 0, 0, 0, false, true, true};
            report(info);
            return bookMove;
        }
    }

    TimeManager::reset();
    TimeManager::setDepth(depth);
    if (timeLimitMilliseconds > 0)
        TimeManager::setTimeLimit(timeLimitMilliseconds);
    TimeManager::start();
    const auto start = std::chrono::steady_clock::now();
    const Move move = Search::findBestMove(state.board, depth,
        [&](const Search::SearchInfo& info)
        {
            if (info.finished)
            {
                state.lastSearchResult = {
                    info.bestMove, info.nodes, info.elapsedMilliseconds,
                    info.depth, info.score, info.scoreAvailable, true,
                    info.fromOpeningBook};
            }
            report(info);
        });
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - start).count();
    state.lastSearchResult.elapsedMilliseconds = elapsed;
    return move;
}

EngineState::LastSearchResult EngineController::lastSearchResult() const
{
    return EngineState::instance().lastSearchResult;
}

bool EngineController::startSearch(
    int depth,
    const Search::InfoCallback& callback,
    const std::vector<Move>& rootMoves)
{
    EngineState& state = EngineState::instance();
    if (state.searchActive.load(std::memory_order_acquire))
        return false;
    if (state.searchThread.joinable())
        state.searchThread.join();

    state.searchActive = true;
    state.searchStarted = false;
    state.lastSearchResult = {};
    const Search::InfoCallback report = callback
        ? callback
        : Search::InfoCallback([](const Search::SearchInfo&) {});
    state.searchThread = std::thread([&state, depth, report, rootMoves]()
    {
        Search::findBestMove(state.board, depth,
            [&state, &report](const Search::SearchInfo& info)
            {
                if (info.finished)
                {
                    state.lastSearchResult = {
                        info.bestMove, info.nodes, info.elapsedMilliseconds,
                        info.depth, info.score, info.scoreAvailable, true,
                        info.fromOpeningBook};
                }
                report(info);
            },
            [&state]()
            {
                state.searchStarted.store(true, std::memory_order_release);
            },
            rootMoves);
        state.searchActive.store(false, std::memory_order_release);
    });

    while (!state.searchStarted.load(std::memory_order_acquire))
        std::this_thread::sleep_for(std::chrono::microseconds(100));
    return true;
}

void EngineController::stopSearch()
{
    EngineState& state = EngineState::instance();
    if (state.searchThread.joinable())
    {
        TimeManager::stop();
        state.searchThread.join();
    }
    state.searchActive = false;
}

bool EngineController::isSearchActive() const
{
    return EngineState::instance().searchActive.load(std::memory_order_acquire);
}

uint64_t EngineController::perft(const Board& position, int depth) const
{
    if (depth < 0)
        return 0;
    Board copy = position;
    return perftRecursive(copy, depth);
}

bool EngineController::isOpeningBookEnabled() const
{
    return EngineState::instance().openingBookEnabled;
}

void EngineController::setOpeningBookEnabled(bool enabled)
{
    EngineState::instance().openingBookEnabled = enabled;
    std::string error;
    if (!UCIOptions::setOption("BookMoves", enabled ? "true" : "false", error))
        throw std::logic_error(error);
}

int EngineController::openingBookDepth() const
{
    return EngineState::instance().openingBookMaxPly;
}

bool EngineController::setOpeningBookDepth(int fullmoves)
{
    if (fullmoves < 0)
        return false;

    EngineState& state = EngineState::instance();
    state.openingBookMaxPly = fullmoves == 0
        ? state.openingBookPhysicalMaxPly
        : std::min(fullmoves, state.openingBookPhysicalMaxPly);
    return true;
}

int EngineController::openingBookPhysicalDepth() const
{
    return EngineState::instance().openingBookPhysicalMaxPly;
}

size_t EngineController::openingBookEntries() const
{
    return EngineState::instance().openingBook.size();
}
