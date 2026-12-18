// Märmel – SFZ Sample Player
// Copyright (C) 2026 Björn Bojahr – http://www.bjoernbojahr.de/
// SPDX-License-Identifier: AGPL-3.0-or-later
// Additional terms under section 7 of the license (attribution, name): see NOTICE.md
//
// Vec4.h – Märmel Engine
// Vier float-Werte, die gemeinsam gerechnet werden (SIMD): SSE2 auf x86/x64, NEON auf arm64,
// sonst eine einfache Schleife. Alle Plattformunterschiede stehen nur in dieser Datei.
//
// Jede Funktion ist genau eine IEEE-Grundrechenart je Lane – keine Näherungen wie _mm_rcp_ps. Einzige Ausnahme ist
// Vec4MulAdd (a · b + c): auf ARM (NEON) und auf x86 mit FMA-Befehlen (Build mit -mfma bzw. AVX2) als ein
// FMA-Befehl mit nur einer Rundung, sonst als Multiplikation und Addition. Release-Builds für Intel/AMD zielen auf
// x86-64 ohne FMA und rechnen deshalb bitgenau wie skalarer Code in derselben Reihenfolge. Auf ARM weicht das
// Ergebnis im letzten Bit ab (um −120 dB, im Blindtest nicht hörbar) – bewusst zugunsten der Geschwindigkeit.
//
// Parameter als const-Referenz: MSVC für 32-Bit-x86 kann ausgerichtete __m128-Werte nicht als
// Wertparameter übergeben (Fehler C2719). Da alles inline ist, kostet das nichts.

#pragma once

#if defined (__SSE2__) || defined (_M_X64) || (defined (_M_IX86_FP) && _M_IX86_FP >= 2)
 #include <emmintrin.h>
 #define MAERMEL_VEC4_SSE2 1
 // FMA nur, wenn der Build FMA-Befehle erlaubt (nicht in Release-Builds). GCC/Clang melden das mit __FMA__ (z. B. bei
 // -mfma oder -march=haswell). __AVX2__ allein reicht dort nicht: Mit -mavx2 ohne -mfma bricht der Build ab, weil
 // _mm_fmadd_ps die Zielfunktion „fma“ braucht. MSVC kennt kein __FMA__; dort schaltet /arch:AVX2 FMA mit ein.
 #if defined (__FMA__) || (defined (_MSC_VER) && ! defined (__clang__) && defined (__AVX2__))
  #include <immintrin.h>     // _mm_fmadd_ps
  #define MAERMEL_VEC4_FMA 1
 #endif
#elif (defined (__ARM_NEON) || defined (__ARM_NEON__)) && (defined (__aarch64__) || defined (_M_ARM64))
 #include <arm_neon.h>   // nur 64-Bit-ARM: vdivq_f32 gibt es auf 32-Bit-ARM nicht
 #define MAERMEL_VEC4_NEON 1
 #define MAERMEL_VEC4_FMA 1   // jeder 64-Bit-ARM-Prozessor hat FMA
#endif

