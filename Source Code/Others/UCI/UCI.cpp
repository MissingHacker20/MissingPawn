/*
 * MissingPawn
 * Copyright (C) 2026 Kacper Wieczorek
 *
 * This file is part of MissingPawn.
 *
 * Licensed under the GNU General Public License v3 or later.
 * See LICENSE for details.
 */

#include "Others/UCI/UCI.h"
#include "Others/EngineController.h"
#include "Others/EngineState.h"
#include "Others/TimeManager.h"
#include "Others/UCI/UCIOptions.h"
#include "Engine/Search.h"
#include "Others/UCI/UCIParser.h"
#include "Others/UCI/UCIPositionParser.h"
#include "Others/UCI/UCIOptionParser.h"
#include "Others/UCI/UCIInfoPrinter.h"
#include "OpeningBooks/OpeningBooks.h"
#include "Move/MoveParser.h"
#include "Move/MoveGenerator.h"
#include "Move/MoveList.h"
#include "Move/MoveValidator.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace
{
Board& board = EngineState::instance().board;
bool& debugMode = EngineState::instance().debugMode;
std::vector<PolyglotBookEntry>& g_openingBook = EngineState::instance().openingBook;
bool& g_openingBookEnabled = EngineState::instance().openingBookEnabled;
int& g_openingBookMaxPly = EngineState::instance().openingBookMaxPly;

std::string formatSearchScore(int score)
{
    const int mateThreshold = Search::MateScore - Search::MaxPly * 10;
    if (score >= mateThreshold)
    {
        const int matePlies = (Search::MateScore - score + 9) / 10;
        return UCIInfoPrinter::scoreMateValue((matePlies + 1) / 2);
    }
    if (score <= -mateThreshold)
    {
        const int matePlies = (Search::MateScore + score + 9) / 10;
        return UCIInfoPrinter::scoreMateValue(-((matePlies + 1) / 2));
    }
    return "score cp " + std::to_string(score / 10);
}
}

bool UCI::executeCommand(
    const std::string &command)
{
    auto tokens = tokenize(command);

    if (tokens.empty())
    {
        return true;
    }

    std::string commandName = tokens[0];
    std::transform(commandName.begin(), commandName.end(), commandName.begin(),
                   [](unsigned char c)
                   { return static_cast<char>(std::tolower(c)); });

    // Podczas trwającego searchu ignorujemy komendy, które modyfikują
    // planszę / tablice (wyścigi danych z wątkiem przeszukującym).
    // "go" jest ignorowane, by nie uruchamiać drugiego wątku searchu.
    if (EngineController::instance().isSearchActive() &&
        (commandName == "position" ||
         commandName == "setoption" ||
         commandName == "ucinewgame" ||
         commandName == "go"))
    {
        std::cout << "info string Ignoring commands during the search." << std::endl;
        return true;
    }

    if (commandName == "uci")
    {
        commandUCI();
        return true;
    }

    if (commandName == "isready")
    {
        commandIsReady();
        return true;
    }

    if (commandName == "quit")
    {
        commandQuit();
        return false;
    }

    if (commandName == "position")
    {
        std::string errorMessage;
        if (UCIPositionParser::parse(board, tokens, errorMessage))
        {
            EngineController::instance().clearMoveHistory();
            std::cout << "info string Position updated." << std::endl;
        }
        else
            std::cout << "info string position error: " << errorMessage << std::endl;
        return true;
    }

    if (commandName == "go")
    {
        commandGo(tokens);
        return true;
    }

    if (commandName == "stop")
    {
        commandStop();
        return true;
    }

    if (commandName == "ucinewgame")
    {
        commandUCINewGame();
        return true;
    }

    if (commandName == "setoption")
    {
        if (tokens.size() < 2)
        {
            std::cout << "info string Missing option name." << std::endl;
        }
        else
        {
            std::string errorMessage;
            if (!UCIOptionParser::parse(tokens, errorMessage))
            {
                std::cout << "info string setoption error: " << errorMessage << std::endl;
                return true;
            }
            if (std::find(tokens.begin(), tokens.end(), "BookMoves") != tokens.end())
                g_openingBookEnabled = UCIOptions::getBoolOption("BookMoves");
            if (std::find(tokens.begin(), tokens.end(), "Hash") != tokens.end())
                Search::initTranspositionTable(static_cast<size_t>(UCIOptions::getIntOption("Hash")));
            std::cout << "info string Option processed." << std::endl;
        }
        return true;
    }

    if (commandName == "debug")
    {
        commandDebug(tokens);
        return true;
    }

    if (commandName == "ponderhit")
    {
        commandPonderHit();
        return true;
    }

    if (commandName == "register")
    {
        commandRegister(tokens);
        return true;
    }

    std::cout << "info string Unknown command: " << tokens[0] << std::endl;
    return true;
}

