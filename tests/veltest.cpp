// Märmel – SFZ Sample Player
// Copyright (C) 2026 Björn Bojahr – http://www.bjoernbojahr.de/
// SPDX-License-Identifier: AGPL-3.0-or-later
// Additional terms under section 7 of the license (attribution, name): see NOTICE.md
//
// veltest.cpp – Märmel: zeigt Velocity-Kurve und Offset als Tabelle und prüft, wie der Pfeil von
// Vel Decay beim Ziehen über den Fader anhält (FaderStop.h)
#include "../Source/FaderStop.h"
#include "../Source/VelocityTools.h"
#include <cmath>
#include <cstdio>
#include <initializer_list>
using namespace maermel::velocity;

// Pfeil von beiden Seiten über den Fader ziehen, dreimal hin und zurück: jedes Mal anhalten, nie springen
static int faderStopErrors()
{
    int errors = 0;
    const float fader = 50.0f;
    const int hold = (int) maermel::ui::FaderStop::kHoldPixels;
    for (int direction : { -1, 1 })
    {
        maermel::ui::FaderStop stop;
        const float start = fader - 20.0f * (float) direction;
        float last = start;
        int position = 0;                                     // Weg der Maus ab dem Start
        stop.begin (start, fader);
        for (int round = 0; round < 6; ++round)
        {
            const int step = (round % 2 == 0) ? 1 : -1;       // abwechselnd hin und zurück
            int held = 0;
            for (int i = 0; i < 40 + hold; ++i)               // Pixel für Pixel
            {
                position += step;
                const float y = stop.move (start + (float) (position * direction), fader);
                if (std::fabs (y - last) > 1.001f) ++errors;  // Sprung
                if (std::fabs (y - fader) < 0.001f) ++held;
                last = y;
            }
            if (held != hold + 1) ++errors;                   // Ankunft und die Haltestrecke
        }
        if (std::fabs (last - start) > 0.001f) ++errors;      // wieder am Start: nichts summiert sich auf
    }

    maermel::ui::FaderStop stop;                              // Start am Fader: sofort frei
    stop.begin (fader, fader);
    for (int d = 0; d <= 20; ++d)
        if (std::fabs (stop.move (fader + (float) d, fader) - (fader + (float) d)) > 0.001f) ++errors;
    if (std::fabs (stop.move (fader - 10.0f, fader) - fader) > 0.001f) ++errors;   // zurück darüber: hält an
    return errors;
}

int main()
{
    std::printf ("Kurve      ");
    for (int v : { 1, 10, 20, 40, 64, 90, 110, 127 }) std::printf ("%5d", v);
    std::printf ("   (eingehende Velocity)\n");
    for (float c : { -1.0f, -0.5f, 0.0f, 0.5f, 1.0f })
    {
        std::printf ("%+5.0f      ", c * 100);
        for (int v : { 1, 10, 20, 40, 64, 90, 110, 127 }) std::printf ("%5d", applyCurve (v, c));
        std::printf ("\n");
    }
    std::printf ("\nOffset: 126 + 1 = %d, 127 + 5 = %d, 20 - 32 = %d, 1 - 1 = %d, Velocity 0 (Note aus) + 10 = %d\n",
                 transform (126, 0, 1), transform (127, 0, 5), transform (20, 0, -32), transform (1, 0, -1), transform (0, 0, 10));
    std::printf ("Piano nur unterstes Layer (z. B. 1-60): Offset -67 nicht möglich, -32 → 127 wird %d\n", transform (127, 0, -32));

    const int errors = faderStopErrors();
    std::printf ("Pfeil am Fader: %d Fehler\n", errors);
    return errors == 0 ? 0 : 1;
}
