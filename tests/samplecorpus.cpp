// Märmel – SFZ Sample Player
// Copyright (C) 2026 Björn Bojahr – http://www.bjoernbojahr.de/
// SPDX-License-Identifier: AGPL-3.0-or-later
// Additional terms under section 7 of the license (attribution, name): see NOTICE.md
//
// samplecorpus.cpp – erzeugt einen Satz WAV- und AIFF-Testdateien für den Vergleich alter gegen neuer Lader
// (tests/loadercompare.cpp) und als Ausgangsmaterial für den Fuzz-Test (tests/loaderfuzz.cpp).
//
// Enthalten: alle Bittiefen (8/12/16/20/24/32 Bit, 24 im 4-Byte-Container in beiden Ausrichtungen, Float 32/64),
// WAV, WAVE_FORMAT_EXTENSIBLE, AIFF und AIFC (NONE, sowt, fl32, fl64, in24, komprimiert), mono/stereo, Loops und
// Grundton (smpl, inst, INST/MARK), Restbytes, Dateien um die Blockgröße des Laders (1 MB) herum, fehlende Füllbytes,
// doppelte Chunks und eine Reihe gezielt beschädigter Dateien. Keine Bibliothek nötig.
//
// Aufruf (aus dem Projektordner):
//   g++ -std=c++17 -O2 -Wall -Wextra tests/samplecorpus.cpp -o samplecorpus
//   mkdir -p /tmp/korpus && ./samplecorpus /tmp/korpus            (kleiner Satz, wenige MB)
//   ./samplecorpus /tmp/korpus gross                               (zusätzlich drei große Dateien je ca. 100 MB
//                                                                    zum Messen der Speicherspitze)

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace
{
using Bytes = std::vector<uint8_t>;
std::string folder;
int written = 0;

// ---- Schreibhilfen: Byte für Byte, unabhängig von der Byte-Reihenfolge des Rechners ----------------------------

void le16 (Bytes& b, uint32_t v) { b.push_back ((uint8_t) v); b.push_back ((uint8_t) (v >> 8)); }
void le32 (Bytes& b, uint32_t v) { for (int i = 0; i < 4; ++i) b.push_back ((uint8_t) (v >> (8 * i))); }
void be16 (Bytes& b, uint32_t v) { b.push_back ((uint8_t) (v >> 8)); b.push_back ((uint8_t) v); }
void be32 (Bytes& b, uint32_t v) { for (int i = 3; i >= 0; --i) b.push_back ((uint8_t) (v >> (8 * i))); }
void tag (Bytes& b, const char* t) { for (int i = 0; i < 4; ++i) b.push_back ((uint8_t) t[i]); }
void append (Bytes& b, const Bytes& more) { b.insert (b.end(), more.begin(), more.end()); }

// Chunk mit Kennung, Länge und Inhalt; Füllbyte nach ungerader Länge (abschaltbar), Länge frei wählbar
Bytes chunk (const char* id, const Bytes& body, bool bigEndian, bool pad = true, int64_t declared = -1)
{
    Bytes c;
    tag (c, id);
    const uint32_t size = declared >= 0 ? (uint32_t) declared : (uint32_t) body.size();
    if (bigEndian) be32 (c, size); else le32 (c, size);
    append (c, body);
    if (pad && (body.size() & 1))
        c.push_back (0);
    return c;
}

void save (const std::string& name, const Bytes& data)
{
    std::ofstream f (folder + name, std::ios::binary);
    f.write (reinterpret_cast<const char*> (data.data()), (std::streamsize) data.size());
    ++written;
}

// RIFF/WAVE bzw. FORM/AIFF um die Chunks legen
Bytes riff (const Bytes& chunks)
{
    Bytes f; tag (f, "RIFF"); le32 (f, (uint32_t) (4 + chunks.size())); tag (f, "WAVE"); append (f, chunks); return f;
}
Bytes form (const Bytes& chunks, bool aifc)
{
    Bytes f; tag (f, "FORM"); be32 (f, (uint32_t) (4 + chunks.size())); tag (f, aifc ? "AIFC" : "AIFF"); append (f, chunks); return f;
}

// ---- Signal -------------------------------------------------------------------------------------------------------

// Sinus mit etwas Rauschen (damit alle Bytes belegt sind), Wert −1 … +1; Kanal 2 mit anderer Frequenz
double signal (int64_t frame, int channel)
{
    const double pi = 3.14159265358979323846;
    const double f = channel == 0 ? 440.0 : 660.0 + 110.0 * channel;
    const double noise = (double) (((uint32_t) (frame * 2654435761u + (uint32_t) channel * 40503u) >> 8) & 0xFFFF) / 65535.0 - 0.5;
    return 0.7 * std::sin (2.0 * pi * f * (double) frame / 44100.0) + 0.01 * noise;
}

enum class Kind { Int, Float };

// Audiodaten erzeugen: 'bits' gültige Bits in 'bytesPer' Bytes, linksbündig (AIFF/WAV üblich),
// bigEndian für AIFF, unsigned8 für WAV-8-Bit. rightJustified24: 24 Bit unten im 4-Byte-Container.
Bytes makeAudio (int64_t frames, int channels, int bits, int bytesPer, Kind kind, bool bigEndian,
                 bool unsigned8, bool rightJustified24 = false)
{
    Bytes out;
    out.reserve ((size_t) (frames * channels * bytesPer));
    for (int64_t fr = 0; fr < frames; ++fr)
    {
        for (int c = 0; c < channels; ++c)
        {
            const double x = signal (fr, c);
            uint8_t b[8] = {};
            if (kind == Kind::Float && bytesPer == 4)
            {
                const float v = (float) x; uint32_t u; std::memcpy (&u, &v, 4);
                for (int i = 0; i < 4; ++i) b[i] = (uint8_t) (u >> (8 * (3 - i)));            // b[0] = höchstes Byte
            }
            else if (kind == Kind::Float)
            {
                const double v = x; uint64_t u; std::memcpy (&u, &v, 8);
                for (int i = 0; i < 8; ++i) b[i] = (uint8_t) (u >> (8 * (7 - i)));
            }
            else
            {
                // Ganzzahl mit 'bits' gültigen Bits, linksbündig in bytesPer Bytes
                const int64_t maxV = ((int64_t) 1 << (bits - 1)) - 1;
                int64_t v = (int64_t) std::llround (x * (double) maxV);
                uint64_t u = 0;
                if (rightJustified24)
                    u = (uint64_t) (int64_t) v;                                               // unten, Vorzeichen oben
                else
                    u = (uint64_t) v << (bytesPer * 8 - bits);
                if (bytesPer == 1 && unsigned8)
                    u = (uint64_t) (v + 128) << 0;
                for (int i = 0; i < bytesPer; ++i)
                    b[i] = (uint8_t) (u >> (8 * (bytesPer - 1 - i)));
            }
            for (int i = 0; i < bytesPer; ++i)
                out.push_back (bigEndian ? b[i] : b[bytesPer - 1 - i]);
        }
    }
    return out;
}

// ---- WAV-Bausteine ------------------------------------------------------------------------------------------------

Bytes fmtBody (int formatTag, int channels, uint32_t rate, int blockAlign, int bits)
{
    Bytes b; le16 (b, (uint32_t) formatTag); le16 (b, (uint32_t) channels); le32 (b, rate);
    le32 (b, rate * (uint32_t) blockAlign); le16 (b, (uint32_t) blockAlign); le16 (b, (uint32_t) bits);
    return b;
}

Bytes fmtExtensible (int subFormat, int channels, uint32_t rate, int containerBits, int validBits)
{
    const int blockAlign = channels * containerBits / 8;
    Bytes b = fmtBody (0xFFFE, channels, rate, blockAlign, containerBits);
    le16 (b, 22); le16 (b, (uint32_t) validBits); le32 (b, channels == 2 ? 3u : 4u);
    le16 (b, (uint32_t) subFormat);                                        // GUID: erste 2 Bytes = Formattyp
    const uint8_t rest[14] = { 0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 };
    b.insert (b.end(), rest, rest + 14);
    return b;
}

Bytes smplBody (int rootKey, int64_t loopStart, int64_t loopEnd, uint32_t pitchFraction = 0)
{
    Bytes b; le32 (b, 0); le32 (b, 0); le32 (b, 22675); le32 (b, (uint32_t) rootKey); le32 (b, pitchFraction);
    le32 (b, 0); le32 (b, 0);
    const bool loop = loopStart >= 0;
    le32 (b, loop ? 1u : 0u); le32 (b, 0);
    if (loop)
    {
        le32 (b, 0); le32 (b, 0); le32 (b, (uint32_t) loopStart); le32 (b, (uint32_t) loopEnd); le32 (b, 0); le32 (b, 0);
    }
    return b;
}

Bytes instBody (int note) { Bytes b = { (uint8_t) note, 0, 0, 0, 127, 1, 127 }; return b; }

// Einfache PCM-WAV mit optionalem smpl
Bytes simpleWav (int64_t frames, int channels, int bits, int bytesPer, Kind kind, int rootKey = -1,
                 int64_t loopStart = -1, int64_t loopEnd = -1, int formatTag = -1)
{
    const int tagValue = formatTag >= 0 ? formatTag : (kind == Kind::Float ? 3 : 1);
    Bytes c = chunk ("fmt ", fmtBody (tagValue, channels, 44100, channels * bytesPer, bits), false);
    append (c, chunk ("data", makeAudio (frames, channels, bits, bytesPer, kind, false, bits <= 8), false));
    if (rootKey >= 0 || loopStart >= 0)
        append (c, chunk ("smpl", smplBody (rootKey < 0 ? 60 : rootKey, loopStart, loopEnd), false));
    return riff (c);
}

// ---- AIFF-Bausteine -----------------------------------------------------------------------------------------------

// 80-Bit-Gleitkommazahl für die Samplerate (nur ganze Zahlen)
void extended80 (Bytes& b, uint32_t rate)
{
    int exponent = 16383 + 31;
    uint64_t mantissa = (uint64_t) rate << 32;
    while ((mantissa & 0x8000000000000000ull) == 0 && mantissa != 0) { mantissa <<= 1; --exponent; }
    be16 (b, (uint32_t) exponent);
    for (int i = 7; i >= 0; --i) b.push_back ((uint8_t) (mantissa >> (8 * i)));
}

Bytes commBody (int channels, uint32_t frames, int bits, uint32_t rate, const char* compression = nullptr)
{
    Bytes b; be16 (b, (uint32_t) channels); be32 (b, frames); be16 (b, (uint32_t) bits); extended80 (b, rate);
    if (compression != nullptr)
    {
        tag (b, compression);
        b.push_back (0); b.push_back (0);                                 // leerer Pascal-String (Name), gerade Länge
    }
    return b;
}

Bytes ssndBody (const Bytes& audio, uint32_t offset = 0)
{
    Bytes b; be32 (b, offset); be32 (b, 0);
    for (uint32_t i = 0; i < offset; ++i) b.push_back (0);
    append (b, audio);
    return b;
}

Bytes markBody (uint32_t start, uint32_t end)
{
    Bytes b; be16 (b, 2);
    be16 (b, 1); be32 (b, start); b.push_back (1); b.push_back ('a');     // Name "a": 1 + 1 Bytes, gerade
    be16 (b, 2); be32 (b, end);   b.push_back (1); b.push_back ('b');
    return b;
}

Bytes instAiffBody (int note, int loopMode)
{
    Bytes b = { (uint8_t) note, 0, 0, 127, 1, 127 };
    be16 (b, 0);                                                          // gain
    be16 (b, (uint32_t) loopMode); be16 (b, 1); be16 (b, 2);              // Sustain-Loop: Modus, Marker 1, Marker 2
    be16 (b, 0); be16 (b, 0); be16 (b, 0);                                // Release-Loop: aus
    return b;
}

Bytes simpleAiff (int64_t frames, int channels, int bits, bool withLoop, bool aifc = false, const char* comp = nullptr,
                  Kind kind = Kind::Int, bool littleEndianData = false)
{
    const int bytesPer = (bits + 7) / 8;
    Bytes audio = makeAudio (frames, channels, bits, bytesPer, kind, ! littleEndianData, false);
    Bytes c = chunk ("COMM", commBody (channels, (uint32_t) frames, bits, 44100, aifc ? (comp ? comp : "NONE") : nullptr), true);
    if (withLoop)
    {
        append (c, chunk ("MARK", markBody (1000, 5000), true));
        append (c, chunk ("INST", instAiffBody (62, 1), true));
    }
    append (c, chunk ("SSND", ssndBody (audio), true));
    return form (c, aifc);
}

// ---- Die Testdateien ----------------------------------------------------------------------------------------------

void normalFiles()
{
    const int64_t n = 12000;
    // WAV PCM, alle üblichen Bittiefen, mono und stereo, mit und ohne smpl
    save ("w08_mono.wav",            simpleWav (n, 1, 8, 1, Kind::Int));
    save ("w08_stereo_loop.wav",     simpleWav (n, 2, 8, 1, Kind::Int, 57, 100, 9000));
    save ("w12_in2bytes.wav",        simpleWav (n, 1, 12, 2, Kind::Int));
    save ("w16_mono.wav",            simpleWav (n, 1, 16, 2, Kind::Int));
    save ("w16_stereo_loop.wav",     simpleWav (n, 2, 16, 2, Kind::Int, 64, 2000, 11000));
    save ("w16_root_noloop.wav",     simpleWav (n, 2, 16, 2, Kind::Int, 48));
    save ("w16_loop_end_hinter.wav", simpleWav (n, 1, 16, 2, Kind::Int, 60, 500, 50000));
    save ("w16_loop_end_exkl.wav",   simpleWav (n, 1, 16, 2, Kind::Int, 60, 500, n));
    save ("w16_loop_start_hinter.wav", simpleWav (n, 1, 16, 2, Kind::Int, 60, 20000, 30000));
    save ("w16_root_200.wav",        simpleWav (n, 1, 16, 2, Kind::Int, 200));
    save ("w16_6kanal.wav",          simpleWav (n, 6, 16, 2, Kind::Int));
    save ("w20_in3bytes.wav",        simpleWav (n, 2, 20, 3, Kind::Int));
    save ("w24_mono.wav",            simpleWav (n, 1, 24, 3, Kind::Int));
    save ("w24_stereo_loop.wav",     simpleWav (n, 2, 24, 3, Kind::Int, 70, 300, 7000));
    save ("w32_int.wav",             simpleWav (n, 2, 32, 4, Kind::Int));
    save ("w32_float.wav",           simpleWav (n, 2, 32, 4, Kind::Float));
    save ("w64_float.wav",           simpleWav (n, 1, 64, 8, Kind::Float));

    // WAVE_FORMAT_EXTENSIBLE
    {
        Bytes c = chunk ("fmt ", fmtExtensible (1, 2, 44100, 32, 24), false);
        append (c, chunk ("data", makeAudio (n, 2, 24, 4, Kind::Int, false, false), false));
        save ("wext_pcm24in32.wav", riff (c));
        Bytes c2 = chunk ("fmt ", fmtExtensible (3, 2, 44100, 32, 32), false);
        append (c2, chunk ("data", makeAudio (n, 2, 32, 4, Kind::Float, false, false), false));
        save ("wext_float.wav", riff (c2));
        Bytes c3 = chunk ("fmt ", fmtExtensible (1, 1, 48000, 16, 16), false);
        append (c3, chunk ("data", makeAudio (n, 1, 16, 2, Kind::Int, false, false), false));
        save ("wext_pcm16.wav", riff (c3));
    }

    // 24 Bit im 4-Byte-Container, Kopf sagt 24 Bit (oben und unten ausgerichtet)
    {
        Bytes c = chunk ("fmt ", fmtBody (1, 2, 44100, 8, 24), false);
        append (c, chunk ("data", makeAudio (n, 2, 24, 4, Kind::Int, false, false), false));
        save ("w24in32_oben.wav", riff (c));
        Bytes c2 = chunk ("fmt ", fmtBody (1, 2, 44100, 8, 24), false);
        append (c2, chunk ("data", makeAudio (n, 2, 24, 4, Kind::Int, false, false, true), false));
        save ("w24in32_unten.wav", riff (c2));
    }

    // Chunks in anderer Reihenfolge und Zusatz-Chunks
    {
        Bytes c = chunk ("JUNK", Bytes (28, 0), false);
        append (c, chunk ("LIST", Bytes { 'I', 'N', 'F', 'O', 'I', 'N', 'A', 'M', 3, 0, 0, 0, 'a', 'b', 'c', 0 }, false));
        append (c, chunk ("data", makeAudio (n, 1, 16, 2, Kind::Int, false, false), false));
        append (c, chunk ("fmt ", fmtBody (1, 1, 44100, 2, 16), false));
        append (c, chunk ("smpl", smplBody (66, 10, 9000), false));
        append (c, chunk ("inst", instBody (66), false, true));
        save ("w16_data_vor_fmt.wav", riff (c));
    }

    // WAV-inst: 7 Bytes mit Füllbyte, 7 Bytes ohne Füllbyte, Angabe 8 (wie DSP-Quattro), nur inst ohne smpl
    for (int variant = 0; variant < 3; ++variant)
    {
        Bytes c = chunk ("fmt ", fmtBody (1, 1, 44100, 2, 16), false);
        Bytes inst = instBody (55);
        if (variant == 2) inst.push_back (0);
        append (c, chunk ("inst", inst, false, variant == 0));
        append (c, chunk ("data", makeAudio (n, 1, 16, 2, Kind::Int, false, false), false));
        const char* names[] = { "w16_inst7_fuell.wav", "w16_inst7_ohnefuell.wav", "w16_inst8.wav" };
        save (names[variant], riff (c));
    }

    // smpl ohne Loop (36 Bytes), zwei smpl (erster gilt), zwei data (erster gilt)
    {
        Bytes c = chunk ("fmt ", fmtBody (1, 1, 44100, 2, 16), false);
        append (c, chunk ("data", makeAudio (n, 1, 16, 2, Kind::Int, false, false), false));
        append (c, chunk ("smpl", smplBody (61, -1, -1), false));
        append (c, chunk ("smpl", smplBody (62, 100, 200), false));
        append (c, chunk ("data", makeAudio (100, 1, 16, 2, Kind::Int, false, false), false));
        save ("w16_doppelt.wav", riff (c));
    }

    // Restbytes am Ende der Daten (kein ganzer Frame)
    {
        Bytes audio = makeAudio (n, 2, 24, 3, Kind::Int, false, false);
        audio.push_back (1); audio.push_back (2); audio.push_back (3); audio.push_back (4);
        Bytes c = chunk ("fmt ", fmtBody (1, 2, 44100, 6, 24), false);
        append (c, chunk ("data", audio, false));
        save ("w24_restbytes.wav", riff (c));
    }

    // AIFF/AIFC
    save ("a08_mono.aif",         simpleAiff (n, 1, 8, false));
    save ("a16_stereo_loop.aif",  simpleAiff (n, 2, 16, true));
    save ("a24_mono_loop.aif",    simpleAiff (n, 1, 24, true));
    save ("a32_stereo.aif",       simpleAiff (n, 2, 32, false));
    save ("a12_mono.aif",         simpleAiff (n, 1, 12, false));
    save ("c16_none.aifc",        simpleAiff (n, 2, 16, false, true, "NONE"));
    save ("c16_sowt.aifc",        simpleAiff (n, 2, 16, true, true, "sowt", Kind::Int, true));
    save ("c24_in24.aifc",        simpleAiff (n, 1, 24, false, true, "in24"));
    save ("c32_fl32.aifc",        simpleAiff (n, 2, 32, false, true, "fl32", Kind::Float));
    save ("c64_fl64.aifc",        simpleAiff (n, 1, 64, true, true, "fl64", Kind::Float));
    save ("c16_ima4.aifc",        simpleAiff (n, 1, 16, false, true, "ima4"));

    // AIFF: COMM-Frames kleiner als SSND (Restbytes), COMM-Frames 0, SSND mit Offset
    {
        Bytes audio = makeAudio (n, 1, 16, 2, Kind::Int, true, false);
        Bytes c = chunk ("COMM", commBody (1, (uint32_t) (n - 500), 16, 44100), true);
        append (c, chunk ("SSND", ssndBody (audio), true));
        save ("a16_comm_kuerzer.aif", form (c, false));
        Bytes c2 = chunk ("COMM", commBody (1, 0, 16, 44100), true);
        append (c2, chunk ("SSND", ssndBody (audio), true));
        save ("a16_comm_null.aif", form (c2, false));
        Bytes c3 = chunk ("COMM", commBody (1, (uint32_t) n, 16, 44100), true);
        append (c3, chunk ("SSND", ssndBody (audio, 64), true));
        save ("a16_ssnd_offset.aif", form (c3, false));
    }

    // Dateien um die Blockgröße des Laders (1 MB) herum: 16 Bit stereo (4 Bytes je Frame) und 24 Bit stereo (6)
    {
        const int64_t mb = 1 << 20;
        const int64_t frames16[] = { mb / 4 - 1, mb / 4, mb / 4 + 1, 2 * mb / 4, 3 * mb / 4 + 7 };
        for (int64_t f : frames16)
            save ("blk16_" + std::to_string (f) + ".wav", simpleWav (f, 2, 16, 2, Kind::Int, 60, 10, f - 10));
        const int64_t frames24[] = { mb / 6, mb / 6 + 1, 2 * (mb / 6), 2 * (mb / 6) + 1 };
        for (int64_t f : frames24)
            save ("blk24_" + std::to_string (f) + ".wav", simpleWav (f, 2, 24, 3, Kind::Int));
        save ("blk08_" + std::to_string (mb + 3) + ".wav", simpleWav (mb + 3, 1, 8, 1, Kind::Int));
        save ("blkaiff16_" + std::to_string (mb / 4 + 1) + ".aif", simpleAiff (mb / 4 + 1, 2, 16, true));
        save ("blksowt_" + std::to_string (mb / 4 + 3) + ".aifc", simpleAiff (mb / 4 + 3, 2, 16, false, true, "sowt", Kind::Int, true));
    }
}

void damagedFiles()
{
    const int64_t n = 3000;
    Bytes audio16 = makeAudio (n, 1, 16, 2, Kind::Int, false, false);
    Bytes audio16be = makeAudio (n, 1, 16, 2, Kind::Int, true, false);

    // Nicht fertig geschriebene WAV: data-Länge 0xFFFFFFFF
    {
        Bytes c = chunk ("fmt ", fmtBody (1, 1, 44100, 2, 16), false);
        append (c, chunk ("data", audio16, false, true, 0xFFFFFFFFll));
        save ("x_data_ffffffff.wav", riff (c));
    }
    // data länger angegeben als vorhanden
    {
        Bytes c = chunk ("fmt ", fmtBody (1, 2, 44100, 4, 16), false);
        append (c, chunk ("data", audio16, false, true, (int64_t) audio16.size() * 3));
        save ("x_data_zu_lang.wav", riff (c));
    }
    // fmt zu kurz (14 Bytes), fmt 16 Bytes aber Datei endet in fmt
    {
        Bytes fmt = fmtBody (1, 1, 44100, 2, 16); fmt.resize (14);
        Bytes c = chunk ("fmt ", fmt, false);
        append (c, chunk ("data", audio16, false));
        save ("x_fmt14.wav", riff (c));
        Bytes f2 = riff (chunk ("fmt ", fmtBody (1, 1, 44100, 2, 16), false));
        f2.resize (f2.size() - 6);
        save ("x_fmt_abgeschnitten.wav", f2);
    }
    // Formate, die nicht geladen werden
    save ("x_adpcm.wav",       simpleWav (n, 1, 4, 1, Kind::Int, -1, -1, -1, 2));
    save ("x_float24.wav",     simpleWav (n, 1, 24, 3, Kind::Float));
    save ("x_int40.wav",       simpleWav (n, 1, 40, 5, Kind::Int));
    save ("x_bits0.wav",       simpleWav (n, 1, 0, 2, Kind::Int, -1, -1, -1, 1));
    {
        Bytes c = chunk ("fmt ", fmtBody (3, 1, 44100, 3, 24), false);
        append (c, chunk ("data", Bytes(), false));
        save ("x_float24_leer.wav", riff (c));
        Bytes c2 = chunk ("fmt ", fmtBody (1, 0, 44100, 2, 16), false);
        append (c2, chunk ("data", audio16, false));
        save ("x_kanaele0.wav", riff (c2));
        Bytes c3 = chunk ("fmt ", fmtBody (1, 1, 0, 2, 16), false);
        append (c3, chunk ("data", audio16, false));
        save ("x_rate0.wav", riff (c3));
        Bytes c4 = chunk ("fmt ", fmtBody (1, 1, 44100, 2, 16), false);
        append (c4, chunk ("data", Bytes(), false));
        save ("x_data_leer.wav", riff (c4));
        Bytes c5 = chunk ("fmt ", fmtBody (1, 1, 44100, 2, 16), false);
        save ("x_ohne_data.wav", riff (c5));
    }
    // Wave-List statt data
    {
        Bytes list = { 'w', 'a', 'v', 'l' };
        append (list, chunk ("data", audio16, false));
        Bytes slnt; le32 (slnt, 500);
        append (list, chunk ("slnt", slnt, false));
        Bytes c = chunk ("fmt ", fmtBody (1, 1, 44100, 2, 16), false);
        append (c, chunk ("LIST", list, false));
        save ("x_wavl.wav", riff (c));
    }
    // smpl zu kurz (20 Bytes: Grundton da, kein Loop) und 60 Bytes mit Loop-Anzahl 1, aber Datei endet
    {
        Bytes s = smplBody (65, 10, 2000); s.resize (20);
        Bytes c = chunk ("fmt ", fmtBody (1, 1, 44100, 2, 16), false);
        append (c, chunk ("data", audio16, false));
        append (c, chunk ("smpl", s, false));
        append (c, chunk ("smpl", smplBody (66, 10, 2000), false));
        save ("x_smpl20_dann_voll.wav", riff (c));
        Bytes s2 = smplBody (65, 10, 2000); s2.resize (10);
        Bytes c2 = chunk ("fmt ", fmtBody (1, 1, 44100, 2, 16), false);
        append (c2, chunk ("data", audio16, false));
        append (c2, chunk ("smpl", s2, false));
        append (c2, chunk ("smpl", smplBody (67, 10, 2000), false));
        save ("x_smpl10_dann_voll.wav", riff (c2));
    }
    // Unplausible Chunk-Kennung zwischen fmt und data
    {
        Bytes c = chunk ("fmt ", fmtBody (1, 1, 44100, 2, 16), false);
        Bytes bad = { 0x01, 0x02, 0x03, 0x04, 8, 0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 8 };
        append (c, bad);
        append (c, chunk ("data", audio16, false));
        save ("x_kennung_unplausibel.wav", riff (c));
    }
    // Sehr viele kleine Chunks vor data (1200)
    {
        Bytes c = chunk ("fmt ", fmtBody (1, 1, 44100, 2, 16), false);
        for (int i = 0; i < 1200; ++i)
            append (c, chunk ("JUNK", Bytes (2, 0), false));
        append (c, chunk ("data", audio16, false));
        save ("x_1200_chunks.wav", riff (c));
    }
    // AIFF: COMM zu kurz, AIFC mit 18-Byte-COMM, SSND zu kurz, INST zu kurz, SSND-Offset hinter dem Dateiende
    {
        Bytes comm = commBody (1, (uint32_t) n, 16, 44100); comm.resize (16);
        Bytes c = chunk ("COMM", comm, true);
        append (c, chunk ("SSND", ssndBody (audio16be), true));
        save ("x_comm16.aif", form (c, false));

        Bytes c2 = chunk ("COMM", commBody (1, (uint32_t) n, 16, 44100), true);   // 18 Bytes, aber AIFC
        append (c2, chunk ("SSND", ssndBody (audio16be), true));
        save ("x_aifc_comm18.aifc", form (c2, true));

        Bytes c3 = chunk ("COMM", commBody (1, (uint32_t) n, 16, 44100), true);
        append (c3, chunk ("SSND", Bytes { 0, 0, 0, 0 }, true));
        save ("x_ssnd4.aif", form (c3, false));

        Bytes inst = instAiffBody (63, 1); inst.resize (10);
        Bytes c4 = chunk ("COMM", commBody (1, (uint32_t) n, 16, 44100), true);
        append (c4, chunk ("MARK", markBody (100, 900), true));
        append (c4, chunk ("INST", inst, true));
        append (c4, chunk ("INST", instAiffBody (64, 1), true));
        append (c4, chunk ("SSND", ssndBody (audio16be), true));
        save ("x_inst10_dann_voll.aif", form (c4, false));

        Bytes ssnd; be32 (ssnd, 100000); be32 (ssnd, 0); append (ssnd, audio16be);
        Bytes c5 = chunk ("COMM", commBody (1, (uint32_t) n, 16, 44100), true);
        append (c5, chunk ("SSND", ssnd, true));
        save ("x_ssnd_offset_hinter.aif", form (c5, false));

        Bytes c6 = chunk ("COMM", commBody (-1, (uint32_t) n, 16, 44100), true);
        append (c6, chunk ("SSND", ssndBody (audio16be), true));
        save ("x_aiff_kanaele_neg.aif", form (c6, false));

        Bytes c7 = chunk ("COMM", commBody (1, (uint32_t) n, 16, 44100), true);
        save ("x_aiff_ohne_ssnd.aif", form (c7, false));
    }
    // Keine Audiodatei, zu kurz, leer
    save ("x_leer.wav", Bytes());
    save ("x_5bytes.wav", Bytes { 'R', 'I', 'F', 'F', 0 });
    save ("x_text.wav", Bytes { 'H', 'a', 'l', 'l', 'o', ' ', 'W', 'e', 'l', 't', '!', '!', '!', '!' });
    {
        Bytes rf; tag (rf, "RF64"); le32 (rf, 0xFFFFFFFF); tag (rf, "WAVE");
        save ("x_rf64.wav", rf);
    }
}

// Große Dateien zum Messen der Speicherspitze beim Laden (je ca. 100 MB)
void bigFiles()
{
    const int64_t frames = 100ll * 1024 * 1024 / 4;
    save ("gross_16bit.wav", simpleWav (frames, 2, 16, 2, Kind::Int));
    save ("gross_24bit.wav", simpleWav (100ll * 1024 * 1024 / 6, 2, 24, 3, Kind::Int));
    save ("gross_08bit.wav", simpleWav (100ll * 1024 * 1024 / 2, 2, 8, 1, Kind::Int));
}
} // namespace

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::printf ("Aufruf: samplecorpus <Ordner> [gross]\n");
        return 2;
    }
    folder = std::string (argv[1]) + "/";
    normalFiles();
    damagedFiles();
    if (argc >= 3 && std::string (argv[2]) == "gross")
        bigFiles();
    std::printf ("%d Dateien geschrieben nach %s\n", written, folder.c_str());
    return 0;
}
