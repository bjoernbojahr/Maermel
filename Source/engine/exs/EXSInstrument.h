// Märmel – SFZ Sample Player
// Copyright (C) 2026 Björn Bojahr – http://www.bjoernbojahr.de/
// SPDX-License-Identifier: AGPL-3.0-or-later
// Additional terms under section 7 of the license (attribution, name): see NOTICE.md
//
// EXSInstrument.h
// Reines Datenmodell eines eingelesenen EXS24-Instruments.
// Keine Abhängigkeit von JUCE oder einer Oberfläche – nutzbar im Player,
// in Kommandozeilen-Tools und in den Web-Tools (z. B. über Emscripten).
//
// Herkunft des Formatwissens: ermittelt durch Analyse selbst erstellter EXS-Dateien (Björn Bojahrs eigene
// Library, ursprünglich vor über 20 Jahren); kein Code und keine Dokumentation von Apple verwendet, nichts
// dekompiliert. Zweck ist allein die Kompatibilität (Import des Sample-Mappings). EXS24 und Logic sind Marken
// von Apple Inc.; Märmel steht in keiner Verbindung zu Apple.

#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace exs
{

// Gelöschte Objekte stehen weiter in der Datei. Sie bleiben als Platzhalter im Array,
// damit die Indizes (zone.groupIndex, zone.sampleIndex) gültig bleiben.

struct Zone
{
    std::string name;
    bool deleted = false;

    int rootKey = 60;
    int keyLow = 0, keyHigh = 127;

    bool velocityEnabled = false;          // Velocity-Bereich gilt
    int velocityLow = 0, velocityHigh = 127;

    int transpose = 0;                     // Halbtöne (EXS "Coarse")
    int tuneCents = 0;                     // Cent (EXS "Fine")
    int volumeDb = 0;
    int pan = 0;                           // -100 … +100 wie SFZ

    bool oneShot = false;                  // SFZ: loop_mode=one_shot
    bool pitchDisabled = false;            // SFZ: pitch_keytrack=0
    bool reverse = false;                  // SFZ: direction=reverse
    bool outputActive = false;             // eigener Ausgang
    int output = 0;
    int volumeScale = 0;

    bool loopEnabled = false;
    bool loopEqualPower = false;
    int64_t loopCrossfade = 0;
    int loopTune = 0;                      // in SFZ nicht vorgesehen

    int64_t startFrame = 0, endFrame = 0; // endFrame: je nach Ersteller inklusiv oder exklusiv
    int64_t loopStart = 0, loopEnd = 0;   // loopEnd exklusiv (wie im EXS gespeichert)

    int groupIndex = -1;                   // -1 = keine Gruppe
    int sampleIndex = -1;
};

enum class SelectMode
{
    None,
    KeySwitch,
    Controller,
    Other               // nicht umgesetzt
};

struct Group
{
    std::string name;
    bool deleted = false;

    int volumeDb = 0;
    int pan = 0;                           // -100 … +100 wie SFZ
    int polyphony = 0;                     // 0 = unbegrenzt
    int velocityLow = 0, velocityHigh = 127;
    int keyLow = 0, keyHigh = 127;

    bool triggerOnRelease = false;

    // Relative Offsets der Gruppe
    int cutoffOffset = 0, resonanceOffset = 0;
    int attackOffset = 0, decayOffset = 0, sustainOffset = 0, releaseOffset = 0;

    SelectMode selectMode = SelectMode::None;
    int selectModeRaw = 0;
    int keySwitchNote = 0;
    int controllerNumber = 0;
    int controllerLow = 0, controllerHigh = 127;
};

struct Sample
{
    std::string name;
    bool deleted = false;
    std::string path;                      // Originalpfad vom Rechner des Erstellers
    int64_t lengthFrames = 0;
    int sampleRate = 0;
    int64_t fileSizeBytes = 0;
    std::string formatTag;                 // "WAVE" oder "AIFF"
    int bitDepth = 0;
    int channels = 0;
    int64_t dataOffset = 0;                // Beginn der Audiodaten in der Datei
};

// Klangeinstellungen des Instruments. Fehlt eine Nummer, ist dafür nichts festgelegt.
struct Settings
{
    std::map<int, int> values;

    bool has (int number) const { return values.count (number) > 0; }
    int get (int number, int fallback) const
    {
        const auto found = values.find (number);
        return found != values.end() ? found->second : fallback;
    }
};

struct Instrument
{
    std::string name;                      // interner Instrumentenname aus dem Header
    std::vector<Zone> zones;
    std::vector<Group> groups;
    std::vector<Sample> samples;
    Settings settings;

    bool bigEndian = false;
    bool usedSignatureTypes = false;       // true = Chunk-Typ aus Signatur, false = Positionslogik
    int declaredZones = 0, declaredGroups = 0, declaredSamples = 0;

    std::vector<std::string> warnings;
};

} // namespace exs
