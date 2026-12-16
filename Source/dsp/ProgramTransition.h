// Bloom Verb. Copyright (C) 2026 Blush Audio.
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
// What happens to the old program's sound when the program changes.
//
// The new program always starts from cleared memory (RateBridge). The old one doesn't stop dead:
//
//  Hardware: it runs on briefly through a delay whose length moves, so its pitch bends like a
//            delay's clock changing speed, darkening as it bends, then fades out while the new
//            program builds. Towards a longer delay the clock slows and the pitch dips; towards a
//            shorter one it speeds up and rises. What's in the memory sets the depth, darkness,
//            flutter and timing, so no two changes sound quite alike. The bend starts from the
//            live output, so it doesn't click.
//  Hi-Fi:    it fades out over 20 ms, with no bend.

#include "MidiverbCore.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <type_traits>

namespace bv
{

/** Longest transition. */
inline constexpr double kTransitionMaxSeconds = 0.8;
/** Bend depth, as a fraction of the interval between the old and new delay lengths, and its limits
    in semitones. */
inline constexpr double kTransitionDepth = 0.18;
inline constexpr float kTransitionMaxDip = 2.5f, kTransitionMaxRise = 2.0f;
/** How much of the darkening low-pass is blended in at the peak of the bend. */
inline constexpr float kTransitionDarkMix = 0.6f;
/** The new program's input fade-in, and the Hi-Fi fade-out of the old program. */
inline constexpr double kTransitionFadeSeconds = 0.02;
/** A transition interrupted by another change fades out over this time. */
inline constexpr double kTransitionHandoffSeconds = 0.02;

/** Raised-cosine fades over t = 0..1. */
inline float fadeUp (float t) noexcept   { return 0.5f - 0.5f * std::cos (kPiF * t); }
inline float fadeDown (float t) noexcept { return 0.5f + 0.5f * std::cos (kPiF * t); }

/** A program's characteristic delay, in seconds: the reverse window for the one-shot programs
    (as named), the loop period for the programs with a loop. */
inline double programSpanSeconds (Program p) noexcept
{
    switch (p)
    {
        case Program::Reverse400_40: return 0.40;
        case Program::Reverse450_41: return 0.45;
        case Program::Reverse250_42: return 0.25;
        case Program::Reverse200_43: return 0.20;
        case Program::Reverse150_44: return 0.15;
        case Program::Reverse500_46: return 0.50;
        case Program::Bloom1_45:
        case Program::Bloom2_49:
        case Program::ReverseRegen2_47:
        case Program::ReverseRegen8_48:
        case Program::count:         break;
    }
    return loopSpec (p).periodSamples / kCoreSampleRate;
}

/** How one program change sounds. */
struct TransitionShape
{
    float semitones = 0.0f;      // peak pitch bend: < 0 dips (clock slows), > 0 rises (speeds up)
    int length = 0;              // core samples
    float peakAt = 0.5f;         // where in the bend the peak falls (0..1)
    float flutterHz = 0.0f, flutterSemitones = 0.0f, flutterPhase = 0.0f;
    float darkHz = 4000.0f;      // low-pass cutoff at the peak of the bend
    float startDelay = 0.0f;     // samples behind live at the start (a rise needs some in hand)
    bool plain = false;          // Hi-Fi: no bend, no darkening, just a fade-out from the start
};

/** Summary of a delay memory: level, brightness and a fingerprint. */
struct MemoryStats
{
    float rms = 0.0f;            // core units (full scale 4096)
    float brightness = 0.0f;     // 0 (dull) .. 1 (bright): first-difference energy / (2 x energy)
    uint32_t fingerprint = 2166136261u;
};

template <typename Word>
inline MemoryStats analyseMemory (const DaspMemory<Word>& mem) noexcept
{
    MemoryStats st;
    double e = 0.0, de = 0.0;
    // In core units, whatever the word type.
    constexpr float unit = static_cast<float> (Arith<Word>::kUnit);
    float prev = static_cast<float> (mem.at (DaspMemory<Word>::kSize - 1)) / unit;
    for (int i = 0; i < DaspMemory<Word>::kSize; ++i)
    {
        const float x = static_cast<float> (mem.at (i)) / unit;
        e += static_cast<double> (x) * x;
        de += static_cast<double> (x - prev) * (x - prev);
        prev = x;
        if ((i & 63) == 0)   // FNV-1a over a coarse sample of the contents
        {
            st.fingerprint ^= static_cast<uint32_t> (static_cast<int32_t> (x));
            st.fingerprint *= 16777619u;
        }
    }
    st.rms = static_cast<float> (std::sqrt (e / DaspMemory<Word>::kSize));
    st.brightness = e > 0.0 ? static_cast<float> (std::min (1.0, de / (2.0 * e))) : 0.0f;
    return st;
}

/** One program change's transition: the old program, run over a copy of the old memory with the
    live input, through a delay whose length moves so its pitch bends, darkened as it bends, then
    faded out. In core units (full scale 4096).

    The pitch curve, in semitones, is s(u) = S bump(u) + flutter over u = 0..1, with bump = sin^2
    warped so its peak falls at peakAt. Each sample the delay moves by 1 - 2^(s/12). A dip starts
    at the live output (delay 0); a rise starts startDelay behind it (from the output history),
    crossfading in from live over kCrossfade. The fade-out starts a quarter of the way in. */
class ProgramTransition
{
public:
    static constexpr int kBufferSize = 8192;   // history / delay buffer, a power of two
    static constexpr int kMaxLength = static_cast<int> (kTransitionMaxSeconds * kCoreSampleRate);
    static constexpr int kCrossfade = static_cast<int> (0.02 * kCoreSampleRate);
    static constexpr float kMaxDelay = static_cast<float> (kBufferSize - 64);
    using History = std::array<float, kBufferSize>;

