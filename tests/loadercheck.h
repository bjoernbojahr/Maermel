// Märmel – SFZ Sample Player
// Copyright (C) 2026 Björn Bojahr – http://www.bjoernbojahr.de/
// SPDX-License-Identifier: AGPL-3.0-or-later
// Additional terms under section 7 of the license (attribution, name): see NOTICE.md
//
// loadercheck.h – gemeinsamer Vergleich neuer Lader gegen den eingefrorenen Lader aus 1.0.3 (tests/legacy).
// Genutzt von tests/loadercompare.cpp und tests/loaderfuzz.cpp. Vergleicht Byte für Byte: Ergebnis (geladen ja/nein,
// Meldung), Format, Kanäle, Samplerate, Frames, Bittiefe, alle Werte, Loop, Grundton – und die drei
// Kopfdaten-Funktionen (Grundton, Loop, Speicherbedarf).
//
// Gewollte Abweichungen (siehe Planung 1.0.4) werden als "gewollt" mit Grund gemeldet:
//   - neue, genauere Meldungen für beschädigte Dateien (kleine Chunks zu kurz, Wave-List);
//   - 24 Bit im 4-Byte-Container, deren Ausrichtung 1.0.3 falsch erkannt hat (Punkt 8);
//   - Speicherschätzung 0 für Formate, die nicht geladen werden können;
//   - Kopfdaten-Funktionen nach den Regeln des Ladens: Der neue Wert muss mit dem übereinstimmen, was das (neue)
//     Laden liefert;
//   - Dateien mit mehr als 1000 Chunks, zu kurze kleine Chunks (smpl 16 … 35, AIFF-INST unter 14, SSND unter 8,
//     MARK unter 2 Bytes), kleine Chunks, die über das Dateiende reichen, und unplausible Chunk-Kennungen (die
//     Kopfdaten-Funktionen laufen jetzt wie das Laden weiter) – das erkennt der Vergleich selbst an den Chunks der
//     Datei. Verschiedene Audiodaten gelten dabei NIE als gewollt (außer Punkt 8).
// Alles andere ist ein Fehler.

#pragma once

