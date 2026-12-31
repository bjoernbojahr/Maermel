// Märmel – SFZ Sample Player
// Copyright (C) 2026 Björn Bojahr – http://www.bjoernbojahr.de/
// SPDX-License-Identifier: AGPL-3.0-or-later
// Additional terms under section 7 of the license (attribution, name): see NOTICE.md
//
// startvalues.cpp – Märmel: prüft, welche Startwerte für die Regler aus SFZ-Dateien entstehen (StartValues.h),
// dazu Fader und Pfeil von Vel Decay (Envelope::hardKnob)
#include "../Source/engine/Envelope.h"
#include "../Source/engine/SfzParser.h"
#include "../Source/engine/StartValues.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

using namespace maermel;

namespace
{
int checks = 0, errors = 0;
constexpr float kNone = -99.0f;            // Regler kommt in der Liste nicht vor (behält Märmels Standard)

void check (const char* what, float is, float expected, float tolerance = 0.002f)
{
    ++checks;
    if (std::fabs (is - expected) <= tolerance)
        return;
    ++errors;
    std::printf ("FEHLER  %-52s ist %.4f, soll %.4f\n", what, (double) is, (double) expected);
}

StartValues load (const std::string& sfz)          { return startValuesFromSfz (SfzParser::parse (sfz).sounds); }
StartValues region (const std::string& opcodes)    { return load ("<region> sample=a.wav " + opcodes); }

float value (const StartValues& values, const std::string& id)
{
    float result = kNone;
    for (const auto& v : values)
        if (v.id == id)
            result = v.value;                      // der letzte gilt
    return result;
}

float seconds (const StartValues& values, const std::string& id) { return Envelope::timeFromKnob (value (values, id)); }

float hardSeconds (const StartValues& values, const std::string& fader, const std::string& arrow)
{
    return Envelope::timeFromKnob (Envelope::hardKnob (value (values, fader), value (values, arrow)));
}
} // namespace

