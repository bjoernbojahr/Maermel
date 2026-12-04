// Märmel – SFZ Sample Player
// Copyright (C) 2026 Björn Bojahr – http://www.bjoernbojahr.de/
// SPDX-License-Identifier: AGPL-3.0-or-later
// Additional terms under section 7 of the license (attribution, name): see NOTICE.md
//
// padded24test.cpp – prüft WAV-Dateien mit 24 Bit im 4-Byte-Container (Kopf sagt 24 Bit, nBlockAlign = 4 × Kanäle).
//
// Normale Programme schreiben solche Dateien beim 24-Bit-Export nicht; deshalb erzeugt dieser Test sie selbst:
// dasselbe Signal einmal regulär (24 Bit in 3 Bytes, als Referenz) und in mehreren 4-Byte-Varianten. Danach lädt
// er jede Datei mit loadSampleFile und vergleicht int32Data Wert für Wert mit der Referenz.
//
// Die erzeugten Dateien bleiben im Ordner liegen, damit man sie auch in anderen Samplern ausprobieren kann.
//
// Aufruf (aus dem Projektordner):
//   g++ -std=c++17 -O2 -Wall -Wextra -ISource/engine -ISource tests/padded24test.cpp Source/engine/*.cpp Source/engine/exs/*.cpp -o padded24test
//   mkdir -p /tmp/p24 && ./padded24test /tmp/p24
//
// Erwartung:
//   - Mit 1.0.3 schlägt "rechts_stereo_stille" fehl: Die Erkennung sieht nur die ersten 65536 Werte an, und die
//     sind dort digitale Stille. Das Sample spielt dann um 48 dB zu leise. Genau das behebt Planung 1.0.4, Punkt 8.
//   - "rechts_16bit_inhalt" ist eine bekannte Grenze (siehe Planung, Punkt 8): Bei nur 16 Bit Auflösung ist das
//     unterste Byte nie belegt, die Daten "unten" werden also nicht erkannt; dann wird bewusst NICHT geschoben
//     (zu leise ist harmlos, falsch geschoben wäre laut und verzerrt). Zählt nicht als Fehler.
//   - Die zweite bekannte Grenze ("unten"-Datei mit mehr als 30 s Stille am Anfang) hat bewusst keinen Testfall.
//   - Alle anderen Fälle: OK.

#include "../Source/engine/SampleFile.h"
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>
using namespace maermel;