void UCI::run()
{
    const std::string initializationError = EngineController::instance().initialize();
    if (!initializationError.empty())
        std::cerr << "info string " << initializationError << std::endl;

    std::string command;

    while (std::getline(
        std::cin,
        command))
    {
        if (!executeCommand(command))
        {
            break;
        }
    }

    // EOF ends the UCI session. Always request cancellation before joining:
    // the worker may not yet have counted its first node (or may be waiting
    // on a finite depth/time limit), and joining it without cancellation can
    // make EOF hang indefinitely for "go infinite".
    EngineController::instance().stopSearch();
}

void UCI::commandUCI()
{
    std::cout << "id name MissingPawn v4" << std::endl;
    std::cout << "id author Kacper Wieczorek" << std::endl;
    std::cout << "option name Hash type spin default 64 min 1 max 4096" << std::endl;
    std::cout << "option name Ponder type check default false" << std::endl;
    std::cout << "option name BookMoves type check default true" << std::endl;
    std::cout << "uciok" << std::endl;
}

void UCI::commandIsReady()
{
    std::cout << "readyok" << std::endl;
}

void UCI::commandQuit()
{
    // UCI wymaga natychmiastowego zakończenia wyszukiwania przed wyjściem.
    // Jest to szczególnie ważne dla "go infinite", gdzie nie ma limitu czasu.
    EngineController::instance().stopSearch();
}

