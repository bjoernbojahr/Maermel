// Märmel – SFZ Sample Player
// Copyright (C) 2026 Björn Bojahr – http://www.bjoernbojahr.de/
// SPDX-License-Identifier: AGPL-3.0-or-later
// Additional terms under section 7 of the license (attribution, name): see NOTICE.md
//
// NumberParsing.h – Märmel
// Kommazahlen lesen, immer mit Punkt als Dezimalzeichen – unabhängig von der Spracheinstellung des Hosts.
//
// Warum: std::strtod richtet sich nach der C-Locale des Prozesses (LC_NUMERIC). Ruft der Host beim Start
// setlocale (LC_ALL, "") auf – unter Linux z. B. jede Qt-Anwendung wie Carla –, erwartet strtod in Deutschland,
// Frankreich usw. ein Komma. Dann ergab "0.35" nur 0 und "-6.5" nur -6, ohne jede Fehlermeldung: SFZ-Werte wie
// ampeg_release=0.35 wurden stillschweigend abgeschnitten (bis 1.0.7).
//
// Lösung: dieselbe Lesefunktion der C-Bibliothek, aber mit fest eingestellter „C“-Locale (strtod_l, unter Windows
// _strtod_l). Ergebnis, Rundung und Randfälle (Teilzahlen, Exponent, unlesbarer Text) sind damit genau wie bei
// strtod in der „C“-Locale – die Renders bleiben bitgleich. Ein selbst geschriebener Zahlenleser könnte im letzten
// Bit anders runden, deshalb bewusst nicht.
//
// Reines C++ ohne JUCE (Engine und ValueParsing.h sind ohne JUCE testbar). Läuft mit Xcode 13 / macOS 10.11,
// Visual Studio und GCC/Clang unter Linux.

#pragma once

#include <cstdlib>
#include <clocale>

#if defined (_WIN32)
 #include <locale.h>     // _create_locale, _locale_t
 #include <stdlib.h>     // _strtod_l
#elif defined (__APPLE__)
 #include <xlocale.h>    // newlocale, strtod_l (macOS: hier statt in stdlib.h)
#else
 #include <locale.h>     // newlocale (POSIX 2008)
 #include <stdlib.h>     // strtod_l (glibc: mit _GNU_SOURCE, das g++/clang++ für C++ automatisch setzen)
#endif

namespace maermel
{
namespace detail
{
// Die feste „C“-Locale wird beim ersten Aufruf einmal angelegt (Initialisierung statischer lokaler Variablen ist
// seit C++11 threadsicher) und bleibt bis zum Programmende bestehen – bewusst nie freigegeben, das kostet ein paar
// Bytes und erspart Fragen zur Reihenfolge beim Beenden. Als inline-Funktion im Header gibt es sie im ganzen
// Programm nur einmal.
#if defined (_WIN32)
inline _locale_t numericCLocale()
{
    static const _locale_t locale = _create_locale (LC_NUMERIC, "C");
    return locale;
}
#else
inline locale_t numericCLocale()
{
    static const locale_t locale = newlocale (LC_NUMERIC_MASK, "C", (locale_t) 0);
    return locale;
}
#endif
} // namespace detail

// Wie std::strtod, aber immer mit Punkt als Dezimalzeichen. 'end' zeigt danach auf das erste nicht gelesene
// Zeichen (end == text: keine Zahl gefunden). 'end' darf nullptr sein.
inline double readNumber (const char* text, char** end)
{
    const auto locale = detail::numericCLocale();
    if (locale == nullptr)   // locale_t und _locale_t sind Zeiger
        return std::strtod (text, end);   // Locale ließ sich nicht anlegen (praktisch ausgeschlossen): wie bisher
#if defined (_WIN32)
    return _strtod_l (text, end, locale);
#else
    return strtod_l (text, end, locale);
#endif
}

} // namespace maermel
