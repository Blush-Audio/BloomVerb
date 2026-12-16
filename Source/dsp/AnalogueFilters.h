// Bloom Verb. Copyright (C) 2026 Blush Audio.
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
// Models of the Midiverb II's analogue input (anti-alias) and output (reconstruction) filters.
// Derivation and component values: docs/Midiverb-II-Hardware-IO.md, sections 3, 4 and 7.
//
// Each circuit is realised as a causal FIR made by sampling its exact complex response
// (magnitude and phase) and inverse-transforming it, so it keeps the circuit's own small group
// delay and adds no reported latency. Two realisations:
//
//  * "Grit" stages (the plugin's Hardware engine): run at 4x the core rate (125 kHz). The input
//    circuit is applied there and every 4th sample kept, so content the real filter lets through
//    above 15.6 kHz aliases exactly as on the unit. On the way out, each core sample is held for
//    4 sub-samples (the DAC's staircase) and shaped by the output circuit, so the images above
//    15.6 kHz come through as they do on the unit.
//  * Core-rate FIRs (inputFir / outputFir): the same circuits applied in-band only, at 31.25 kHz,
//    with no aliasing or images. Cheaper; intended for the pedal.
// Accuracy against the analogue responses is checked in CoreTests.

#include "DaspCore.h"

#include <array>
#include <cmath>
#include <complex>

