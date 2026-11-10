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

namespace Benchmark
{
    // Sprawdza poprawność hot-path silnika (perft, inkrementalny hash Zobrista,
    // parser/serializacja ruchów). Nie wypisuje nic na wyjście.
    // Zwraca true, gdy silnik przechodzi wszystkie kontrole poprawności.
    bool runSelfCheck();
}
