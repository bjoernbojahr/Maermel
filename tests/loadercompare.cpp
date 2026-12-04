// Märmel – SFZ Sample Player
// Copyright (C) 2026 Björn Bojahr – http://www.bjoernbojahr.de/
// SPDX-License-Identifier: AGPL-3.0-or-later
// Additional terms under section 7 of the license (attribution, name): see NOTICE.md
//
// loadercompare.cpp – vergleicht den neuen Sample-Lader mit dem eingefrorenen Lader aus 1.0.3 (tests/legacy),
// Byte für Byte, für alle angegebenen Dateien. Was verglichen wird und welche Abweichungen gewollt sind, steht in
// tests/loadercheck.h. Rückgabe 0, wenn es keine ungewollte Abweichung gibt.
//
// Aufruf (aus dem Projektordner, eine Zeile):
//   g++ -std=c++17 -O2 -Wall -Wextra -ISource/engine -ISource tests/loadercompare.cpp tests/legacy/SampleFile103.cpp
//       Source/engine/*.cpp Source/engine/exs/*.cpp -o loadercompare
//   ./loadercompare /tmp/korpus/*                       (Dateien z. B. von tests/samplecorpus.cpp)
//   ./loadercompare -q /tmp/korpus/*                    (nur Abweichungen ausgeben)

#include "loadercheck.h"
#include <cstdio>
#include <string>

int main (int argc, char** argv)
{
    bool quiet = false;
    int errors = 0, wanted = 0, same = 0;
    for (int i = 1; i < argc; ++i)
    {
        const std::string path = argv[i];
        if (path == "-q") { quiet = true; continue; }

        const loadercheck::CheckResult r = loadercheck::compareLoaders (path);
        if (r.verdict == loadercheck::Verdict::Same)
        {
            ++same;
            if (! quiet)
                std::printf ("gleich   %s%s\n", path.c_str(), r.newLoaded ? "" : ("  (beide: " + r.newError + ")").c_str());
        }
        else if (r.verdict == loadercheck::Verdict::Wanted)
        {
            ++wanted;
            std::printf ("GEWOLLT  %s: %s – %s\n", path.c_str(), r.problem.c_str(), r.reason.c_str());
        }
        else
        {
            ++errors;
            std::printf ("FEHLER   %s: %s\n", path.c_str(), r.problem.c_str());
        }
    }
    std::printf ("\n%d gleich, %d gewollt anders, %d Fehler\n", same, wanted, errors);
    return errors == 0 ? 0 : 1;
}
