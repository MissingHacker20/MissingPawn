/*
 * MissingPawn
 * Copyright (C) 2026 Kacper Wieczorek
 *
 * This file is part of MissingPawn.
 *
 * Licensed under the GNU General Public License v3 or later.
 * See LICENSE for details.
 */

#include "Others/DCB/TerminalRenderer.h"

#include <cstdio>
#include <iostream>

#ifdef _WIN32
#include <io.h>
#include <windows.h>
#else
#include <termios.h>
#include <unistd.h>
#endif

namespace
{
bool enableAnsi()
{
#ifdef _WIN32
    if (_isatty(_fileno(stdout)) == 0)
        return false;
    const HANDLE handle = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    if (handle == INVALID_HANDLE_VALUE || !GetConsoleMode(handle, &mode))
        return false;
    return SetConsoleMode(handle, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING) != 0;
#else
    return isatty(STDOUT_FILENO) != 0;
#endif
}

void drawCellPosition(int row, int file)
{
    std::cout << "\x1b[" << (row + 2) << ';' << (5 + file * 2) << 'H';
}
}

void TerminalRenderer::draw(const BoardFrame& frame, int whiteEvaluation)
{
    if (!initialized)
    {
        useAnsi = enableAnsi();
        if (useAnsi)
            std::cout << "\x1b[2J\x1b[H";
        std::cout << BoardRenderer::render(frame)
                  << "Evaluation (White): " << whiteEvaluation << " mP\n"
                  << std::flush;
        previous = frame;
        previousEvaluation = whiteEvaluation;
        initialized = true;
        return;
    }

    if (!useAnsi)
    {
        std::cout << BoardRenderer::render(frame)
                  << "Evaluation (White): " << whiteEvaluation << " mP\n"
                  << std::flush;
        previous = frame;
        previousEvaluation = whiteEvaluation;
        return;
    }

    std::cout << "\x1b[s";
    for (int row = 0; row < 8; ++row)
    {
        for (int file = 0; file < 8; ++file)
        {
            if (previous[row][file] == frame[row][file])
                continue;
            drawCellPosition(row, file);
            std::cout << frame[row][file];
        }
    }
    if (previousEvaluation != whiteEvaluation)
        std::cout << "\x1b[12;1H\x1b[2KEvaluation (White): "
                  << whiteEvaluation << " mP";
    std::cout << "\x1b[u" << std::flush;
    previous = frame;
    previousEvaluation = whiteEvaluation;
}

void TerminalRenderer::showMessages(
    const std::string& userMessage,
    const std::string& engineMessage)
{
    if (!useAnsi)
    {
        std::cout << "You: " << userMessage << '\n'
                  << "Engine: " << engineMessage << '\n';
        return;
    }

    std::cout << "\x1b[14;1H\x1b[2KYou: " << userMessage
              << "\x1b[15;1H\x1b[2KEngine: " << engineMessage
              << "\x1b[17;1H\x1b[2K" << std::flush;
}

void TerminalRenderer::showPrompt()
{
    constexpr char prompt[] = "Move (e2e4), undo, new, or quit: ";
    if (useAnsi)
        std::cout << "\x1b[17;1H\x1b[2K";
    std::cout << prompt << std::flush;
}

bool TerminalRenderer::discardPendingInput() const
{
#ifdef _WIN32
    if (_isatty(_fileno(stdin)) == 0)
        return true;
    const HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    return input != INVALID_HANDLE_VALUE &&
        FlushConsoleInputBuffer(input) != FALSE;
#else
    return isatty(STDIN_FILENO) == 0 ||
        tcflush(STDIN_FILENO, TCIFLUSH) == 0;
#endif
}
