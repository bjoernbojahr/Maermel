// Märmel – SFZ Sample Player
// Copyright (C) 2026 Björn Bojahr – http://www.bjoernbojahr.de/
// SPDX-License-Identifier: AGPL-3.0-or-later
// Additional terms under section 7 of the license (attribution, name): see NOTICE.md
//
// SampleFile.cpp – Märmel Engine
//
// Aufbau (seit 1.0.4):
//   FileReader      – liest an einer Position aus der Datei, ohne sie ganz in den Speicher zu holen
//   readLayout      – EIN Durchlauf durch die Chunks; alle Sonderfälle der Formate stehen hier und nur hier.
//                     Laden, Speicherschätzung und Kopfdaten-Funktionen nutzen ihn gemeinsam.
//   loadSampleFile  – legt das Ziel einmal in der endgültigen Größe an und liest die Audiodaten in Blöcken
//                     von 1 MB hinein. Speicherspitze = Ergebnis + ein Block (bis 1.0.3: ganze Datei + Ergebnis).
// Die Umwandlungsschleifen (Byte-Reihenfolge, Vorzeichen, 8/16/24/32 Bit, Float 32/64) sind dieselben wie bis 1.0.3;
// der Klang bleibt bitgleich. Der alte Lader liegt als Referenz in tests/legacy/SampleFile103.cpp.

#include "SampleFile.h"
#include "FileUtil.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <map>

// Märmel setzt einen 64-Bit-Build voraus: Speichergrößen und Längen (z. B. Abtastrate × 30 s in finishPadded24, auch
// bei einer beschädigten Abtastrate bis 4,29 GHz) werden in size_t gerechnet und dürfen nicht überlaufen.
static_assert (sizeof (size_t) >= 8, "Maermel requires a 64-bit build");

namespace maermel
{
namespace
{

// Blockgröße beim Lesen der Audiodaten. Konstante, leicht änderbar; 1 MB hält die Speicherspitze klein und ist
// für Festplatte, SSD und Netzlaufwerk eine gute Größe.
constexpr size_t kReadBlockBytes = (size_t) 1 << 20;

// Höchstens so viele Chunks werden durchlaufen (wie bis 1.0.3 bei den Kopfdaten). Echte Dateien haben eine Handvoll;
// die Grenze schützt nur bei beschädigten Dateien vor sehr vielen kleinen Lesezugriffen. Beim Erreichen endet nur
// der Durchlauf – was bis dahin gefunden wurde, gilt.
constexpr int kMaxChunks = 1000;

// ---- Kleine Lesehilfen ----------------------------------------------------------------------------------------------

uint32_t le16 (const unsigned char* p) { return (uint32_t) p[0] | ((uint32_t) p[1] << 8); }
uint32_t le32 (const unsigned char* p) { return (uint32_t) p[0] | ((uint32_t) p[1] << 8) | ((uint32_t) p[2] << 16) | ((uint32_t) p[3] << 24); }
uint32_t be16 (const unsigned char* p) { return ((uint32_t) p[0] << 8) | (uint32_t) p[1]; }
uint32_t be32 (const unsigned char* p) { return ((uint32_t) p[0] << 24) | ((uint32_t) p[1] << 16) | ((uint32_t) p[2] << 8) | (uint32_t) p[3]; }
bool isTag (const unsigned char* p, const char* t) { return std::memcmp (p, t, 4) == 0; }

// 16-Bit-Wert mit Vorzeichen aus einem vorzeichenlosen. Über memcpy statt (int16_t) u: Die Umwandlung eines Werts
// über 32767 in int16_t ist vor C++20 implementierungsabhängig (funktioniert aber überall gleich). So ist es
// ausdrücklich das Zweierkomplement – Ergebnis bitgleich zu 1.0.3.
int16_t toInt16 (uint32_t u)
{
    const uint16_t v = (uint16_t) u;
    int16_t s;
    std::memcpy (&s, &v, 2);
    return s;
}

int32_t toInt32 (uint32_t u)
{
    int32_t s;
    std::memcpy (&s, &u, 4);
    return s;
}

// C++17 kennt std::endian noch nicht (erst C++20). Ein Wert 1 in einem uint16_t hat auf Little-Endian-Rechnern
// (Intel, ARM) die 1 im ersten Byte. Der Compiler rechnet das ohnehin vorab aus.
bool hostIsLittleEndian()
{
    const uint16_t probe = 1;
    unsigned char firstByte = 0;
    std::memcpy (&firstByte, &probe, 1);
    return firstByte == 1;
}

// ---- FileReader -----------------------------------------------------------------------------------------------------

// Kleine Hülle um std::ifstream: öffnet über openForReading (UTF-8-Pfade, Windows) und liest an einer Position.
// Der Rest des Codes muss sich so nicht um Stream-Zustände kümmern.
class FileReader
{
public:
    explicit FileReader (const std::string& path)
    {
        openForReading (stream, path);
        if (! stream)
            return;
        stream.seekg (0, std::ios::end);
        const std::streamoff end = stream.tellg();
        if (end < 0)
            return;
        fileSize = (uint64_t) end;
        opened = true;
    }

    bool isOpen() const noexcept { return opened; }
    uint64_t size() const noexcept { return fileSize; }

    // Liest ab 'offset' bis zu 'bytes' Bytes und gibt zurück, wie viele wirklich gelesen wurden (am Dateiende
    // weniger, hinter dem Dateiende 0). Der Stream-Zustand wird vor jedem Zugriff zurückgesetzt: Nach einem Lesen
    // über das Dateiende hinaus blieben sonst eof/fail gesetzt, und jeder weitere seekg würde stillschweigend
    // fehlschlagen.
    size_t readAt (uint64_t offset, void* buffer, size_t bytes)
    {
        if (! opened || offset >= fileSize || bytes == 0)
            return 0;
        stream.clear();
        stream.seekg ((std::streamoff) offset, std::ios::beg);
        stream.read (static_cast<char*> (buffer), (std::streamsize) bytes);
        return (size_t) stream.gcount();
    }

