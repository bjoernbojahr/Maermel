// Märmel – SFZ Sample Player
// Copyright (C) 2026 Björn Bojahr – http://www.bjoernbojahr.de/
// SPDX-License-Identifier: AGPL-3.0-or-later
// Additional terms under section 7 of the license (attribution, name): see NOTICE.md
//
// exsfuzz.cpp – Märmel: verändert vorhandene EXS-Dateien zufällig und liest sie. Beschädigte Dateien dürfen nie zu
// einem Absturz führen, und die Startwerte für die Regler müssen immer gültige Zahlen sein.
// Mit -fsanitize=address,undefined bauen, dann fallen auch Speicherfehler auf.
//
// Aufruf: exsfuzz <Startwert> <Durchläufe> datei1.exs datei2.exs ...
// Der gleiche Startwert ergibt mit denselben Dateien dieselbe Folge, jeder Fund ist so nachstellbar.
#include "../Source/engine/StartValues.h"
#include "../Source/engine/exs/EXSParser.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace
{
using Bytes = std::vector<uint8_t>;

// Einfacher Zufallsgenerator (xorshift64*), überall dieselbe Folge
uint64_t state = 1;
size_t randomBelow (size_t n)
{
    state ^= state >> 12;
    state ^= state << 25;
    state ^= state >> 27;
    return n == 0 ? 0 : (size_t) ((state * 2685821657736338717ull >> 16) % n);
}

// Liest die Datei und prüft die Startwerte. Gibt die Anzahl ungültiger Werte zurück.
int readAndCheck (const Bytes& data)
{
    exs::Instrument instrument;
    std::string error;
    if (! exs::Parser::parse (data.data(), data.size(), instrument, error))
        return 0;                                            // als unlesbar erkannt: in Ordnung
    int invalid = 0;
    for (const auto& start : maermel::startValuesFromExs (instrument.settings))
        if (! std::isfinite (start.value) || std::fabs (start.value) > 100.0f)
            ++invalid;
    return invalid;
}
} // namespace

int main (int argc, char** argv)
{
    if (argc < 4)
    {
        std::printf ("Aufruf: exsfuzz <Startwert> <Durchlaeufe> datei1.exs datei2.exs ...\n");
        return 2;
    }
    state = std::max<uint64_t> (1, std::strtoull (argv[1], nullptr, 10));
    const long runs = std::strtol (argv[2], nullptr, 10);

    std::vector<Bytes> files;
    for (int i = 3; i < argc; ++i)
    {
        std::ifstream f (argv[i], std::ios::binary);
        Bytes data ((std::istreambuf_iterator<char> (f)), std::istreambuf_iterator<char>());
        if (! data.empty())
            files.push_back (std::move (data));
    }
    if (files.empty())
    {
        std::printf ("Keine Datei lesbar\n");
        return 2;
    }

    int errors = 0;
    for (long run = 0; run < runs; ++run)
    {
        Bytes data = files[randomBelow (files.size())];
        const size_t changes = 1 + randomBelow (20);
        for (size_t i = 0; i < changes; ++i)
            data[randomBelow (data.size())] = (uint8_t) randomBelow (256);
        if (randomBelow (4) == 0)
            data.resize (randomBelow (data.size() + 1));     // abgeschnitten
        if (readAndCheck (data) > 0)
        {
            ++errors;
            std::printf ("FEHLER  Lauf %ld: ungueltiger Startwert\n", run);
        }
    }
    std::printf ("%ld Durchlaeufe, %d Fehler\n", runs, errors);
    return errors == 0 ? 0 : 1;
}
