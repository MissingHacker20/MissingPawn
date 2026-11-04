/*
 * MissingPawn
 * Copyright (C) 2026 Kacper Wieczorek
 *
 * This file is part of MissingPawn.
 *
 * Licensed under the GNU General Public License v3 or later.
 * See LICENSE for details.
 */

#include "Others/InterfaceSelector.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <iostream>
#include <string>

#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

#include "Others/DCB/DCB.h"
#include "Others/DI/DI.h"
#include "Others/UCI/UCI.h"

namespace
{
bool isInteractiveInput()
{
#ifdef _WIN32
    return _isatty(_fileno(stdin)) != 0;
#else
    return isatty(STDIN_FILENO) != 0;
#endif
}

std::string normalized(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(),
        [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return value;
}

int runInterface(const std::string& mode)
{
    if (mode == "uci")
        UCI::run();
    else if (mode == "play" || mode == "dcb")
        DCB::run();
    else
        DI::run();
    return 0;
}
}

int InterfaceSelector::run(int argc, char* argv[])
{
    if (argc > 2)
    {
        std::cerr << "Usage: MissingPawn.exe [uci|play|di]\n";
        return 2;
    }

    if (argc == 2)
    {
        const std::string mode = normalized(argv[1]);
        if (mode != "uci" && mode != "play" && mode != "dcb" && mode != "di")
        {
            std::cerr << "Unknown interface '" << argv[1]
                      << "'. Available interfaces: uci, play, di.\n";
            return 2;
        }
        return runInterface(mode);
    }

    if (!isInteractiveInput())
        return runInterface("uci");

    std::cout << "MissingPawn v4\n"
              << "Select interface:\n"
              << "\"uci\" - Chess GUI\n"
              << "\"play\" - Digital Chess Board\n"
              << "\"di\"  - Debug Interface\n\n"
              << "Interface: " << std::flush;

    std::string choice;
    if (!std::getline(std::cin, choice))
        return 0;

    choice = normalized(choice);
    if (choice == "uci" || choice == "play" || choice == "di")
        return runInterface(choice);

    std::cerr << "Invalid interface. Select uci, play, or di.\n";
    return 2;
}