void UCI::commandGo(
    const std::vector<std::string> &tokens)
{
    std::string parseError;
    GoParameters params = UCIParser::parseGo(tokens, parseError);
    if (!parseError.empty())
    {
        std::cout << "info string go error: " << parseError << std::endl;
        return;
    }

    std::vector<Move> searchMoves;
    if (!params.searchMoves.empty())
    {
        MoveList legalMoves;
        MoveGenerator::generateMoves(board, legalMoves, MoveValidator::CheckInfo{});
        for (const std::string& uciMove : params.searchMoves)
        {
            Move move;
            if (!MoveParser::parseMove(board, uciMove, move) ||
                !MoveValidator::isMoveLegal(board, move) ||
                std::find(legalMoves.begin(), legalMoves.end(), move) == legalMoves.end())
            {
                std::cout << "info string go error: illegal searchmoves move '"
                          << uciMove << "'." << std::endl;
                return;
            }
            if (std::find(searchMoves.begin(), searchMoves.end(), move) ==
                searchMoves.end())
                searchMoves.push_back(move);
        }
    }

    // Sprawdź książkę otwarć

    if (g_openingBookEnabled && g_openingBookMaxPly > 0 &&
        (board.getFullmoveNumber() - 1) < g_openingBookMaxPly)
    {
        Move bookMove = getOpeningBookMove(g_openingBook, board, g_openingBookMaxPly);
        const bool bookMoveAllowed = searchMoves.empty() ||
            std::find(searchMoves.begin(), searchMoves.end(), bookMove) !=
                searchMoves.end();
        if (bookMove.from != Square::None && bookMoveAllowed)
        {
            std::cout << "info string Bookmove "
                      << bookMove.toUCI() << " at search depth 0." << std::endl;
            std::cout << "bestmove " << bookMove.toUCI() << std::endl;
            return;
        }
    }

    TimeManager::reset();

    TimeManager::start();

    if (params.depth > 0)
    {
        TimeManager::setDepth(params.depth);
    }

    if (params.hasMoveTime)
    {
        TimeManager::setMoveTime(
            params.moveTime);
    }

    if (params.infinite)
    {
        TimeManager::setInfinite(true);
    }

    TimeManager::setWhiteTime(
        params.whiteTime);

    TimeManager::setBlackTime(
        params.blackTime);

    TimeManager::setWhiteIncrement(
        params.whiteIncrement);

    TimeManager::setBlackIncrement(
        params.blackIncrement);

    TimeManager::setMovesToGo(
        params.movesToGo);

    TimeManager::setNodeLimit(
        params.nodeLimit);

    TimeManager::setMateSearch(
        params.mateDepth);

    TimeManager::setPonder(
        params.ponder);

    Search::setPonder(
        params.ponder);

    // WAŻNE: limit czasu (z wtime/btime) ustawiamy TYLKO wtedy, gdy nie
    // podano jawnej głębokości (depth). W przeciwnym razie "go depth N"
    // zostało by przerwane po upływie czasu, zanim osiągnie żądaną głębokość
    // (stąd "kulawa" głębokość — raz 6, raz 5, raz 8...).
    // "movetime" jest twardym limitem i jest obsługiwany osobno w
    // TimeManager::shouldStop() (moveTime >= 0), więc działa zawsze.
    if (!params.infinite && params.depth == 0 && !TimeManager::hasTimeControl())
    {
        ChessColor side = board.getSideToMove();
        TimeManager::setTimeLimit(
            TimeManager::calculateTimeLimit(side));
    }

    //--------------------------------------------------
    // Automatyczna głębokość jeśli nie podano
    //--------------------------------------------------

    int depth;

    if (params.depth > 0)
    {
        depth = params.depth;
    }
    else if (params.infinite)
    {
        depth = 64;
    }
    else if (TimeManager::hasTimeControl())
    {
        // Przeszukuj jak najgłębsze - TimeManager::shouldStop() przerwie wyszukiwanie
        // gdy upłynie czas. Ustawiamy maksymalną głębokość.
        depth = 64;

        // Ustaw limit czasu jako twardy limit (bezpiecznik)
        ChessColor side = board.getSideToMove();
        TimeManager::setTimeLimit(
            TimeManager::calculateTimeLimit(side));
    }
    else
    {
        // Bez kontroli czasu — oblicz głębokość na podstawie czasu
        ChessColor side = board.getSideToMove();
        depth = TimeManager::calculateDepthFromTime(board, side);
    }

    // Wyszukiwanie mata (go mate N)

    if (params.mateDepth > 0)
    {
        // Aby znaleźć mata w N ruchach, musimy przeszukać co najmniej
        // 2N-1 półruchów (N ruchów strony szukającej mata).
        depth = std::max(depth, params.mateDepth * 2);
    }

    if (UCI::isDebugMode())
    {
        std::cout << "info string go depth=" << depth
                  << " movetime=" << params.moveTime
                  << " nodes=" << params.nodeLimit
                  << " mate=" << params.mateDepth
                  << " infinite=" << (params.infinite ? "true" : "false")
                  << std::endl;
    }

    // Keep protocol formatting in the UCI adapter while search runs.
    
    EngineController::instance().startSearch(depth,
        [](const Search::SearchInfo& info)
        {
            if (info.finished)
            {
                if (info.depth == 0 || info.nodes == 0)
                {
                    std::cout << "info depth " << info.depth;
                    if (info.scoreAvailable)
                        std::cout << ' ' << formatSearchScore(info.score);
                    std::cout << " nodes " << info.nodes
                              << " time " << info.elapsedMilliseconds;
                    if (!info.principalVariation.empty())
                    {
                        std::cout << " pv";
                        for (const Move& move : info.principalVariation)
                            std::cout << ' ' << move.toUCI();
                    }
                    std::cout << std::endl;
                }
                std::cout << "bestmove "
                          << (info.bestMove.from == Square::None
                                  ? "0000" : info.bestMove.toUCI())
                          << std::endl;
                return;
            }

            const uint64_t nps = info.elapsedMilliseconds > 0
            ? info.nodes * 1000 /
                static_cast<uint64_t>(info.elapsedMilliseconds)
            : 0;
            std::cout << "info depth " << info.depth
                  << ' ' << formatSearchScore(info.score)
                  << " nodes " << info.nodes
                      << " nps " << nps
                      << " time " << info.elapsedMilliseconds
                      << " pv";
            for (const Move& move : info.principalVariation)
                std::cout << ' ' << move.toUCI();
            std::cout << std::endl;
        },
        searchMoves);
}

