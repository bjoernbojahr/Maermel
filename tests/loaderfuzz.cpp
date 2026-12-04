// Märmel – SFZ Sample Player
// Copyright (C) 2026 Björn Bojahr – http://www.bjoernbojahr.de/
// SPDX-License-Identifier: AGPL-3.0-or-later
// Additional terms under section 7 of the license (attribution, name): see NOTICE.md
//
// loaderfuzz.cpp – einfacher Fuzz-Test ohne Bibliothek: verändert vorhandene Testdateien zufällig (einzelne Bytes,
// besonders in den Chunk-Köpfen; Längenangaben; abgeschnittene Dateien), speichert das Ergebnis als Datei und
// vergleicht neuen gegen alten Lader (tests/loadercheck.h). Findet Randfälle – und mit Sanitizern gebaut
// (siehe BUILDING.md) auch Speicherfehler und Abstürze.
//
// Der Zufallsgenerator startet mit einem festen Wert (erstes Argument). Er wird bei jedem Lauf ausgegeben; mit
// demselben Startwert und denselben Dateien entsteht genau dieselbe Folge – jeder Fund ist so nachstellbar.
// Gefundene Fehler werden als Datei behalten (fuzz_fehler_<Nummer>.wav), alles andere wird wieder gelöscht.
//
// Aufruf (aus dem Projektordner, eine Zeile):
//   g++ -std=c++17 -O1 -g -fsanitize=address,undefined -Wall -Wextra -ISource/engine -ISource tests/loaderfuzz.cpp
//       tests/legacy/SampleFile103.cpp Source/engine/*.cpp Source/engine/exs/*.cpp -o loaderfuzz
//   ./loaderfuzz <Startwert> <Durchläufe> <Arbeitsordner> datei1.wav datei2.aif ...
//   z. B. ./loaderfuzz 1 5000 /tmp/fuzz /tmp/korpus/w*.wav /tmp/korpus/a*.aif /tmp/korpus/c*.aifc

#include "loadercheck.h"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

namespace
{
using Bytes = std::vector<unsigned char>;

// Kleiner, gut bekannter Zufallsgenerator (xorshift64*) – gleiche Folge auf allen Rechnern und Compilern
struct Random
{
    uint64_t state;
    explicit Random (uint64_t seed) : state (seed == 0 ? 0x9E3779B97F4A7C15ull : seed) {}
    uint64_t next()
    {
        state ^= state >> 12;
        state ^= state << 25;
        state ^= state >> 27;
        return state * 2685821657736338717ull;
    }
    size_t below (size_t n) { return n == 0 ? 0 : (size_t) (next() % n); }
};

Bytes readFile (const std::string& path)
{
    std::ifstream f (path, std::ios::binary);
    return Bytes ((std::istreambuf_iterator<char> (f)), std::istreambuf_iterator<char>());
}

void writeFile (const std::string& path, const Bytes& data)
{
    std::ofstream f (path, std::ios::binary);
    f.write (reinterpret_cast<const char*> (data.data()), (std::streamsize) data.size());
}

// Positionen der Chunk-Köpfe auf oberster Ebene (für gezielte Veränderungen)
std::vector<size_t> chunkHeads (const Bytes& d)
{
    std::vector<size_t> heads;
    if (d.size() < 12)
        return heads;
    const bool bigEndian = std::memcmp (d.data(), "FORM", 4) == 0;
    size_t pos = 12;
    while (pos + 8 <= d.size() && heads.size() < 200)
    {
        heads.push_back (pos);
        const unsigned char* c = &d[pos];
        const uint32_t size = bigEndian ? ((uint32_t) c[4] << 24 | (uint32_t) c[5] << 16 | (uint32_t) c[6] << 8 | c[7])
                                        : ((uint32_t) c[7] << 24 | (uint32_t) c[6] << 16 | (uint32_t) c[5] << 8 | c[4]);
        pos += 8 + (size_t) size + (size & 1);
    }
    return heads;
}

// Eine zufällige Veränderung. Gibt eine kurze Beschreibung zurück.
std::string mutate (Bytes& d, Random& rnd)
{
    if (d.empty())
        return "leer";
    const std::vector<size_t> heads = chunkHeads (d);
    switch (rnd.below (6))
    {
        case 0:   // einzelne Bytes im vorderen Bereich (Kopf, kleine Chunks)
        {
            const size_t count = 1 + rnd.below (4);
            for (size_t i = 0; i < count; ++i)
                d[rnd.below (std::min<size_t> (d.size(), 512))] = (unsigned char) rnd.below (256);
            return "Bytes vorne";
        }
        case 1:   // Länge eines Chunks verändern: klein, um ±1, oder beliebig
        {
            if (heads.empty()) return "keine Chunks";
            const size_t h = heads[rnd.below (heads.size())] + 4;
            const size_t mode = rnd.below (3);
            uint32_t v = (uint32_t) rnd.below (64);
            if (mode == 1) v = (uint32_t) (d[h] + (rnd.below (2) ? 1 : 0xFFFFFFFFu));
            if (mode == 2) v = (uint32_t) rnd.next();
            const bool bigEndian = std::memcmp (d.data(), "FORM", 4) == 0;
            for (int i = 0; i < 4; ++i)
                d[h + (size_t) i] = (unsigned char) (bigEndian ? v >> (8 * (3 - i)) : v >> (8 * i));
            return "Chunk-Laenge";
        }
        case 2:   // Kennung eines Chunks zerstören oder gegen eine andere tauschen
        {
            if (heads.empty()) return "keine Chunks";
            static const char* const ids[] = { "fmt ", "data", "smpl", "inst", "LIST", "COMM", "SSND", "MARK", "INST", "JUNK" };
            const size_t h = heads[rnd.below (heads.size())];
            if (rnd.below (2))
                std::memcpy (&d[h], ids[rnd.below (10)], 4);
            else
                d[h + rnd.below (4)] = (unsigned char) rnd.below (256);
            return "Chunk-Kennung";
        }
        case 3:   // Bytes in einem kleinen Chunk (die ersten 32 Bytes des Inhalts)
        {
            if (heads.empty()) return "keine Chunks";
            const size_t body = heads[rnd.below (heads.size())] + 8;
            const size_t count = 1 + rnd.below (3);
            for (size_t i = 0; i < count; ++i)
            {
                const size_t p = body + rnd.below (32);
                if (p < d.size())
                    d[p] = (unsigned char) rnd.below (256);
            }
            return "Chunk-Inhalt";
        }
        case 4:   // Datei abschneiden
            d.resize (rnd.below (d.size() + 1));
            return "abgeschnitten";
        default:  // Füllbyte entfernen oder einfügen
        {
            if (heads.empty()) return "keine Chunks";
            const size_t h = heads[rnd.below (heads.size())];
            if (rnd.below (2) && h > 12)
                d.erase (d.begin() + (std::ptrdiff_t) (h - 1));
            else
                d.insert (d.begin() + (std::ptrdiff_t) h, (unsigned char) 0);
            return "Fuellbyte";
        }
    }
}
} // namespace

