// Märmel – SFZ Sample Player
// Copyright (C) 2026 Björn Bojahr – http://www.bjoernbojahr.de/
// SPDX-License-Identifier: AGPL-3.0-or-later
// Additional terms under section 7 of the license (attribution, name): see NOTICE.md
//
// FaderStop.h – Märmel
// Hält den Pfeil von Vel Decay beim Ziehen über den Fader jedes Mal kurz an, wie eine Gangschaltung. So trifft man
// den Fader leicht, ohne eine normale Rastung: Die sinnvollen Werte liegen oft dicht daneben und müssen fein
// einstellbar bleiben. Ohne JUCE, damit es sich einzeln testen lässt.

#pragma once

#include <cmath>

namespace maermel::ui
{

struct FaderStop
{
    static constexpr float kHoldPixels  = 30.0f;  // so lange steht der Pfeil (in Punkten, wächst mit der GUI-Größe)
    static constexpr float kStartRadius = 5.0f;   // halbe Höhe des Pfeils: Wer ihn dort greift, startet „am Fader“

    // Maustaste gedrückt. y wächst nach unten.
    void begin (float mouseY, float faderY) noexcept
    {
        atFader = std::fabs (mouseY - faderY) <= kStartRadius;   // Start am Fader: in beide Richtungen sofort frei
        startedAbove = mouseY < faderY;
    }

    // Lage des Pfeils zur Mausposition
    float move (float mouseY, float faderY) noexcept
    {
        if (atFader)
        {
            if (std::fabs (mouseY - faderY) <= kStartRadius)
                return mouseY;
            atFader = false;                      // jetzt steht fest, von welcher Seite er zurückkommt
            startedAbove = mouseY < faderY;
        }

        // Weg der Maus über den Fader hinaus, gesehen von der Startseite
        const float beyond = startedAbove ? mouseY - faderY : faderY - mouseY;
        if (beyond <= 0.0f)
            return mouseY;                        // auf der Startseite
        if (beyond < kHoldPixels)
            return faderY;                        // anhalten, auf dem Hin- und auf dem Rückweg

        // Ohne Sprung weiter: Der Mausweg, den das Anhalten verbraucht hat, wird abgezogen
        return startedAbove ? mouseY - kHoldPixels : mouseY + kHoldPixels;
    }

private:
    bool atFader = false;                         // am Fader gestartet und noch nicht weggezogen
    bool startedAbove = false;
};

} // namespace maermel::ui