void UCI::commandStop()
{
    // Natychmiastowe przerwanie searchu: ustawiamy flagę, a wątek
    // przeszukujący wykryje ją przy najbliższym sprawdzeniu i się zakończy.
    EngineController::instance().stopSearch();

    std::cout << "info string Search stop requested." << std::endl;
}

bool UCI::shouldStop()
{
    return TimeManager::shouldStop();
}

std::vector<std::string> UCI::tokenize(
    const std::string &command)
{
    std::string normalizedCommand = command;
    if (normalizedCommand.size() >= 3 &&
        static_cast<unsigned char>(normalizedCommand[0]) == 0xEF &&
        static_cast<unsigned char>(normalizedCommand[1]) == 0xBB &&
        static_cast<unsigned char>(normalizedCommand[2]) == 0xBF)
    {
        normalizedCommand.erase(0, 3);
    }
    std::stringstream ss(normalizedCommand);

    std::vector<std::string> tokens;

    std::string token;

    while (ss >> token)
    {
        if (tokens.empty() && token.size() >= 3 &&
            static_cast<unsigned char>(token[0]) == 0xEF &&
            static_cast<unsigned char>(token[1]) == 0xBB &&
            static_cast<unsigned char>(token[2]) == 0xBF)
        {
            token.erase(0, 3);
        }
        tokens.push_back(token);
    }

    return tokens;
}

void UCI::commandUCINewGame()
{
    EngineController::instance().newGame();

    std::cout << "info string New game initialized." << std::endl;
}

void UCI::commandDebug(
    const std::vector<std::string> &tokens)
{
    if (tokens.size() != 2)
    {
        std::cout << "info string debug error: use debug on|off." << std::endl;
        return;
    }

    std::string mode = tokens[1];
    std::transform(mode.begin(), mode.end(), mode.begin(),
                   [](unsigned char c)
                   { return static_cast<char>(std::tolower(c)); });

    if (mode == "on" || mode == "true" || mode == "1")
    {
        debugMode = true;
    }
    else if (mode == "off" || mode == "false" || mode == "0")
    {
        debugMode = false;
    }
    else
    {
        std::cout << "info string debug error: expected on|off, got '" << tokens[1] << "'." << std::endl;
        return;
    }

    std::cout << "info string Debug mode is "
              << (debugMode ? "ON" : "OFF")
              << std::endl;
}

bool UCI::isDebugMode()
{
    return debugMode;
}

void UCI::commandRegister(
    const std::vector<std::string> &)
{
    std::cout << "info string MissingPawn does not require registration." << std::endl;
}

void UCI::commandPonderHit()
{
    // Leave ponder mode first, then restart the clock from the moment the
    // opponent's expected move is confirmed.  The already configured wtime,
    // btime, increments and movestogo remain intact in TimeManager.
    TimeManager::setPonder(false);
    Search::setPonder(false);
    TimeManager::start();

    if (TimeManager::hasTimeControl())
    {
        TimeManager::setTimeLimit(
            TimeManager::calculateTimeLimit(board.getSideToMove()));
    }

    std::cout << "info string PonderHit received." << std::endl;
}
