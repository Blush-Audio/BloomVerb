// Bloom Verb. Copyright (C) 2026 Blush Audio.
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
// Model of the Alesis DASP16 data path used by the Midiverb II.
// See docs/Midiverb-II-Programs-45-49.md section 1.
//
// The core is templated on the memory word type:
//   int16_t -> the original unit, bit-exact: 16-bit words, int32 intermediate sums,
//              every scaled term truncated toward zero, wrap (no saturation)
//              whenever a value is stored or becomes the accumulator. (The pedal uses this.)
//   int32_t -> "Hardware" engine (HardwareWord): the same machine with kFineBits extra
//              fractional bits under each word. It wraps at the same level and truncates the
//              same way, but each truncation is 2^kFineBits times finer, so the grain the
//              rounding leaves in the reverb is much quieter (12-18 dB at 3 bits) while the
//              13-bit converters, wrap and analogue circuits stay as they were.
//   float   -> "Hi-Fi" engine: identical topology and coefficients, exact maths.
//
// All three hold the signal in the same "core units" (one unit = one step of the 13-bit
// converters, full scale 4096); Arith<Word>::kUnit says how many word steps make one unit.

#include "Maths.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <type_traits>

namespace bv
{

/** Hardware sample rate of the Midiverb II core: 16 MHz crystal / 512 = 31 250 Hz.
    (23 437.5 Hz is the first Midiverb's rate; see docs/Midiverb-II-Hardware-IO.md section 1.) */
inline constexpr double kCoreSampleRate = 31250.0;

/** Loop coefficients that the Decay control can change are fractions num / kLoopQ (14-bit).
    The factory values (1/4, 1/2, 3/4) reduce exactly, so with Decay at 100% the arithmetic is
    identical to the original program's. */
inline constexpr int kLoopQ = 16384;

template <typename Word> struct Arith;

template <> struct Arith<int16_t>
{
    using Word = int16_t;
    using Acc  = int32_t;

    /** x * num / den with C semantics (truncation toward zero). */
    static constexpr Acc term (Acc x, int num, int den) noexcept { return (x * num) / den; }

    /** Two's-complement wrap to a 16-bit word. */
    static constexpr Word wrap (Acc x) noexcept { return static_cast<Word> (static_cast<uint16_t> (static_cast<uint32_t> (x))); }

    static constexpr Word neg (Word x) noexcept { return wrap (-static_cast<Acc> (x)); }

    static constexpr int kUnit = 1;
    static constexpr Acc kMax = 32767, kMin = -32768;
};

/** Extra fractional bits under each word in the Hardware engine (see the top of this file). */
inline constexpr int kFineBits = 3;

template <> struct Arith<int32_t>
{
    using Word = int32_t;
    using Acc  = int64_t;

    static constexpr int kUnit = 1 << kFineBits;
    static constexpr Acc kMax = 32767 * static_cast<Acc> (kUnit) + (kUnit - 1), kMin = -32768 * static_cast<Acc> (kUnit);

    /** x * num / den with C semantics (truncation toward zero). */
    static constexpr Acc term (Acc x, int num, int den) noexcept { return (x * num) / den; }

    /** Two's-complement wrap to a (16 + kFineBits)-bit word: the same level as the 16-bit wrap. */
    static constexpr Word wrap (Acc x) noexcept
    {
        constexpr int shift = 64 - 16 - kFineBits;
        return static_cast<Word> (static_cast<int64_t> (static_cast<uint64_t> (x) << shift) >> shift);
    }

    static constexpr Word neg (Word x) noexcept { return wrap (-static_cast<Acc> (x)); }
};

/** The Hardware engine's word. */
using HardwareWord = int32_t;

template <> struct Arith<float>
{
    using Word = float;
    using Acc  = float;

    static constexpr Acc  term (Acc x, int num, int den) noexcept { return x * static_cast<float> (num) / static_cast<float> (den); }
    static constexpr Word wrap (Acc x) noexcept { return x; }
    static constexpr Word neg  (Word x) noexcept { return -x; }

    static constexpr int kUnit = 1;
};

/** The 16K-word delay memory with its per-sample incrementing pointer.
    A value written at offset w is read back r samples later at (w, r). */
template <typename Word>
class DaspMemory
{
public:
    static constexpr int kSize = 16384;
    static constexpr int kMask = kSize - 1;

    Word read (int w, int r) const noexcept { return mem[static_cast<size_t> ((ptr + w - r) & kMask)]; }
    void write (int w, Word v) noexcept     { mem[static_cast<size_t> ((ptr + w) & kMask)] = v; }
    void advance() noexcept                 { ptr = (ptr + 1) & kMask; }
    void clear() noexcept                   { mem.fill (Word {}); ptr = 0; }

    /** Copy another memory's contents and pointer (converting the word type and its scale), so
        a different program or engine can read what that one left behind. */
    template <typename Other>
    void copyFrom (const DaspMemory<Other>& other) noexcept
    {
        constexpr int to = Arith<Word>::kUnit, from = Arith<Other>::kUnit;
        for (int i = 0; i < kSize; ++i)
        {
            const auto x = other.at (i);
            if constexpr (std::is_integral_v<Word> && ! std::is_integral_v<Other>)
            {
                // Float -> integer word: round and saturate (the float core doesn't wrap).
                const auto v = static_cast<int64_t> (std::llrint (static_cast<double> (x) * to));
                mem[static_cast<size_t> (i)] = static_cast<Word> (std::clamp<int64_t> (v, Arith<Word>::kMin, Arith<Word>::kMax));
            }
            else if constexpr (std::is_integral_v<Word>)
            {
                // Integer -> integer word: finer keeps every value; coarser truncates toward
                // zero, as the core does.
                const auto v = static_cast<int64_t> (x) * to / from;
                mem[static_cast<size_t> (i)] = static_cast<Word> (std::clamp<int64_t> (v, Arith<Word>::kMin, Arith<Word>::kMax));
            }
            else
                mem[static_cast<size_t> (i)] = static_cast<Word> (static_cast<double> (x) / from);
        }
        ptr = other.position();
    }

    Word at (int index) const noexcept { return mem[static_cast<size_t> (index & kMask)]; }
    int position() const noexcept      { return ptr; }

private:
    std::array<Word, kSize> mem {};
    int ptr = 0;
};

/** One delay line used as a g = 1/2 all-pass: written at w, read back after len samples. */
struct AllpassStage
{
    int w;
    int len;
};

/** Runs a chain of inverting 1/2-coefficient all-pass stages (doc section 2).
    On entry acc must already hold (input + 1/2 * first stage's delayed value).
    If 'following' is given, half of that stage's delayed value is added after
    the last stage (the next stage's input term), as the hardware does. */
template <typename Word>
inline Word allpassChain (DaspMemory<Word>& mem, Word acc,
                          std::span<const AllpassStage> stages,
                          const AllpassStage* following = nullptr) noexcept
{
    using A = Arith<Word>;

    for (size_t i = 0; i < stages.size(); ++i)
    {
        const auto& s = stages[i];
        mem.write (s.w, A::neg (acc));

        typename A::Acc next = A::term (acc, -1, 2) + mem.read (s.w, s.len);

        const AllpassStage* nxt = (i + 1 < stages.size()) ? &stages[i + 1] : following;
        if (nxt != nullptr)
            next += A::term (mem.read (nxt->w, nxt->len), 1, 2);

        acc = A::wrap (next);
    }
    return acc;
}

template <typename Word>
struct StereoWord
{
    Word left {};
    Word right {};
};

} // namespace bv
