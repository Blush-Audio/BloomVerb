// Bloom Verb. Copyright (C) 2026 Blush Audio.
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
// Four-stage reverse topology, Midiverb II programs 40, 46, 47 and 48.
// See docs/Midiverb-II-Programs-45-49.md section 4 (and section 6 for program 40).

#include "DaspCore.h"

namespace bv
{

/** A set of taps on the long line that share one weight num/den. */
struct TapGroup
{
    int num;
    int den;
    std::span<const int16_t> offsets;
};

/** One of the four accumulating stages A..D. */
struct TapStage
{
    bool hasCarry;               // previous stage value (or line head) scaled by carryNum/carryDen
    int carryNum, carryDen;
    int leakW;                   // one-pole leak node (store + read back /2), or -1 for none
    std::span<const TapGroup> groups;
};

enum class ReverseHead
{
    Direct,        // 40: half the input goes straight into a one-shot long line
    PreDelayed,    // 46: 2000-sample pre-delay, then a one-shot long line
    Regen2s,       // 47: long line regenerates with gain -1/4
    Regen8s        // 48: long line regenerates with gain -3/4
};

struct ReverseTable
{
    ReverseHead head;
    int lineW;                   // long tapped line write address
    int endTap;                  // the final (loudest, x9/4) tap
    bool storeS1Negated;         // 46 stores -D, 47/48 store +D
    std::array<AllpassStage, 3> rightChain;
    std::array<AllpassStage, 3> leftChain;
    std::array<TapStage, 4> stages;
};

namespace detail
{
    inline constexpr int kS1W = 11;   // output-chain source node (read 2 samples late)

    // ---- Program 46 -------------------------------------------------------
    inline constexpr int16_t r46A_m16[] = { 401, 750, 1054 };
    inline constexpr int16_t r46A_p8[]  = { 1222, 1423, 1731, 1851, 2138 };
    inline constexpr int16_t r46A_m4[]  = { 1544, 2035, 2245, 2432, 2710, 2862 };
    inline constexpr int16_t r46B_p32[] = { 3110, 3256, 3558, 3878, 4023, 5023 };
    inline constexpr int16_t r46B_m16[] = { 3714, 4246, 4481, 4716, 4838 };
    inline constexpr int16_t rB_p8[]    = { 5118, 5224, 5410, 5523, 5748, 6848 };
    inline constexpr int16_t r46B_m4[]  = { 6024, 6212, 7115 };
    inline constexpr int16_t r46C_p8[]  = { 5826, 6435, 6523, 7028, 7210, 7428 };
    inline constexpr int16_t rC_m4[]    = { 7725, 7880, 8023, 8436, 8554, 9204, 9502 };
    inline constexpr int16_t rD_m4[]    = { 8135, 8689, 8874, 9001, 9160, 9438, 9754, 9856, 10035, 10099 };
    inline constexpr int16_t rD_p2[]    = { 10274, 10417, 10567, 10723, 10804, 11012, 11243 };

    inline constexpr TapGroup g46A[] = { { -1, 16, r46A_m16 }, { 1, 8, r46A_p8 }, { -1, 4, r46A_m4 } };
    inline constexpr TapGroup g46B[] = { { 1, 32, r46B_p32 }, { -1, 16, r46B_m16 }, { 1, 8, rB_p8 }, { -1, 4, r46B_m4 } };
    inline constexpr TapGroup g46C[] = { { 1, 8, r46C_p8 }, { -1, 4, rC_m4 } };
    inline constexpr TapGroup gD[]   = { { -1, 4, rD_m4 }, { 1, 2, rD_p2 } };