#include "../Source/engine/SampleFile.h"
#include "legacy/SampleFile103.h"
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace loadercheck
{
// Neue Meldungen, die es in 1.0.3 nicht gab – nur bei beschädigten oder bewusst nicht unterstützten Dateien
inline bool isNewDamageMessage (const std::string& e)
{
    return e == "Damaged WAV file: fmt chunk too short"
        || e == "Damaged AIFF file: COMM chunk too short"
        || e == "WAV files with a wave list (wavl/slnt) are not supported";
}

// Einfache Bestandsaufnahme der Chunks auf oberster Ebene (Schritt immer mit Füllbyte) – nur, um gewollte
// Abweichungen bei beschädigten Dateien zu erkennen. Jedes Merkmal entspricht einer Regel aus Punkt 1 der Planung.
struct ChunkFacts
{
    int count = 0;
    bool implausibleId = false;   // Chunk-Kennung mit Zeichen außer A–Z, a–z, 0–9, Leerzeichen, Unterstrich
    bool truncatedSmall = false;  // kleiner Chunk (fmt, COMM, smpl, inst, INST, MARK, SSND), der über das Dateiende reicht
    bool shortSmpl = false;       // smpl mit 16 … 35 Bytes
    bool shortInst = false;       // AIFF-INST mit 1 … 13 Bytes
    bool shortSsnd = false;       // AIFF-SSND mit weniger als 8 Bytes
    bool shortMark = false;       // AIFF-MARK mit weniger als 2 Bytes
    bool anyDamage() const { return implausibleId || truncatedSmall || shortSmpl || shortInst || shortSsnd || shortMark; }
};

inline ChunkFacts scanChunks (const std::string& path)
{
    ChunkFacts facts;
    std::ifstream f (path, std::ios::binary);
    std::vector<unsigned char> d ((std::istreambuf_iterator<char> (f)), std::istreambuf_iterator<char>());
    if (d.size() < 12)
        return facts;
    const bool bigEndian = std::memcmp (d.data(), "FORM", 4) == 0;
    size_t pos = 12;
    while (pos + 8 <= d.size() && facts.count < 100000)
    {
        const unsigned char* c = &d[pos];
        const uint32_t size = bigEndian ? ((uint32_t) c[4] << 24 | (uint32_t) c[5] << 16 | (uint32_t) c[6] << 8 | c[7])
                                        : ((uint32_t) c[7] << 24 | (uint32_t) c[6] << 16 | (uint32_t) c[5] << 8 | c[4]);
        for (int k = 0; k < 4; ++k)
        {
            const unsigned char x = c[k];
            if (! ((x >= 'A' && x <= 'Z') || (x >= 'a' && x <= 'z') || (x >= '0' && x <= '9') || x == ' ' || x == '_'))
                facts.implausibleId = true;
        }
        const bool small = std::memcmp (c, "fmt ", 4) == 0 || std::memcmp (c, "COMM", 4) == 0 || std::memcmp (c, "smpl", 4) == 0
                        || std::memcmp (c, "inst", 4) == 0 || std::memcmp (c, "INST", 4) == 0 || std::memcmp (c, "MARK", 4) == 0
                        || std::memcmp (c, "SSND", 4) == 0;
        if (small && (uint64_t) pos + 8 + size > d.size())
            facts.truncatedSmall = true;
        const uint64_t avail = std::min<uint64_t> (size, d.size() - (pos + 8));
        if (std::memcmp (c, "smpl", 4) == 0 && avail >= 16 && avail < 36)
            facts.shortSmpl = true;
        if (std::memcmp (c, "INST", 4) == 0 && avail < 14)
            facts.shortInst = true;
        if (std::memcmp (c, "SSND", 4) == 0 && avail < 8)
            facts.shortSsnd = true;
        if (std::memcmp (c, "MARK", 4) == 0 && avail < 2)
            facts.shortMark = true;
        ++facts.count;
        // Nächster Chunk: nach ungerader Länge mit Füllbyte – außer dort steht kein plausibler Kopf, ohne Füllbyte
        // aber schon (grob wie im Lader; reicht zum Erkennen der Merkmale)
        size_t next = pos + 8 + (size_t) size + (size & 1);
        if ((size & 1) != 0 && next + 4 <= d.size() && pos + 8 + (size_t) size + 4 <= d.size())
        {
            auto plausible = [&] (size_t p)
            {
                for (int k = 0; k < 4; ++k)
                {
                    const unsigned char x = d[p + (size_t) k];
                    if (! ((x >= 'A' && x <= 'Z') || (x >= 'a' && x <= 'z') || (x >= '0' && x <= '9') || x == ' ' || x == '_'))
                        return false;
                }
                return true;
            };
            if (! plausible (next) && plausible (next - 1))
                next -= 1;
        }
        pos = next;
    }
    return facts;
}

// Grund für eine Abweichung bei Grundton, Loop oder Kopfdaten in einer beschädigten Datei (leer = keiner)
inline std::string damageReason (const ChunkFacts& facts)
{
    if (facts.shortSmpl)      return "smpl mit 16 ... 35 Bytes zaehlt jetzt als gefunden (liefert den Grundton)";
    if (facts.shortInst || facts.shortMark)
                              return "zu kurzer INST/MARK wird nur innerhalb seiner Groesse gelesen";
    if (facts.shortSsnd)      return "SSND unter 8 Bytes gilt jetzt als fehlend";
    if (facts.truncatedSmall) return "kleiner Chunk am Dateiende abgeschnitten: gelesen wird, was vorhanden ist (wie beim Laden)";
    if (facts.implausibleId)  return "unplausible Chunk-Kennung: Kopfdaten laufen jetzt wie das Laden weiter";
    return "";
}

// Vergleich Wert für Wert über das Bitmuster (memcmp): Float-Werte können NaN sein, und NaN ist nie gleich NaN –
// auch bei identischen Bits. Bitgleich heißt hier wirklich: gleiche Bytes.
template <typename A, typename B>
inline bool sameVector (const A& a, const B& b, size_t& firstDiff)
{
    if (a.size() != b.size()) { firstDiff = 0; return false; }
    for (size_t i = 0; i < a.size(); ++i)
        if (std::memcmp (&a[i], &b[i], sizeof (a[i])) != 0) { firstDiff = i; return false; }
    return true;
}

enum class Verdict { Same, Wanted, Error };

struct CheckResult
{
    Verdict verdict = Verdict::Same;
    std::string problem;       // was verschieden ist (leer bei Same)
    std::string reason;        // Grund bei Wanted
    bool newLoaded = false;
    std::string newError;
};

inline CheckResult compareLoaders (const std::string& path)
{
    maermel::SampleData n;
    maermel_legacy103::SampleData o;
    std::string en, eo;
    const bool okN = maermel::loadSampleFile (path, n, en);
    const bool okO = maermel_legacy103::loadSampleFile (path, o, eo);

    std::string problem;      // leer = gleich
    std::string reason;       // gefüllt = gewollte Abweichung
    const ChunkFacts facts = scanChunks (path);

    if (okN != okO || (! okN && en != eo))
    {
        problem = "Ergebnis: alt " + std::string (okO ? "geladen" : "\"" + eo + "\"")
                + ", neu " + std::string (okN ? "geladen" : "\"" + en + "\"");
        if (! okN && isNewDamageMessage (en))
            reason = "neue Meldung fuer beschaedigte Datei";
        else if (! okN && ! okO && eo == "Empty sample file" && en.rfind ("Unsupported float bit depth", 0) == 0)
            reason = "Float-Bittiefe jetzt vor dem Laden geprueft";
        else if (! okN && facts.count > 1000)
            reason = "mehr als 1000 Chunks: Durchlauf endet dort";
        else if (! okN && facts.shortSsnd && en == "AIFF file without COMM or SSND chunk")
            reason = "SSND unter 8 Bytes gilt jetzt als fehlend";
    }
    else if (okN)
    {
        size_t d = 0;
        if (n.numChannels != o.numChannels || n.sampleRate != o.sampleRate || n.numFrames != o.numFrames
            || n.bitsPerSample != o.bitsPerSample || (int) n.format != (int) o.format)
            problem = "Kopfwerte (Kanaele/Rate/Frames/Bits/Format) verschieden";
        else if (! sameVector (n.int16Data, o.int16Data, d))
            problem = "int16Data verschieden ab Wert " + std::to_string (d);
        else if (! sameVector (n.int32Data, o.int32Data, d))
        {
            problem = "int32Data verschieden ab Wert " + std::to_string (d);
            // Punkt 8: 1.0.3 hat nur 65536 Werte angesehen; neu um genau 8 Bit verschoben = Ausrichtung korrigiert
            bool shifted = n.int32Data.size() == o.int32Data.size() && n.bitsPerSample == 24;
            for (size_t k = 0; shifted && k < o.int32Data.size(); ++k)
                if (n.int32Data[k] != (int32_t) ((uint32_t) o.int32Data[k] << 8)
                    && o.int32Data[k] != (int32_t) ((uint32_t) n.int32Data[k] << 8))
                    shifted = false;
            if (shifted)
                reason = "24 Bit im 4-Byte-Container: Ausrichtung jetzt richtig erkannt (Punkt 8)";
        }
        else if (! sameVector (n.floatData, o.floatData, d))
            problem = "floatData verschieden ab Wert " + std::to_string (d);
        else if (n.hasLoop != o.hasLoop || n.loopStart != o.loopStart || n.loopEnd != o.loopEnd)
            problem = "Loop verschieden: alt " + std::to_string (o.hasLoop ? o.loopStart : -1) + "-"
                    + std::to_string (o.hasLoop ? o.loopEnd : -1) + ", neu " + std::to_string (n.hasLoop ? n.loopStart : -1)
                    + "-" + std::to_string (n.hasLoop ? n.loopEnd : -1);
        else if (n.rootKey != o.rootKey)
            problem = "Grundton verschieden: alt " + std::to_string (o.rootKey) + ", neu " + std::to_string (n.rootKey);
        // Nur Loop oder Grundton verschieden (Audiodaten gleich): gewollt, wenn ein zu kurzer kleiner Chunk vorkommt
        const bool onlyLoopOrRoot = problem.rfind ("Loop", 0) == 0 || problem.rfind ("Grundton", 0) == 0;
        if (! problem.empty() && reason.empty() && onlyLoopOrRoot
            && (facts.shortSmpl || facts.shortInst || facts.shortMark || facts.truncatedSmall))
            reason = damageReason (facts);
    }

    // Kopfdaten-Funktionen
    if (problem.empty())
    {
        const int rn = maermel::sampleRootKeyFromHeader (path), ro = maermel_legacy103::sampleRootKeyFromHeader (path);
        const auto ln = maermel::sampleLoopFromHeader (path);
        const auto lo = maermel_legacy103::sampleLoopFromHeader (path);
        const uint64_t mn = maermel::sampleMemoryFromHeader (path), mo = maermel_legacy103::sampleMemoryFromHeader (path);
        const int64_t nls = n.hasLoop ? n.loopStart : -1, nle = n.hasLoop ? n.loopEnd : -1;
        if (rn != ro)
        {
            problem = "Kopfdaten-Grundton: alt " + std::to_string (ro) + ", neu " + std::to_string (rn);
            if (okN && rn == n.rootKey)
                reason = "Kopfdaten-Funktion folgt jetzt der Regel des Ladens";
            else
                reason = damageReason (facts);
        }
        else if (ln.start != lo.start || ln.end != lo.end)
        {
            problem = "Kopfdaten-Loop: alt " + std::to_string (lo.start) + "-" + std::to_string (lo.end)
                    + ", neu " + std::to_string (ln.start) + "-" + std::to_string (ln.end);
            if (okN && ln.start == nls && ln.end == nle)
                reason = "Kopfdaten-Funktion folgt jetzt der Regel des Ladens";
            else
                reason = damageReason (facts);
        }
        else if (mn != mo)
        {
            problem = "Kopfdaten-Speicher: alt " + std::to_string (mo) + ", neu " + std::to_string (mn);
            if (! okN && mn == 0)
                reason = "Schaetzung 0 fuer nicht ladbares Format";
            else if (okN && mn == n.memoryBytes())
                reason = "Schaetzung stimmt jetzt mit dem Laden ueberein";
            else
                reason = damageReason (facts);
        }
    }

    CheckResult result;
    result.newLoaded = okN;
    result.newError = en;
    result.problem = problem;
    result.reason = reason;
    result.verdict = problem.empty() ? Verdict::Same : (reason.empty() ? Verdict::Error : Verdict::Wanted);
    return result;
}

} // namespace loadercheck
