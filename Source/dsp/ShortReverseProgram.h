// Bloom Verb. Copyright (C) 2026 Blush Audio.
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
// Single-stage reverse topology, Midiverb II programs 41-44
// (Reverse 450, 250, 200 and 150 ms). See docs/Midiverb-II-Programs-45-49.md section 6.
//
// The input word itself (slot 0) is the long line. One accumulating stage sums
// a ramp of weighted taps into the output source node s1, and two 3-stage
// all-pass chains, fed from s1 two samples late, give the stereo outputs. Each
// chain ends with a full-level tap at the end of the line (the "release" edge).

#include "ReverseProgram.h"

namespace bv
{

struct ShortReverseTable
{
    int endTap;                        // end-of-line tap added at full level to both outputs
    int carryNum, carryDen;            // weight of the left chain's accumulator carried into the tap sum (0 = none)
    bool inverted;                     // 43/44 negate both outputs and the stored tap sum
    std::span<const TapGroup> taps;
};

namespace detail
{
    inline constexpr std::array<AllpassStage, 3> kShortRight { { { 2298, 21 }, { 2275, 53 }, { 2220, 173 } } };
    inline constexpr std::array<AllpassStage, 3> kShortLeft  { { { 2045, 32 }, { 2011, 75 }, { 1934, 133 } } };

    // ---- Program 41 -------------------------------------------------------
    inline constexpr int16_t r41_p32[] = { 1065, 1119, 1233, 1434, 1555, 1742, 1862, 2046, 2256, 2443, 2721, 3121, 3569 };
    inline constexpr int16_t r41_m16[] = { 2149, 2579, 2873, 3036, 3267, 3451, 3725, 3889, 4034, 4152, 4257, 4492, 4556, 4727, 4849, 5129, 5235, 5534, 6035, 6223 };
    inline constexpr int16_t r41_p8[]  = { 5034, 5421, 5759, 5837, 6159, 6446, 6534, 6782, 6859, 7039, 7126, 7221, 7534, 7736, 7891, 8146, 8278, 8565, 9215 };
    inline constexpr int16_t r41_m4[]  = { 7439, 8034, 8447, 8700, 8885, 9012, 9171, 9449, 9513, 9765, 9867, 10046, 10110, 10285, 10578, 10734, 11023, 11185, 11715, 12074 };
    inline constexpr int16_t r41_p2[]  = { 10428, 10815, 11254, 11479, 11546, 11847, 12112, 12279, 12415, 12516, 12746, 12815, 13046, 13217, 13378, 13534 };
    inline constexpr TapGroup g41[] = { { 1, 32, r41_p32 }, { -1, 16, r41_m16 }, { 1, 8, r41_p8 }, { -1, 4, r41_m4 }, { 1, 2, r41_p2 } };

    // ---- Program 42 -------------------------------------------------------
    inline constexpr int16_t r42_p32[] = { 163, 233, 412, 534, 761, 875, 1065, 1119, 1233, 1434, 1742, 1862, 2149, 2579, 3036 };
    inline constexpr int16_t r42_m16[] = { 1555, 2046, 2256, 2443, 2721, 2873, 3121, 3267, 3451, 3569, 3889, 4034, 4257, 4727, 5034 };
    inline constexpr int16_t r42_p8[]  = { 3725, 4152, 4492, 4556, 4849, 5129, 5235, 5421, 5534, 5759, 6035, 6159, 6223, 6534, 6859, 7126 };
    inline constexpr int16_t r42_m4[]  = { 5837, 6446, 6782, 7039, 7221, 7439, 7534, 7736, 7891, 8034, 8278, 8447, 8565, 8885, 9215, 9513 };
    inline constexpr int16_t r42_p2[]  = { 8146, 8700, 9012, 9171, 9449, 9765, 9867, 10046, 10110, 10285, 10428, 10578, 10734, 10815, 11023, 11185, 11254 };
    inline constexpr TapGroup g42[] = { { 1, 32, r42_p32 }, { -1, 16, r42_m16 }, { 1, 8, r42_p8 }, { -1, 4, r42_m4 }, { 1, 2, r42_p2 } };

