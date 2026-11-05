/*
 * MissingPawn
 * Copyright (C) 2026 Kacper Wieczorek
 *
 * This file is part of MissingPawn.
 *
 * Licensed under the GNU General Public License v3 or later.
 * See LICENSE for details.
 */

#include "Others/DI/DICommands.h"

#include <algorithm>
#include <charconv>
#include <cctype>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "Engine/Search.h"
#include "Game/Fen.h"
#include "Move/MoveGenerator.h"
#include "Move/MoveList.h"
#include "Move/MoveValidator.h"
#include "Others/EngineController.h"
#include "Others/TimeManager.h"
#include "Rate/Evaluation.h"

namespace
{
enum class DIError
{
    UnknownCommand = 1,
    FenArguments = 2,
    InvalidFen = 3,
    SawArguments = 4,
    GoArguments = 5,
    EvalArguments = 6,
    ErrorInfoArguments = 7,
    QuitArguments = 8
};

void printError(DIError error)
{
    std::cout << "error " << std::setw(2) << std::setfill('0')
              << static_cast<int>(error) << '\n' << std::flush;
}

void printCommandEntered()
{
    std::cout << "command entered\n" << std::flush;
}

void printErrorInfo()
{
    std::cout
        << "error 01: unknown command\n"
        << "error 02: fen requires a six-field FEN argument\n"
        << "error 03: invalid FEN position\n"
        << "error 04: saw accepts only an optional side: w or b\n"
        << "error 05: go syntax is 'go depth N', where N is 1..64\n"
        << "error 06: eval syntax is 'eval N [w|b]', where N is 0..64\n"
        << "error 07: errorinfo takes no arguments\n"
        << "error 08: quit takes no arguments\n"
        << std::flush;
}

std::vector<std::string> tokenize(const std::string& command)
{
    std::istringstream input(command);
    std::vector<std::string> result;
    std::string token;
    while (input >> token)
    {
        std::transform(token.begin(), token.end(), token.begin(),
            [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        result.push_back(token);
    }
    return result;
}

bool parseInteger(const std::string& text, int& value)
{
    const char* begin = text.data();
    const char* end = begin + text.size();
    const auto [position, error] = std::from_chars(begin, end, value);
    return error == std::errc{} && position == end;
}

ChessColor parseColor(const std::string& text)
{
    return text == "b" ? ChessColor::Black : ChessColor::White;
}

char pieceLetter(Piece piece)
{
    switch (piece)
    {
    case Piece::WhitePawn: return 'P';
    case Piece::WhiteKnight: return 'N';
    case Piece::WhiteBishop: return 'B';
    case Piece::WhiteRook: return 'R';
    case Piece::WhiteQueen: return 'Q';
    case Piece::WhiteKing: return 'K';
    case Piece::BlackPawn: return 'p';
    case Piece::BlackKnight: return 'n';
    case Piece::BlackBishop: return 'b';
    case Piece::BlackRook: return 'r';
    case Piece::BlackQueen: return 'q';
    case Piece::BlackKing: return 'k';
    default: return '?';
    }
}

std::string moveAnnotations(const Board& board, const Move& move)
{
    std::string annotations;
    switch (move.flag)
    {
    case MoveFlag::KingCastle:
        annotations += "O-O";
        break;
    case MoveFlag::QueenCastle:
        annotations += "O-O-O";
        break;
    default:
        break;
    }

    if (move.flag == MoveFlag::EnPassant)
        annotations += "E";
    else if (move.capturedPiece != Piece::None)
        annotations += "x";

    switch (move.flag)
    {
    case MoveFlag::PromotionKnight:
    case MoveFlag::PromotionCaptureKnight:
        annotations += "=N";
        break;
    case MoveFlag::PromotionBishop:
    case MoveFlag::PromotionCaptureBishop:
        annotations += "=B";
        break;
    case MoveFlag::PromotionRook:
    case MoveFlag::PromotionCaptureRook:
        annotations += "=R";
        break;
    case MoveFlag::PromotionQueen:
    case MoveFlag::PromotionCaptureQueen:
        annotations += "=Q";
        break;
    default:
        break;
    }

    Board position = board;
    UndoInfo undo;
    position.makeMove(move, undo);
    if (MoveValidator::isKingInCheck(position, position.getSideToMove()))
        annotations += "+";
    return annotations;
}

std::string fenArgument(const std::string& command)
{
    const size_t commandStart = command.find_first_not_of(" \t");
    if (commandStart == std::string::npos)
        return {};
    const size_t separator = command.find_first_of(" \t", commandStart);
    if (separator == std::string::npos)
        return {};
    const size_t argumentStart = command.find_first_not_of(" \t", separator);
    if (argumentStart == std::string::npos)
        return {};
    return command.substr(argumentStart);
}

void printScore(int score, ChessColor perspective, bool staticEvaluation)
{
    const int perspectiveScore = staticEvaluation &&
            perspective == ChessColor::Black
        ? -score
        : score;
    std::cout << (perspectiveScore > 0 ? "+" : "")
              << perspectiveScore << " mP\n";
}
}

bool DICommands::execute(const std::string& command)
{
    const std::vector<std::string> tokens = tokenize(command);
    if (tokens.empty())
        return true;

    EngineController& controller = EngineController::instance();
    Board& board = controller.board();
    const std::string& name = tokens[0];

    if (name == "quit")
    {
        if (tokens.size() != 1)
        {
            printError(DIError::QuitArguments);
            return true;
        }
        printCommandEntered();
        std::cout << std::flush;
        return false;
    }

    if (name == "errorinfo")
    {
        if (tokens.size() != 1)
        {
            printError(DIError::ErrorInfoArguments);
            return true;
        }
        printCommandEntered();
        printErrorInfo();
        return true;
    }

    if (name == "fen")
    {
        const std::string fen = fenArgument(command);
        if (fen.empty())
        {
            printError(DIError::FenArguments);
            return true;
        }
        if (!controller.setFen(fen))
        {
            printError(DIError::InvalidFen);
            return true;
        }
        printCommandEntered();
        std::cout << "position set\n" << std::flush;
        return true;
    }

    if (name == "saw")
    {
        if (tokens.size() > 2 ||
            (tokens.size() == 2 && tokens[1] != "w" && tokens[1] != "b"))
        {
            printError(DIError::SawArguments);
            return true;
        }

        printCommandEntered();
        const ChessColor side = tokens.size() == 2
            ? parseColor(tokens[1])
            : board.getSideToMove();
        Board position = board;
        if (position.getSideToMove() != side)
        {
            UndoInfo nullMove;
            position.makeNullMove(nullMove);
        }

        MoveList moves;
        MoveGenerator::generateMoves(position, moves, MoveValidator::CheckInfo{});
        bool foundMove = false;
        for (int i = 0; i < moves.size(); ++i)
        {
            const Move& first = moves[i];
            if (!MoveValidator::isMoveLegal(position, first))
                continue;

            bool alreadyPrinted = false;
            for (int j = 0; j < i; ++j)
                if (moves[j].from == first.from &&
                    MoveValidator::isMoveLegal(position, moves[j]))
                    alreadyPrinted = true;
            if (alreadyPrinted)
                continue;

            foundMove = true;
            std::cout << pieceLetter(first.piece) << squareToString(first.from) << ':';
            bool firstDestination = true;
            for (int j = i; j < moves.size(); ++j)
            {
                const Move& move = moves[j];
                if (move.from != first.from ||
                    !MoveValidator::isMoveLegal(position, move))
                    continue;
                std::cout << (firstDestination ? " " : ", ")
                          << moveAnnotations(position, move)
                          << squareToString(move.to);
                firstDestination = false;
            }
            std::cout << '\n';
        }
        if (!foundMove)
            std::cout << "nomoves\n";
        std::cout << std::flush;
        return true;
    }

    if (name == "go")
    {
        int depth = 0;
        if (tokens.size() != 3 || tokens[1] != "depth" ||
            !parseInteger(tokens[2], depth) || depth < 1 || depth > 64)
        {
            printError(DIError::GoArguments);
            return true;
        }

        printCommandEntered();
        const Move move = controller.findBestMove(depth,
            [](const Search::SearchInfo& info)
            {
                if (!info.finished)
                    return;
                std::cout << "bestmove "
                          << (info.bestMove.from == Square::None
                                  ? "0000" : info.bestMove.toUCI())
                          << " depth " << info.depth << '\n' << std::flush;
            });
        (void)move;
        return true;
    }

    if (name == "eval")
    {
        int depth = -1;
        ChessColor perspective = ChessColor::White;
        if ((tokens.size() != 2 && tokens.size() != 3) ||
            !parseInteger(tokens[1], depth) || depth < 0 || depth > 64 ||
            (tokens.size() == 3 && tokens[2] != "w" && tokens[2] != "b"))
        {
            printError(DIError::EvalArguments);
            return true;
        }
        if (tokens.size() == 3)
            perspective = parseColor(tokens[2]);

        printCommandEntered();
        if (depth == 0)
        {
            printScore(Evaluation::evaluate(board), perspective, true);
            std::cout << std::flush;
            return true;
        }

        Board position = board;
        if (position.getSideToMove() != perspective)
        {
            UndoInfo nullMove;
            position.makeNullMove(nullMove);
        }

        Search::SearchInfo result;
        TimeManager::reset();
        TimeManager::setDepth(depth);
        Search::findBestMove(position, depth,
            [&result](const Search::SearchInfo& info)
            {
                if (info.finished)
                    result = info;
            });
        if (result.scoreAvailable)
            printScore(result.score, perspective, false);
        else
            std::cout << "nomoves\n";
        std::cout << std::flush;
        return true;
    }

    printError(DIError::UnknownCommand);
    return true;
}