    // 4 Bytes an einer Position mit einer Kennung vergleichen (z. B. "RIFF")
    bool tagAt (uint64_t offset, const char* tag)
    {
        unsigned char b[4];
        return readAt (offset, b, 4) == 4 && isTag (b, tag);
    }

private:
    std::ifstream stream;
    uint64_t fileSize = 0;
    bool opened = false;
};

// ---- Chunk-Kopf und Füllbytes ---------------------------------------------------------------------------------------

// Plausibler Chunk-Kopf an Position p: Kennung nur aus Buchstaben, Ziffern, Leerzeichen und Unterstrich
// (z. B. "data", "smpl", "fmt ", "LIST", "_PMX") und eine Länge, die in die Datei passt.
// id (4 Bytes) wird gefüllt, wenn ein Kopf gelesen werden konnte.
bool plausibleChunkAt (FileReader& file, uint64_t p, bool bigEndian, unsigned char* id)
{
    unsigned char head[8];
    if (file.readAt (p, head, 8) != 8)
        return false;
    std::memcpy (id, head, 4);
    for (int k = 0; k < 4; ++k)
    {
        const unsigned char c = head[k];
        const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == ' ' || c == '_';
        if (! ok)
            return false;
    }
    const uint32_t size = bigEndian ? be32 (head + 4) : le32 (head + 4);
    return (uint64_t) size <= file.size() - (p + 8);
}

// Bekannte Kennungen in WAV- und AIFF-Dateien (für die Entscheidung bei fehlendem Füllbyte)
bool knownChunkId (const unsigned char* c) noexcept
{
    static const char* const ids[] = { "fmt ", "data", "smpl", "inst", "LIST", "cue ", "fact", "bext", "iXML", "JUNK",
                                       "junk", "PAD ", "acid", "id3 ", "ID3 ", "labl", "note", "ltxt", "plst", "DISP",
                                       "COMM", "SSND", "MARK", "INST", "APPL", "NAME", "AUTH", "(c) ", "ANNO", "COMT",
                                       "FVER", "AESD", "MIDI" };
    for (const char* id : ids)
        if (std::memcmp (c, id, 4) == 0)
            return true;
    return false;
}

// Entscheidung bei Chunks ungerader Länge (siehe nextChunkPosition): 1. nur eine Stelle plausibel → diese;
// 2. beide plausibel → die mit bekannter Kennung; 3. sonst entscheidet das Füllbyte: Es muss 0 sein – steht dort
// etwas anderes (z. B. das „d“ von „data“), fehlt es. Gültige Dateien (Füllbyte 0) werden nie anders gelesen.
bool readWithoutPadding (bool paddedOk, bool unpaddedOk, bool paddedKnown, bool unpaddedKnown,
                         unsigned char padByte) noexcept
{
    if (! unpaddedOk) return false;
    if (! paddedOk)   return true;
    if (paddedKnown != unpaddedKnown) return unpaddedKnown;
    return padByte != 0;
}

// Position des nächsten Chunks. Nach Vorschrift folgt auf einen Chunk ungerader Länge ein Füllbyte.
// Manche Programme vergessen es (bekannt beim 7 Byte langen WAV-„inst“-Chunk); dann stünde der nächste Chunk
// ein Byte früher, und ohne Korrektur gingen alle folgenden Chunks verloren – bis hin zu „data“.
// Regel: Steht an der korrekten Position (mit Füllbyte) ein plausibler Chunk-Kopf, gilt sie – gültige Dateien
// werden also nie anders gelesen. Nur wenn dort keiner steht, aber ohne Füllbyte einer, wird diese genommen.
// Wichtig: Gelesen wird ein Chunk immer mit seiner ANGEGEBENEN Größe; das Füllbyte gehört nicht zum Inhalt.
uint64_t nextChunkPosition (FileReader& file, uint64_t body, uint32_t size, bool bigEndian)
{
    const uint64_t padded = body + size + (size & 1);
    if ((size & 1) == 0)
        return padded;
    const uint64_t unpadded = body + size;
    unsigned char idPadded[4] = {}, idUnpadded[4] = {};
    const bool paddedOk = plausibleChunkAt (file, padded, bigEndian, idPadded);
    const bool unpaddedOk = plausibleChunkAt (file, unpadded, bigEndian, idUnpadded);
    const bool paddedKnown = paddedOk && knownChunkId (idPadded);
    const bool unpaddedKnown = unpaddedOk && knownChunkId (idUnpadded);
    unsigned char padByte = 0;
    file.readAt (unpadded, &padByte, 1);          // hinter dem Dateiende: bleibt 0
    // Beispiel (gefunden 08.10.2026): inst (7 Byte) ohne Füllbyte, direkt dahinter data mit kleiner Länge und stillem
    // Anfang – mit Füllbyte gelesen ergibt sich der Schein-Chunk „atab“ mit plausibler Länge.
    return readWithoutPadding (paddedOk, unpaddedOk, paddedKnown, unpaddedKnown, padByte) ? unpadded : padded;
}

// 80-Bit-Gleitkommazahl (AIFF-Samplerate)
double extended80 (const uint8_t* p)
{
    const int exponent = ((p[0] & 0x7F) << 8) | p[1];
    uint64_t mantissa = 0;
    for (int i = 0; i < 8; ++i)
        mantissa = (mantissa << 8) | p[2 + i];
    if (exponent == 0 && mantissa == 0)
        return 0.0;
    const double v = std::ldexp ((double) mantissa, exponent - 16383 - 63);
    return (p[0] & 0x80) ? -v : v;
}

enum class Encoding { PcmInt, Float };

// WAV: Bytes je Sample in der Datei. Normalerweise (bits + 7) / 8. Manche Programme schreiben 24 Bit in
// 4-Byte-Containern, ohne das in wBitsPerSample anzugeben (dort steht 24); verraten wird es nur durch
// nBlockAlign = 4 × Kanäle. Mit 3 Byte Schrittweite gelesen käme Rauschen heraus.
// nBlockAlign dient NUR dieser Erkennung, nie als Frame-Größe: Dateien mit falschem nBlockAlign würden sonst anders
// gelesen als bis 1.0.3.
int wavBytesPerSample (int bits, int channels, int blockAlign)
{
    if (bits == 24 && channels > 0 && blockAlign == 4 * channels)
        return 4;
    return (bits + 7) / 8;
}

// ---- SampleLayout und readLayout ------------------------------------------------------------------------------------

enum class Container { None, Wav, Aiff };

// Wofür readLayout aufgerufen wird
enum class Purpose
{
    Load,       // Laden und Kopfdaten: alle Chunks bis zum Ende durchlaufen (smpl/INST stehen oft hinter den Daten)
    SizeOnly    // Speicherschätzung: aufhören, sobald Format und Länge bekannt sind (wie bis 1.0.3)
};

// Ergebnis des Chunk-Durchlaufs: alles, was Laden, Speicherschätzung und Kopfdaten brauchen
struct SampleLayout
{
    Container container = Container::None;
    bool valid = false;              // true = die Datei kann geladen werden
    std::string error;               // Meldung, wenn nicht (Texte wie bis 1.0.3)