    // ---- Program 47 (same line as 46, a few taps differ) ------------------
    inline constexpr int16_t r47A_p8[]  = { 1222, 1423, 1731, 1851, 2138, 3025 };
    inline constexpr int16_t r47B_p32[] = { 3110, 3256, 3440, 3558, 3878, 4023, 5023 };
    inline constexpr int16_t r47B_m16[] = { 3714, 4246, 4481, 4545, 4716, 4838 };
    inline constexpr int16_t r47B_m4[]  = { 6024, 6148, 6212, 7115 };
    inline constexpr int16_t r47C_p8[]  = { 5826, 6435, 6523, 6771, 7028, 7210, 7428 };

    inline constexpr TapGroup g47A[] = { { 1, 8, r47A_p8 }, { -1, 4, r46A_m4 } };
    inline constexpr TapGroup g47B[] = { { 1, 32, r47B_p32 }, { -1, 16, r47B_m16 }, { 1, 8, rB_p8 }, { -1, 4, r47B_m4 } };
    inline constexpr TapGroup g47C[] = { { 1, 8, r47C_p8 }, { -1, 4, rC_m4 } };

    // ---- Program 48 (separate line, offsets mostly 9 shorter) -------------
    inline constexpr int16_t r48A_p8[]  = { 1213, 2129 };
    inline constexpr int16_t r48A_m4[]  = { 2026, 2236, 2853 };
    inline constexpr int16_t r48B_p32[] = { 3101, 3549, 3869, 4014, 5014 };
    inline constexpr int16_t r48B_m16[] = { 3705, 4237, 4472, 4536, 4707, 4829 };
    inline constexpr int16_t r48B_p8[]  = { 5109, 5215, 5401, 5514, 5739, 6839 };
    inline constexpr int16_t r48B_m4[]  = { 6015, 6139, 6203, 7106 };
    inline constexpr int16_t r48C_p8[]  = { 5817, 6426, 6514, 6762, 7019, 7201, 7419 };
    inline constexpr int16_t r48C_m4[]  = { 7716, 7871, 8014, 8427, 8545, 9195, 9493 };
    inline constexpr int16_t r48D_m4[]  = { 8126, 8680, 8865, 8992, 9151, 9429, 9745, 9847, 10026, 10090 };
    inline constexpr int16_t r48D_p2[]  = { 10265, 10408, 10558, 10714, 10795, 11003, 11234 };

    inline constexpr TapGroup g48A[] = { { 1, 8, r48A_p8 }, { -1, 4, r48A_m4 } };
    inline constexpr TapGroup g48B[] = { { 1, 32, r48B_p32 }, { -1, 16, r48B_m16 }, { 1, 8, r48B_p8 }, { -1, 4, r48B_m4 } };
    inline constexpr TapGroup g48C[] = { { 1, 8, r48C_p8 }, { -1, 4, r48C_m4 } };
    inline constexpr TapGroup g48D[] = { { -1, 4, r48D_m4 }, { 1, 2, r48D_p2 } };

    // ---- Program 40 (line 9 words later than 47's; taps mostly 47's + 9) --
    inline constexpr int16_t r40A_m16[] = { 231, 410, 759, 1063 };
    inline constexpr int16_t r40A_p8[]  = { 1231, 1432, 1740, 1860, 2147, 3034 };
    inline constexpr int16_t r40A_m4[]  = { 1553, 2044, 2254, 2441, 2719, 2871 };
    inline constexpr int16_t r40B_p32[] = { 3119, 3265, 3449, 3567, 3887, 4032, 5032 };
    inline constexpr int16_t r40B_m16[] = { 3723, 4255, 4490, 4554, 4725, 4847 };
    inline constexpr int16_t r40B_p8[]  = { 5127, 5233, 5419, 5532, 5757, 6857 };
    inline constexpr int16_t r40B_m4[]  = { 6033, 6157, 6221, 7124 };
    inline constexpr int16_t r40C_p8[]  = { 5835, 6444, 6532, 6780, 7037, 7219, 7437 };
    inline constexpr int16_t r40C_m4[]  = { 7734, 7889, 8032, 8445, 8563, 9213, 9511 };
    inline constexpr int16_t r40D_m4[]  = { 8144, 8698, 8883, 9010, 9169, 9447, 9763, 9865, 10044, 10108 };
    inline constexpr int16_t r40D_p2[]  = { 10283, 10426, 10576, 10732, 10813, 11021, 11252 };