    // ---- Program 43 -------------------------------------------------------
    inline constexpr int16_t r43_p32[] = { 163, 233, 412, 534, 761, 875, 1119, 1233, 1434, 1742, 1862, 2443, 2721 };
    inline constexpr int16_t r43_m16[] = { 1065, 1555, 2046, 2149, 2256, 2579, 2873, 3036, 3267, 3451, 3725, 4152, 4492 };
    inline constexpr int16_t r43_p8[]  = { 3121, 3569, 3889, 4034, 4257, 4556, 4727, 4849, 5129, 5235, 5421, 5837, 6159 };
    inline constexpr int16_t r43_m4[]  = { 5034, 5534, 5759, 6035, 6223, 6446, 6534, 6859, 7039, 7221, 7439, 7736, 8034 };
    inline constexpr int16_t r43_p2[]  = { 6782, 7126, 7534, 7891, 8146, 8278, 8447, 8565, 8700 };
    inline constexpr TapGroup g43[] = { { 1, 32, r43_p32 }, { -1, 16, r43_m16 }, { 1, 8, r43_p8 }, { -1, 4, r43_m4 }, { 1, 2, r43_p2 } };

    // ---- Program 44 -------------------------------------------------------
    inline constexpr int16_t r44_p32[] = { 163, 233, 412, 534, 761, 875, 1119, 1434, 1862 };
    inline constexpr int16_t r44_m16[] = { 1065, 1233, 1555, 1742, 2046, 2149, 2443, 2721, 2873, 3121 };
    inline constexpr int16_t r44_p8[]  = { 2256, 2579, 3036, 3267, 3451, 3569, 3889, 4034, 4152, 4492, 4849 };
    inline constexpr int16_t r44_m4[]  = { 3725, 4257, 4556, 4727, 5034, 5235, 5421, 5837, 6159 };
    inline constexpr int16_t r44_p2[]  = { 5129, 5534, 5759, 6035, 6223, 6446 };
    inline constexpr TapGroup g44[] = { { 1, 32, r44_p32 }, { -1, 16, r44_m16 }, { 1, 8, r44_p8 }, { -1, 4, r44_m4 }, { 1, 2, r44_p2 } };
} // namespace detail

/** Program 41: Reverse 450 ms. */
inline constexpr ShortReverseTable kReverse450 { 14000, 3, 32, false, detail::g41 };
/** Program 42: Reverse 250 ms. */
inline constexpr ShortReverseTable kReverse250 { 11718, 0, 1, false, detail::g42 };
/** Program 43: Reverse 200 ms. */
inline constexpr ShortReverseTable kReverse200 { 9375, 0, 1, true, detail::g43 };
/** Program 44: Reverse 150 ms. */
inline constexpr ShortReverseTable kReverse150 { 7031, 0, 1, true, detail::g44 };

/** One output chain: (1/2)*s1[n-2] through three all-passes, plus the end-of-line tap.
    Returns the accumulator before any output inversion. */
template <typename Word>
inline Word shortReverseChain (const ShortReverseTable& t, DaspMemory<Word>& mem,
                               const std::array<AllpassStage, 3>& c) noexcept
{
    using A = Arith<Word>;

    Word acc = A::wrap (A::term (mem.read (detail::kS1W, 2), 1, 2) + A::term (mem.read (c[0].w, c[0].len), 1, 2));
    acc = allpassChain<Word> (mem, acc, std::span<const AllpassStage> (c.data(), 2), &c[2]);

    mem.write (c[2].w, A::neg (acc));
    return A::wrap (A::term (acc, -1, 2)
                    + static_cast<typename A::Acc> (mem.read (c[2].w, c[2].len))
                    + static_cast<typename A::Acc> (mem.read (0, t.endTap)));
}

template <typename Word>
inline StereoWord<Word> tickShortReverse (const ShortReverseTable& t, DaspMemory<Word>& mem, Word input) noexcept
{
    using A = Arith<Word>;
    StereoWord<Word> out;

    // The input slot doubles as the long tapped line.
    mem.write (0, input);

    const Word right = shortReverseChain (t, mem, detail::kShortRight);
    const Word left  = shortReverseChain (t, mem, detail::kShortLeft);
    out.right = t.inverted ? A::neg (right) : right;
    out.left  = t.inverted ? A::neg (left) : left;

    // Program 41 starts the tap sum from the accumulator the left chain left behind.
    typename A::Acc sum = t.carryNum != 0 ? A::term (left, t.carryNum, t.carryDen) : typename A::Acc {};
    for (const auto& g : t.taps)
        for (const auto off : g.offsets)
            sum += A::term (mem.read (0, off), g.num, g.den);

    const Word s1 = A::wrap (sum);
    mem.write (detail::kS1W, t.inverted ? A::neg (s1) : s1);
    return out;
}

} // namespace bv