    // Format (WAV fmt bzw. AIFF COMM)
    int channels = 0;
    int bits = 0;                    // Bittiefe laut Datei (wird als bitsPerSample gemeldet; 24 auch im 4-Byte-Container)
    int bytesPerSample = 0;          // Bytes je Sample in der Datei (24 im 4-Byte-Container: 4)
    double sampleRate = 0.0;
    Encoding encoding = Encoding::PcmInt;
    bool bigEndian = false;          // AIFF (außer AIFC 'sowt')
    bool signed8 = false;            // AIFF: 8 Bit mit Vorzeichen
    bool padded24 = false;           // WAV: 24 Bit im 4-Byte-Container

    // Audiodaten: Position und Länge in der Datei, Länge bereits nach allen Regeln begrenzt und auf ganze Frames
    // abgerundet
    uint64_t dataOffset = 0;
    uint64_t dataBytes = 0;
    int64_t frames = 0;

    // Für die Kopfdaten-Funktionen: Frame-Anzahl wie bis 1.0.3 dort gerechnet (WAV aus data/fmt, AIFF aus COMM;
    // -1 = unbekannt) – auch für Formate, die nicht geladen werden können
    int64_t headerFrames = -1;

    // Loop (roh: WAV smpl dwStart/dwEnd, AIFF Marker-Positionen; Ende inklusiv), -1 = keiner
    int64_t loopStart = -1, loopEnd = -1;

    // Grundton: zwei getrennte Felder, damit Laden und Kopfdaten-Funktion sich genau wie bis 1.0.3 verhalten
    int loadRootKey = -1;            // WAV: smpl (dwMIDIUnityNote), AIFF: INST (baseNote) – das nutzt das Laden
    int wavInstRootKey = -1;         // nur WAV: inst-Chunk (Byte 0). Das Laden ignoriert ihn,
                                     // sampleRootKeyFromHeader nimmt ihn, wenn smpl fehlt

    // Grundton für sampleRootKeyFromHeader: zuerst smpl bzw. AIFF-INST, falls vorhanden und 0 … 127;
    // sonst WAV-inst (0 … 127); sonst -1
    int headerRootKey() const
    {
        if (loadRootKey >= 0 && loadRootKey <= 127)
            return loadRootKey;
        if (wavInstRootKey >= 0 && wavInstRootKey <= 127)
            return wavInstRootKey;
        return -1;
    }

    size_t bytesPerFrame() const { return (size_t) channels * (size_t) bytesPerSample; }