    inline constexpr TapGroup g40A[] = { { -1, 16, r40A_m16 }, { 1, 8, r40A_p8 }, { -1, 4, r40A_m4 } };
    inline constexpr TapGroup g40B[] = { { 1, 32, r40B_p32 }, { -1, 16, r40B_m16 }, { 1, 8, r40B_p8 }, { -1, 4, r40B_m4 } };
    inline constexpr TapGroup g40C[] = { { 1, 8, r40C_p8 }, { -1, 4, r40C_m4 } };
    inline constexpr TapGroup g40D[] = { { -1, 4, r40D_m4 }, { 1, 2, r40D_p2 } };

    inline constexpr std::array<AllpassStage, 3> kRegenRight { { { 2298, 51 }, { 2245, 131 }, { 2112, 213 } } };
    inline constexpr std::array<AllpassStage, 3> kRegenLeft  { { { 1897, 62 }, { 1833, 105 }, { 1726, 189 } } };
} // namespace detail

/** Program 40: Reverse 400 ms. */
inline constexpr ReverseTable kReverse400 {
    ReverseHead::Direct, 16382, 11316, false,
    detail::kRegenRight, detail::kRegenLeft,
    { { { false, 0, 1, 1535, detail::g40A },
        { true,  3, 32, 1532, detail::g40B },
        { true,  3,  8, 1529, detail::g40C },
        { true, -3,  4,   -1, detail::g40D } } }
};

/** Program 46: Reverse 500 ms. */
inline constexpr ReverseTable kReverse500 {
    ReverseHead::PreDelayed, 16373, 11307, true,
    { { { 4298, 51 }, { 4245, 231 }, { 4012, 313 } } },
    { { { 3697, 62 }, { 3633, 165 }, { 3466, 289 } } },
    { { { true, -3, 16, 3175, detail::g46A },
        { true,  3, 32, 3172, detail::g46B },
        { true,  3,  8, 3169, detail::g46C },
        { true, -3,  4,   -1, detail::gD } } }
};

/** Program 47: Reverse Regen. 2 sec. */
inline constexpr ReverseTable kReverseRegen2 {
    ReverseHead::Regen2s, 16373, 11307, false,
    detail::kRegenRight, detail::kRegenLeft,
    { { { false, 0, 1, 1535, detail::g47A },
        { true,  3, 32, 1532, detail::g47B },
        { true,  3,  8, 1529, detail::g47C },
        { true, -3,  4,   -1, detail::gD } } }
};

/** Program 48: Reverse Regen. 8 sec. */
inline constexpr ReverseTable kReverseRegen8 {
    ReverseHead::Regen8s, 16364, 11298, false,
    detail::kRegenRight, detail::kRegenLeft,
    { { { false, 0, 1, 1535, detail::g48A },
        { true,  3, 32, 1532, detail::g48B },
        { true,  3,  8, 1529, detail::g48C },
        { true, -3,  4,   -1, detail::g48D } } }
};

/** Factory regeneration coefficients on the end tap (Decay control; see tickReverse).
    47: node = in/2 + endTap/2, head = -node/2, so -1/4 per repeat.
    48: head = -(endTap * 3/4 + in/2), so -3/4 per repeat. */
inline constexpr int kRegen2Num = kLoopQ / 2;
inline constexpr int kRegen8Num = kLoopQ * 3 / 4;

/** Output chain: (1/2)*s1[n-2] through two all-passes, the third scaled 9/4 plus 9/4 x end tap, inverted. */
template <typename Word>
inline Word reverseOutputChain (const ReverseTable& t, DaspMemory<Word>& mem,
                                const std::array<AllpassStage, 3>& c) noexcept
{
    using A = Arith<Word>;

    Word acc = A::wrap (A::term (mem.read (detail::kS1W, 2), 1, 2) + A::term (mem.read (c[0].w, c[0].len), 1, 2));
    acc = allpassChain<Word> (mem, acc, std::span<const AllpassStage> (c.data(), 2), &c[2]);

    mem.write (c[2].w, A::neg (acc));
    acc = A::wrap (A::term (acc, -9, 8)
                   + A::term (mem.read (c[2].w, c[2].len), 9, 4)
                   + A::term (mem.read (t.lineW, t.endTap), 9, 4));
    return A::neg (acc);
}

/** regenNum / kLoopQ replaces the end-tap coefficient of the regenerating heads (47, 48);
    pass -1 for the factory value. Ignored by the one-shot heads (40, 46). */
template <typename Word>
inline StereoWord<Word> tickReverse (const ReverseTable& t, DaspMemory<Word>& mem, Word input,
                                     int regenNum = -1) noexcept
{
    using A = Arith<Word>;
    StereoWord<Word> out;

    // Instruction slot 0 always writes the input word to memory.
    mem.write (0, input);

    if (t.head == ReverseHead::PreDelayed)
    {
        // 2000-sample pre-delay: the delayed input replaces the input slot.
        mem.write (3166, A::neg (mem.read (0, 0)));
        mem.write (0, A::neg (mem.read (3166, 2000)));
    }

    out.right = reverseOutputChain (t, mem, t.rightChain);
    out.left  = reverseOutputChain (t, mem, t.leftChain);

    // Feed the long line ("head").
    Word head {};
    switch (t.head)
    {
        case ReverseHead::Direct:
            head = A::wrap (A::term (input, 1, 2));
            mem.write (t.lineW, head);
            break;

        case ReverseHead::PreDelayed:
            head = A::wrap (A::term (mem.read (0, 10), 1, 2));
            mem.write (t.lineW, head);
            break;

        case ReverseHead::Regen2s:
        {
            const int k = regenNum >= 0 ? regenNum : kRegen2Num;
            const Word node = A::wrap (A::term (input, 1, 2) + A::term (mem.read (t.lineW, t.endTap), k, kLoopQ));
            mem.write (16383, A::neg (node));
            head = A::wrap (A::term (mem.read (16383, 9), 1, 2));
            mem.write (t.lineW, head);
            break;
        }

        case ReverseHead::Regen8s:
        {
            // Copy of the input through a 1300-sample line; by address analysis this slot
            // is overwritten before it is ever read, but it is kept for fidelity.
            mem.write (1526, A::neg (mem.read (0, 3)));
            mem.write (16380, A::neg (mem.read (1526, 1300)));

            const int k = regenNum >= 0 ? regenNum : kRegen8Num;
            const Word node = A::wrap (A::term (mem.read (t.lineW, t.endTap), k, kLoopQ) + A::term (mem.read (0, 0), 1, 2));
            head = A::neg (node);
            mem.write (t.lineW, head);
            break;
        }
    }

    // Four accumulating tap stages.
    Word acc = head;
    for (const auto& st : t.stages)
    {
        typename A::Acc sum = st.hasCarry ? A::term (acc, st.carryNum, st.carryDen) : typename A::Acc {};

        for (const auto& g : st.groups)
            for (const auto off : g.offsets)
                sum += A::term (mem.read (t.lineW, off), g.num, g.den);

        if (st.leakW >= 0)
            sum += A::term (mem.read (st.leakW, 1), 1, 2);

        acc = A::wrap (sum);

        if (st.leakW >= 0)
            mem.write (st.leakW, acc);
    }

    mem.write (detail::kS1W, t.storeS1Negated ? A::neg (acc) : acc);
    return out;
}

} // namespace bv