    /** Decide how a change sounds, from the two programs and what's in the old memory. */
    static TransitionShape shapeFor (Program from, Program to, const MemoryStats& st) noexcept
    {
        // A repeatable pseudo-random sequence seeded by the memory and the change.
        uint32_t h = st.fingerprint ^ (static_cast<uint32_t> (from) * 2654435761u) ^ (static_cast<uint32_t> (to) * 40503u);
        auto rnd = [&h]
        {
            h = h * 1664525u + 1013904223u;
            return static_cast<float> (h >> 8) / 16777216.0f;
        };

        const double spanFrom = programSpanSeconds (from), spanTo = programSpanSeconds (to);
        const float fullness = std::clamp (st.rms / (0.15f * 4096.0f), 0.0f, 1.0f);
        const float gainFrom = static_cast<float> (loopSpec (from).gain), gainTo = static_cast<float> (loopSpec (to).gain);

        TransitionShape sh;
        float semis = static_cast<float> (-12.0 * std::log2 (spanTo / spanFrom) * kTransitionDepth);
        if (std::abs (semis) < 0.5f)   // about the same delay: a small bend, its way set by the memory
            semis = (rnd() < 0.5f ? -1.0f : 1.0f) * (0.25f + 0.35f * rnd());
        semis *= 0.7f + 0.6f * fullness;
        sh.semitones = std::clamp (semis, -kTransitionMaxDip, kTransitionMaxRise);

        const double seconds = (0.18 + 0.45 * std::max (spanFrom, spanTo)) * (1.0 + 0.5 * gainFrom) * (0.85 + 0.3 * rnd());
        sh.length = std::min (kMaxLength, static_cast<int> (seconds * kCoreSampleRate));
        sh.peakAt = 0.3f + 0.35f * rnd();
        sh.flutterHz = 3.0f + 5.0f * rnd();
        sh.flutterSemitones = (0.06f + 0.25f * std::abs (gainTo - gainFrom) + 0.1f * rnd()) * (0.5f + 0.5f * fullness);
        sh.flutterPhase = kTwoPiF * rnd();
        sh.darkHz = (3000.0f + 8000.0f * std::sqrt (st.brightness)) * (sh.semitones > 0.0f ? 1.3f : 1.0f);

        // Keep the travel inside the buffer: shrink the bend until it fits. A rise starts
        // behind live by its whole travel (plus a margin for the flutter).
        for (int i = 0; i < 16; ++i)
        {
            if (travelFor (sh) < kMaxDelay * 0.8f) break;
            sh.semitones *= 0.8f;
        }
        sh.startDelay = sh.semitones > 0.0f ? std::min (kMaxDelay * 0.9f, travelFor (sh) * 1.05f + 16.0f) : 0.0f;
        return sh;
    }

    /** Hi-Fi: the old program just fades out over kTransitionFadeSeconds, with no bend. */
    static TransitionShape plainFade() noexcept
    {
        TransitionShape sh;
        sh.plain = true;
        sh.length = static_cast<int> (kTransitionFadeSeconds * kCoreSampleRate);
        return sh;
    }

    /** Start from the old core as it stands, continuing it in its own word type (so in Hardware
        the handover is exact). 'history' is the old core's recent output, in core units. */
    template <typename Word>
    void start (const MidiverbCore<Word>& from, Program to, const History& historyL, const History& historyR,
                int historyWrite, bool plain) noexcept
    {
        sh = plain ? plainFade() : shapeFor (from.getProgram(), to, analyseMemory (from.memory()));
        useInt = std::is_integral_v<Word>;
        if (useInt)
        {
            tailInt.copyMemoryFrom (from);
            tailInt.setProgram (from.getProgram());
        }
        else
        {
            tail.copyMemoryFrom (from);
            tail.setProgram (from.getProgram());
        }
        bufL = historyL;
        bufR = historyR;
        write = historyWrite;
        delay = sh.startDelay;
        darkCoeff = 1.0f - std::exp (-kTwoPiF * sh.darkHz / static_cast<float> (kCoreSampleRate));
        lpL = lpR = 0.0f;
        lpPrimed = false;
        pos = 0;
    }