    // Speicherbedarf nach dem Laden: 8 und 16 Bit → 16 Bit, 24 und 32 Bit → 32 Bit, Float → 32 Bit Float
    uint64_t storedBytes() const
    {
        const uint64_t perSample = (encoding == Encoding::PcmInt && bytesPerSample <= 2) ? 2u : 4u;
        return (uint64_t) frames * (uint64_t) channels * perSample;
    }
};

SampleLayout invalid (SampleLayout layout, const std::string& message)
{
    layout.valid = false;
    layout.error = message;
    return layout;
}

// Gemeinsamer Abschluss für WAV und AIFF: Format prüfen und die Länge auf ganze Frames bringen – VOR jeder
// Speicheranforderung. Reihenfolge und Texte der Meldungen wie bis 1.0.3 (convertPcm):
//   1. Bittiefe 0, mehr als 8 Bytes je Sample oder keine Kanäle → "Unsupported bit depth: X"
//      (auch bei 0 Kanälen – diese Eigenheit von 1.0.3 bleibt)
//   2. Float mit anderer Bittiefe als 32/64 → "Unsupported float bit depth: X" (nur wenn Daten vorhanden sind –
//      bei leeren Daten meldete 1.0.3 "Empty sample file", das bleibt so)
//   3. Ganzzahl mit 5 … 8 Bytes je Sample → "Unsupported bit depth: X"
//   4. keine ganzen Frames oder keine Samplerate → "Empty sample file"
SampleLayout finishLayout (SampleLayout layout, int convertBits)
{
    layout.bytesPerSample = (convertBits + 7) / 8;
    if (convertBits < 1 || layout.bytesPerSample > 8 || layout.channels < 1)
        return invalid (layout, "Unsupported bit depth: " + std::to_string (convertBits));

    // Auf ganze Frames abrunden. Restbytes am Ende (beschädigte oder ungewöhnlich geschriebene Datei) verwarf schon
    // convertPcm in 1.0.3. Wichtig für die Blockschleife: Sonst bliebe ein Rest < 1 Frame, der nie umgewandelt wird.
    const uint64_t frameBytes = (uint64_t) layout.bytesPerFrame();
    layout.frames = (int64_t) (layout.dataBytes / frameBytes);
    layout.dataBytes = (uint64_t) layout.frames * frameBytes;

    if (layout.encoding == Encoding::Float)
    {
        if (convertBits != 32 && convertBits != 64 && layout.frames > 0)
            return invalid (layout, "Unsupported float bit depth: " + std::to_string (convertBits));
    }
    else if (layout.bytesPerSample > 4)
    {
        return invalid (layout, "Unsupported bit depth: " + std::to_string (convertBits));
    }

    if (layout.frames <= 0 || layout.sampleRate <= 0.0)
        return invalid (layout, "Empty sample file");

    layout.valid = true;
    return layout;
}

// ---- WAV ------------------------------------------------------------------------------------------------------------

SampleLayout readWavLayout (FileReader& file, Purpose purpose)
{
    SampleLayout layout;
    layout.container = Container::Wav;

    int formatTag = 0, blockAlign = 0;
    bool haveFmt = false, haveData = false, haveSmpl = false, haveInst = false;
    bool fmtTooShort = false, sawWaveList = false;
    // Doppelte Chunks (entschieden 17.10.2026): jeweils der ERSTE gilt, spätere werden übersprungen – wie bei
    // üblicher Audiosoftware. Ein zu kurzer smpl/inst zählt nur als „gefunden“, wenn er den Grundton liefert
    // (smpl ab 16 Bytes, inst ab 1 Byte); sonst darf ein späterer gelten. fmt zählt immer – ist er zu kurz, wird die
    // Datei abgelehnt.

    uint64_t pos = 12;
    for (int guard = 0; guard < kMaxChunks && pos + 8 <= file.size(); ++guard)
    {
        unsigned char head[8];
        if (file.readAt (pos, head, 8) != 8)
            break;
        const uint32_t size = le32 (head + 4);
        const uint64_t body = pos + 8;
        // Kleine Chunks werden nur innerhalb ihrer Größe gelesen. Grenze ist die angegebene Größe UND das Dateiende:
        // Ein Chunk, der laut Größe lang genug wäre, aber vom Dateiende abgeschnitten ist, gilt als zu kurz.
        // Bis 1.0.3 wurde z. B. ein zu kurzer fmt-Chunk über sein Ende hinaus gelesen – aus dem nächsten Chunk.
        const uint32_t avail = (uint32_t) std::min<uint64_t> (size, file.size() - body);
        if (isTag (head, "fmt ") && ! haveFmt)
        {
            haveFmt = true;
            if (avail < 16)
            {
                fmtTooShort = true;          // Pflichtangaben fehlen
            }
            else
            {
                unsigned char b[26] = {};    // "= {}": nicht vorhandene Bytes (Erweiterung) bleiben 0
                file.readAt (body, b, std::min<uint32_t> (avail, 26));
                formatTag = (int) le16 (b);
                layout.channels = (int) le16 (b + 2);
                layout.sampleRate = (double) le32 (b + 4);
                blockAlign = (int) le16 (b + 12);
                layout.bits = (int) le16 (b + 14);
                if (formatTag == 0xFFFE && avail >= 26)
                    formatTag = (int) le16 (b + 24);     // WAVE_FORMAT_EXTENSIBLE: Unterformat
            }
        }
        else if (isTag (head, "data") && ! haveData)
        {
            haveData = true;
            layout.dataOffset = body;
            // Auf die Dateigröße begrenzen. Nicht fertig geschriebene WAVs haben oft data-Länge 0xFFFFFFFF.
            layout.dataBytes = std::min<uint64_t> (size, file.size() - body);
        }
        else if (isTag (head, "smpl") && ! haveSmpl && avail >= 16 && purpose == Purpose::Load)
        {
            // Grundton (dwMIDIUnityNote) in den Bytes 12–15: ab 16 Bytes verwendbar.
            // Loop nur bei Loop-Anzahl > 0 UND dem ganzen ersten Loop-Eintrag (60 Bytes) – wie bis 1.0.3.
            haveSmpl = true;
            unsigned char b[60] = {};
            file.readAt (body, b, std::min<uint32_t> (avail, 60));
            layout.loadRootKey = (int) le32 (b + 12);
            if (avail >= 60 && le32 (b + 28) > 0)
            {
                layout.loopStart = (int64_t) le32 (b + 36 + 8);
                layout.loopEnd   = (int64_t) le32 (b + 36 + 12);
            }
        }
        else if (isTag (head, "inst") && ! haveInst && avail >= 1 && purpose == Purpose::Load)
        {
            // Laut Vorgabe 7 Bytes (+ Füllbyte); 8 als angegebene Größe (z. B. DSP-Quattro) ist ebenso gültig.
            // Gebraucht wird nur Byte 0 (unshifted note).
            haveInst = true;
            unsigned char b[1] = {};
            file.readAt (body, b, 1);
            layout.wavInstRootKey = b[0];
        }
        else if (isTag (head, "LIST") && avail >= 4)
        {
            // Listentyp ansehen: Eine Wave-List (data/slnt statt eines data-Chunks) unterstützt Märmel bewusst nicht –
            // dafür gibt es unten eine eigene Meldung.
            unsigned char listType[4] = {};
            if (file.readAt (body, listType, 4) == 4 && isTag (listType, "wavl"))
                sawWaveList = true;
        }

        // Speicherschätzung: Format und Länge reichen – nicht bis ans Dateiende springen (wie bis 1.0.3)
        if (purpose == Purpose::SizeOnly && haveFmt && haveData)
            break;

        pos = nextChunkPosition (file, body, size, false);   // fehlendes Füllbyte wird erkannt
    }

    // Für die Kopfdaten-Funktionen: Frames wie bis 1.0.3 dort gerechnet, auch für nicht ladbare Formate
    if (haveFmt && haveData && ! fmtTooShort && layout.channels > 0 && layout.bits > 0)
        layout.headerFrames = (int64_t) (layout.dataBytes
                              / ((uint64_t) layout.channels * (uint64_t) wavBytesPerSample (layout.bits, layout.channels, blockAlign)));

    if (! haveFmt || ! haveData)
    {
        if (! haveData && sawWaveList)
            return invalid (layout, "WAV files with a wave list (wavl/slnt) are not supported");
        return invalid (layout, "WAV file without fmt or data chunk");
    }
    if (fmtTooShort)
        return invalid (layout, "Damaged WAV file: fmt chunk too short");

    if (formatTag == 1)
        layout.encoding = Encoding::PcmInt;
    else if (formatTag == 3)
        layout.encoding = Encoding::Float;
    else
        return invalid (layout, "Unsupported WAV format (type " + std::to_string (formatTag) + ")");

    // 24 Bit im 4-Byte-Container (siehe wavBytesPerSample): wie 32 Bit lesen, als 24 Bit melden
    layout.padded24 = layout.encoding == Encoding::PcmInt && layout.bits == 24
                      && wavBytesPerSample (layout.bits, layout.channels, blockAlign) == 4;
    layout.bigEndian = false;
    layout.signed8 = false;
    return finishLayout (layout, layout.padded24 ? 32 : layout.bits);
}

// ---- AIFF / AIFC ----------------------------------------------------------------------------------------------------

SampleLayout readAiffLayout (FileReader& file, Purpose purpose, bool isAifc)
{
    SampleLayout layout;
    layout.container = Container::Aiff;

    bool haveComm = false, haveSsnd = false, haveMark = false, haveInst = false;   // doppelte Chunks: der erste gilt
    bool commTooShort = false, compressed = false, littleEndianData = false;
    uint32_t commFrames = 0;                  // Anzahl Frames laut COMM (maßgeblich für die Länge)
    std::map<int, uint32_t> markers;
    int loopMode = 0, loopBeginId = -1, loopEndId = -1;

    uint64_t pos = 12;
    for (int guard = 0; guard < kMaxChunks && pos + 8 <= file.size(); ++guard)
    {
        unsigned char head[8];
        if (file.readAt (pos, head, 8) != 8)
            break;
        const uint32_t size = be32 (head + 4);
        const uint64_t body = pos + 8;
        // Grenze für kleine Chunks: angegebene Größe UND Dateiende (siehe readWavLayout)
        const uint32_t avail = (uint32_t) std::min<uint64_t> (size, file.size() - body);

        if (isTag (head, "COMM") && ! haveComm)
        {
            // Pflichtangaben: 18 Bytes (AIFC zusätzlich 4 Bytes Kompressionstyp). Zu kurz → Datei abgelehnt,
            // statt wie bis 1.0.3 aus dem nächsten Chunk weiterzulesen.
            haveComm = true;
            if (avail < 18 || (isAifc && avail < 22))
            {
                commTooShort = true;
            }
            else
            {
                unsigned char b[22] = {};
                file.readAt (body, b, std::min<uint32_t> (avail, 22));
                layout.channels = (int) (int16_t) be16 (b);         // mit Vorzeichen gespeichert: kann negativ sein
                commFrames = be32 (b + 2);
                layout.bits = (int) (int16_t) be16 (b + 6);
                layout.sampleRate = extended80 (b + 8);
                if (isAifc)
                {
                    const unsigned char* c = b + 18;
                    if (isTag (c, "sowt"))                          littleEndianData = true;
                    else if (isTag (c, "fl32") || isTag (c, "FL32")) layout.encoding = Encoding::Float;
                    else if (isTag (c, "fl64") || isTag (c, "FL64")) layout.encoding = Encoding::Float;
                    // in24/in32 (von einigen Apple-Programmen): unkomprimiert wie NONE
                    else if (! isTag (c, "NONE") && ! isTag (c, "twos") && ! isTag (c, "in24") && ! isTag (c, "in32"))
                        compressed = true;
                }
            }
            // Speicherschätzung: Länge steht schon in COMM – hier aufhören (wie bis 1.0.3)
            if (purpose == Purpose::SizeOnly)
                break;
        }
        else if (isTag (head, "SSND") && ! haveSsnd && avail >= 8)
        {
            // Kürzer als 8 Bytes (offset + blockSize fehlen): gilt als fehlend
            haveSsnd = true;
            unsigned char b[4] = {};
            file.readAt (body, b, 4);
            const uint32_t offset = be32 (b);
            layout.dataOffset = body + 8 + offset;
            // Chunk-Größe minus offset/blockSize (8 Byte) und Offset. Ist die Chunk-Größe unplausibel klein (beschädigte
            // oder nicht fertig geschriebene Datei), gilt der Rest der Datei – begrenzt wird danach durch die
            // Frame-Anzahl aus COMM.
            const uint64_t restOfFile = (layout.dataOffset < file.size()) ? file.size() - layout.dataOffset : 0u;
            const uint64_t chunkData = ((uint64_t) size >= 8u + (uint64_t) offset) ? (uint64_t) size - 8u - offset
                                                                                  : restOfFile;
            layout.dataBytes = (layout.dataOffset < file.size()) ? std::min<uint64_t> (chunkData, restOfFile) : 0;
        }
        else if (isTag (head, "MARK") && ! haveMark && avail >= 2 && purpose == Purpose::Load)
        {
            haveMark = true;
            unsigned char b[2] = {};
            file.readAt (body, b, 2);
            const int count = (int) be16 (b);
            uint64_t p = body + 2;
            // Nur innerhalb des MARK-Chunks lesen: Eine beschädigte Marker-Anzahl würde sonst Unsinn aus dem nächsten
            // Chunk als Marker lesen
            const uint64_t markEnd = std::min<uint64_t> (body + size, file.size());
            for (int i = 0; i < count && p + 7 <= markEnd; ++i)
            {
                unsigned char m[7];
                if (file.readAt (p, m, 7) != 7)
                    break;
                markers[(int) (int16_t) be16 (m)] = be32 (m + 2);
                const uint64_t nameLen = m[6];
                p += 6 + 1 + nameLen;
                if (((1 + nameLen) & 1) != 0)
                    ++p;                                            // Pascal-String auf gerade Länge aufgefüllt
            }
        }
        else if (isTag (head, "INST") && ! haveInst && avail >= 1 && purpose == Purpose::Load)
        {
            // Grundton (baseNote, Byte 0) ab 1 Byte; Sustain-Loop (Bytes 8–13) nur ab 14 Bytes
            haveInst = true;
            unsigned char b[14] = {};
            file.readAt (body, b, std::min<uint32_t> (avail, 14));
            layout.loadRootKey = b[0];
            if (avail >= 14)
            {
                loopMode    = (int) (int16_t) be16 (b + 8);
                loopBeginId = (int) (int16_t) be16 (b + 10);
                loopEndId   = (int) (int16_t) be16 (b + 12);
            }
        }

        pos = nextChunkPosition (file, body, size, true);    // fehlendes Füllbyte wird erkannt
    }

    // Für die Kopfdaten-Funktionen: Frames aus COMM, wie bis 1.0.3
    if (haveComm && ! commTooShort)
        layout.headerFrames = (int64_t) commFrames;

    // Loop aus INST/MARK (Ende exklusiv → inklusiv)
    if (loopMode != 0 && markers.count (loopBeginId) && markers.count (loopEndId))
    {
        layout.loopStart = (int64_t) markers[loopBeginId];
        layout.loopEnd = (int64_t) markers[loopEndId] - 1;   // AIFF-Marker liegen zwischen Samples
    }

    // Speicherschätzung: Länge aus COMM (SSND wird dort nicht gelesen). COMM-Frames 0 → 0 = unbekannt.
    if (purpose == Purpose::SizeOnly)
    {
        if (! haveComm || commTooShort || compressed)
            return invalid (layout, "no size");
        layout.dataBytes = (uint64_t) commFrames * (uint64_t) std::max (layout.channels, 0)
                           * (uint64_t) ((std::max (layout.bits, 0) + 7) / 8);
        layout.bigEndian = ! littleEndianData;
        layout.signed8 = true;
        return finishLayout (layout, layout.bits);
    }

    // Reihenfolge der Meldungen wie bis 1.0.3: Fehler im COMM-Chunk zuerst (1.0.3 brach dort schon beim ersten COMM
    // ab: komprimiert; neu: zu kurz) → COMM/SSND fehlt → Daten hinter dem Dateiende → Format
    if (compressed)
        return invalid (layout, "Compressed AIFC files are not supported");
    if (commTooShort)
        return invalid (layout, "Damaged AIFF file: COMM chunk too short");
    if (! haveComm || ! haveSsnd)
        return invalid (layout, "AIFF file without COMM or SSND chunk");

    // Audiodaten müssen innerhalb der Datei beginnen (offset im SSND-Chunk kann bei beschädigten Dateien dahinter
    // zeigen). Vor jeder Rechnung mit der Länge prüfen.
    if (layout.dataOffset > file.size())
        return invalid (layout, "Damaged file: audio data starts beyond the end of the file");

    // Länge laut COMM (seit 1.0.3): Maßgeblich ist nach der AIFF-Spezifikation die Frame-Anzahl in COMM, nicht die
    // Größe des SSND-Chunks. Gilt nur, wenn COMM eine Frame-Anzahl > 0 angibt; ist SSND kürzer, bleibt es bei den
    // vorhandenen Daten.
    if (commFrames > 0 && layout.channels > 0 && layout.bits > 0)
    {
        const uint64_t bytesPerSample = (uint64_t) (layout.bits + 7) / 8u;
        const uint64_t commBytes = (uint64_t) commFrames * (uint64_t) layout.channels * bytesPerSample;
        if (commBytes < layout.dataBytes)
            layout.dataBytes = commBytes;
    }

    layout.bigEndian = ! littleEndianData;
    layout.signed8 = true;
    return finishLayout (layout, layout.bits);
}

// Liest nur Kopf und kleine Chunks. Alle Sonderfälle der Formate stehen in readWavLayout/readAiffLayout.
SampleLayout readLayout (FileReader& file, Purpose purpose)
{
    unsigned char h[12] = {};
    if (file.size() < 12 || file.readAt (0, h, 12) != 12)
        return invalid (SampleLayout(), "Not a WAV or AIFF file (only WAV and AIFF are supported)");
    if (isTag (h, "RIFF") && isTag (h + 8, "WAVE"))
        return readWavLayout (file, purpose);
    if (isTag (h, "FORM") && (isTag (h + 8, "AIFF") || isTag (h + 8, "AIFC")))
        return readAiffLayout (file, purpose, isTag (h + 8, "AIFC"));
    return invalid (SampleLayout(), "Not a WAV or AIFF file (only WAV and AIFF are supported)");
}

// ---- Laden ----------------------------------------------------------------------------------------------------------

// Ziel EINMAL in der endgültigen Größe anlegen – die einzige große Speicheranforderung beim Laden
void prepareTarget (SampleData& out, const SampleLayout& layout)
{
    const size_t n = (size_t) layout.frames * (size_t) layout.channels;
    if (layout.encoding == Encoding::Float)
    {
        out.format = SampleFormat::Float32;
        out.floatData.resize (n);
    }
    else if (layout.bytesPerSample <= 2)
    {
        out.format = SampleFormat::Int16;
        out.int16Data.resize (n);
    }
    else
    {
        out.format = SampleFormat::Int32;
        out.int32Data.resize (n);
    }
    out.numFrames = layout.frames;
}

// Float-Samples: NaN und ±Unendlich durch 0 ersetzen. Eine defekte Float-Datei kann solche Werte enthalten; schon ein
// einziges NaN setzt sich in Filtern mit Zustand fest (z. B. Hüllkurvenfolger und Filter des Chorus) und macht danach
// auch saubere Instrumente stumm bzw. ungültig, bis der Effekt ausgeschaltet wird. Ersetzt wird hier beim Laden, damit
// der Audio-Thread nichts zusätzlich prüfen muss. Gültige Werte (auch −0 und sehr kleine Werte) bleiben unverändert.
//
// Geprüft werden die Bits statt std::isfinite: NaN und Unendlich haben alle acht Exponent-Bits gesetzt. Der Vergleich
// mit Ganzzahlen bleibt auch dann erhalten, wenn mit Fast-Math übersetzt wird – std::isfinite darf der Compiler dort
// streichen (im Test mit GCC und Clang so beobachtet).
// Auf 0 statt auf den vorherigen Wert: Defekte Dateien haben meist ganze kaputte Abschnitte. Halten würde dort eine
// Gleichspannung erzeugen (Plopp am Anfang und Ende), 0 ergibt Stille.
inline float finiteOrZero (float value) noexcept
{
    constexpr uint32_t exponentMask = 0x7F800000u;
    static_assert (sizeof (float) == sizeof (uint32_t), "float muss 32 Bit groß sein");

    uint32_t bits;
    std::memcpy (&bits, &value, sizeof (float));
    if ((bits & exponentMask) == exponentMask)
        return 0.0f;
    return value;
}

// Wandelt einen Block Rohdaten (nur ganze Frames) um und schreibt ab Sample 'firstSample' ins Ziel.
// Die Umwandlung ist dieselbe wie bis 1.0.3 in convertPcm – nur mit Zielposition statt eigenem resize.
void convertBlock (const uint8_t* src, size_t bytes, const SampleLayout& layout, SampleData& out, size_t firstSample)
{
    const int bytesPerSample = layout.bytesPerSample;
    const bool bigEndian = layout.bigEndian;
    const size_t count = bytes / (size_t) bytesPerSample;

    // Byte i eines Samples, i = 0: höchstwertiges Byte
    auto byteAt = [&] (size_t sample, int i) -> uint32_t
    {
        const size_t base = sample * (size_t) bytesPerSample;
        return src[base + (size_t) (bigEndian ? i : bytesPerSample - 1 - i)];
    };

    if (layout.encoding == Encoding::Float)
    {
        for (size_t s = 0; s < count; ++s)
        {
            if (bytesPerSample == 4)
            {
                uint32_t u = 0;
                for (int i = 0; i < 4; ++i) u = (u << 8) | byteAt (s, i);
                float f; std::memcpy (&f, &u, 4);
                out.floatData[firstSample + s] = finiteOrZero (f);
            }
            else
            {
                uint64_t u = 0;
                for (int i = 0; i < 8; ++i) u = (u << 8) | byteAt (s, i);
                double f; std::memcpy (&f, &u, 8);
                // Erst umwandeln, dann prüfen: Ein für float zu großer double-Wert wird beim Umwandeln zu Unendlich
                // (laut C++-Standard undefiniert, auf allen Zielplattformen mit IEEE-Gleitkomma Unendlich) und dann
                // ebenfalls durch 0 ersetzt.
                out.floatData[firstSample + s] = finiteOrZero ((float) f);
            }
        }
        return;
    }

    if (bytesPerSample == 1)
    {
        for (size_t s = 0; s < count; ++s)
        {
            const int v = layout.signed8 ? (int) (int8_t) byteAt (s, 0) : (int) byteAt (s, 0) - 128;
            out.int16Data[firstSample + s] = (int16_t) (v * 256);
        }
        return;
    }

    if (bytesPerSample == 2)
    {
        for (size_t s = 0; s < count; ++s)
            out.int16Data[firstSample + s] = toInt16 ((byteAt (s, 0) << 8) | byteAt (s, 1));
        return;
    }

    // 3 oder 4 Bytes: linksbündig in 32 Bit (24 Bit liegen in den oberen Bits)
    for (size_t s = 0; s < count; ++s)
    {
        uint32_t u = (byteAt (s, 0) << 24) | (byteAt (s, 1) << 16) | (byteAt (s, 2) << 8);
        if (bytesPerSample == 4)
            u |= byteAt (s, 3);
        out.int32Data[firstSample + s] = toInt32 (u);
    }
}

// Bei einer Datei, die sich beim Lesen als kürzer herausstellt (Lesefehler): Länge anpassen.
// Seltener Sonderfall – readLayout hat die Länge schon auf die Dateigröße begrenzt.
void shrinkTo (SampleData& out, int64_t frames)
{
    const size_t n = (size_t) frames * (size_t) out.numChannels;
    if (! out.int16Data.empty()) out.int16Data.resize (n);
    if (! out.int32Data.empty()) out.int32Data.resize (n);
    if (! out.floatData.empty()) out.floatData.resize (n);
    out.numFrames = frames;
}

// 24 Bit im 4-Byte-Container: arbeitet IM Ziel, braucht keinen zusätzlichen Speicher.
void finishPadded24 (SampleData& out, const SampleLayout& layout)
{
    if (! layout.padded24)
        return;

    // Standard ist "oben" (linksbündig, Füllung im untersten Byte): als 32 Bit gelesen, ist nichts weiter zu tun.
    // Ist in den ersten 30 Sekunden ein unterstes Byte belegt, stehen die Daten "unten" (rechtsbündig) und werden
    // um 8 Bit nach oben geschoben.
    //
    // Warum 30 Sekunden: Bis 1.0.3 wurden nur die ersten 65536 Werte angesehen (Stereo/44,1 kHz knapp 0,75 s).
    // Begann eine "unten"-Datei mit längerer Stille, wurde nichts erkannt und das Sample spielte um 48 dB zu leise.
    // 30 s reichen für jede übliche Stille am Anfang und bleiben auch bei sehr großen Dateien schnell.
    //
    // Bekannte Grenzen (bewusst in Kauf genommen, beide spielen dann um 48 dB zu leise, wie bisher):
    //  - "unten"-Datei, die mit mehr als 30 s digitaler Stille beginnt;
    //  - "unten"-Datei mit nur 16 Bit Auflösung (unterstes Byte der 24 Bit immer 0).
    // Im Zweifel wird NICHT geschoben: Ein zu leises Sample ist harmlos, ein fälschlich geschobenes wäre laut und
    // verzerrt.
    //
    // Gegenprobe: Rechtsbündige 24 Bit haben im obersten Byte nur die Vorzeichen-Erweiterung (0xFF bei gesetztem
    // Bit 23, sonst 0x00) oder immer 0. Steht dort etwas anderes, sind es keine rechtsbündigen 24 Bit (z. B. echte
    // 32-Bit-Daten mit falscher Angabe) – dann NICHT schieben. Deshalb darf die Schleife nach dem ersten belegten
    // untersten Byte nicht abbrechen; sie läuft die vollen 30 s (oder bis zur Gegenprobe) – das bleibt schnell.
    const size_t limit = (size_t) (30.0 * out.sampleRate) * (size_t) out.numChannels;
    bool lowByteUsed = false;
    bool topByteIsPadding = true;
    for (size_t i = 0; i < out.int32Data.size() && i < limit; ++i)
    {
        const uint32_t u = (uint32_t) out.int32Data[i];
        const uint32_t top = u >> 24;
        const bool bit23 = (u & 0x00800000u) != 0;
        if (top != 0x00u && ! (top == 0xFFu && bit23))
        {
            topByteIsPadding = false;     // keine rechtsbündigen 24 Bit: nicht schieben, Suche beenden
            break;
        }
        if ((u & 0xFFu) != 0)
            lowByteUsed = true;
    }

    if (lowByteUsed && topByteIsPadding)
        for (auto& s : out.int32Data)
            s = toInt32 ((uint32_t) s << 8);   // nach oben schieben; das oberste Byte fällt dabei heraus
}

// Grundton und Loop übernehmen; die Loop-Begrenzung braucht die endgültige Länge
void applyLoopAndRoot (SampleData& out, const SampleLayout& layout)
{
    out.rootKey = layout.loadRootKey;
    const int64_t s = layout.loopStart, e = layout.loopEnd;
    if (s >= 0 && e > s && s < out.numFrames)
    {
        out.hasLoop = true;
        out.loopStart = s;
        // Manche Programme schreiben das Ende exklusiv (= Anzahl Frames): auf das letzte Sample begrenzen
        out.loopEnd = std::min<int64_t> (e, out.lastFrame());
    }
}

// Liest die Audiodaten in Blöcken ins Ziel. Gibt die Anzahl wirklich gelesener Frames zurück, -1 bei Abbruch.
int64_t readAudio (FileReader& file, const SampleLayout& layout, SampleData& out, const std::atomic<bool>* cancel)
{
    const size_t frameBytes = layout.bytesPerFrame();
    // Puffergröße auf ganze Frames abrunden: Ein Frame darf nie auf zwei Blöcke verteilt sein. Mindestens ein Frame
    // je Block (ein Frame ist höchstens 65535 Kanäle × 8 Bytes ≈ 512 KB, passt also immer – die Zeile kostet aber
    // nichts und schützt vor einer Endlosschleife).
    const size_t blockBytes = std::max<size_t> (1, kReadBlockBytes / frameBytes) * frameBytes;

    // Schneller Weg für den häufigsten Fall: 16 Bit (genauer: 2 Bytes je Sample, Ganzzahl) Little-Endian wird auch
    // intern als int16 gespeichert. Das gilt für WAV und für AIFC 'sowt'. Auf Intel und ARM (Little-Endian) wird die
    // Datei dann direkt ins Ziel gelesen – ohne Puffer und ohne Umwandlung. Ergebnis gleich wie über convertBlock.
    const bool direct = layout.encoding == Encoding::PcmInt && layout.bytesPerSample == 2 && ! layout.bigEndian
                        && hostIsLittleEndian();
    std::vector<uint8_t> block;
    if (! direct)
        block.resize (blockBytes);                  // wird für alle Blöcke wiederverwendet

    uint64_t done = 0;
    int64_t frame = 0;
    while (done < layout.dataBytes)
    {
        if (cancel != nullptr && cancel->load())
            return -1;
        const size_t want = (size_t) std::min<uint64_t> (blockBytes, layout.dataBytes - done);
        uint8_t* target = direct ? reinterpret_cast<uint8_t*> (out.int16Data.data()) + done : block.data();
        const size_t got = file.readAt (layout.dataOffset + done, target, want);
        const size_t whole = (got / frameBytes) * frameBytes;     // nur ganze Frames umwandeln
        if (whole == 0)
            break;                                  // Sicherheitsnetz: nichts Ganzes mehr gelesen, nie endlos laufen
        if (! direct)
            convertBlock (block.data(), whole, layout, out, (size_t) frame * (size_t) layout.channels);
        frame += (int64_t) (whole / frameBytes);
        done += whole;
        if (got < want)
            break;                                  // Datei kürzer als erwartet (Lesefehler): Rest weglassen
    }
    return frame;
}

} // namespace

// ---- Öffentliche Funktionen -----------------------------------------------------------------------------------------

uint64_t sampleMemoryFromHeader (const std::string& path)
{
    FileReader file (path);
    if (! file.isOpen())
        return 0;
    const SampleLayout layout = readLayout (file, Purpose::SizeOnly);
    return layout.valid ? layout.storedBytes() : 0;
}

int sampleRootKeyFromHeader (const std::string& path)
{
    FileReader file (path);
    if (! file.isOpen())
        return -1;
    const SampleLayout layout = readLayout (file, Purpose::Load);
    if (layout.container == Container::None)
        return -1;
    return layout.headerRootKey();                   // smpl bzw. AIFF-INST, sonst WAV-inst – wie bis 1.0.3
}

SampleLoopPoints sampleLoopFromHeader (const std::string& path)
{
    SampleLoopPoints loop;
    FileReader file (path);
    if (! file.isOpen())
        return loop;
    const SampleLayout layout = readLayout (file, Purpose::Load);
    if (layout.container == Container::None)
        return loop;

    // Regel wie beim Laden (applyLoopAndRoot); die Länge stammt aus den Kopfdaten (-1 = unbekannt)
    const int64_t start = layout.loopStart, end = layout.loopEnd, frames = layout.headerFrames;
    if (start < 0 || end <= start || (frames >= 0 && start >= frames))
        return loop;                                                 // kein oder unplausibler Loop: -1 / -1
    loop.start = start;
    loop.end = frames > 0 ? std::min<int64_t> (end, frames - 1) : end;   // auf das letzte Sample begrenzen
    return loop;
}

bool loadSampleFile (const std::string& path, SampleData& out, std::string& error, const std::atomic<bool>* cancel)
{
    out = SampleData();

    // Datei nur EINMAL öffnen. Bis 1.0.3 öffneten fileTag und readWholeFile getrennt – bei fehlenden Dateien lief
    // openForReading dann zweimal durch alle Rückgriffe (andere Umlaut-Form, findIgnoringCase mit readdir).
    FileReader file (path);
    if (! file.isOpen())
    {
        error = "File not found or unreadable";
        return false;
    }

    // RF64/BW64 (WAV über 4 GB, z. B. lange Aufnahmen): eigener Hinweis statt „not found“ – vor allem anderen
    if (file.tagAt (0, "RF64") || file.tagAt (0, "BW64"))
    {
        error = "RF64/BW64 WAV files (over 4 GB) are not supported";
        return false;
    }

    // Wie bis 1.0.3: leere Dateien und Dateien über 4 GB (+16 Bytes Kopf) sind kein Sample (WAV und AIFF haben
    // 32-Bit-Längenangaben). Ohne diese Prüfung würde der Blocklader eine über 4 GB gewachsene WAV (kein RF64,
    // data-Länge 0xFFFFFFFF) teilweise laden, statt sie abzulehnen.
    if (file.size() == 0 || file.size() > 0xFFFFFFFFull + 16u)
    {
        error = "File not found or unreadable";
        return false;
    }

    // Reihenfolge der Meldungen wie bis 1.0.3: Dateien mit 1 bis 11 Bytes und alles ohne WAV/AIFF-Kennung melden
    // "Not a WAV or AIFF file …" – das prüft readLayout zuerst, vor allen Chunks.
    const SampleLayout layout = readLayout (file, Purpose::Load);
    if (! layout.valid)
    {
        error = layout.error;
        return false;
    }

    // Abbruch schon vor der großen Speicheranforderung prüfen (das Anlegen und Nullsetzen des Ziels dauert bei
    // großen Dateien selbst einige zehn Millisekunden)
    if (cancel != nullptr && cancel->load())
    {
        error = "cancelled";
        return false;
    }

    out.numChannels = layout.channels;
    out.sampleRate = layout.sampleRate;
    out.bitsPerSample = layout.bits;
    // Die einzige große Speicheranforderung. Schlägt sie fehl, fängt das Sicherheitsnetz in loadInstrumentNow die
    // bad_alloc (wie bisher).
    prepareTarget (out, layout);

    const int64_t framesRead = readAudio (file, layout, out, cancel);
    if (framesRead < 0)
    {
        out = SampleData();                          // halb geladene Daten sofort freigeben
        error = "cancelled";
        return false;
    }

    // Reihenfolge ist wichtig:
    if (framesRead != out.numFrames)
        shrinkTo (out, framesRead);                  // 1. bei kürzerer Datei die Länge anpassen
    finishPadded24 (out, layout);                    // 2. darf nur die wirklich gelesenen Daten ansehen
    applyLoopAndRoot (out, layout);                  // 3. Loop-Begrenzung braucht die endgültige Länge

    if (out.numFrames <= 0 || out.sampleRate <= 0)
    {
        error = "Empty sample file";
        return false;
    }
    return true;
}

} // namespace maermel