namespace
{
const int kSampleRate = 44100;

// Wie die 24 Bit in der Datei abgelegt werden
enum class Layout
{
    Packed3,           // regulär: 3 Bytes je Sample (Referenz)
    Left4,             // 4 Bytes, Daten oben, unterstes Byte = Füllung (0) – der übliche Fall
    Right4SignExt,     // 4 Bytes, Daten unten, oberstes Byte = Vorzeichen-Erweiterung (0x00 bzw. 0xFF)
    Right4ZeroTop      // 4 Bytes, Daten unten, oberstes Byte immer 0 (Schreiber hat nicht vorzeichen-erweitert)
};

struct TestCase
{
    const char* name;
    Layout layout;
    int channels;
    double leadingSilenceSeconds;   // digitale Stille vor dem Signal
    double levelDb;                 // Pegel des Sinus in dBFS
    bool content16Bit;              // Signal nur mit 16 Bit Auflösung (unterstes der 24 Bit-Bytes immer 0)
    bool knownLimit;                // erwartete Abweichung, zählt nicht als Fehler
};

// Kleine Schreibhilfen: Little-Endian, Byte für Byte – unabhängig von der Byte-Reihenfolge des Rechners
void putLe16 (std::vector<uint8_t>& out, uint32_t v)
{
    out.push_back ((uint8_t) (v & 0xFF));
    out.push_back ((uint8_t) ((v >> 8) & 0xFF));
}

void putLe32 (std::vector<uint8_t>& out, uint32_t v)
{
    out.push_back ((uint8_t) (v & 0xFF));
    out.push_back ((uint8_t) ((v >> 8) & 0xFF));
    out.push_back ((uint8_t) ((v >> 16) & 0xFF));
    out.push_back ((uint8_t) ((v >> 24) & 0xFF));
}

void putTag (std::vector<uint8_t>& out, const char* tag)
{
    for (int i = 0; i < 4; ++i)
        out.push_back ((uint8_t) tag[i]);
}

// Erzeugt das Testsignal als 24-Bit-Werte (−8388608 … 8388607), Kanäle verschachtelt
std::vector<int32_t> makeSignal (const TestCase& tc)
{
    const int silenceFrames = (int) (tc.leadingSilenceSeconds * kSampleRate);
    const int toneFrames = kSampleRate;                       // 1 s Sinus
    const double amplitude = std::pow (10.0, tc.levelDb / 20.0);
    const double pi = 3.14159265358979323846;

    std::vector<int32_t> values;
    for (int f = 0; f < silenceFrames + toneFrames; ++f)
    {
        for (int c = 0; c < tc.channels; ++c)
        {
            if (f < silenceFrames)
            {
                values.push_back (0);
                continue;
            }
            // Zweiter Kanal mit anderer Frequenz, damit eine Kanal-Verwechslung auffiele
            const double freq = (c == 0) ? 440.0 : 660.0;
            const double x = amplitude * std::sin (2.0 * pi * freq * (f - silenceFrames) / kSampleRate);
            int32_t v = 0;
            if (tc.content16Bit)
                v = (int32_t) std::lround (x * 32767.0) * 256;    // 16-Bit-Wert, auf 24 Bit gestellt
            else
                v = (int32_t) std::lround (x * 8388607.0);
            values.push_back (v);
        }
    }
    return values;
}

// Schreibt eine WAV-Datei. Im fmt-Chunk steht immer 24 Bit; nBlockAlign verrät den 4-Byte-Container.
bool writeWav (const std::string& path, const TestCase& tc, Layout layout, const std::vector<int32_t>& values)
{
    const int bytesPerSample = (layout == Layout::Packed3) ? 3 : 4;

    std::vector<uint8_t> data;
    for (size_t i = 0; i < values.size(); ++i)
    {
        const uint32_t u = (uint32_t) values[i];
        const uint8_t b0 = (uint8_t) (u & 0xFF);           // unterstes Byte der 24 Bit
        const uint8_t b1 = (uint8_t) ((u >> 8) & 0xFF);
        const uint8_t b2 = (uint8_t) ((u >> 16) & 0xFF);   // oberstes Byte der 24 Bit (mit Vorzeichen-Bit 23)
        const uint8_t signByte = (b2 & 0x80) ? 0xFF : 0x00;

        if (layout == Layout::Packed3)
        {
            data.push_back (b0); data.push_back (b1); data.push_back (b2);
        }
        else if (layout == Layout::Left4)
        {
            data.push_back (0); data.push_back (b0); data.push_back (b1); data.push_back (b2);
        }
        else if (layout == Layout::Right4SignExt)
        {
            data.push_back (b0); data.push_back (b1); data.push_back (b2); data.push_back (signByte);
        }
        else // Right4ZeroTop
        {
            data.push_back (b0); data.push_back (b1); data.push_back (b2); data.push_back (0);
        }
    }

    std::vector<uint8_t> file;
    putTag (file, "RIFF");
    putLe32 (file, (uint32_t) (4 + 8 + 16 + 8 + data.size()));
    putTag (file, "WAVE");

    putTag (file, "fmt ");
    putLe32 (file, 16);
    putLe16 (file, 1);                                                    // PCM
    putLe16 (file, (uint32_t) tc.channels);
    putLe32 (file, (uint32_t) kSampleRate);
    putLe32 (file, (uint32_t) (kSampleRate * tc.channels * bytesPerSample));
    putLe16 (file, (uint32_t) (tc.channels * bytesPerSample));            // nBlockAlign
    putLe16 (file, 24);                                                   // wBitsPerSample: immer 24

    putTag (file, "data");
    putLe32 (file, (uint32_t) data.size());
    file.insert (file.end(), data.begin(), data.end());
    if (data.size() & 1)
        file.push_back (0);                                               // Füllbyte nach ungerader Länge

    std::ofstream f (path, std::ios::binary);
    f.write (reinterpret_cast<const char*> (file.data()), (std::streamsize) file.size());
    return (bool) f;
}

const char* layoutName (Layout layout)
{
    if (layout == Layout::Left4)         return "4 Bytes, Daten oben";
    if (layout == Layout::Right4SignExt) return "4 Bytes, Daten unten";
    if (layout == Layout::Right4ZeroTop) return "4 Bytes, unten, ohne Vorzeichen";
    return "3 Bytes";
}
} // namespace

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::printf ("Aufruf: padded24test <Ordner für die Testdateien>\n");
        return 2;
    }
    const std::string folder = std::string (argv[1]) + "/";

    const TestCase cases[] =
    {
        //  Name                     Ausrichtung            Kan.  Stille  Pegel   16 Bit  bek. Grenze
        { "links_mono",              Layout::Left4,          1,   0.0,   -6.0,  false,  false },
        { "links_stereo",            Layout::Left4,          2,   0.0,   -6.0,  false,  false },
        { "links_stereo_stille",     Layout::Left4,          2,   2.0,   -6.0,  false,  false },
        { "links_leise_-50dB",       Layout::Left4,          2,   0.0,  -50.0,  false,  false },  // darf NICHT geschoben werden
        { "rechts_mono",             Layout::Right4SignExt,  1,   0.0,   -6.0,  false,  false },
        { "rechts_stereo",           Layout::Right4SignExt,  2,   0.0,   -6.0,  false,  false },
        { "rechts_stereo_stille",    Layout::Right4SignExt,  2,   2.0,   -6.0,  false,  false },  // 1.0.3: FEHLER
        { "rechts_ohne_vorzeichen",  Layout::Right4ZeroTop,  2,   0.0,   -6.0,  false,  false },
        { "rechts_16bit_inhalt",     Layout::Right4SignExt,  2,   0.0,   -6.0,  true,   true  },
    };

    int errors = 0;
    for (const TestCase& tc : cases)
    {
        const std::vector<int32_t> values = makeSignal (tc);
        const std::string refPath = folder + "p24_" + tc.name + "_referenz.wav";
        const std::string testPath = folder + "p24_" + tc.name + ".wav";
        if (! writeWav (refPath, tc, Layout::Packed3, values) || ! writeWav (testPath, tc, tc.layout, values))
        {
            std::printf ("FEHLER  %s: Datei konnte nicht geschrieben werden\n", tc.name);
            ++errors;
            continue;
        }

        SampleData ref, test;
        std::string errRef, errTest;
        const bool okRef = loadSampleFile (refPath, ref, errRef);
        const bool okTest = loadSampleFile (testPath, test, errTest);
        if (! okRef || ! okTest)
        {
            std::printf ("FEHLER  %-24s Laden fehlgeschlagen: %s %s\n", tc.name, errRef.c_str(), errTest.c_str());
            ++errors;
            continue;
        }

        // Wert für Wert vergleichen; erste Abweichung merken
        bool same = test.numFrames == ref.numFrames && test.numChannels == ref.numChannels
                    && test.int32Data.size() == ref.int32Data.size();
        size_t firstDiff = 0;
        if (same)
        {
            for (size_t i = 0; i < ref.int32Data.size(); ++i)
            {
                if (test.int32Data[i] != ref.int32Data[i])
                {
                    same = false;
                    firstDiff = i;
                    break;
                }
            }
        }

        const char* verdict = "OK    ";
        if (! same)
            verdict = tc.knownLimit ? "GRENZE" : "FEHLER";
        if (! same && ! tc.knownLimit)
            ++errors;

        std::printf ("%s  %-24s %-32s %d Kan., %.0f s Stille, %5.0f dB", verdict, tc.name, layoutName (tc.layout),
                     tc.channels, tc.leadingSilenceSeconds, tc.levelDb);
        if (! same && firstDiff < ref.int32Data.size() && firstDiff < test.int32Data.size())
            std::printf ("  – Wert %zu: %d statt %d", firstDiff, test.int32Data[firstDiff], ref.int32Data[firstDiff]);
        std::printf ("\n");
    }

    std::printf ("\n%d Fehler\n", errors);
    return errors == 0 ? 0 : 1;
}