namespace maermel
{

#if defined (MAERMEL_VEC4_SSE2)

struct Vec4 { __m128 v; };
inline Vec4 Vec4Load (const float* p) noexcept                 { return { _mm_loadu_ps (p) }; }
inline void Vec4Store (float* p, const Vec4& a) noexcept       { _mm_storeu_ps (p, a.v); }
inline Vec4 Vec4Set (float x) noexcept                         { return { _mm_set1_ps (x) }; }
inline Vec4 operator+ (const Vec4& a, const Vec4& b) noexcept  { return { _mm_add_ps (a.v, b.v) }; }
inline Vec4 operator- (const Vec4& a, const Vec4& b) noexcept  { return { _mm_sub_ps (a.v, b.v) }; }
inline Vec4 operator* (const Vec4& a, const Vec4& b) noexcept  { return { _mm_mul_ps (a.v, b.v) }; }
inline Vec4 operator/ (const Vec4& a, const Vec4& b) noexcept  { return { _mm_div_ps (a.v, b.v) }; }
// NaN: _mm_min_ps/_mm_max_ps liefern bei NaN den ZWEITEN Wert. Soll NaN durchgereicht werden
// (wie im skalaren Code), muss der fragliche Wert als zweiter Parameter stehen.
inline Vec4 Vec4Min (const Vec4& a, const Vec4& b) noexcept    { return { _mm_min_ps (a.v, b.v) }; }
inline Vec4 Vec4Max (const Vec4& a, const Vec4& b) noexcept    { return { _mm_max_ps (a.v, b.v) }; }
#if defined (MAERMEL_VEC4_FMA)
inline Vec4 Vec4MulAdd (const Vec4& a, const Vec4& b, const Vec4& c) noexcept { return { _mm_fmadd_ps (a.v, b.v, c.v) }; }
#else
inline Vec4 Vec4MulAdd (const Vec4& a, const Vec4& b, const Vec4& c) noexcept
{
    return { _mm_add_ps (_mm_mul_ps (a.v, b.v), c.v) };   // erst runden nach ·, dann nach + (wie skalarer Code)
}
#endif

#elif defined (MAERMEL_VEC4_NEON)

struct Vec4 { float32x4_t v; };
inline Vec4 Vec4Load (const float* p) noexcept                 { return { vld1q_f32 (p) }; }
inline void Vec4Store (float* p, const Vec4& a) noexcept       { vst1q_f32 (p, a.v); }
inline Vec4 Vec4Set (float x) noexcept                         { return { vdupq_n_f32 (x) }; }
inline Vec4 operator+ (const Vec4& a, const Vec4& b) noexcept  { return { vaddq_f32 (a.v, b.v) }; }
inline Vec4 operator- (const Vec4& a, const Vec4& b) noexcept  { return { vsubq_f32 (a.v, b.v) }; }
inline Vec4 operator* (const Vec4& a, const Vec4& b) noexcept  { return { vmulq_f32 (a.v, b.v) }; }
inline Vec4 operator/ (const Vec4& a, const Vec4& b) noexcept  { return { vdivq_f32 (a.v, b.v) }; }
// NaN: vminq_f32/vmaxq_f32 liefern NaN, sobald ein Wert NaN ist – unabhängig von der Reihenfolge.
inline Vec4 Vec4Min (const Vec4& a, const Vec4& b) noexcept    { return { vminq_f32 (a.v, b.v) }; }
inline Vec4 Vec4Max (const Vec4& a, const Vec4& b) noexcept    { return { vmaxq_f32 (a.v, b.v) }; }
inline Vec4 Vec4MulAdd (const Vec4& a, const Vec4& b, const Vec4& c) noexcept { return { vfmaq_f32 (c.v, a.v, b.v) }; }

#else   // Ohne SIMD: einfache Schleifen (gleiches Verhalten wie SSE2, auch bei NaN)

struct Vec4 { float v[4]; };
inline Vec4 Vec4Load (const float* p) noexcept                 { return { { p[0], p[1], p[2], p[3] } }; }
inline void Vec4Store (float* p, const Vec4& a) noexcept       { for (int i = 0; i < 4; ++i) p[i] = a.v[i]; }
inline Vec4 Vec4Set (float x) noexcept                         { return { { x, x, x, x } }; }
inline Vec4 operator+ (const Vec4& a, const Vec4& b) noexcept  { Vec4 r; for (int i = 0; i < 4; ++i) r.v[i] = a.v[i] + b.v[i]; return r; }
inline Vec4 operator- (const Vec4& a, const Vec4& b) noexcept  { Vec4 r; for (int i = 0; i < 4; ++i) r.v[i] = a.v[i] - b.v[i]; return r; }
inline Vec4 operator* (const Vec4& a, const Vec4& b) noexcept  { Vec4 r; for (int i = 0; i < 4; ++i) r.v[i] = a.v[i] * b.v[i]; return r; }
inline Vec4 operator/ (const Vec4& a, const Vec4& b) noexcept  { Vec4 r; for (int i = 0; i < 4; ++i) r.v[i] = a.v[i] / b.v[i]; return r; }
inline Vec4 Vec4Min (const Vec4& a, const Vec4& b) noexcept    { Vec4 r; for (int i = 0; i < 4; ++i) r.v[i] = (a.v[i] < b.v[i]) ? a.v[i] : b.v[i]; return r; }
inline Vec4 Vec4Max (const Vec4& a, const Vec4& b) noexcept    { Vec4 r; for (int i = 0; i < 4; ++i) r.v[i] = (a.v[i] > b.v[i]) ? a.v[i] : b.v[i]; return r; }
inline Vec4 Vec4MulAdd (const Vec4& a, const Vec4& b, const Vec4& c) noexcept
{
    Vec4 r;
    for (int i = 0; i < 4; ++i)
        r.v[i] = a.v[i] * b.v[i] + c.v[i];   // ob zusammengefasst wird, entscheidet hier der Compiler
    return r;
}

#endif

} // namespace maermel
