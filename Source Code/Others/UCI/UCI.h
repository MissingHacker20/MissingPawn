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

#include <string>
#include <vector>

class UCI
{
public:

    static void run();

    static bool executeCommand(
        const std::string& command);

    static bool shouldStop();

    static bool isDebugMode();

private:

    static void commandUCI();

    static void commandIsReady();

    static void commandQuit();

    static void commandGo(
        const std::vector<std::string>& tokens);

    static void commandStop();

    static void commandUCINewGame();

    static std::vector<std::string> tokenize(
        const std::string& command);

    static void commandDebug(
    const std::vector<std::string>& tokens);

    static void commandRegister(
        const std::vector<std::string>& tokens);

static void commandPonderHit();

};
