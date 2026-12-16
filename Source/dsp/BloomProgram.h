// Bloom Verb. Copyright (C) 2026 Blush Audio.
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
// Bloom topology, Midiverb II programs 45 (Bloom 1) and 49 (Bloom 2).
// See docs/Midiverb-II-Programs-45-49.md section 3.

#include "DaspCore.h"

namespace bv
{

struct BloomTable
{
    int inputPreDelay;   // read offset of the input line (1 = 45, 2000 = 49)
    int inputLpW;        // one-pole input low-pass node
    int feedbackLpW;     // one-pole feedback low-pass node
    int outRightW;       // right output latch line
    int outLeftW;        // left output latch line
    int loopW;           // loop node r[n]
    std::array<AllpassStage, 15> loop;
    std::array<AllpassStage, 3>  rightChain;
    std::array<AllpassStage, 3>  leftChain;
};

namespace detail
{
    constexpr BloomTable makeBloom (int shift, int preDelay, int lpW, int fbW, int outR, int outL,
                                    std::array<AllpassStage, 3> rc, std::array<AllpassStage, 3> lc)
    {
        constexpr int lens[15]    = { 13, 83, 116, 239, 339, 481, 555, 823, 999, 1100, 1347, 1563, 1841, 2001, 2083 };
        constexpr int writes45[15] = { 16381, 16366, 16281, 16163, 15922, 15581, 15098, 14541,
                                       13716, 12715, 11613, 10264, 8699, 6856, 4853 };
        BloomTable t {};
        t.inputPreDelay = preDelay;
        t.inputLpW = lpW;
        t.feedbackLpW = fbW;
        t.outRightW = outR;
        t.outLeftW = outL;
        t.loopW = 11;
        for (int i = 0; i < 15; ++i)
            t.loop[static_cast<size_t> (i)] = { writes45[i] - shift, lens[i] };
        t.rightChain = rc;
        t.leftChain = lc;
        return t;
    }
} // namespace detail

/** Program 45: Bloom 1, 8 sec. */
inline constexpr BloomTable kBloom1 = detail::makeBloom (0, 1, 2193, 2184, 2190, 2187,
                                                         { { { 2666, 147 }, { 2768, 43 }, { 2723, 55 } } },
                                                         { { { 2444, 249 }, { 2494, 48 }, { 2517, 21 } } });

/** Program 49: Bloom 2, 7 sec (same delays, 2000-sample input pre-delay, layout moved by 1999 words). */
inline constexpr BloomTable kBloom2 = detail::makeBloom (1999, 2000, 194, 185, 191, 188,
                                                         { { { 667, 147 }, { 769, 43 }, { 724, 55 } } },
                                                         { { { 445, 249 }, { 495, 48 }, { 518, 21 } } });

/** Factory feedback coefficient (-1/4 of r[n-1] into the feedback low-pass): a low-frequency
    loop gain of 3 * 1/4 = 0.75 per pass. */
inline constexpr int kBloomFeedbackNum = -kLoopQ / 4;

/** Factory pole of the feedback low-pass (s2 = s2/2 + ...): the Damping control. */
inline constexpr int kBloomLowPassNum = kLoopQ / 2;

/** fbNum / kLoopQ scales r[n-1] into the feedback low-pass (Decay control), and lpNum / kLoopQ is
    that low-pass's pole (Damping control); the defaults are the factory values. */
template <typename Word>
inline StereoWord<Word> tickBloom (const BloomTable& t, DaspMemory<Word>& mem, Word input,
                                   int fbNum = kBloomFeedbackNum, int lpNum = kBloomLowPassNum) noexcept
{
    using A = Arith<Word>;
    StereoWord<Word> out;

    mem.write (0, input);

    // Outputs are latched from lines written during the previous sample.
    out.right = A::neg (mem.read (t.outRightW, 1));
    out.left  = A::neg (mem.read (t.outLeftW, 1));

    // Input one-pole low-pass: s5 = s5/2 + x[n-P]/2
    Word acc = A::wrap (A::term (mem.read (t.inputLpW, 1), 1, 2) + A::term (mem.read (0, t.inputPreDelay), 1, 2));
    mem.write (t.inputLpW, acc);

    // Feedback one-pole: s2 = s2/2 - r[n-1]/4 (factory)
    acc = A::wrap (A::term (mem.read (t.loopW, 1), fbNum, kLoopQ) + A::term (mem.read (t.feedbackLpW, 1), lpNum, kLoopQ));
    mem.write (t.feedbackLpW, acc);

    // Chain input: 1.5*s2 + s5[n-1] (+ first stage's half term)
    acc = A::wrap (A::term (acc, 3, 2) + mem.read (t.inputLpW, 1)
                   + A::term (mem.read (t.loop[0].w, t.loop[0].len), 1, 2));

    acc = allpassChain<Word> (mem, acc, t.loop);
    mem.write (t.loopW, A::neg (acc));

    // Stereo decorrelators fed from the loop node (zero-delay read of r[n]).
    acc = A::wrap (mem.read (t.loopW, 0) + A::term (mem.read (t.rightChain[0].w, t.rightChain[0].len), 1, 2));
    acc = allpassChain<Word> (mem, acc, t.rightChain);
    mem.write (t.outRightW, A::neg (acc));

    acc = A::wrap (mem.read (t.loopW, 0) + A::term (mem.read (t.leftChain[0].w, t.leftChain[0].len), 1, 2));
    acc = allpassChain<Word> (mem, acc, t.leftChain);
    mem.write (t.outLeftW, A::neg (acc));

    return out;
}

} // namespace bv
