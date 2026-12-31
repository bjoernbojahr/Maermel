// Märmel – SFZ Sample Player
// Copyright (C) 2026 Björn Bojahr – http://www.bjoernbojahr.de/
// SPDX-License-Identifier: AGPL-3.0-or-later
// Additional terms under section 7 of the license (attribution, name): see NOTICE.md
//
// StartValues.cpp – Märmel Engine

#include "StartValues.h"
#include "Envelope.h"
#include "Synth.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace maermel
{
namespace
{

constexpr float kLongestTime  = 10.0f;     // Zeitregler (Attack, Decay, Release, LFO-Delay) enden bei 10 s
constexpr float kLongestGlide = 5.0f;      // Glide endet bei 5 s

// Filtertypen wie im Regler „Filter Type“
constexpr float kNoFilter = 0.0f, kLowpass12 = 1.0f, kLowpass24 = 2.0f, kHighpass = 3.0f, kBandpass = 4.0f;

float limit (float v, float lo, float hi) { return std::min (hi, std::max (lo, v)); }

// Zeit → Stellung eines Zeitreglers (Umkehrung von Envelope::timeFromKnob)
float knobFromSeconds (float seconds, float longest)
{
    return std::pow (limit (seconds / longest, 0.0f, 1.0f), 1.0f / Envelope::kTimeCurveExponent);
}

// Frequenz → Stellung des Rate-Reglers. 0 bedeutet dort Stillstand (DC), ein sehr langsamer LFO bleibt knapp darüber.
float knobFromLfoHertz (float hertz)
{
    return limit (std::log (std::max (hertz, 0.05f) / 0.05f) / std::log (600.0f), 0.01f, 1.0f);
}

// Attack bei leisem und hartem Anschlag → Regler Attack und Vel Attack. Hart kann in Märmel nur kürzer sein;
// wäre es länger, gilt das normale Attack ohne Wirkung der Velocity.
void addAttack (StartValues& out, float softSeconds, float hardSeconds, const char* knobId, const char* velocityId)
{
    const float soft = knobFromSeconds (softSeconds, kLongestTime);
    const float hard = knobFromSeconds (hardSeconds, kLongestTime);
    out.push_back ({ knobId, soft });
    out.push_back ({ velocityId, hard < soft ? hard / soft : 1.0f });
}

// Decay bei leisem und hartem Anschlag → Fader und Pfeil (hier darf hart auch länger sein)
void addDecay (StartValues& out, float softSeconds, float hardSeconds, const char* knobId, const char* velocityId)
{
    const float fader = knobFromSeconds (softSeconds, kLongestTime);
    const float hard  = knobFromSeconds (hardSeconds, kLongestTime);
    out.push_back ({ knobId, fader });
    out.push_back ({ velocityId, Envelope::arrowFromHardKnob (fader, hard) });
}

// LFO auf ein Ziel: Tiefe als Anteil von Märmels größter Tiefe (0 … 1), ohne und mit voll aufgedrehtem Modulationsrad.
// Der Fader rechnet quadratisch, links steht der Poly-LFO, rechts der Mono-LFO. Gibt false zurück, wenn nichts wirkt.
bool addLfoRoute (StartValues& out, const char* knobId, const char* wheelId, float fixed, float withWheel, bool poly)
{
    const float most = std::max (fixed, withWheel);
    if (most <= 0.0f)
        return false;
    out.push_back ({ knobId, std::sqrt (most) * (poly ? -1.0f : 1.0f) });
    out.push_back ({ wheelId, withWheel > fixed ? 1.0f - fixed / withWheel : 0.0f });
    return true;
}

// ---------------------------------------------------------------------------
// EXS24

// Modulation aus dem EXS24
struct Modulation { int target, source, via; float low, high; bool inverted; };

constexpr int kSourceVelocity = -3, kSourceLfo2 = -11, kSourceLfo1 = -12, kSourceFilterEnvelope = -14, kSourceFixed = -16;
constexpr int kViaNone = -1, kViaWheel = 1;
constexpr int kTargetStart = 4, kTargetPitch = 6, kTargetCutoff = 8, kTargetVolume = 10;
constexpr int kTargetFilterAttack = 20, kTargetFilterDecay = 21, kTargetAmpAttack = 24, kTargetAmpDecay = 25;
constexpr int kTargetPan = 1000;           // eigene Nummer für Panorama

// Filterhüllkurve aus EXS24 an Märmel angleichen
constexpr float kFilterDecayFactor = 1.4f;

float exsSeconds (int raw)
{
    return 10.0f * std::pow (limit ((float) raw / 127.0f, 0.0f, 1.0f), 4.0f);
}

float exsLevel (int raw)
{
    const float x = limit ((float) raw / 127.0f, 0.0f, 1.0f);
    return x * x;
}

// Attack-Kurve aus EXS24 umrechnen
float attackCurveFactor (int curve)
{
    const float amount = 1.0f + std::fabs (limit ((float) curve, -99.0f, 99.0f)) / 10.0f;
    const float a = curve >= 0 ? amount : 1.0f / amount;
    return 2.0f * a / (1.0f + a);
}

// Modulationen auslesen
std::vector<Modulation> readModulations (const exs::Settings& s)
{
    std::vector<Modulation> list;
    if (s.has (71))
    {
        const int lfoPitch  = s.get (47, 0) == 0 ? kSourceLfo1 : kSourceLfo2;
        const int lfoFilter = s.get (48, 1) == 0 ? kSourceLfo1 : kSourceLfo2;
        const int lfoVolume = s.get (49, 1) == 0 ? kSourceLfo1 : kSourceLfo2;
        const float velocityToCutoff = (float) s.get (86, 0) / 1000.0f;
        list.push_back ({ kTargetPitch,  lfoPitch,  kViaWheel, (float) s.get (70, 0) / 127.0f, (float) s.get (71, 0) / 127.0f, false });
        list.push_back ({ kTargetCutoff, lfoFilter, kViaWheel, (float) s.get (53, 0) / 128.0f, (float) s.get (52, 0) / 128.0f, false });
        list.push_back ({ kTargetCutoff, kSourceFilterEnvelope, kSourceVelocity,
                          (float) s.get (55, 0) / 100.0f, (float) s.get (54, 0) / 100.0f, false });
        list.push_back ({ kTargetCutoff, kSourceVelocity, kViaNone, velocityToCutoff, velocityToCutoff, false });
        if (s.get (94, 0) != 0 || s.get (93, 0) != 0)
            list.push_back ({ kTargetStart, kSourceFixed, kSourceVelocity,
                              (float) s.get (94, 0) / 127.0f, (float) s.get (93, 0) / 127.0f, true });
        const int fixed = s.get (59, 0), wheel = s.get (58, 0);
        const bool pan = fixed < 0 || wheel < 0;
        list.push_back ({ pan ? kTargetPan : kTargetVolume, lfoVolume, kViaWheel,
                          (float) std::abs (fixed) / 100.0f, (float) std::abs (wheel) / 100.0f, false });
        return list;
    }
    for (int slot = 0; slot < 10; ++slot)
    {
        const int first = 173 + 6 * slot;
        const int target = s.get (first, 0);
        if (target == 0 || s.get (244 + slot, 0) != 0)
            continue;                              // unbenutzt oder abgeschaltet
        const int via = s.get (first + 2, kViaNone);
        const float low = (float) s.get (first + 3, 0) / 1000.0f;
        const float high = via == kViaNone ? low : (float) s.get (first + 4, 0) / 1000.0f;
        list.push_back ({ target, s.get (first + 1, 0), via, low, high, s.get (233 + slot, 0) != 0 });
    }
    return list;
}

// Zeiten für leisen und harten Anschlag
struct VelocityTimes { float soft, hard; };

VelocityTimes withVelocity (VelocityTimes times, const std::vector<Modulation>& modulations, int target)
{
    for (const auto& m : modulations)
    {
        if (m.source != kSourceVelocity || m.target != target)
            continue;
        const float extra = std::copysign (10.0f * std::pow (std::fabs (m.low), 4.0f), m.low);
        float& changed = m.inverted ? times.soft : times.hard;
        changed = std::max (0.0f, changed + extra);
    }
    return times;
}

// Attack auslesen und umrechnen
void addExsAttack (StartValues& out, const exs::Settings& s, const std::vector<Modulation>& modulations,
                   int hardNumber, int softNumber, int target, const char* knobId, const char* velocityId)
{
    if (! s.has (hardNumber) && ! s.has (softNumber))
        return;
    const float hard = exsSeconds (s.get (hardNumber, s.get (softNumber, 0)));
    const float soft = exsSeconds (s.get (softNumber, s.get (hardNumber, 0)));
    const VelocityTimes times = withVelocity ({ soft, hard }, modulations, target);
    const float curve = attackCurveFactor (s.get (91, 0));
    addAttack (out, times.soft * curve, times.hard * curve, knobId, velocityId);
}

// Filtertyp auslesen und umrechnen
float exsFilterType (const exs::Settings& s)
{
    if (s.get (389, 0) > 24)
        return kNoFilter;                          // gibt es in Märmel nicht

    int type = s.get (243, 0);
    if (s.has (28))
        type = std::min (2, s.get (28, 0));
    else if (type == 0 && (s.get (389, 0) == 1 || s.get (389, 0) == 2))
        type = s.get (389, 0);

    switch (type)
    {
        case 1: case 2: return kLowpass24;
        case 4:         return kBandpass;
        case 5:         return kHighpass;
        default:        return kLowpass12;
    }
}

// Sample-Start auslesen und umrechnen
void addExsSampleStart (StartValues& out, const std::vector<Modulation>& modulations)
{
    // Weg in Sekunden, abzüglich der 2 ms, die Märmel danach zum Einblenden braucht
    auto seconds = [] (float x)
    {
        x = limit (x, 0.0f, 1.0f);
        return std::max (0.0f, 0.5f * x * x * x - 0.002f);
    };
    for (const auto& m : modulations)
    {
        if (m.target != kTargetStart)
            continue;
        float soft = 0.0f, hard = 0.0f;
        if (m.source == kSourceVelocity && m.via == kViaNone)
            (m.inverted ? soft : hard) = seconds (m.low);
        else if (m.source == kSourceFixed && m.via == kSourceVelocity)
        {
            hard = seconds (m.low);
            soft = seconds (m.high);
        }
        else
            continue;
        out.push_back ({ "start", std::cbrt (soft) });              // Märmels Regler: x³ bis 1 s
        out.push_back ({ "startvel", std::cbrt (hard - soft) });
    }
}

// LFO auslesen und umrechnen
void addExsLfo (StartValues& out, const exs::Settings& s, const std::string& prefix, int rateNumber, int waveNumber)
{
    const int rate = s.get (rateNumber, 98);
    if (rate < 34)
    {
        // Notenwert: in Märmels Liste den nächstliegenden suchen (Längen in Vierteln, wie im Regler Rate bei Sync)
        static const double notes[] = { 16.0, 8.0, 4.0, 2.0, 1.5, 4.0 / 3.0, 1.0, 0.75, 2.0 / 3.0, 0.5, 1.0 / 3.0,
                                        0.25, 1.0 / 6.0, 0.125 };
        constexpr int numNotes = (int) (sizeof (notes) / sizeof (notes[0]));
        const int step = std::max (0, rate);
        double quarters = std::pow (2.0, step / 3 - 4);
        if (step % 3 == 1) quarters *= 4.0 / 3.0;
        if (step % 3 == 2) quarters *= 1.5;
        int best = 0;
        for (int i = 1; i < numNotes; ++i)
            if (std::fabs (std::log2 (notes[i] / quarters)) < std::fabs (std::log2 (notes[best] / quarters)))
                best = i;
        out.push_back ({ prefix + "sync", 1.0f });
        out.push_back ({ prefix + "rate", (float) best / (float) (numNotes - 1) });
    }
    else if (rate == 34)
        out.push_back ({ prefix + "rate", 0.0f });
    else
    {
        float hertz = 4.8f * std::pow (2.0f, (float) (rate - 98) / 12.0f);
        if (rate > 122)      hertz = 20.0f + 3.0f * (float) (rate - 122);
        else if (rate > 120) hertz = 17.0f + 1.5f * (float) (rate - 120);
        out.push_back ({ prefix + "rate", knobFromLfoHertz (hertz) });
    }

    const int wave = s.get (waveNumber, 0);
    float shape = 0.0f;                                             // Dreieck
    if (wave == 1 || wave == 2) shape = 2.0f;                       // Sägezahn
    if (wave == 3 || wave == 4) shape = 3.0f;                       // Rechteck
    out.push_back ({ prefix + "wave", shape });
    out.push_back ({ prefix + "invert", (wave == 1 || wave == 3) ? 1.0f : 0.0f });
}

// Tiefe eines LFOs als Anteil von Märmels größter Tiefe
float exsLfoDepth (int target, float amount)
{
    const float x = limit (std::fabs (amount), 0.0f, 1.0f);
    if (target == kTargetPitch)
        return x / (12.0f - 11.0f * x);
    if (target == kTargetCutoff)
        return std::min (1.0f, x * 10.0f / 4.0f);
    return x;
}

bool filterEnvelopeUsed (const std::vector<Modulation>& modulations)
{
    for (const auto& m : modulations)
        if (m.source == kSourceFilterEnvelope && m.target == kTargetCutoff && (m.low != 0.0f || m.high != 0.0f))
            return true;
    return false;
}

void addExsAmp (StartValues& out, const exs::Settings& s, const std::vector<Modulation>& modulations)
{
    // Hüllkurve
    addExsAttack (out, s, modulations, 82, 83, kTargetAmpAttack, "attack", "velattack");
    // Bei vollem Sustain ist das Decay unhörbar. Dann bleibt Märmels Standard, damit der Ton beim ersten
    // Zurückdrehen von Sustain nicht sofort abbricht.
    if (s.has (84) && s.get (81, 127) < 127)
    {
        const float hold = s.get (363, 0) == 3 ? exsSeconds (s.get (56, 0)) : 0.0f;
        const float decay = exsSeconds (s.get (84, 0)) + hold;
        const VelocityTimes times = withVelocity ({ decay, decay }, modulations, kTargetAmpDecay);
        addDecay (out, times.soft, times.hard, "decay", "veldecay");
    }
    if (s.has (81))
        out.push_back ({ "sustain", exsLevel (s.get (81, 127)) });
    if (s.has (85))
        out.push_back ({ "release", knobFromSeconds (exsSeconds (s.get (85, 0)), kLongestTime) });
    if (s.has (92))
    {
        const float key = limit ((float) s.get (92, 0) / 100.0f, 0.0f, 1.0f);
        out.push_back ({ "ampkey", key });
        out.push_back ({ "fkey", key });
    }

    // Lautstärke
    if (s.has (7))
        out.push_back ({ "volume", limit ((float) s.get (7, 0) + (float) s.get (89, 0) / 2.0f, -60.0f, 6.0f) });
    if (s.has (90))
        out.push_back ({ "velocity", limit ((float) (s.get (89, 0) - s.get (90, 0)) / 2.0f, 0.0f, 84.0f) });
    if (s.has (8))
        out.push_back ({ "ampkeyscale", limit ((float) s.get (8, 0) / 15.0f, -1.0f, 1.0f) });
}

void addExsVoices (StartValues& out, const exs::Settings& s)
{
    // Stimmen: Mono und Legato direkt, sonst die nächsthöhere Stufe (Reihenfolge wie im Regler „Voices“)
    const int mode = s.get (10, 0);
    if (mode == 1 || mode == 2)
        out.push_back ({ "voicemode", mode == 1 ? 1.0f : 0.0f });
    else if (s.has (5))
    {
        static const int voices[] = { 2, 6, 8, 12, 16, 32, 64 };
        int index = 0;
        while (index < 6 && voices[index] < s.get (5, 16))
            ++index;
        out.push_back ({ "voicemode", (float) (index + 2) });
    }
    if (s.has (20))
    {
        const float x = limit ((float) s.get (20, 0) / 127.0f, 0.0f, 1.0f);
        out.push_back ({ "glide", knobFromSeconds (5.0f * x / (11.0f - 10.0f * x), kLongestGlide) });
    }
    if (s.has (3))
    {
        int bend = s.get (3, 2);
        if (bend == 0)
            bend = std::max (0, s.get (4, 0));
        out.push_back ({ "pitchbend", limit ((float) bend, 0.0f, 12.0f) });
    }
    if (s.get (45, 0) != 0)
        out.push_back ({ "coarse", limit ((float) s.get (45, 0), -24.0f, 24.0f) });
}

void addExsFilter (StartValues& out, const exs::Settings& s, const std::vector<Modulation>& modulations)
{
    out.push_back ({ "filtertype", exsFilterType (s) });
    out.push_back ({ "cutoff", limit ((float) s.get (30, 1000) / 1000.0f, 0.0f, 1.0f) });
    out.push_back ({ "resonance", limit ((float) s.get (29, 0) / 1000.0f, 0.0f, 1.0f) });
    out.push_back ({ "drive", limit ((float) s.get (75, 100) / 1000.0f - 0.1f, 0.0f, 1.0f) });
    out.push_back ({ "filterkey", limit ((float) s.get (46, 0) / 1000.0f, 0.0f, 1.0f) });

    for (const auto& m : modulations)
    {
        if (m.target != kTargetCutoff || m.inverted)
            continue;
        if (m.source == kSourceFilterEnvelope)
        {
            out.push_back ({ "filterenv", limit (m.low, -1.0f, 1.0f) });
            if (m.via == kSourceVelocity)
                out.push_back ({ "filtervel", limit (m.high - m.low, -1.0f, 1.0f) });
        }
        if (m.source == kSourceVelocity)
            out.push_back ({ "filtervelcutoff", limit (m.low * Synth::kEnvOctaves / Synth::kVelocityCutoffOctaves, -1.0f, 1.0f) });
    }

    // Hüllkurve nur, wenn sie das Filter steuert. Sonst bleibt Märmels Standard, und Filter Env ist sofort brauchbar.
    if (! filterEnvelopeUsed (modulations))
        return;
    addExsAttack (out, s, modulations, 76, 77, kTargetFilterAttack, "fattack", "fvelattack");
    if (s.has (78) && s.get (79, 0) < 127)
    {
        const float hold = s.get (362, 0) == 3 ? exsSeconds (s.get (88, 0)) : 0.0f;
        const float decay = exsSeconds (s.get (78, 0)) + hold;
        const VelocityTimes times = withVelocity ({ decay, decay }, modulations, kTargetFilterDecay);
        addDecay (out, times.soft * kFilterDecayFactor, times.hard * kFilterDecayFactor, "fdecay", "fveldecay");
    }
    if (s.has (79))
        out.push_back ({ "fsustain", exsLevel (s.get (79, 0)) });
    if (s.has (80))
        out.push_back ({ "frelease", knobFromSeconds (exsSeconds (s.get (80, 0)) * kFilterDecayFactor, kLongestTime) });
}

void addExsLfos (StartValues& out, const exs::Settings& s, const std::vector<Modulation>& modulations, bool filterOn)
{
    bool polyUsed = false, monoUsed = false;
    for (const auto& m : modulations)
    {
        const bool poly = m.source == kSourceLfo1;
        if (! poly && m.source != kSourceLfo2)
            continue;
        const char* knobId = nullptr;
        const char* wheelId = nullptr;
        if (m.target == kTargetPitch)                { knobId = "lfopitch";  wheelId = "wheelpitch"; }
        if (m.target == kTargetCutoff && filterOn)   { knobId = "lfofilter"; wheelId = "wheelfilter"; }
        if (m.target == kTargetVolume)               { knobId = "lfovolume"; wheelId = "wheelamp"; }
        if (m.target == kTargetPan)                  { knobId = "lfopan";    wheelId = "wheelamp"; }
        if (knobId == nullptr)
            continue;
        const float fixed = exsLfoDepth (m.target, m.low);
        const float withWheel = m.via == kViaWheel ? exsLfoDepth (m.target, m.high) : fixed;
        if (addLfoRoute (out, knobId, wheelId, fixed, withWheel, poly))
            (poly ? polyUsed : monoUsed) = true;
    }
    // Nur benutzte LFOs einstellen, die anderen behalten Märmels Standard
    if (polyUsed)
    {
        addExsLfo (out, s, "plfo", 61, 62);
        if (s.get (60, 0) > 0)
            out.push_back ({ "plfodelay", knobFromSeconds ((float) s.get (60, 0) / 1000.0f, kLongestTime) });
    }
    if (monoUsed)
        addExsLfo (out, s, "mlfo", 63, 64);
}

// ---------------------------------------------------------------------------
// SFZ

// Mittlerer Wert: sortieren und die Mitte nehmen, bei gerader Anzahl den unteren der beiden mittleren.
// So kommt das Ergebnis immer in mindestens einer Region vor (ein Durchschnitt wäre oft ein Wert, den es nie gab).
float median (std::vector<float> values)
{
    std::sort (values.begin(), values.end());
    return values[(values.size() - 1) / 2];
}

// SFZ nennt die Zeit, in der der Ton um 80 dB fällt (so spielt es Dimension Pro), Märmel die Zeit für 20 dB.
constexpr float kSfzTimeFactor = 20.0f / 80.0f;

// Bei höherem Sustain ist der Weg kürzer und der Ton entsprechend früher unten
float decayFromSfz (float seconds, float sustainPercent)
{
    return seconds * kSfzTimeFactor * (1.0f - limit (sustainPercent / 100.0f, 0.0f, 1.0f));
}

// Resonanz in dB → Reglerstellung, bei der Märmels Spitze etwa so hoch ist wie in Dimension Pro.
// Zwischen den Stützstellen gerade verbinden.
float resonanceFromSfz (float decibels, bool fourPole)
{
    static const float db[]   = { 0.0f, 3.0f, 6.0f, 10.0f, 15.0f, 20.0f, 30.0f };
    static const float lp12[] = { 0.08f, 0.12f, 0.20f, 0.30f, 0.42f, 0.54f, 0.72f };
    static const float lp24[] = { 0.18f, 0.18f, 0.24f, 0.34f, 0.46f, 0.58f, 0.76f };
    const float* knob = fourPole ? lp24 : lp12;
    const float x = limit (decibels, db[0], db[6]);
    int i = 0;
    while (i < 5 && x > db[i + 1])
        ++i;
    return knob[i] + (knob[i + 1] - knob[i]) * (x - db[i]) / (db[i + 1] - db[i]);
}

// Cutoff in Hz → Reglerstellung (20 Hz bis 20 kHz über 10 Oktaven)
float cutoffFromSfz (float hertz)
{
    return limit (std::log2 (std::max (hertz, 1.0f) / 20.0f) / 10.0f, 0.0f, 1.0f);
}

// Steht der Wert in mindestens einer Region?
bool anyGiven (const std::vector<RegionSound>& sounds, SoundOpcode RegionSound::* opcode)
{
    for (const auto& sound : sounds)
        if ((sound.*opcode).given)
            return true;
    return false;
}

// Mittlerer Wert eines Opcodes. Fehlt er in einer Region, zählt dort der SFZ-Standardwert (steht schon in RegionSound).
float medianOf (const std::vector<RegionSound>& sounds, SoundOpcode RegionSound::* opcode)
{
    std::vector<float> values;
    for (const auto& sound : sounds)
        values.push_back ((sound.*opcode).value);
    return median (values);
}

// Hüllkurve: gleiche Rechnung für Lautstärke und Filter. all = auch nicht angegebene Werte setzen (SFZ-Standard).
void addSfzEnvelope (StartValues& out, const std::vector<RegionSound>& sounds, EnvelopeOpcodes RegionSound::* envelope,
                     bool isFilter, bool all)
{
    std::vector<float> softAttack, hardAttack, softDecay, hardDecay, sustain, release;
    bool hasAttack = all, hasDecay = all, hasSustain = all, hasRelease = all;

    for (const auto& sound : sounds)
    {
        const EnvelopeOpcodes& e = sound.*envelope;
        hasAttack  = hasAttack  || e.attack.given || e.velToAttack.given;
        hasDecay   = hasDecay   || e.decay.given || e.hold.given || e.velToDecay.given;
        hasSustain = hasSustain || e.sustain.given;
        hasRelease = hasRelease || e.release.given;

        softAttack.push_back (e.attack.value);
        hardAttack.push_back (std::max (0.0f, e.attack.value + e.velToAttack.value));
        sustain.push_back (limit (e.sustain.value / 100.0f, 0.0f, 1.0f));
        release.push_back (e.release.value * kSfzTimeFactor);
        if (e.sustain.value < 100.0f)                    // bei vollem Sustain ist das Decay unhörbar
        {
            // Märmel hat keinen Hold-Regler: Die Haltezeit kommt zum Decay dazu
            const float hardSeconds = std::max (0.0f, e.decay.value + e.velToDecay.value);
            softDecay.push_back (e.hold.value + decayFromSfz (e.decay.value, e.sustain.value));
            hardDecay.push_back (e.hold.value + decayFromSfz (hardSeconds, e.sustain.value));
        }
    }

    if (hasAttack)
        addAttack (out, median (softAttack), median (hardAttack), isFilter ? "fattack" : "attack",
                   isFilter ? "fvelattack" : "velattack");
    if (hasDecay && ! softDecay.empty())
        addDecay (out, median (softDecay), median (hardDecay), isFilter ? "fdecay" : "decay",
                  isFilter ? "fveldecay" : "veldecay");
    if (hasSustain)
        out.push_back ({ isFilter ? "fsustain" : "sustain", median (sustain) });
    if (hasRelease)
        out.push_back ({ isFilter ? "frelease" : "release", knobFromSeconds (median (release), kLongestTime) });
}

// Filtertyp der meisten Regionen mit Filter (eine Mitte gibt es hier nicht)
float mostCommonFilterType (const std::vector<RegionSound>& sounds)
{
    int counts[5] = {};
    for (const auto& sound : sounds)
        if (sound.cutoff.given)
            ++counts[(size_t) sound.filterType];
    int best = 0;
    for (int i = 1; i < 5; ++i)
        if (counts[i] > counts[best])
            best = i;
    return (float) best;
}

void addSfzFilter (StartValues& out, const std::vector<RegionSound>& sounds, float type)
{
    // Eine Region ohne cutoff hat kein Filter, das entspricht einem ganz offenen. Beim Bandpass gibt es keine
    // offene Stellung, dort zählen nur die Regionen mit Filter.
    std::vector<float> cutoff;
    for (const auto& sound : sounds)
    {
        if (sound.cutoff.given)
            cutoff.push_back (cutoffFromSfz (sound.cutoff.value));
        else if (type != kBandpass)
            cutoff.push_back (type == kHighpass ? 0.0f : 1.0f);
    }
    out.push_back ({ "filtertype", type });
    out.push_back ({ "cutoff", median (cutoff) });
    if (anyGiven (sounds, &RegionSound::resonance))
        out.push_back ({ "resonance", resonanceFromSfz (medianOf (sounds, &RegionSound::resonance), type == kLowpass24) });
    if (anyGiven (sounds, &RegionSound::filterKeytrack))
        out.push_back ({ "filterkey", limit (medianOf (sounds, &RegionSound::filterKeytrack) / 100.0f, 0.0f, 1.0f) });

    // Stärken in Cent, Märmels Regler reichen über 10 bzw. 7 Oktaven
    const float envelopeCents = 1200.0f * Synth::kEnvOctaves, velocityCents = 1200.0f * Synth::kVelocityCutoffOctaves;
    if (anyGiven (sounds, &RegionSound::filterVeltrack))
        out.push_back ({ "filtervelcutoff", limit (medianOf (sounds, &RegionSound::filterVeltrack) / velocityCents, -1.0f, 1.0f) });
    if (anyGiven (sounds, &RegionSound::filterEnvDepth))
        out.push_back ({ "filterenv", limit (medianOf (sounds, &RegionSound::filterEnvDepth) / envelopeCents, -1.0f, 1.0f) });
    if (anyGiven (sounds, &RegionSound::filterEnvVelToDepth))
        out.push_back ({ "filtervel", limit (medianOf (sounds, &RegionSound::filterEnvVelToDepth) / envelopeCents, -1.0f, 1.0f) });
}

// LFO-Tiefen als Anteil von Märmels größter Tiefe
float pitchLfoDepth (float cents)      { return limit (std::fabs (cents) / 1200.0f, 0.0f, 1.0f); }
float filterLfoDepth (float cents)     { return limit (std::fabs (cents) / 4800.0f, 0.0f, 1.0f); }
// SFZ schwankt um ± dB, Märmel nur nach unten: gleicher Abstand zwischen lautester und leisester Stelle
float volumeLfoDepth (float decibels)  { return 1.0f - std::pow (10.0f, -2.0f * std::fabs (decibels) / 20.0f); }

void addSfzLfos (StartValues& out, const std::vector<RegionSound>& sounds, bool filterOn)
{
    struct Route { LfoOpcodes RegionSound::* lfo; const char* knobId; const char* wheelId; float (*depth) (float); };
    const Route routes[] = { { &RegionSound::pitchLfo,  "lfopitch",  "wheelpitch",  pitchLfoDepth },
                             { &RegionSound::filterLfo, "lfofilter", "wheelfilter", filterLfoDepth },
                             { &RegionSound::ampLfo,    "lfovolume", "wheelamp",    volumeLfoDepth } };
    bool rateSet = false;
    for (const auto& route : routes)
    {
        if (route.lfo == &RegionSound::filterLfo && ! filterOn)
            continue;
        std::vector<float> fixed, withWheel, hertz, delay;
        bool hasRate = false, hasDelay = false;
        for (const auto& sound : sounds)
        {
            const LfoOpcodes& lfo = sound.*(route.lfo);
            // Ein LFO mit 0 Hz steht still und bewegt nichts
            const bool still = lfo.frequency.given && lfo.frequency.value <= 0.0f;
            fixed.push_back (still ? 0.0f : route.depth (lfo.depth.value));
            withWheel.push_back (still ? 0.0f : route.depth (lfo.depth.value + lfo.wheelDepth.value));
            hertz.push_back (lfo.frequency.value);
            delay.push_back (lfo.delay.value);
            hasRate  = hasRate  || lfo.frequency.given;
            hasDelay = hasDelay || lfo.delay.given;
        }
        if (! addLfoRoute (out, route.knobId, route.wheelId, median (fixed), median (withWheel), true) || rateSet)
            continue;
        // Nur ein Poly-LFO für alle drei Ziele: Der erste benutzte bestimmt Rate und Delay
        rateSet = true;
        if (hasRate && median (hertz) > 0.0f)
            out.push_back ({ "plforate", knobFromLfoHertz (median (hertz)) });
        if (hasDelay)
            out.push_back ({ "plfodelay", knobFromSeconds (median (delay), kLongestTime) });
    }
}

} // namespace

StartValues startValuesFromExs (const exs::Settings& s)
{
    StartValues out;
    if (s.values.empty())
        return out;
    const std::vector<Modulation> modulations = readModulations (s);

    addExsAmp (out, s, modulations);
    addExsVoices (out, s);
    addExsSampleStart (out, modulations);
    // Ausgeschaltetes Filter: Märmels Standard (ganz offen), so wirkt der Regler Cutoff sofort
    const bool filterOn = s.get (44, 0) != 0 && exsFilterType (s) != kNoFilter;
    if (filterOn)
        addExsFilter (out, s, modulations);
    addExsLfos (out, s, modulations, filterOn);
    return out;
}

StartValues startValuesFromSfz (const std::vector<RegionSound>& sounds)
{
    StartValues out;
    if (sounds.empty())
        return out;

    addSfzEnvelope (out, sounds, &RegionSound::ampEnvelope, false, false);
    // 100 % Dynamik entsprechen Märmels Standard von 30 dB
    if (anyGiven (sounds, &RegionSound::ampVeltrack))
        out.push_back ({ "velocity", limit (medianOf (sounds, &RegionSound::ampVeltrack) * 0.3f, 0.0f, 84.0f) });
    if (anyGiven (sounds, &RegionSound::bendUp))
        out.push_back ({ "pitchbend", limit (std::round (medianOf (sounds, &RegionSound::bendUp) / 100.0f), 0.0f, 12.0f) });

    // Ohne cutoff gibt es in SFZ kein Filter, dann bleibt Märmels offener Tiefpass
    const float type = mostCommonFilterType (sounds);
    const bool filterOn = anyGiven (sounds, &RegionSound::cutoff) && type != kNoFilter;
    if (filterOn)
        addSfzFilter (out, sounds, type);
    // Hüllkurve mit Stärke: Für fehlende Zeiten gilt der SFZ-Standard. Ohne Stärke bleibt Filter Env auf 0, die
    // angegebenen Zeiten stehen aber schon auf den Fadern, falls man es aufdreht.
    const bool envelopeUsed = filterOn && (anyGiven (sounds, &RegionSound::filterEnvDepth)
                                           || anyGiven (sounds, &RegionSound::filterEnvVelToDepth));
    addSfzEnvelope (out, sounds, &RegionSound::filterEnvelope, true, envelopeUsed);

    addSfzLfos (out, sounds, filterOn);
    return out;
}

} // namespace maermel
