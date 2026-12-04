// Märmel – SFZ Sample Player
// Copyright (C) 2026 Björn Bojahr – http://www.bjoernbojahr.de/
// SPDX-License-Identifier: AGPL-3.0-or-later
// Additional terms under section 7 of the license (attribution, name): see NOTICE.md
//
// ratechangetest.cpp – Märmel: Lo-Fi nach einem Samplerate-Wechsel (seit 1.0.4, Synth::prepare setzt crushRunning
// zurück). Die DAW ruft bei einem Wechsel prepare mit der neuen Rate auf. Danach muss die Lo-Fi-Kette genau so klingen
// wie bei einem frischen Synth mit dieser Rate – vorher behielten die Emphasis-Filter die Koeffizienten der alten Rate,
// bis Lo-Fi einmal pausierte.
//
// Ablauf je Ratenpaar (alt → neu):
//   A: prepare (alt), Note mit Lo-Fi spielen, prepare (neu), sofort dieselbe Note noch einmal
//   B: frischer Synth, prepare (neu), dieselbe Note
//   Erwartet: Ausgabe von A nach dem Wechsel und B sind bitgleich.
//
// Aufruf (eine Zeile): g++ -std=c++17 -O2 -Wall -Wextra -ISource/engine -ISource
//             tests/ratechangetest.cpp Source/engine/*.cpp Source/engine/exs/*.cpp -o ratechangetest
//         cd tests && ../ratechangetest layer/layer-test.sfz

#include "../Source/engine/Synth.h"
#include "../Source/engine/ExsImport.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>
#if defined (__SSE__) || defined (_M_X64)
 #include <xmmintrin.h>
#endif
using namespace maermel;

namespace
{
    const int kBlock = 256;

    // Einstellungen, die beide Synths gleich bekommen (Lo-Fi deutlich, damit die Emphasis-Filter arbeiten)
    void setUp (Synth& synth, const std::shared_ptr<const Instrument>& inst)
    {
        synth.setFxMode (Synth::FxMode::LoFi);
        synth.setCrush (70.0f);
        synth.setInstrument (inst);
    }

    // Spielt eine Note für 'seconds' und hängt die Ausgabe (links, rechts abwechselnd) an 'out' an
    void playNote (Synth& synth, double sampleRate, double seconds, std::vector<float>& out)
    {
        std::vector<float> l (kBlock), r (kBlock);
        synth.noteOn (60, 100);
        const int total = (int) (seconds * sampleRate);
        for (int done = 0; done < total; done += kBlock)
        {
            std::fill (l.begin(), l.end(), 0.0f);
            std::fill (r.begin(), r.end(), 0.0f);
            synth.render (l.data(), r.data(), kBlock);
            for (int i = 0; i < kBlock; ++i)
            {
                out.push_back (l[(size_t) i]);
                out.push_back (r[(size_t) i]);
            }
        }
        synth.noteOff (60);
    }

    // Lautester Wert – damit sicher ist, dass überhaupt etwas klingt (sonst wäre „gleich“ wertlos)
    float peak (const std::vector<float>& v)
    {
        float p = 0.0f;
        for (float x : v)
            if (x > p) p = x; else if (-x > p) p = -x;
        return p;
    }
}

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::printf ("Aufruf: ratechangetest instrument.sfz\n");
        return 2;
    }
   #if defined (__SSE__) || defined (_M_X64)
    _mm_setcsr (_mm_getcsr() | 0x8040);   // Denormals auf null, wie im Plugin und in sfzrender
   #endif

    std::shared_ptr<const Instrument> inst = loadAnyInstrument (argv[1]);
    if (inst->regions.empty())
    {
        std::printf ("Instrument nicht geladen: %s\n", argv[1]);
        return 2;
    }

    const double pairs[][2] = { { 44100.0, 48000.0 }, { 48000.0, 96000.0 }, { 96000.0, 44100.0 } };
    int errors = 0;
    for (const auto& pair : pairs)
    {
        const double oldRate = pair[0], newRate = pair[1];

        Synth a;
        a.prepare (oldRate);
        setUp (a, inst);
        std::vector<float> before, afterChange;
        playNote (a, oldRate, 0.5, before);
        a.prepare (newRate);                       // Samplerate-Wechsel in der DAW
        playNote (a, newRate, 1.0, afterChange);

        Synth b;
        b.prepare (newRate);
        setUp (b, inst);
        std::vector<float> fresh;
        playNote (b, newRate, 1.0, fresh);

        const bool same = afterChange.size() == fresh.size()
                          && std::memcmp (afterChange.data(), fresh.data(), fresh.size() * sizeof (float)) == 0;
        const bool audible = peak (fresh) > 0.01f && peak (before) > 0.01f;
        std::printf ("%6.0f -> %6.0f Hz: %s (Spitze %.3f)\n", oldRate, newRate,
                     same && audible ? "OK, bitgleich mit frischem Synth" : (audible ? "FEHLER: verschieden" : "FEHLER: still"),
                     (double) peak (fresh));
        if (! same || ! audible)
            ++errors;
    }
    std::printf ("%d Fehler\n", errors);
    return errors == 0 ? 0 : 1;
}
