// Bloom Verb. Copyright (C) 2026 Blush Audio.
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
// Streaming arbitrary-ratio resampler (Kaiser-windowed sinc). It bridges the host rate and the
// core rate (Hi-Fi) or the 125 kHz converter rate (Hardware), in both directions.

#include "Maths.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace bv
{

/** Shared windowed-sinc kernel, tabulated in units of zero crossings. */
class SincKernel
{
public:
    static constexpr int kZeroCrossings = 12;
    static constexpr int kTableRes = 512;   // points per zero crossing

    SincKernel()
    {
        constexpr double beta = 9.0;
        const int n = kZeroCrossings * kTableRes;
        table.resize (static_cast<size_t> (n + 2));
        const double i0b = besselI0 (beta);
        for (int i = 0; i <= n + 1; ++i)
        {
            const double u = static_cast<double> (i) / kTableRes;
            const double x = u / kZeroCrossings;
            const double w = x < 1.0 ? besselI0 (beta * std::sqrt (1.0 - x * x)) / i0b : 0.0;
            const double s = u == 0.0 ? 1.0 : std::sin (kPi * u) / (kPi * u);
            table[static_cast<size_t> (i)] = static_cast<float> (s * w);
        }
    }

    /** u = |distance| in zero crossings, must be < kZeroCrossings. */
    float operator() (float u) const noexcept
    {
        const float pos = u * kTableRes;
        const int i = static_cast<int> (pos);
        const float f = pos - static_cast<float> (i);
        const float a = table[static_cast<size_t> (i)];
        return a + f * (table[static_cast<size_t> (i) + 1] - a);
    }

    static const SincKernel& get() { static const SincKernel k; return k; }

private:
    static double besselI0 (double x)
    {
        double sum = 1.0, term = 1.0;
        for (int k = 1; k < 50; ++k)
        {
            term *= (x / (2.0 * k)) * (x / (2.0 * k));
            sum += term;
            if (term < 1e-12 * sum) break;
        }
        return sum;
    }

    std::vector<float> table;
};

/** Push input samples one at a time; collect zero or more outputs per push.
    Output k is centred exactly on input time k * (inRate / outRate), so the
    resampler adds no delay of its own, it only produces each output once
    enough future input (half the kernel width) has arrived. */
class SincResampler
{
public:
    void prepare (double inRate, double outRate, double minCutoffHz)
    {
        inputRate = inRate;
        step = inRate / outRate;
        maxNyquist = 0.49 * std::min (inRate, outRate);

        // History must hold the widest kernel (lowest cutoff).
        const double fcMin = std::min (minCutoffHz, maxNyquist);
        const double maxHalfWidth = SincKernel::kZeroCrossings * inRate / (2.0 * fcMin);
        int size = 16;
        while (size < static_cast<int> (2.0 * maxHalfWidth) + 8) size <<= 1;
        history.assign (static_cast<size_t> (size), 0.0f);
        mask = size - 1;

        setCutoff (minCutoffHz);
        reset();
    }

    void reset() noexcept
    {
        std::fill (history.begin(), history.end(), 0.0f);
        numIn = 0;
        outIndex = 0;
    }

    void setCutoff (double hz) noexcept
    {
        const double fc = std::min (hz, maxNyquist);
        twoFc = static_cast<float> (2.0 * fc / inputRate);   // 2 * normalised cutoff
        halfWidth = SincKernel::kZeroCrossings / static_cast<double> (twoFc);
    }

    /** Pushes one input sample; writes any ready outputs to out[] and returns how many. */
    int push (float x, float* out, int maxOut) noexcept
    {
        history[static_cast<size_t> (numIn & mask)] = x;
        ++numIn;

        const auto& K = SincKernel::get();
        int produced = 0;
        while (produced < maxOut)
        {
            const double t = static_cast<double> (outIndex) * step;
            if (t + halfWidth > static_cast<double> (numIn - 1))
                break;

            const int64_t k0 = static_cast<int64_t> (std::ceil (t - halfWidth));
            const int64_t k1 = static_cast<int64_t> (std::floor (t + halfWidth));
            float acc = 0.0f;
            for (int64_t k = std::max<int64_t> (k0, 0); k <= k1; ++k)
            {
                const float u = std::abs (static_cast<float> (t - static_cast<double> (k))) * twoFc;
                if (u < SincKernel::kZeroCrossings)
                    acc += history[static_cast<size_t> (k & mask)] * K (u);
            }
            out[produced++] = acc * twoFc;
            ++outIndex;
        }
        return produced;
    }

private:
    std::vector<float> history;
    int64_t mask = 0;
    int64_t numIn = 0;
    int64_t outIndex = 0;
    double inputRate = 48000.0, step = 1.0, halfWidth = 1.0, maxNyquist = 20000.0;
    float twoFc = 0.5f;
};

} // namespace bv
