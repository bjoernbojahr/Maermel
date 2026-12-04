// Märmel – SFZ Sample Player
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// voicebench.cpp – Märmel: wiederholbare Messung der Stimmen-Schleife (Engine ohne JUCE).
//
// Spielt eine feste Anzahl Noten (Standard 64) über einen weiten Tastenbereich, hält sie die ganze Messzeit über und
// misst nur die Rechenzeit von Synth::render. Jede Messung läuft mehrmals; ausgegeben wird der schnellste Lauf (der
// am wenigsten von anderen Programmen gestörte). Dazu eine Prüfsumme über alle Ausgabewerte: Zwei Fassungen der
// Engine rechnen genau dann bitgleich, wenn die Prüfsummen gleich sind.
//
// Aufruf (eine Zeile): g++ -std=c++17 -O2 -DNDEBUG -I<quelle>/Source/engine -I<quelle>/Source voicebench.cpp
//                      <quelle>/Source/engine/*.cpp <quelle>/Source/engine/exs/*.cpp -o voicebench
//         ./voicebench instrument.sfz [filtertyp 0..4] [drive 0..1] [sekunden] [stimmen]
//         filtertyp: 0 aus, 1 LP12, 2 LP24, 3 HP, 4 BP

#include "Synth.h"
#include "ExsImport.h"
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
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
    const double kRate = 48000.0;

    // Prüfsumme (FNV-1a über die Bits der float-Werte): ändert sich bei jeder noch so kleinen Abweichung
    struct Checksum
    {
        uint64_t h = 1469598103934665603ull;
        void add (float x)
        {
            uint32_t u;
            std::memcpy (&u, &x, 4);
            for (int k = 0; k < 4; ++k)
            {
                h ^= (u >> (8 * k)) & 0xFFu;
                h *= 1099511628211ull;
            }
        }
    };

    struct Result { double seconds; uint64_t checksum; };

    Result runOnce (const std::shared_ptr<const Instrument>& inst, int filterType, float drive, double seconds, int voices)
    {
        Synth synth;
        synth.prepare (kRate);
        synth.setVoiceMode (Synth::VoiceMode::Poly, voices);
        synth.setFilterType ((FilterType) filterType);
        synth.setFilterCutoff (0.6f);
        synth.setDrive (drive);
        synth.setInstrument (inst);

        // Noten auf allen Tasten von 30 an (Halbtonschritte): jede Stimme hat eine andere, krumme Schrittweite
        for (int i = 0; i < voices; ++i)
            synth.noteOn (30 + i, 100);

        std::vector<float> l ((size_t) kBlock), r ((size_t) kBlock);
        Checksum sum;
        const int blocks = (int) (seconds * kRate / kBlock);

        const auto start = std::chrono::steady_clock::now();
        for (int b = 0; b < blocks; ++b)
        {
            std::fill (l.begin(), l.end(), 0.0f);
            std::fill (r.begin(), r.end(), 0.0f);
            synth.render (l.data(), r.data(), kBlock);
            // Prüfsumme nur über jeden 16. Block: hält die Messung schlank, erkennt Abweichungen trotzdem sicher
            // (eine Abweichung wirkt in Hüllkurve, Filter und Position über viele Blöcke weiter)
            if ((b & 15) == 0)
                for (int i = 0; i < kBlock; ++i)
                {
                    sum.add (l[(size_t) i]);
                    sum.add (r[(size_t) i]);
                }
        }
        const auto end = std::chrono::steady_clock::now();
        return { std::chrono::duration<double> (end - start).count(), sum.h };
    }
}

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::printf ("Aufruf: voicebench instrument.sfz [filtertyp 0..4] [drive 0..1] [sekunden] [stimmen]\n");
        return 2;
    }
   #if defined (__SSE__) || defined (_M_X64)
    _mm_setcsr (_mm_getcsr() | 0x8040);   // Denormals auf null, wie im Plugin
   #endif
    const int filterType = argc > 2 ? std::atoi (argv[2]) : 0;
    const float drive    = argc > 3 ? (float) std::atof (argv[3]) : 0.0f;
    const double seconds = argc > 4 ? std::atof (argv[4]) : 10.0;
    const int voices     = argc > 5 ? std::atoi (argv[5]) : 64;

    std::shared_ptr<const Instrument> inst = loadAnyInstrument (argv[1]);
    if (inst->regions.empty())
    {
        std::printf ("Instrument nicht geladen: %s\n", argv[1]);
        return 2;
    }

    const int runs = 5;
    double best = 1.0e9;
    uint64_t checksum = 0;
    for (int i = 0; i < runs; ++i)
    {
        const Result res = runOnce (inst, filterType, drive, seconds, voices);
        best = std::min (best, res.seconds);
        if (i > 0 && res.checksum != checksum)
            std::printf ("WARNUNG: Läufe nicht gleich (Engine nicht deterministisch?)\n");
        checksum = res.checksum;
    }
    // Last: Rechenzeit im Verhältnis zur gespielten Zeit (100 % = ein ganzer Kern)
    std::printf ("%-16s Filter %d Drive %.1f %d Stimmen: %.3f s für %.0f s Audio = %5.2f %% eines Kerns, Prüfsumme %016llx\n",
                 argv[1], filterType, (double) drive, voices, best, seconds, 100.0 * best / seconds,
                 (unsigned long long) checksum);
    return 0;
}