namespace bv::analogue
{

using cplx = std::complex<double>;

/** Unity-gain Sallen-Key low-pass: R1 from the source, R2 to the + input,
    Cf from the R1/R2 junction to the output, Cg from the + input to ground. */
inline cplx sallenKey (cplx s, double r1, double r2, double cf, double cg)
{
    return 1.0 / (s * s * (r1 * r2 * cf * cg) + s * ((r1 + r2) * cg) + 1.0);
}

/** Second-order low-pass from f0 and Q. */
inline cplx lowPass2 (cplx s, double f0, double q)
{
    const double w = 2.0 * kPi * f0;
    return (w * w) / (s * s + s * (w / q) + w * w);
}

/** Input path (page 0008): stage 1 -> SK 10k/10k/4700p/330p -> SK 1.5k/1.5k/0.1u/470p.
    Stage 1 as drawn (30k/30k, 0.047 uF, 1000 pF, 470R + 0.022 uF) gives about -25 dB across
    the audio band, so the drawing must be wrong there. The two readable stages match a 6-pole,
    ~0.75 dB Chebyshev (the top stage's Q 7.29 is exact), which needs a low-Q pair from
    stage 1. The best fit to the drawn stages is 5.3 kHz, Q 0.83: within +/-1.3 dB to 14.5 kHz. */
inline constexpr double kInputStage1Hz = 5300.0;
inline constexpr double kInputStage1Q = 0.83;

inline cplx inputResponse (double hz)
{
    const cplx s { 0.0, 2.0 * kPi * hz };
    return lowPass2 (s, kInputStage1Hz, kInputStage1Q)
         * sallenKey (s, 10e3, 10e3, 4700e-12, 330e-12)
         * sallenKey (s, 1.5e3, 1.5e3, 0.1e-6, 470e-12);
}

/** Output path (page 0008), per channel:
      DAC sample-and-hold -> 470R / 0.047 uF -> SK 6.8k/6.8k/6800p/330p -> SK 2.4k/3.3k/6800p/C?
    The RC is loaded by the first Sallen-Key, so together they form one 3rd-order section
    (real pole 7.26 kHz, pair 15.56 kHz, Q 2.12). The second Sallen-Key's ground capacitor is
    unlabelled; 1000 pF gives the flattest overall response (section 3 of the docs).
    The hold's sinc droop is included as magnitude only: its half-sample delay can't be made
    by a short causal FIR, and a constant 16 us shift doesn't matter. */
inline cplx outputResponse (double hz, bool includeHold = true)
{
    const cplx s { 0.0, 2.0 * kPi * hz };

    constexpr double r0 = 470.0, c0 = 0.047e-6;                       // RC
    constexpr double r1 = 6.8e3, r2 = 6.8e3, cf = 6800e-12, cg = 330e-12; // first Sallen-Key
    const double a1 = r0 * c0 + (r0 + r1 + r2) * cg;
    const double a2 = r0 * c0 * (r1 + r2) * cg + (r0 + r1) * r2 * cf * cg;
    const double a3 = r0 * r1 * r2 * c0 * cf * cg;
    const cplx rcSk = 1.0 / (1.0 + s * (a1 + s * (a2 + s * a3)));

    const double x = kPi * hz / kCoreSampleRate;
    const double hold = (hz == 0.0 || ! includeHold) ? 1.0 : std::sin (x) / x;

    return rcSk * sallenKey (s, 2.4e3, 3.3e3, 6800e-12, 1000e-12) * hold;
}

/** Causal N-tap FIR at `rate` whose response follows `response` up to rate/2:
    sample it on an M-point grid (Nyquist bin made real), inverse DFT, keep the first
    N taps with a half-Hann taper over the last quarter, normalise DC gain to 1. */
template <int N, int M, typename Response>
std::array<float, N> designFir (Response&& response, double rate)
{
    std::array<cplx, M / 2 + 1> bins {};
    for (int k = 0; k <= M / 2; ++k)
        bins[(size_t) k] = response (k * rate / M);
    bins[M / 2] = bins[M / 2].real();

    std::array<double, N> h {};
    for (int n = 0; n < N; ++n)
    {
        double acc = bins[0].real() + bins[M / 2].real() * ((n & 1) ? -1.0 : 1.0);
        for (int k = 1; k < M / 2; ++k)
            acc += 2.0 * (bins[(size_t) k] * std::polar (1.0, 2.0 * kPi * k * n / M)).real();
        h[(size_t) n] = acc / M;
    }

    constexpr int taper = N / 4;
    for (int i = 0; i < taper; ++i)
        h[(size_t) (N - taper + i)] *= 0.5 * (1.0 + std::cos (kPi * (i + 1) / (taper + 1)));

    double sum = 0.0;
    for (double v : h) sum += v;

    std::array<float, N> out {};
    for (int n = 0; n < N; ++n)
        out[(size_t) n] = static_cast<float> (h[(size_t) n] / sum);
    return out;
}

//==============================================================================
// Core-rate realisation (in-band only; for the pedal)

inline constexpr int kFirTaps = 48;
using FirCoeffs = std::array<float, kFirTaps>;

/** Coefficients are computed once, on first use (call from prepare, not the audio thread). */
inline const FirCoeffs& inputFir()
{
    static const FirCoeffs c = designFir<kFirTaps, 512> ([] (double hz) { return inputResponse (hz); }, kCoreSampleRate);
    return c;
}

inline const FirCoeffs& outputFir()
{
    static const FirCoeffs c = designFir<kFirTaps, 512> ([] (double hz) { return outputResponse (hz); }, kCoreSampleRate);
    return c;
}

/** Direct-form FIR with a doubled ring buffer (no wrap in the inner loop). */
class CoreFir
{
public:
    void setCoefficients (const FirCoeffs& c) noexcept { coeffs = &c; }

    void reset() noexcept
    {
        buffer.fill (0.0f);
        pos = 0;
    }

