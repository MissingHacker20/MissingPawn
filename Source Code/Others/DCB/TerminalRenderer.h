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

#include "Others/DCB/BoardRenderer.h"

#include <string>

class TerminalRenderer
{
public:
    void draw(const BoardFrame& frame, int whiteEvaluation);
    void showMessages(const std::string& userMessage,
                      const std::string& engineMessage);
    void showPrompt();
    bool discardPendingInput() const;

private:
    bool initialized = false;
    bool useAnsi = false;
    BoardFrame previous{};
    int previousEvaluation = 0;
};
