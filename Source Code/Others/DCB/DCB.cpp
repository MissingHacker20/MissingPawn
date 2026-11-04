/*
 * MissingPawn
 * Copyright (C) 2026 Kacper Wieczorek
 *
 * This file is part of MissingPawn.
 *
 * Licensed under the GNU General Public License v3 or later.
 * See LICENSE for details.
 */

#include "Others/DCB/DCB.h"

#include <algorithm>
#include <cctype>
#include <iostream>
#include <string>

#include "Game/GameState.h"
#include "Others/DCB/BoardRenderer.h"
#include "Others/DCB/TerminalRenderer.h"
#include "Others/EngineController.h"
#include "Others/EngineState.h"
#include "Rate/Evaluation.h"

namespace
{
std::string gameResultMessage(const Board& board)
{
    switch (GameState::getResult(board))
    {
    case GameResult::Playing:
        return {};
    case GameResult::WhiteWin:
        return "White wins by checkmate.";
    case GameResult::BlackWin:
        return "Black wins by checkmate.";
    case GameResult::Stalemate:
        return "Draw by stalemate.";
    case GameResult::FiftyMoveRule:
        return "Draw by the fifty-move rule.";
    case GameResult::ThreefoldRepetition:
        return "Draw by threefold repetition.";
    }
    return {};
}

void runEngineTurn(
    EngineController& controller,
    TerminalRenderer& renderer,
    const std::string& userMessage,
    std::string& engineMessage,
    int& whiteEvaluation)
{
    Board& board = controller.board();
    engineMessage = gameResultMessage(board);
    if (!engineMessage.empty() || board.getSideToMove() == ChessColor::White)
        return;

    engineMessage = "Engine is thinking (maximum 5 seconds).";
    renderer.showMessages(userMessage, engineMessage);
    const Move move = controller.findBestMove(64, 5000, {});
    const EngineState::LastSearchResult result = controller.lastSearchResult();
    const bool inputCleared =
        result.fromOpeningBook || renderer.discardPendingInput();
    if (move.from == Square::None || !controller.playUciMove(move.toUCI()))
    {
        engineMessage = gameResultMessage(board);
        if (engineMessage.empty())
            engineMessage = "The engine could not find a legal move.";
        if (!inputCleared)
            engineMessage += " Could not clear pending terminal input.";
        return;
    }

    whiteEvaluation = result.scoreAvailable
        ? -result.score
        : Evaluation::evaluate(board);
    engineMessage = "Engine plays " + move.toUCI();
    if (result.fromOpeningBook)
        engineMessage += " (opening book, depth 0).";
    else
        engineMessage += " (depth " + std::to_string(result.depth) + ").";
    if (!inputCleared)
        engineMessage += " Could not clear pending terminal input.";

    renderer.draw(BoardRenderer::makeFrame(board), whiteEvaluation);
    const std::string gameResult = gameResultMessage(board);
    if (!gameResult.empty())
        engineMessage += " " + gameResult;
}
}

void DCB::run()
{
    EngineController& controller = EngineController::instance();
    const std::string initializationError = controller.initialize();
    if (!initializationError.empty())
        std::cerr << initializationError << '\n';
    controller.newGame();

    TerminalRenderer renderer;
    int whiteEvaluation = Evaluation::evaluate(controller.board());
    renderer.draw(BoardRenderer::makeFrame(controller.board()), whiteEvaluation);

    std::string userMessage;
    std::string engineMessage =
        "You are White. Enter e2e4, undo, new, or quit.";
    renderer.showMessages(userMessage, engineMessage);

    std::string input;
    while (true)
    {
        renderer.showPrompt();
        if (!std::getline(std::cin, input))
            break;

        std::transform(input.begin(), input.end(), input.begin(),
            [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        userMessage = input;
        engineMessage.clear();
        renderer.showMessages(userMessage, engineMessage);

        if (input == "quit")
            break;
        if (input == "new")
        {
            controller.newGame();
            whiteEvaluation = Evaluation::evaluate(controller.board());
            renderer.draw(BoardRenderer::makeFrame(controller.board()), whiteEvaluation);
            engineMessage = "New game started. You are White.";
            renderer.showMessages(userMessage, engineMessage);
            continue;
        }
        if (input == "undo")
        {
            if (!controller.undoTurn())
                engineMessage = "There is no move to undo.";
            else
            {
                whiteEvaluation = Evaluation::evaluate(controller.board());
                renderer.draw(BoardRenderer::makeFrame(controller.board()), whiteEvaluation);
                engineMessage = gameResultMessage(controller.board());
            }
            renderer.showMessages(userMessage, engineMessage);
            continue;
        }

        Board& board = controller.board();
        engineMessage = gameResultMessage(board);
        if (!engineMessage.empty())
        {
            renderer.showMessages(userMessage, engineMessage);
            continue;
        }
        if (board.getSideToMove() != ChessColor::White)
        {
            engineMessage = "Please wait for the engine.";
            renderer.showMessages(userMessage, engineMessage);
            continue;
        }
        if (!controller.playUciMove(input))
        {
            engineMessage = "Illegal move. Enter a move such as e2e4.";
            renderer.showMessages(userMessage, engineMessage);
            continue;
        }

        whiteEvaluation = Evaluation::evaluate(board);
        renderer.draw(BoardRenderer::makeFrame(board), whiteEvaluation);
        engineMessage = gameResultMessage(board);
        if (engineMessage.empty())
            runEngineTurn(
                controller, renderer, userMessage, engineMessage, whiteEvaluation);
        renderer.showMessages(userMessage, engineMessage);
    }
}