    float process (float x) noexcept
    {
        pos = (pos == 0 ? kFirTaps : pos) - 1;
        buffer[(size_t) pos] = x;
        buffer[(size_t) (pos + kFirTaps)] = x;

        const float* b = buffer.data() + pos;   // b[n] = x[t - n]
        float acc = 0.0f;
        for (int n = 0; n < kFirTaps; ++n)
            acc += (*coeffs)[(size_t) n] * b[n];
        return acc;
    }

private:
    const FirCoeffs* coeffs = nullptr;
    std::array<float, 2 * kFirTaps> buffer {};
    int pos = 0;
};

//==============================================================================
// Grit realisation (Hardware engine): converters modelled at 4x the core rate

inline constexpr int kOversample = 4;
inline constexpr double kGritRate = kOversample * kCoreSampleRate;   // 125 kHz
inline constexpr int kGritTaps = 192;                                // 1.5 ms at 125 kHz
using GritCoeffs = std::array<float, kGritTaps>;

/** Input circuit at 125 kHz (its full response, so out-of-band content is shaped correctly before it aliases). */
inline const GritCoeffs& gritInputFir()
{
    static const GritCoeffs c = designFir<kGritTaps, 2048> ([] (double hz) { return inputResponse (hz); }, kGritRate);
    return c;
}

/** Output circuit at 125 kHz, without the hold: the hold is applied explicitly by GritOutput. */
inline const GritCoeffs& gritOutputFir()
{
    static const GritCoeffs c = designFir<kGritTaps, 2048> ([] (double hz) { return outputResponse (hz, false); }, kGritRate);
    return c;
}

/** Input circuit + sampling: push 125 kHz samples; every kOversample-th push yields a core sample.
    No anti-alias filtering beyond the circuit itself, so the unit's aliasing is reproduced. */
class GritInput
{
public:
    void prepare() noexcept { h = &gritInputFir(); reset(); }

    void reset() noexcept
    {
        buffer.fill (0.0f);
        pos = 0;
        phase = 0;
    }

    /** Returns true (and sets coreOut) when this sample is a sampling instant. */
    bool push (float x, float& coreOut) noexcept
    {
        pos = (pos == 0 ? kGritTaps : pos) - 1;
        buffer[(size_t) pos] = x;
        buffer[(size_t) (pos + kGritTaps)] = x;

        const bool sample = phase == 0;
        phase = (phase + 1) % kOversample;
        if (! sample)
            return false;

        const float* b = buffer.data() + pos;
        float acc = 0.0f;
        for (int n = 0; n < kGritTaps; ++n)
            acc += (*h)[(size_t) n] * b[n];
        coreOut = acc;
        return true;
    }

private:
    const GritCoeffs* h = nullptr;
    std::array<float, 2 * kGritTaps> buffer {};
    int pos = 0, phase = 0;
};

/** DAC hold + output circuit: each core sample becomes kOversample samples at 125 kHz.
    The hold (a box of kOversample samples) is folded into the FIR, which is then run polyphase. */
class GritOutput
{
public:
    static constexpr int kPhaseTaps = (kGritTaps + kOversample - 1 + kOversample - 1) / kOversample;

    void prepare() noexcept
    {
        static const Polyphase table = makePolyphase();
        poly = &table;
        reset();
    }

    void reset() noexcept
    {
        buffer.fill (0.0f);
        pos = 0;
    }

    void push (float x, float (&out)[kOversample]) noexcept
    {
        pos = (pos == 0 ? kPhaseTaps : pos) - 1;
        buffer[(size_t) pos] = x;
        buffer[(size_t) (pos + kPhaseTaps)] = x;

        const float* b = buffer.data() + pos;   // b[j] = core sample n - j
        for (int p = 0; p < kOversample; ++p)
        {
            const auto& g = (*poly)[(size_t) p];
            float acc = 0.0f;
            for (int j = 0; j < kPhaseTaps; ++j)
                acc += g[(size_t) j] * b[j];
            out[p] = acc;
        }
    }

private:
    using Polyphase = std::array<std::array<float, kPhaseTaps>, kOversample>;

    static Polyphase makePolyphase()
    {
        // g = h convolved with a box of kOversample ones (the hold); phase p takes g[kOversample * j + p].
        const auto& h = gritOutputFir();
        Polyphase t {};
        for (int k = 0; k < kPhaseTaps * kOversample; ++k)
        {
            double g = 0.0;
            for (int i = 0; i < kOversample; ++i)
                if (k - i >= 0 && k - i < kGritTaps)
                    g += h[(size_t) (k - i)];
            t[(size_t) (k % kOversample)][(size_t) (k / kOversample)] = static_cast<float> (g);
        }
        return t;
    }

    const Polyphase* poly = nullptr;
    std::array<float, 2 * kPhaseTaps> buffer {};
    int pos = 0;
};

} // namespace bv::analogue