    void stop() noexcept { pos = sh.length; }
    bool active() const noexcept { return pos < sh.length; }
    const TransitionShape& shape() const noexcept { return sh; }

    void setLoops (const LoopSettings& loops) noexcept { tail.setLoops (loops); tailInt.setLoops (loops); }

    /** One core sample: 'input' feeds the old program, l and r are its transition output. */
    void next (float input, float& l, float& r) noexcept
    {
        StereoWord<float> o;
        if (useInt)
        {
            // 'input' is the ADC's word, in core units; the tail works in Hardware words.
            constexpr float unit = static_cast<float> (Arith<HardwareWord>::kUnit);
            const auto oi = tailInt.tick (static_cast<HardwareWord> (std::lrint (input * unit)));
            o.left = static_cast<float> (oi.left) / unit;
            o.right = static_cast<float> (oi.right) / unit;
        }
        else
            o = tail.tick (input);

        if (sh.plain)
        {
            const float g = fadeDown (static_cast<float> (pos++) / static_cast<float> (sh.length));
            l = o.left * g;
            r = o.right * g;
            return;
        }
        bufL[static_cast<size_t> (write)] = o.left;
        bufR[static_cast<size_t> (write)] = o.right;

        const float u = static_cast<float> (pos) / static_cast<float> (sh.length);
        const float t = static_cast<float> (pos) / static_cast<float> (kCoreSampleRate);
        const float envelope = std::sin (kPiF * u);
        const float semis = sh.semitones * bump (u, sh.peakAt)
                          + sh.flutterSemitones * envelope * std::sin (kTwoPiF * sh.flutterHz * t + sh.flutterPhase);

        float yl = readAt (bufL, delay), yr = readAt (bufR, delay);
        if (sh.startDelay > 0.0f && pos < kCrossfade)
        {
            // A rise starts behind live: crossfade in from the live output.
            const float c = 0.5f - 0.5f * std::cos (kPiF * static_cast<float> (pos) / static_cast<float> (kCrossfade));
            yl = o.left + c * (yl - o.left);
            yr = o.right + c * (yr - o.right);
        }
        else
        {
            delay = std::clamp (delay + 1.0f - std::exp2 (semis / 12.0f), 0.0f, kMaxDelay);
        }
        write = (write + 1) & (kBufferSize - 1);

        // Darken with the bend: blend in a one-pole low-pass, none at the ends, all at the peak.
        if (! lpPrimed) { lpL = yl; lpR = yr; lpPrimed = true; }
        lpL += darkCoeff * (yl - lpL);
        lpR += darkCoeff * (yr - lpR);
        const float dark = kTransitionDarkMix * bump (u, sh.peakAt);
        yl += dark * (lpL - yl);
        yr += dark * (lpR - yr);

        constexpr float fadeStart = 0.25f;
        const float env = u < fadeStart ? 1.0f : 0.5f + 0.5f * std::cos (kPiF * (u - fadeStart) / (1.0f - fadeStart));
        l = yl * env;
        r = yr * env;
        ++pos;
    }

private:
    /** sin^2 bump over 0..1, warped so its peak falls at 'peak'. */
    static float bump (float u, float peak) noexcept
    {
        const float w = u < peak ? 0.5f * u / peak : 0.5f + 0.5f * (u - peak) / (1.0f - peak);
        const float s = std::sin (kPiF * w);
        return s * s;
    }

    /** How far the delay moves over the bend (no flutter), in samples. */
    static float travelFor (const TransitionShape& sh) noexcept
    {
        constexpr int steps = 256;
        double sum = 0.0;
        for (int i = 0; i < steps; ++i)
            sum += std::abs (1.0 - std::exp2 (sh.semitones * bump ((i + 0.5f) / steps, sh.peakAt) / 12.0));
        return static_cast<float> (sum / steps * sh.length);
    }

    /** Cubic (Hermite) read 'd' samples behind the newest sample. */
    float readAt (const History& buf, float d) const noexcept
    {
        const int whole = static_cast<int> (d);
        const float f = d - static_cast<float> (whole);
        auto at = [&] (int k) { return buf[static_cast<size_t> ((write - k) & (kBufferSize - 1))]; };
        const float x0 = at (whole), x1 = at (whole + 1), x2 = at (whole + 2);
        // At the newest sample there's nothing newer: extrapolate linearly instead.
        const float xm1 = whole > 0 ? at (whole - 1) : 2.0f * x0 - x1;
        const float c1 = 0.5f * (x1 - xm1);
        const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
        const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
        return ((c3 * f + c2) * f + c1) * f + x0;
    }

    MidiverbCore<float> tail;        // Hi-Fi
    MidiverbCore<HardwareWord> tailInt;   // Hardware
    bool useInt = false;
    TransitionShape sh;
    History bufL {}, bufR {};
    int write = 0, pos = 0;
    float delay = 0.0f, darkCoeff = 0.0f, lpL = 0.0f, lpR = 0.0f;
    bool lpPrimed = false;
};

} // namespace bv