int main (int argc, char** argv)
{
    if (argc < 5)
    {
        std::printf ("Aufruf: loaderfuzz <Startwert> <Durchlaeufe> <Arbeitsordner> datei1 datei2 ...\n");
        return 2;
    }
    const uint64_t seed = std::strtoull (argv[1], nullptr, 10);
    const long runs = std::strtol (argv[2], nullptr, 10);
    const std::string work = std::string (argv[3]) + "/";
    std::vector<Bytes> sources;
    std::vector<std::string> names;
    for (int i = 4; i < argc; ++i)
    {
        sources.push_back (readFile (argv[i]));
        names.push_back (argv[i]);
    }
    std::printf ("Startwert %llu, %ld Durchlaeufe, %zu Ausgangsdateien\n", (unsigned long long) seed, runs, sources.size());

    Random rnd (seed);
    int same = 0, wanted = 0, errors = 0;
    std::map<std::string, int> reasons;
    for (long run = 0; run < runs; ++run)
    {
        const size_t pick = rnd.below (sources.size());
        Bytes d = sources[pick];
        std::string what = mutate (d, rnd);
        if (rnd.below (3) == 0)
            what += " + " + mutate (d, rnd);                 // manchmal zwei Veränderungen

        const bool aiff = d.size() >= 4 && std::memcmp (d.data(), "FORM", 4) == 0;
        const std::string path = work + "fuzz_" + std::to_string (run) + (aiff ? ".aif" : ".wav");
        writeFile (path, d);

        const loadercheck::CheckResult r = loadercheck::compareLoaders (path);
        if (r.verdict == loadercheck::Verdict::Same)
            ++same;
        else if (r.verdict == loadercheck::Verdict::Wanted)
        {
            ++wanted;
            ++reasons[r.reason];
        }
        else
        {
            ++errors;
            const std::string keep = work + "fuzz_fehler_" + std::to_string (run) + (aiff ? ".aif" : ".wav");
            writeFile (keep, d);
            std::printf ("FEHLER  Lauf %ld (%s, aus %s): %s\n        behalten: %s\n", run, what.c_str(), names[pick].c_str(),
                         r.problem.c_str(), keep.c_str());
        }
        std::remove (path.c_str());
    }

    std::printf ("\nStartwert %llu: %d gleich, %d gewollt anders, %d Fehler\n", (unsigned long long) seed, same, wanted, errors);
    for (const auto& entry : reasons)
        std::printf ("  gewollt: %5d x %s\n", entry.second, entry.first.c_str());
    return errors == 0 ? 0 : 1;
}
