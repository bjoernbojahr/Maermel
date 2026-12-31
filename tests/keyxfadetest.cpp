// Märmel – SFZ Sample Player
// Copyright (C) 2026 Björn Bojahr – http://www.bjoernbojahr.de/
// SPDX-License-Identifier: AGPL-3.0-or-later
// Additional terms under section 7 of the license (attribution, name): see NOTICE.md
//
// keyxfadetest.cpp – Märmel: Überblendung nach Tasten (xfin_lokey, xfin_hikey, xfout_lokey, xfout_hikey, xf_keycurve).
// Misst den Pegel je Taste gegen dieselbe Region ohne Überblendung. Aufruf aus dem Ordner tests (braucht layer/layer0.wav).
#include "../Source/engine/Synth.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

using namespace maermel;

namespace
{
int checks = 0, errors = 0;

// Höchster Pegel einer kurz gespielten Note. pitch_keytrack=0: alle Tasten klingen gleich, nur die Blende wirkt.
float peak (const std::string& opcodes, int note, int keyShift = 0, const std::string& control = "")
{
    const std::string text = control + "<region> sample=layer/layer0.wav pitch_keytrack=0 " + opcodes;
    std::shared_ptr<const Instrument> instrument = loadInstrumentFromText (text, "keyxfadetest.sfz");
    if (instrument->regions.size() != 1)
    {
        ++errors;
        std::printf ("FEHLER  layer/layer0.wav nicht gefunden (bitte im Ordner tests starten)\n");
        return -1.0f;
    }
    Synth synth;
    synth.prepare (48000.0);
    synth.setInstrument (instrument);
    synth.setKeyShift (keyShift);
    synth.noteOn (note, 127);
    std::vector<float> left (9600), right (9600);
    synth.render (left.data(), right.data(), (int) left.size());
    float highest = 0.0f;
    for (float x : left)
        highest = std::max (highest, std::fabs (x));
    return highest;
}

void check (const char* what, float is, float expected)
{
    ++checks;
    if (std::fabs (is - expected) <= 0.005f)
        return;
    ++errors;
    std::printf ("FEHLER  %-46s ist %.4f, soll %.4f\n", what, (double) is, (double) expected);
}
} // namespace

int main()
{
    const float full = peak ("", 60);
    if (full <= 0.0f)
        return 1;

    // Einblenden 60 … 64: untere Taste stumm, obere voll, dazwischen gleiche Leistung (Wurzel) bzw. linear
    const std::string in = "xfin_lokey=60 xfin_hikey=64 ";
    const std::string out = "xfout_lokey=60 xfout_hikey=64 ";
    for (int note = 58; note <= 66; ++note)
    {
        const float x = std::min (1.0f, std::max (0.0f, (float) (note - 60) / 4.0f));
        check ("Einblenden, power",  peak (in, note) / full, std::sqrt (x));
        check ("Einblenden, gain",   peak (in + "xf_keycurve=gain", note) / full, x);
        check ("Ausblenden, power",  peak (out, note) / full, std::sqrt (1.0f - x));
        check ("Ausblenden, gain",   peak (out + "xf_keycurve=gain", note) / full, 1.0f - x);
    }
    check ("Notennamen (c4 = 60)",      peak ("xfin_lokey=c4 xfin_hikey=e4", 62) / full, std::sqrt (0.5f));
    check ("octave_offset gilt",        peak ("xfin_lokey=c5 xfin_hikey=e5", 62, 0, "<control> octave_offset=-1 ") / full, std::sqrt (0.5f));
    check ("Key Shift: Auswahl zählt",  peak (in, 64, 2) / full, std::sqrt (0.5f));
    check ("lo = hi: harter Wechsel",   peak ("xfin_lokey=60 xfin_hikey=60", 60) / full, 1.0f);
    check ("darunter stumm",            peak ("xfin_lokey=60 xfin_hikey=60", 59) / full, 0.0f);
    check ("zusammen mit Velocity",     peak (in + "xfin_lovel=0 xfin_hivel=127", 62) / full, std::sqrt (0.5f));
    check ("unlesbare Note",            peak ("xfin_lokey=xyz", 60) / full, 1.0f);

    std::printf ("%d Prüfungen, %d Fehler\n", checks, errors);
    return errors == 0 ? 0 : 1;
}
