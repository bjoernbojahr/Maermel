// Märmel – SFZ Sample Player
// Copyright (C) 2026 Björn Bojahr – http://www.bjoernbojahr.de/
// SPDX-License-Identifier: AGPL-3.0-or-later
// Additional terms under section 7 of the license (attribution, name): see NOTICE.md
//
// FilterBankTest.cpp – prüft FilterBank4 gegen Filter::process.
//
// Zwei Prüfarten, je nach Plattform:
//   - Ohne FMA (Intel/AMD, Build ohne -mfma/AVX2 – so wie die Release-Builds): Ergebnis muss BITGLEICH sein.
//   - Mit FMA (ARM, oder x86 mit -mfma): Die Bank rechnet a · b + c als FMA, der skalare Weg so, wie der Compiler
//     zusammenfasst – Abweichungen im letzten Bit sind dort gewollt. Damit sie sich bei hoher Resonanz nicht über
//     viele Blöcke aufschaukeln (Selbstoszillation reagiert auf kleinste Unterschiede mit Phasenverschiebung), startet
//     die Bank jeden Block mit dem Zustand der Referenz. Geprüft wird die Abweichung je Block, relativ zum Signal;
//     Grenze: 80 dB darunter (gemessen typisch um −130 dB).
// Zufällige Blocklängen 1 … 16 (wie bei geteilten Blöcken an MIDI-Ereignissen), Cutoff je Lane,
// Resonanz je Block, gelegentliche Typwechsel (skalarer Überblendungsweg) und laute Stellen,
// an denen softClip begrenzt.

#include "../Source/engine/FilterBank4.h"

#include <algorithm>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace
{
uint32_t rngState = 0x12345678u;

float random01()   // xorshift32, 0 … <1
{
    rngState ^= rngState << 13;
    rngState ^= rngState >> 17;
    rngState ^= rngState << 5;
    return (float) (rngState >> 8) * (1.0f / 16777216.0f);
}

bool sameBits (float a, float b)
{
    if (std::isnan (a) && std::isnan (b))
        return true;   // NaN-Bitmuster können sich unterscheiden, beide sind "kein Wert"
    uint32_t bitsA = 0, bitsB = 0;
    std::memcpy (&bitsA, &a, sizeof bitsA);
    std::memcpy (&bitsB, &b, sizeof bitsB);
    return bitsA == bitsB;
}

#if defined (MAERMEL_VEC4_FMA)
constexpr bool kBitExact = false;
#else
constexpr bool kBitExact = true;
#endif
constexpr double kToleranceDb = -80.0;   // nur ohne kBitExact: erlaubte Abweichung relativ zum Signal
} // namespace

int main()
{
    using namespace maermel;
    const double sampleRate = 44100.0;
    long long checked = 0, mismatches = 0;
    double worstDb = -400.0;   // größte gemessene Abweichung relativ zum Signal (nur mit FMA)
    std::printf ("Pruefart: %s\n", kBitExact ? "bitgleich (ohne FMA)" : "Toleranz (mit FMA, -80 dB)");

    for (int run = 0; run < 200; ++run)
    {
        const int laneCount = 1 + run % 4;
        Filter reference[4], banked[4];
        FilterType type = (FilterType) (1 + run % 4);
        for (int l = 0; l < laneCount; ++l)
        {
            reference[l].prepare (sampleRate);  reference[l].start (type);
            banked[l].prepare (sampleRate);     banked[l].start (type);
        }

        for (int block = 0; block < 2000; ++block)
        {
            const int n = 1 + (int) (random01() * 16.0f);

            if (random01() < 0.003f)   // Typwechsel → 5 ms Überblendung
            {
                type = (FilterType) (int) (random01() * 5.0f);
                for (int l = 0; l < laneCount; ++l)
                {
                    reference[l].setType (type);
                    banked[l].setType (type);
                }
            }

            const auto resonance = Filter::resonanceInfo (random01());
            for (int l = 0; l < laneCount; ++l)
            {
                const float hz = 20.0f * std::exp2 (random01() * 10.0f);
                reference[l].setCutoff (hz, resonance);
                banked[l].setCutoff (hz, resonance);
            }

            float a[4][16], b[4][16];
            const float amplitude = (random01() < 0.1f) ? 20.0f : 1.0f;   // laut: softClip begrenzt
            for (int l = 0; l < laneCount; ++l)
                for (int i = 0; i < n; ++i)
                    a[l][i] = b[l][i] = (random01() * 2.0f - 1.0f) * amplitude;
            float inputPeak[4] = { 0.0f, 0.0f, 0.0f, 0.0f };   // Bezugspegel für die Toleranz (siehe unten)
            for (int l = 0; l < laneCount; ++l)
                for (int i = 0; i < n; ++i)
                    inputPeak[l] = std::max (inputPeak[l], std::fabs (a[l][i]));

            if (! kBitExact)
                for (int l = 0; l < laneCount; ++l)
                    banked[l] = reference[l];   // gleicher Startzustand je Block (siehe oben)

            for (int l = 0; l < laneCount; ++l)
                for (int i = 0; i < n; ++i)
                    a[l][i] = reference[l].process (a[l][i], Filter::kBassCompensation);

            FilterLane lanes[4];
            for (int l = 0; l < laneCount; ++l)
                lanes[l] = { &banked[l], b[l] };
            FilterBank4::process (lanes, laneCount, n, Filter::kBassCompensation);

            for (int l = 0; l < laneCount; ++l)
            {
                if (kBitExact)
                {
                    for (int i = 0; i < n; ++i)
                    {
                        ++checked;
                        if (! sameBits (a[l][i], b[l][i]) && mismatches++ < 10)
                            std::printf ("Abweichung: Lauf %d, Block %d, Lane %d, Sample %d: %.9g / %.9g\n",
                                         run, block, l, i, (double) a[l][i], (double) b[l][i]);
                    }
                    continue;
                }

                // Mit FMA: größte Abweichung im Block relativ zum Signalpegel. Bezug ist der größere Wert aus Eingang und
                // Ausgang – ein einzelnes Ausgangssample nahe null (Nulldurchgang) wäre sonst ein irreführender Maßstab.
                double peak = std::max (1.0e-6, (double) inputPeak[l]), diff = 0.0;
                for (int i = 0; i < n; ++i)
                {
                    ++checked;
                    peak = std::max (peak, std::fabs ((double) a[l][i]));
                    diff = std::max (diff, std::fabs ((double) a[l][i] - (double) b[l][i]));
                }
                const double db = (diff > 0.0) ? 20.0 * std::log10 (diff / peak) : -400.0;
                worstDb = std::max (worstDb, db);
                if (db > kToleranceDb && mismatches++ < 10)
                    std::printf ("Zu grosse Abweichung: Lauf %d, Block %d, Lane %d: %.1f dB\n", run, block, l, db);
            }
        }
    }

    std::printf ("%lld Werte geprueft, %lld Abweichungen\n", checked, mismatches);
    if (! kBitExact)
        std::printf ("Groesste Abweichung je Block: %.1f dB relativ zum Signal\n", worstDb);
    return mismatches == 0 ? 0 : 1;
}