int main()
{
    // Nichts angegeben: keine Startwerte, alles bleibt auf Märmels Standard
    check ("ohne Klang-Opcodes", (float) region ("lokey=10 volume=-3").size(), 0.0f);
    check ("leere Datei", (float) load ("").size(), 0.0f);

    // Amp-Hüllkurve: SFZ-Zeit = 80 dB, Märmel = 20 dB
    auto v = region ("ampeg_attack=0.5 ampeg_hold=0.2 ampeg_decay=4 ampeg_sustain=50 ampeg_release=2");
    check ("Attack", seconds (v, "attack"), 0.5f);
    check ("Vel Attack ohne Angabe", value (v, "velattack"), 1.0f);
    check ("Decay = Hold + Decay / 4 x halber Weg", seconds (v, "decay"), 0.7f);
    check ("Sustain", value (v, "sustain"), 0.5f);
    check ("Release", seconds (v, "release"), 0.5f);
    check ("Release 0", value (region ("ampeg_release=0"), "release"), 0.0f);
    check ("Decay über 10 s begrenzt", value (region ("ampeg_decay=100 ampeg_sustain=0"), "decay"), 1.0f);
    check ("nur Release: Attack bleibt Standard", value (region ("ampeg_release=1"), "attack"), kNone);
    check ("volles Sustain: Decay bleibt Standard", value (region ("ampeg_decay=1 ampeg_sustain=100"), "decay"), kNone);
    v = region ("ampeg_attack=1 ampeg_vel2attack=-0.75");
    check ("Attack bei hartem Anschlag kürzer", hardSeconds (v, "attack", "velattack"), 0.25f);
    check ("Attack hart nie länger", value (region ("ampeg_attack=1 ampeg_vel2attack=1"), "velattack"), 1.0f);
    check ("Attack hart nie unter 0", value (region ("ampeg_attack=1 ampeg_vel2attack=-5"), "velattack"), 0.0f);
    check ("Dynamik 100 %", value (region ("amp_veltrack=100"), "velocity"), 30.0f);
    check ("Dynamik 50 %", value (region ("amp_veltrack=50"), "velocity"), 15.0f);
    check ("Dynamik negativ", value (region ("amp_veltrack=-50"), "velocity"), 0.0f);
    check ("Pitch Bend", value (region ("bend_up=700"), "pitchbend"), 7.0f);
    check ("Pitch Bend begrenzt", value (region ("bend_up=2400"), "pitchbend"), 12.0f);

    // Filter
    v = region ("cutoff=1000 fil_type=lpf_4p resonance=8 fil_keytrack=50 fil_veltrack=4200 fileg_depth=3600 fileg_vel2depth=-1200");
    check ("Cutoff", 20.0f * std::pow (2.0f, 10.0f * value (v, "cutoff")), 1000.0f, 1.0f);
    check ("LPF24", value (v, "filtertype"), 2.0f);
    check ("Resonanz LPF24", value (v, "resonance"), 0.29f);
    check ("Filter Key", value (v, "filterkey"), 0.5f);
    check ("Filter Vel", value (v, "filtervelcutoff"), 0.5f);
    check ("Filter Env", value (v, "filterenv"), 0.3f);
    check ("Filter Vel Env", value (v, "filtervel"), -0.1f);
    check ("ohne fil_type: LPF12", value (region ("cutoff=500"), "filtertype"), 1.0f);
    check ("Resonanz LPF12", value (region ("cutoff=500 resonance=6"), "resonance"), 0.2f);
    check ("Resonanz zu hoch", value (region ("cutoff=500 resonance=90"), "resonance"), 0.72f);
    check ("keine Resonanz angegeben", value (region ("cutoff=500"), "resonance"), kNone);
    check ("Highpass", value (region ("cutoff=500 fil_type=hpf_2p"), "filtertype"), 3.0f);
    check ("Bandpass", value (region ("cutoff=500 fil_type=bpf_2p"), "filtertype"), 4.0f);
    check ("1-poliger Tiefpass", value (region ("cutoff=500 fil_type=lpf_1p"), "filtertype"), 1.0f);
    check ("Bandsperre gibt es nicht", value (region ("cutoff=500 fil_type=brf_2p"), "cutoff"), kNone);
    check ("ohne cutoff kein Filter", (float) region ("fil_type=hpf_2p resonance=9 fileg_depth=2400 fil_veltrack=100").size(), 0.0f);

    // Filterhüllkurve
    v = region ("cutoff=500 fileg_depth=3600");
    check ("nur Stärke: Sustain voll (SFZ-Standard)", value (v, "fsustain"), 1.0f);
    check ("nur Stärke: Attack 0", value (v, "fattack"), 0.0f);
    check ("nur Stärke: Release 0", value (v, "frelease"), 0.0f);
    v = region ("cutoff=500 fileg_decay=4 fileg_sustain=0");
    check ("ohne Stärke: Filter Env bleibt 0", value (v, "filterenv"), kNone);
    check ("ohne Stärke: Zeit steht trotzdem", seconds (v, "fdecay"), 1.0f);
    check ("ohne Stärke: Release bleibt Standard", value (v, "frelease"), kNone);
    v = region ("cutoff=500 fileg_depth=3600 fileg_decay=2 fileg_sustain=0 fileg_vel2decay=2");
    check ("Filter Decay leise", seconds (v, "fdecay"), 0.5f);
    check ("Filter Decay hart länger", hardSeconds (v, "fdecay", "fveldecay"), 1.0f);
    v = region ("cutoff=500 fileg_depth=3600 fileg_decay=2 fileg_sustain=0 fileg_vel2decay=-1");
    check ("Filter Decay hart kürzer", hardSeconds (v, "fdecay", "fveldecay"), 0.25f);

    // Dasselbe beim Amp Decay
    v = region ("ampeg_decay=2 ampeg_sustain=0 ampeg_vel2decay=2");
    check ("Amp Decay leise", seconds (v, "decay"), 0.5f);
    check ("Amp Decay hart länger", hardSeconds (v, "decay", "veldecay"), 1.0f);
    v = region ("ampeg_decay=2 ampeg_sustain=0 ampeg_vel2decay=-1");
    check ("Amp Decay hart kürzer", hardSeconds (v, "decay", "veldecay"), 0.25f);
    v = region ("ampeg_decay=0 ampeg_sustain=0 ampeg_vel2decay=4");
    check ("Amp Decay leise 0", value (v, "decay"), 0.0f);
    check ("Amp Decay leise 0, hart 1 s", hardSeconds (v, "decay", "veldecay"), 1.0f);
    check ("Amp Decay ohne Velocity: Pfeil auf dem Fader", value (region ("ampeg_decay=2 ampeg_sustain=0"), "veldecay"), 1.0f);

    // Kurze Namen (Dimension Pro)
    v = region ("cutoff=500 fil_depth=2400 fil_attack=1 amp_attack=0.3 amp_release=4");
    check ("fil_depth", value (v, "filterenv"), 0.2f);
    check ("fil_attack", seconds (v, "fattack"), 1.0f);
    check ("amp_attack", seconds (v, "attack"), 0.3f);
    check ("amp_release", seconds (v, "release"), 1.0f);

    // LFOs: Fader links = Poly-LFO, Weg quadratisch
    v = region ("pitchlfo_depth=0 pitchlfo_depthcc1=48 pitchlfo_freq=5 pitchlfo_delay=0.5");
    check ("Vibrato: Tiefe", 1200.0f * value (v, "lfopitch") * value (v, "lfopitch"), 48.0f, 0.1f);
    check ("Vibrato: Poly-LFO", value (v, "lfopitch") < 0.0f ? 1.0f : 0.0f, 1.0f);
    check ("Vibrato: nur übers Rad", value (v, "wheelpitch"), 1.0f);
    check ("Vibrato: Rate", 0.05f * std::pow (600.0f, value (v, "plforate")), 5.0f, 0.01f);
    check ("Vibrato: Delay", seconds (v, "plfodelay"), 0.5f);
    v = region ("amplfo_depth=3 amplfo_freq=2");
    check ("Tremolo: gleiche Schwankung (6 dB)", 1.0f - std::pow (value (v, "lfovolume"), 2.0f), 0.501f);
    check ("Tremolo: Rad ohne Wirkung", value (v, "wheelamp"), 0.0f);
    v = region ("cutoff=500 fillfo_depth=1200 fillfo_freq=1 pitchlfo_depth=10 pitchlfo_freq=6");
    check ("LFO auf Filter", value (v, "lfofilter"), -0.5f);
    check ("Rate vom ersten Ziel (Tonhöhe)", 0.05f * std::pow (600.0f, value (v, "plforate")), 6.0f, 0.01f);
    check ("LFO mit 0 Hz bewegt nichts", value (region ("pitchlfo_depth=50 pitchlfo_freq=0"), "lfopitch"), kNone);
    check ("Rate ohne Tiefe: nichts", (float) region ("pitchlfo_freq=5").size(), 0.0f);

    // Mehrere Regionen: Mitte je Wert, bei gerader Anzahl die untere
    const std::string two = "<region> sample=a.wav ampeg_attack=1 <region> sample=b.wav ampeg_attack=3";
    check ("zwei Regionen: unterer Wert", seconds (load (two), "attack"), 1.0f);
    check ("drei Regionen: Mitte", seconds (load (two + " <region> sample=c.wav ampeg_attack=9"), "attack"), 3.0f);
    check ("fehlt teilweise: SFZ-Standard zählt mit",
           value (load ("<region> sample=a.wav <region> sample=b.wav <region> sample=c.wav ampeg_attack=2"), "attack"), 0.0f);
    check ("Cutoff teilweise: übrige gelten als offen",
           value (load ("<region> sample=a.wav <region> sample=b.wav <region> sample=c.wav cutoff=200"), "cutoff"), 1.0f);
    check ("Highpass teilweise: übrige gelten als offen",
           value (load ("<region> sample=a.wav <region> sample=b.wav <region> sample=c.wav cutoff=200 fil_type=hpf_2p"), "cutoff"), 0.0f);
    check ("häufigster Filtertyp",
           value (load ("<region> sample=a.wav cutoff=99 fil_type=lpf_4p <region> sample=b.wav cutoff=99 fil_type=bpf_2p "
                        "<region> sample=c.wav cutoff=99 fil_type=lpf_4p"), "filtertype"), 2.0f);
    check ("Release-Regionen zählen nicht",
           seconds (load ("<region> sample=a.wav ampeg_release=4 <region> sample=b.wav trigger=release ampeg_release=0 "
                          "<region> sample=c.wav trigger=release ampeg_release=0"), "release"), 1.0f);

    // Vererbung, Unsinnswerte, Meldungen
    v = load ("<global> ampeg_release=4 ampeg_attack=2 <group> ampeg_attack=1 <region> sample=a.wav <region> sample=b.wav");
    check ("aus <global>", seconds (v, "release"), 1.0f);
    check ("<group> gewinnt", seconds (v, "attack"), 1.0f);
    check ("unlesbarer Wert zählt nicht", value (region ("ampeg_attack=abc cutoff=nan"), "attack"), kNone);
    check ("negative Zeit", value (region ("ampeg_attack=-3"), "attack"), 0.0f);
    for (const auto& x : region ("ampeg_attack=1e30 cutoff=1e30 resonance=-1e30 fil_veltrack=1e30 pitchlfo_depth=1e30 pitchlfo_freq=1e30 bend_up=-1e30"))
        check (("endlich: " + x.id).c_str(), std::isfinite (x.value) ? 1.0f : 0.0f, 1.0f);
    const auto parsed = SfzParser::parse ("<region> sample=a.wav cutoff=500 fil_type=lpf_2p ampeg_attack=1 ampeg_delay=1");
    check ("nur ampeg_delay gilt noch als ignoriert", (float) parsed.ignoredOpcodes.size(), 1.0f);
    check ("keine Warnungen", (float) parsed.warnings.size(), 0.0f);

    // Fader und Pfeil: hin und zurück, unter, auf und über dem Fader, auch bei Fader 0
    check ("Pfeil auf dem Fader", Envelope::hardKnob (0.4f, 1.0f), 0.4f);
    check ("Pfeil halb darunter", Envelope::hardKnob (0.4f, 0.5f), 0.2f);
    check ("Pfeil ganz oben", Envelope::hardKnob (0.4f, 2.0f), 1.0f);
    check ("Fader 0, Pfeil darüber", Envelope::hardKnob (0.0f, 1.5f), 0.5f);
    for (int f = 0; f <= 20; ++f)
        for (int h = 0; h <= 20; ++h)
        {
            const float fader = (float) f / 20.0f, hard = (float) h / 20.0f;
            check ("hin und zurück", Envelope::hardKnob (fader, Envelope::arrowFromHardKnob (fader, hard)), hard, 0.0001f);
        }

    std::printf ("%d Prüfungen, %d Fehler\n", checks, errors);
    return errors == 0 ? 0 : 1;
}
