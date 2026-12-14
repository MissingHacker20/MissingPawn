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
#include "Benchmark.h"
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
#include <mutex>
#include <sstream>
#include <stdexcept>

namespace
{
Board& board = EngineState::instance().board;
bool& debugMode = EngineState::instance().debugMode;
std::vector<PolyglotBookEntry>& g_openingBook = EngineState::instance().openingBook;
bool& g_openingBookEnabled = EngineState::instance().openingBookEnabled;
int& g_openingBookMaxPly = EngineState::instance().openingBookMaxPly;

// Wszystkie komunikaty wychodzące do GUI są wysyłane przez ten mutex,
// aby linie z różnych wątków (np. "info" z wątku searchu i "readyok"
// z wątku głównego) nie mogły się przeplatać.
std::mutex g_outputMutex;

void sendLine(const std::string& message)
{
    std::lock_guard<std::mutex> lock(g_outputMutex);
    std::string line;
    line.reserve(message.size() + 1);
    line += message;
    line += '\n';
    std::cout.write(line.data(), static_cast<std::streamsize>(line.size()));
    std::cout.flush();
}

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
        sendLine("info string Ignoring commands during the search.");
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

    if (commandName == "selfcheck")
    {
        sendLine(Benchmark::runSelfCheck()
            ? "info string selfcheck: ok"
            : "info string selfcheck: FAILED");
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
            sendLine("info string Position updated.");
        }
        else
            sendLine("info string position error: " + errorMessage);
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
            sendLine("info string Missing option name.");
        }
        else
        {
            std::string errorMessage;
            if (!UCIOptionParser::parse(tokens, errorMessage))
            {
                sendLine("info string setoption error: " + errorMessage);
                return true;
            }
            if (std::find(tokens.begin(), tokens.end(), "BookMoves") != tokens.end())
                g_openingBookEnabled = UCIOptions::getBoolOption("BookMoves");
            if (std::find(tokens.begin(), tokens.end(), "Hash") != tokens.end())
                Search::initTranspositionTable(static_cast<size_t>(UCIOptions::getIntOption("Hash")));
            sendLine("info string Option processed.");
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

    sendLine("info string Unknown command: " + tokens[0]);
    return true;
}

void UCI::run()
{
    // Oddcięcie od strumieni C i od std::cout: odczyt komend nie będzie
    // wymuszał opróżniania bufora wyjścia. Komunikaty protokołu i tak są
    // jawnie opróżniane w sendLine().
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);

    const std::string initializationError = EngineController::instance().initialize();
    if (!initializationError.empty())
        std::cerr << "info string " << initializationError << '\n';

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
    sendLine("id name MissingPawn v4");
    sendLine("id author Kacper Wieczorek");
    sendLine("option name Hash type spin default 64 min 1 max 4096");
    sendLine("option name Ponder type check default false");
    sendLine("option name BookMoves type check default true");
    sendLine("uciok");
}

void UCI::commandIsReady()
{
    // Pod "isready" uruchamiamy wewnętrzną weryfikację poprawności
    // silnika (perft, spójność hashy Zobrista, parser ruchów).
    if (!Benchmark::runSelfCheck())
    {
        sendLine("info string self-check failed.");
    }

    sendLine("readyok");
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
        sendLine("info string go error: " + parseError);
        return;
    }

    std::vector<Move> searchMoves;
    if (!params.searchMoves.empty())
    {
        MoveList legalMoves;
        const MoveValidator::CheckInfo checkInfo =
            MoveValidator::computeCheckInfo(board, board.getSideToMove());
        MoveGenerator::generateMoves(board, legalMoves, checkInfo);
        for (const std::string& uciMove : params.searchMoves)
        {
            Move move;
            if (!MoveParser::parseMove(board, uciMove, move) ||
                !MoveValidator::isMoveLegal(board, move) ||
                std::find(legalMoves.begin(), legalMoves.end(), move) == legalMoves.end())
            {
                sendLine("info string go error: illegal searchmoves move '"
                         + uciMove + "'.");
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
            sendLine("info string Bookmove " + bookMove.toUCI()
                     + " at search depth 0.");
            sendLine("bestmove " + bookMove.toUCI());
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
        sendLine("info string go depth=" + std::to_string(depth)
                 + " movetime=" + std::to_string(params.moveTime)
                 + " nodes=" + std::to_string(params.nodeLimit)
                 + " mate=" + std::to_string(params.mateDepth)
                 + " infinite=" + (params.infinite ? "true" : "false"));
    }

    // Keep protocol formatting in the UCI adapter while search runs.

    EngineController::instance().startSearch(depth,
        [](const Search::SearchInfo& info)
        {
            if (info.finished)
            {
                    if (info.depth == 0 || info.nodes == 0)
                    {
                        std::string message;
                        message.reserve(256);
                        message += "info depth ";
                        message += std::to_string(info.depth);
                        if (info.scoreAvailable)
                        {
                            message += ' ';
                            message += formatSearchScore(info.score);
                        }
                        message += " nodes ";
                        message += std::to_string(info.nodes);
                        message += " time ";
                        message += std::to_string(info.elapsedMilliseconds);
                        if (!info.principalVariation.empty())
                        {
                            message += " pv";
                            for (const Move& move : info.principalVariation)
                            {
                                message += ' ';
                                message += move.toUCI();
                            }
                        }
                        sendLine(message);
                    }
                    sendLine(info.bestMove.from == Square::None
                                 ? "bestmove 0000"
                                 : "bestmove " + info.bestMove.toUCI());
                    return;
                }

                    const uint64_t nps = info.elapsedMilliseconds > 0
                    ? info.nodes * 1000 /
                        static_cast<uint64_t>(info.elapsedMilliseconds)
                    : 0;
                    std::string message;
                    message.reserve(256);
                    message += "info depth ";
                    message += std::to_string(info.depth);
                    message += ' ';
                    message += formatSearchScore(info.score);
                    message += " nodes ";
                    message += std::to_string(info.nodes);
                    message += " nps ";
                    message += std::to_string(nps);
                    message += " time ";
                    message += std::to_string(info.elapsedMilliseconds);
                    message += " pv";
                    for (const Move& move : info.principalVariation)
                    {
                        message += ' ';
                        message += move.toUCI();
                    }
                    sendLine(message);
                },
        searchMoves);
}

void UCI::commandStop()
{
    // Natychmiastowe przerwanie searchu: ustawiamy flagę, a wątek
    // przeszukujący wykryje ją przy najbliższym sprawdzeniu i się zakończy.
    EngineController::instance().stopSearch();

    sendLine("info string Search stop requested.");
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

    sendLine("info string New game initialized.");
}

void UCI::commandDebug(
    const std::vector<std::string> &tokens)
{
    if (tokens.size() != 2)
    {
        sendLine("info string debug error: use debug on|off.");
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
        sendLine("info string debug error: expected on|off, got '" + tokens[1] + "'.");
        return;
    }

    sendLine(std::string("info string Debug mode is ")
             + (debugMode ? "ON" : "OFF"));
}

bool UCI::isDebugMode()
{
    return debugMode;
}

void UCI::commandRegister(
    const std::vector<std::string> &)
{
    sendLine("info string MissingPawn does not require registration.");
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

    sendLine("info string PonderHit received.");
}
