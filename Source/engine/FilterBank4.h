// Märmel – SFZ Sample Player
// Copyright (C) 2026 Björn Bojahr – http://www.bjoernbojahr.de/
// SPDX-License-Identifier: AGPL-3.0-or-later
// Additional terms under section 7 of the license (attribution, name): see NOTICE.md
//
// FilterBank4.h – Märmel Engine
// Rechnet bis zu vier Filterkanäle gleichzeitig (SSE2 bzw. NEON). Ein Filterkanal ist der linke oder
// rechte Kanal einer Stereo-Stimme oder der einzige Kanal einer Mono-Stimme.
//
// Jede Lane rechnet genau die Schritte von Filter::process in derselben Reihenfolge. Ohne FMA (Intel/AMD-Release:
// x86-64 ohne FMA-Befehle) ist das Ergebnis bitgleich. Auf ARM rechnet die Bank a · b + c als FMA (Vec4MulAdd) und
// Clang fasst im skalaren Code selbst zusammen – beide Wege weichen dort im letzten Bit voneinander ab (um −120 dB,
// im Blindtest nicht unterscheidbar). Bewusst so: auf ARM zählt die Geschwindigkeit.
//
// Kein FMA auf Intel/AMD (Entscheidung): Die Release-Builds zielen auf x86-64 ohne FMA-Befehle (kein -mfma, kein
// AVX2). FMA gibt es erst ab Haswell (2013); ein Build, der es voraussetzt, liefe auf älteren Rechnern nicht – etwa auf
// dem MacBook Air 11" von 2012 mit High Sierra, das als Bühnenrechner im Einsatz ist und unterstützt bleiben soll.
// Umschalten zur Laufzeit (zweiter Codeweg mit FMA, Auswahl nach Prozessor) wurde gemessen und verworfen: FMA nur in
// der Filterbank brachte etwa 4 % (x64, Stereo LP24, 64 Stimmen; 9,5 → 9,1 % eines Kerns), FMA im ganzen Code etwa
// 10 % – das hieße, die ganze Engine doppelt zu übersetzen. AVX2 bringt darüber hinaus nichts (die Bank rechnet vier
// Kanäle). Der zusätzliche Pflege- und Testaufwand lohnt das nicht; Intel bleibt einfach und bitgleich.
// Vec4MulAdd nutzt FMA auf x86 deshalb nur, wenn jemand selbst mit -mfma/AVX2 baut (z. B. zum Testen).
//
// Zustand und Koeffizienten bleiben in den Filter-Objekten der Stimmen. Die Bank lädt sie je Block in
// Vektoren und schreibt den Zustand am Ende zurück; Filter bleibt so die skalare Referenz.
//
// Wann skalar gerechnet wird – nur hier, an einer Stelle (Synth ruft immer nur FilterBank4::process auf):
//   - MAERMEL_SIMD_FILTER = 0: Vergleichs- und Lesefassung (siehe unten).
//   - Nur ein Kanal in der Gruppe: SIMD rechnete drei Platzhalter mit und müsste verschränken und
//     zurückschreiben – kein Gewinn.
//   - Mehr als vier Kanäle oder mehr als 16 Samples: Sicherheitsnetz, kommt bei richtigem Aufruf nicht vor.
//   - Eine Lane blendet gerade den Filtertyp über (5 ms nach dem Umschalten): Dann ändern sich die Mischgewichte
//     in jedem Sample. Die Überblendung bleibt so allein in Filter (keine zweite Fassung dieser Logik), und die
//     SIMD-Schleife kann Gewichte und Bass-Ausgleich einmal je Block laden. Betrifft nur diese Vierergruppe.
// Der skalare Weg ist kein eigenes Filter, sondern Filter::process selbst.

#pragma once

#include "Filter.h"
#include "Vec4.h"

// Schalter für den SIMD-Weg. 1 = vier Kanäle gemeinsam (schnell), 0 = jeder Kanal einzeln über Filter::process,
// also genau die Rechnung bis 1.0.5. Beide Wege liefern bitgleich dasselbe; 0 ist zum Vergleichen und zur
// Fehlersuche gedacht. Kann hier oder von außen gesetzt werden (Projucer: Preprocessor Definitions,
// z. B. MAERMEL_SIMD_FILTER=0). Beide Wege werden immer übersetzt, so veraltet keiner unbemerkt.
#ifndef MAERMEL_SIMD_FILTER
 #define MAERMEL_SIMD_FILTER 1
