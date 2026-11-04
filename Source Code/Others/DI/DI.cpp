/*
 * MissingPawn
 * Copyright (C) 2026 Kacper Wieczorek
 *
 * This file is part of MissingPawn.
 *
 * Licensed under the GNU General Public License v3 or later.
 * See LICENSE for details.
 */

#include "Others/DI/DI.h"

#include <iostream>

#include "Others/DI/DICommands.h"
#include "Others/EngineController.h"

void DI::run()
{
    const std::string initializationError = EngineController::instance().initialize();
    if (!initializationError.empty())
        std::cerr << initializationError << '\n';
    EngineController::instance().newGame();

    std::string command;
    while (std::getline(std::cin, command))
    {
        if (!DICommands::execute(command))
            break;
    }
}
