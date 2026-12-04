// Märmel – SFZ Sample Player
// Copyright (C) 2026 Björn Bojahr – http://www.bjoernbojahr.de/
// SPDX-License-Identifier: AGPL-3.0-or-later
// Additional terms under section 7 of the license (attribution, name): see NOTICE.md
//
// canceltest.cpp – prüft das Abbruch-Flag beim Laden (Planung 1.0.4, Punkt 2):
//   1. Flag schon vor dem Start gesetzt → Instrument mit cancelled = true, keine Regionen, keine Warnung "cancelled"
//   2. loadSampleFile mit gesetztem Flag → false, Meldung "cancelled", nichts geladen
//   3. Flag während des Ladens einer großen Datei gesetzt → Abbruch innerhalb kurzer Zeit, Speicher freigegeben
//   4. Flag während des Ladens eines Instruments gesetzt → cancelled = true, keine Warnung "cancelled"
//   5. ohne Flag (nullptr) und mit nicht gesetztem Flag → lädt normal
//
// Für 3 und 4 braucht es große Samples, z. B. von tests/samplecorpus.cpp ("gross").
//
// Aufruf (aus dem Projektordner, eine Zeile):
//   g++ -std=c++17 -O2 -Wall -Wextra -pthread -ISource/engine -ISource tests/canceltest.cpp Source/engine/*.cpp
//       Source/engine/exs/*.cpp -o canceltest
//   ./canceltest <grosse.wav> [weitere große Dateien …]

#include "../Source/engine/Instrument.h"
#include "../Source/engine/SampleFile.h"
#include <atomic>
#include <chrono>
#include <cstdio>
#include <string>
#include <thread>
using namespace maermel;

namespace
{
int errors = 0;

void check (bool ok, const char* what)
{
    std::printf ("%s  %s\n", ok ? "OK    " : "FEHLER", what);
    if (! ok)
        ++errors;
}

bool hasCancelWarning (const Instrument& inst)
{
    for (const auto& w : inst.warnings)
        if (w.find ("cancelled") != std::string::npos)
            return true;
    return false;
}

double millisecondsSince (std::chrono::steady_clock::time_point t0)
{
    return std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count();
}
} // namespace

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::printf ("Aufruf: canceltest <grosse.wav> [weitere große Dateien ...]\n");
        return 2;
    }

    // SFZ-Text mit allen angegebenen Dateien (absolute oder relative Pfade, wie angegeben)
    std::string sfz = "<group>\n";
    for (int i = 1; i < argc; ++i)
        sfz += "<region> sample=" + std::string (argv[i]) + " key=" + std::to_string (60 + i) + "\n";

    // 1. Flag vor dem Start gesetzt
    {
        std::atomic<bool> cancel { true };
        MemoryGuard guard;
        guard.cancel = &cancel;
        auto inst = loadInstrumentFromText (sfz, "test.sfz", guard);
        check (inst->cancelled, "Flag vor dem Start: cancelled = true");
        check (inst->regions.empty(), "Flag vor dem Start: keine Regionen");
        check (! hasCancelWarning (*inst), "Flag vor dem Start: keine Warnung \"cancelled\"");

        guard.budgetBytes = 1ull << 40;    // mit Speicherbudget: Abbruch schon in der Speicherschätzung
        auto inst2 = loadInstrumentFromText (sfz, "test.sfz", guard);
        check (inst2->cancelled && inst2->regions.empty(), "Flag vor dem Start, mit Speicherbudget: abgebrochen");
    }

    // 2. loadSampleFile mit gesetztem Flag
    {
        std::atomic<bool> cancel { true };
        SampleData d;
        std::string error;
        const bool ok = loadSampleFile (argv[1], d, error, &cancel);
        check (! ok && error == "cancelled" && d.memoryBytes() == 0, "loadSampleFile mit gesetztem Flag: \"cancelled\", nichts geladen");
    }

    // 3. Flag während des Ladens einer großen Datei
    {
        std::atomic<bool> cancel { false };
        SampleData d;
        std::string error;
        const auto t0 = std::chrono::steady_clock::now();
        std::thread setter ([&cancel] { std::this_thread::sleep_for (std::chrono::milliseconds (5)); cancel = true; });
        const bool ok = loadSampleFile (argv[1], d, error, &cancel);
        const double ms = millisecondsSince (t0);
        setter.join();
        std::printf ("        (Abbruch nach %.1f ms)\n", ms);
        check (! ok && error == "cancelled", "Flag während des Ladens: \"cancelled\"");
        check (d.memoryBytes() == 0, "Flag während des Ladens: halb geladene Daten freigegeben");
    }

    // 4. Flag während des Ladens eines Instruments
    {
        std::atomic<bool> cancel { false };
        MemoryGuard guard;
        guard.cancel = &cancel;
        std::thread setter ([&cancel] { std::this_thread::sleep_for (std::chrono::milliseconds (20)); cancel = true; });
        auto inst = loadInstrumentFromText (sfz, "test.sfz", guard);
        setter.join();
        check (inst->cancelled, "Flag während des Instrument-Ladens: cancelled = true");
        check (! hasCancelWarning (*inst), "Flag während des Instrument-Ladens: keine Warnung \"cancelled\"");
        check (inst->missingSamples == 0, "Flag während des Instrument-Ladens: kein Sample als fehlend gezählt");
    }

    // 5. ohne Flag und mit nicht gesetztem Flag: normal laden
    {
        std::atomic<bool> cancel { false };
        MemoryGuard guard;
        guard.cancel = &cancel;
        auto inst = loadInstrumentFromText (sfz, "test.sfz", guard);
        check (! inst->cancelled && (int) inst->regions.size() == argc - 1, "Flag nicht gesetzt: alles geladen");
        auto inst2 = loadInstrumentFromText (sfz, "test.sfz");
        check (! inst2->cancelled && (int) inst2->regions.size() == argc - 1, "ohne Flag (nullptr): alles geladen");
    }

    std::printf ("\n%d Fehler\n", errors);
    return errors == 0 ? 0 : 1;
}