#endif

namespace maermel
{

struct FilterLane
{
    Filter* filter = nullptr;   // filterL oder filterR einer Stimme
    float* samples = nullptr;   // n Werte, werden an Ort und Stelle gefiltert
};

// softClip für vier Werte. Klemmen auf [-3, 3] ersetzt die beiden if-Abfragen: Bei ±3 ergibt die
// Formel exakt ±1 (3 · 36 / 108), das Ergebnis ist also bitgleich. Der fragliche Wert steht jeweils
// als zweiter Parameter, damit NaN wie im skalaren Code durchgereicht wird (siehe Vec4.h).
inline Vec4 SoftClip4 (const Vec4& x) noexcept
{
    const Vec4 limited = Vec4Min (Vec4Set (3.0f), Vec4Max (Vec4Set (-3.0f), x));
    const Vec4 x2 = limited * limited;
    return limited * (Vec4Set (27.0f) + x2) / (Vec4Set (27.0f) + Vec4Set (9.0f) * x2);
}

class FilterBank4
{
public:
    static constexpr int kMaxBlock = 16;   // Blocklänge der Engine (Synth::render)

    static void process (const FilterLane* lanes, int count, int n, float compensation) noexcept
    {
        if (count <= 0 || n <= 0)
            return;

        // Skalar: SIMD abgeschaltet, eine einzelne Lane (SIMD brächte nichts), ungültige Größen (Sicherheitsnetz)
        // oder eine laufende Überblendung
        if (MAERMEL_SIMD_FILTER == 0 || count == 1 || count > 4 || n > kMaxBlock || anyFading (lanes, count))
        {
            processScalar (lanes, count, n, compensation);
            return;
        }

        // Unbesetzte Lanes rechnen auf einem Platzhalter mit – billiger als ein Sonderfall.
        // Das Ergebnis dieser Lanes wird nicht verwendet.
        Filter spareFilter;
        float spareSamples[kMaxBlock] = {};
        Filter* filters[4];
        float* samples[4];
        for (int l = 0; l < 4; ++l)
        {
            filters[l] = (l < count) ? lanes[l].filter  : &spareFilter;
            samples[l] = (l < count) ? lanes[l].samples : spareSamples;
        }

        // Koeffizienten, Mischung und Zustand je Lane einsammeln (einmal je Block)
        float G[4], oneMinusG[4], G4[4], c0[4], c1[4], c2[4], c3[4], invDen[4], k[4];
        float resGain[4], bass[4];
        float wDry[4], wInput[4], w1[4], w2[4], w3[4], w4[4];
        float st0[4], st1[4], st2[4], st3[4];
        for (int l = 0; l < 4; ++l)
        {
            const Filter& f = *filters[l];
            G[l] = f.G;          oneMinusG[l] = f.oneMinusG;   G4[l] = f.G4;
            c0[l] = f.c0;        c1[l] = f.c1;   c2[l] = f.c2;  c3[l] = f.c3;
            invDen[l] = f.inverseDenominator;
            k[l] = f.k;
            resGain[l] = f.resonanceGain;
            // Ohne Überblendung ist m = current für den ganzen Block. Gleiche Rechenschritte wie in
            // Filter::process, daher derselbe Wert wie dort in jedem Sample.
            bass[l] = f.levelFactor (f.current, compensation);   // Bassausgleich und Korrektur für HP/BP
            wDry[l] = f.current.dry;  wInput[l] = f.current.input;
            w1[l] = f.current.s1;     w2[l] = f.current.s2;   w3[l] = f.current.s3;   w4[l] = f.current.s4;
            st0[l] = f.state[0];      st1[l] = f.state[1];    st2[l] = f.state[2];    st3[l] = f.state[3];
        }

        const Vec4 vG = Vec4Load (G), vOneMinusG = Vec4Load (oneMinusG), vG4 = Vec4Load (G4);
        const Vec4 vc0 = Vec4Load (c0), vc1 = Vec4Load (c1), vc2 = Vec4Load (c2), vc3 = Vec4Load (c3);
        const Vec4 vInvDen = Vec4Load (invDen), vk = Vec4Load (k);
        const Vec4 vResGain = Vec4Load (resGain), vBass = Vec4Load (bass);
        const Vec4 vDry = Vec4Load (wDry), vInput = Vec4Load (wInput);
        const Vec4 vw1 = Vec4Load (w1), vw2 = Vec4Load (w2), vw3 = Vec4Load (w3), vw4 = Vec4Load (w4);
        const Vec4 two = Vec4Set (2.0f);
        Vec4 s0 = Vec4Load (st0), s1 = Vec4Load (st1), s2 = Vec4Load (st2), s3 = Vec4Load (st3);

        // Verschränken: buffer[i * 4 + l] = Sample i von Lane l
        float buffer[kMaxBlock * 4];
        for (int i = 0; i < n; ++i)
            for (int l = 0; l < 4; ++l)
                buffer[i * 4 + l] = samples[l][i];

        for (int i = 0; i < n; ++i)
        {
            const Vec4 x = Vec4Load (buffer + i * 4);

            // Lineare Lösung der Rückkopplung (ZDF) – Reihenfolge wie in Filter::process
            // Vec4MulAdd (a, b, c) = a · b + c, auf ARM als FMA (siehe Vec4.h). Die Additionen laufen in derselben
            // Reihenfolge wie in Filter::process, ohne FMA (Intel/AMD-Release) daher bitgleich.
            const Vec4 S = Vec4MulAdd (vc3, s3, Vec4MulAdd (vc2, s2, Vec4MulAdd (vc1, s1, vc0 * s0)));
            const Vec4 y4estimate = Vec4MulAdd (vG4, x, S) * vInvDen;
            const Vec4 u = SoftClip4 (x - vk * y4estimate);

            // Vier Stufen: y = G·in + (1−G)·s, neuer Zustand s = 2y − s
            const Vec4 y0 = Vec4MulAdd (vG, u,  vOneMinusG * s0);   s0 = two * y0 - s0;
            const Vec4 y1 = Vec4MulAdd (vG, y0, vOneMinusG * s1);   s1 = two * y1 - s1;
            const Vec4 y2 = Vec4MulAdd (vG, y1, vOneMinusG * s2);   s2 = two * y2 - s2;
            const Vec4 y3 = Vec4MulAdd (vG, y2, vOneMinusG * s3);   s3 = two * y3 - s3;

            // Typ-Mischung und Pegelausgleich wie in Filter::process: (gefiltert · resonanceGain) · bass, der trockene
            // Anteil kommt ohne Ausgleich dazu. In der Bank ist vDry immer 0 (Blenden von/zu „kein Filter“ laufen skalar).
            Vec4 filtered = vInput * u;
            filtered = Vec4MulAdd (vw1, y0, filtered);
            filtered = Vec4MulAdd (vw2, y1, filtered);
            filtered = Vec4MulAdd (vw3, y2, filtered);
            filtered = Vec4MulAdd (vw4, y3, filtered);
            Vec4Store (buffer + i * 4, vDry * x + filtered * vResGain * vBass);
        }

        // Zurück in die Puffer der Lanes und Zustand in die Filter schreiben
        for (int i = 0; i < n; ++i)
            for (int l = 0; l < 4; ++l)
                samples[l][i] = buffer[i * 4 + l];

        Vec4Store (st0, s0);  Vec4Store (st1, s1);  Vec4Store (st2, s2);  Vec4Store (st3, s3);
        for (int l = 0; l < count; ++l)
        {
            Filter& f = *lanes[l].filter;
            f.state[0] = st0[l];  f.state[1] = st1[l];  f.state[2] = st2[l];  f.state[3] = st3[l];
        }
    }

private:
    static bool anyFading (const FilterLane* lanes, int count) noexcept
    {
        for (int l = 0; l < count; ++l)
            if (lanes[l].filter->fade < 1.0f)
                return true;
        return false;
    }

    // Referenzweg: genau der Aufruf, den Synth bis 1.0.5 je Sample machte. Langsamer als 1.0.5, weil das Filter hier
    // allein am Stück läuft; in 1.0.5 lief es mitten zwischen der übrigen Arbeit der Stimme, und der Prozessor
    // konnte beides überlappen. Für Vergleich und Fehlersuche gedacht, nicht für die Auslieferung.
    static void processScalar (const FilterLane* lanes, int count, int n, float compensation) noexcept
    {
        for (int l = 0; l < count; ++l)
            for (int i = 0; i < n; ++i)
                lanes[l].samples[i] = lanes[l].filter->process (lanes[l].samples[i], compensation);
    }
};

} // namespace maermel
