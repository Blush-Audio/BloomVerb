// Bloom Verb. Copyright (C) 2026 Blush Audio.
// SPDX-License-Identifier: GPL-3.0-or-later

// Headless checks for the Bloom Verb DSP (no JUCE). Exit code = number of failed checks.
#include "dsp/RateBridge.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>

using namespace bv;

static int failures = 0;
static void check (bool ok, const char* what)
{
    std::printf ("[%s] %s\n", ok ? " OK " : "FAIL", what);
    failures += ok ? 0 : 1;
}

static double db (double e) { return 10.0 * std::log10 (std::max (e, 1e-30)); }
static double dbOf (analogue::cplx v) { return 20.0 * std::log10 (std::abs (v)); }

/** Repeatable pseudo-random numbers (the same on every compiler). */
struct Lcg
{
    uint32_t state;
    uint32_t next() noexcept { return state = state * 1664525u + 1013904223u; }
};

/** A 150 Hz tone at -10 dBFS: smooth, so any discontinuity stands out. */
static float tone150 (int i, double fs) { return 0.3f * (float) std::sin (2.0 * kPi * 150.0 * i / fs); }

static const char* engineName (Engine e) { return e == Engine::Hardware ? "Hardware" : "Hi-Fi"; }

/** A prepared bridge, on the heap: a RateBridge is ~0.5 MB, and Windows' default stack is 1 MB. */
static std::unique_ptr<RateBridge> makeBridge (double fs, Engine e, Program p)
{
    auto b = std::make_unique<RateBridge>();
    b->prepare (fs);
    b->setEngine (e);
    b->setProgram (p, false);
    return b;
}

/** Largest second difference y[n] - 2y[n-1] + y[n-2] seen: barely moves for a smooth signal (even
    one bending in pitch), but jumps at a click. */
struct ClickMeter
{
    float y1 = 0.0f, y2 = 0.0f;
    double peak = 0.0;
    void push (float y, bool measure = true)
    {
        if (measure) peak = std::max (peak, (double) std::abs (y - 2.0f * y1 + y2));
        y2 = y1;
        y1 = y;
    }
};

/** Windowed energy envelope of the core's impulse response (L^2 + R^2), in dB.
    The window defaults to 50 ms at the core rate; timing checks below are written in
    samples so they hold whatever kCoreSampleRate is. */
template <typename Word>
static std::vector<double> impulseEnvelope (Program p, double seconds, Word impulse, int winSamples = 0)
{
    MidiverbCore<Word> core;
    core.reset();
    core.setProgram (p);
    const int n = (int) (seconds * kCoreSampleRate);
    const int win = winSamples > 0 ? winSamples : (int) (0.05 * kCoreSampleRate);
    std::vector<double> env;
    double acc = 0;
    for (int i = 0; i < n; ++i)
    {
        const auto o = core.tick (i == 0 ? impulse : Word {});
        const double l = (double) o.left, r = (double) o.right;
        acc += l * l + r * r;
        if ((i + 1) % win == 0) { env.push_back (db (acc / win)); acc = 0; }
    }
    return env;
}

static int argmax (const std::vector<double>& v)
{
    int k = 0;
    for (int i = 1; i < (int) v.size(); ++i) if (v[(size_t) i] > v[(size_t) k]) k = i;
    return k;
}

static void testEnvelopes()
{
    std::printf ("\n-- Impulse-response envelopes (float engine, 50 ms windows) --\n");
    for (int p = 0; p < (int) Program::count; ++p)
    {
        const auto env = impulseEnvelope<float> ((Program) p, 6.0, 4096.0f);
        const int pk = argmax (env);
        std::printf ("  %-22s peak at %4d ms (%.1f dB)\n", kProgramNames[p], pk * 50, env[(size_t) pk]);
    }

    const int win50 = (int) (0.05 * kCoreSampleRate);
    auto b1 = impulseEnvelope<float> (Program::Bloom1_45, 4.0, 4096.0f);
    const int b1PeakSample = argmax (b1) * win50 + win50 / 2;
    check (b1PeakSample >= 9000 && b1PeakSample <= 15500, "Bloom 1 swells to a peak 9 000-15 500 samples in");
    check (b1[1] < b1[(size_t) argmax (b1)] - 20.0, "Bloom 1 onset is >20 dB below its peak (the bloom)");

    auto b2 = impulseEnvelope<float> (Program::Bloom2_49, 4.0, 4096.0f);
    check (argmax (b2) > argmax (b1) || (argmax (b2) == argmax (b1) && b2[2] < b1[2]), "Bloom 2 is pre-delayed relative to Bloom 1");

    auto r46 = impulseEnvelope<float> (Program::Reverse500_46, 1.5, 4096.0f);
    const int pk46 = argmax (r46);
    // 2000-sample pre-delay + 10 + end tap 11307 = 13317 samples.
    check (std::abs (pk46 - 13317 / win50) <= 1, "Reverse 500 ms peaks at its end tap (13 317 samples)");
    check (r46[(size_t) pk46 + 10] < r46[(size_t) pk46] - 80.0, "Reverse 500 ms is gated (>80 dB down 0.5 s after the peak)");

    // Programs 40-44: one-shot reverses that swell up to an end-of-line tap, then stop.
    struct OneShot { Program p; int endTap; const char* peakMsg; const char* gateMsg; };
    const OneShot oneShots[] = {
        { Program::Reverse400_40, 11316, "Reverse 400 ms peaks at its end tap", "Reverse 400 ms is gated" },
        { Program::Reverse450_41, 14000, "Reverse 450 ms peaks at its end tap", "Reverse 450 ms is gated" },
        { Program::Reverse250_42, 11718, "Reverse 250 ms peaks at its end tap", "Reverse 250 ms is gated" },
        { Program::Reverse200_43,  9375, "Reverse 200 ms peaks at its end tap", "Reverse 200 ms is gated" },
        { Program::Reverse150_44,  7031, "Reverse 150 ms peaks at its end tap", "Reverse 150 ms is gated" },
    };
    for (const auto& o : oneShots)
    {
        auto env = impulseEnvelope<float> (o.p, 1.5, 4096.0f);
        const int pk = argmax (env);
        const int expected = (int) (o.endTap / kCoreSampleRate / 0.05);
        check (std::abs (pk - expected) <= 1, o.peakMsg);
        check (env[(size_t) pk + 10] < env[(size_t) pk] - 80.0, o.gateMsg);
    }

    // Energy per regeneration period (the long line's loop length), repeats 1 -> 2.
    auto r47 = impulseEnvelope<float> (Program::ReverseRegen2_47, 5.0, 4096.0f, 11316);
    auto r48 = impulseEnvelope<float> (Program::ReverseRegen8_48, 5.0, 4096.0f, 11298);
    const double drop47 = r47[1] - r47[2], drop48 = r48[1] - r48[2];
    std::printf ("  regen drop per repeat: 47 = %.1f dB, 48 = %.1f dB\n", drop47, drop48);
    check (drop47 > 9.0 && drop47 < 16.0, "Reverse Regen 2 s loses ~12 dB per repeat (gain -1/4)");
    check (drop48 > 1.0 && drop48 < 5.0, "Reverse Regen 8 s loses ~2.5 dB per repeat (gain -3/4)");

    // Hardware engine with a 13-bit-scale impulse should follow the same envelope.
    auto h1 = impulseEnvelope<int16_t> (Program::Bloom1_45, 4.0, (int16_t) 4095);
    check (std::abs (argmax (h1) - argmax (b1)) <= 1, "Hardware and Hi-Fi Bloom 1 peak at the same time");
}

static double sineError (double hostRate, double freq, double cutoff, double& gainOut)
{
    // Down to core rate and back up (no core), measuring the steady-state round trip.
    SincResampler down, up;
    down.prepare (hostRate, kCoreSampleRate, cutoff);
    up.prepare (kCoreSampleRate, hostRate, cutoff);
    down.setCutoff (cutoff);
    up.setCutoff (cutoff);

    std::vector<float> in, out;
    const int n = (int) hostRate * 2;
    for (int i = 0; i < n; ++i)
    {
        const float x = (float) std::sin (2.0 * kPi * freq * i / hostRate);
        in.push_back (x);
        float c[16];
        const int nc = down.push (x, c, 16);
        for (int k = 0; k < nc; ++k)
        {
            float h[16];
            const int nh = up.push (c[k], h, 16);
            for (int j = 0; j < nh; ++j) out.push_back (h[j]);
        }
    }
    // Outputs are time-aligned with inputs (zero-phase kernels), so compare index for index.
    double e = 0, s = 0, o = 0;
    const size_t start = (size_t) hostRate / 2, end = std::min (out.size(), in.size()) - 1;
    for (size_t i = start; i < end; ++i)
    {
        const double d = out[i] - in[i];
        e += d * d; s += in[i] * in[i]; o += out[i] * out[i];
    }
    gainOut = db (o / s);
    return db (e / s);
}

static void testResampler()
{
    std::printf ("\n-- Resampler round trip (host -> 31 250 Hz -> host) --\n");
    for (double fs : { 44100.0, 48000.0, 96000.0 })
    {
        double g;
        const double err = sineError (fs, 1000.0, 10000.0, g);
        std::printf ("  fs=%6.0f  1 kHz error %.1f dB\n", fs, err);
        check (err < -60.0, "1 kHz passes the round trip with error below -60 dB");

        sineError (fs, 15000.0, 10000.0, g);
        std::printf ("  fs=%6.0f  15 kHz round-trip gain %.1f dB\n", fs, g);
        check (g < -60.0, "15 kHz is rejected by more than 60 dB");
    }
}

static void testBridgeLatency()
{
    std::printf ("\n-- Bridge latency / FIFO --\n");
    for (double fs : { 22050.0, 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        auto bridge = makeBridge (fs, Engine::Hardware, Program::Bloom1_45);
        auto& b = *bridge;
        int64_t minQ = 1 << 30;
        for (Engine e : { Engine::Hardware, Engine::HiFi })
        {
            b.setEngine (e);
            b.reset();
            for (int i = 0; i < (int) fs * 3; ++i)
            {
                float l, r;
                b.process ((i % 1000) == 0 ? 0.5f : 0.0f, l, r);
                minQ = std::min (minQ, b.queued());
            }
        }
        std::printf ("  fs=%6.0f latency=%d samples (%.2f ms), min queued=%lld\n",
                     fs, b.getLatencySamples(), 1000.0 * b.getLatencySamples() / fs, (long long) minQ);
        check (minQ >= 0, "FIFO never underruns (both engines)");
    }
}

/** Amplitude of the component at `hz` in x (sampled at `rate`), skipping the first `skip` samples. */
static double toneDb (const std::vector<float>& x, double rate, double hz, size_t skip)
{
    analogue::cplx acc = 0.0;
    for (size_t n = skip; n < x.size(); ++n)
        acc += (double) x[n] * std::polar (1.0, -2.0 * kPi * hz * (double) n / rate);
    return 20.0 * std::log10 (2.0 * std::abs (acc) / (double) (x.size() - skip));
}

static void testGrit()
{
    std::printf ("\n-- Hardware converters at 125 kHz (aliasing and images) --\n");
    using namespace analogue;

    // Input: a 17 kHz tone at 125 kHz must alias to 31 250 - 17 000 = 14 250 Hz at the core,
    // at the level the input circuit gives 17 kHz (about -8.6 dB). 1 kHz must pass at the circuit's level.
    for (double f : { 1000.0, 17000.0, 20000.0 })
    {
        GritInput in;
        in.prepare();
        std::vector<float> core;
        for (int n = 0; n < (int) kGritRate; ++n)
        {
            float y;
            if (in.push ((float) std::sin (2.0 * kPi * f * n / kGritRate), y))
                core.push_back (y);
        }
        const double seen = f < 15625.0 ? f : kCoreSampleRate - f;
        const double got = toneDb (core, kCoreSampleRate, seen, 1000);
        const double want = dbOf (inputResponse (f));
        std::printf ("  input %5.0f Hz -> %5.0f Hz at the core: %.2f dB (circuit %.2f dB)\n", f, seen, got, want);
        check (std::abs (got - want) < 0.3, "Input sampling passes/aliases at the circuit's level");
    }

    // Output: a 10 kHz core tone gives the tone plus an image at 21 250 Hz, each at hold x circuit.
    {
        GritOutput out;
        out.prepare();
        std::vector<float> y;
        for (int n = 0; n < (int) kCoreSampleRate; ++n)
        {
            float held[kOversample];
            out.push ((float) std::sin (2.0 * kPi * 10000.0 * n / kCoreSampleRate), held);
            for (float v : held) y.push_back (v);
        }
        for (double f : { 10000.0, 21250.0 })
        {
            // Hold of kOversample samples at 125 kHz (a Dirichlet kernel, which tracks sinc(f/31 250) in band).
            const double w = kPi * f / kGritRate;
            const double hold = std::sin (kOversample * w) / (kOversample * std::sin (w));
            const double want = 20.0 * std::log10 (std::abs (hold)) + dbOf (outputResponse (f, false));
            const double got = toneDb (y, kGritRate, f, 4000);
            std::printf ("  output 10 kHz tone: component at %5.0f Hz %.2f dB (expected %.2f dB)\n", f, got, want);
            check (std::abs (got - want) < 0.3, "Output hold + circuit gives the tone and its image at the expected levels");
        }
    }

    // The 125 kHz FIRs against the circuits, up to 40 kHz.
    double inErr = 0.0, outErr = 0.0;
    auto firAt = [] (const GritCoeffs& h, double hz)
    {
        cplx acc = 0.0;
        for (int n = 0; n < kGritTaps; ++n)
            acc += (double) h[(size_t) n] * std::polar (1.0, -2.0 * kPi * hz * n / kGritRate);
        return 20.0 * std::log10 (std::abs (acc));
    };
    for (double f = 50.0; f <= 40000.0; f += 50.0)
    {
        if (dbOf (inputResponse (f)) > -60.0)
            inErr = std::max (inErr, std::abs (firAt (gritInputFir(), f) - dbOf (inputResponse (f))));
        if (dbOf (outputResponse (f, false)) > -60.0)
            outErr = std::max (outErr, std::abs (firAt (gritOutputFir(), f) - dbOf (outputResponse (f, false))));
    }
    std::printf ("  125 kHz FIR error (where the circuit is above -60 dB): input %.3f dB, output %.3f dB\n", inErr, outErr);
    check (inErr < 0.2 && outErr < 0.2, "125 kHz FIRs are within 0.2 dB of the circuits");
}

/** Independent nodal solve of the output RC + first Sallen-Key (unity buffer), by Cramer's rule,
    to cross-check the closed-form cubic in AnalogueFilters.h. */
static analogue::cplx outputLadderNodal (double hz)
{
    using analogue::cplx;
    const cplx s { 0.0, 2.0 * kPi * hz };
    const double r0 = 470.0, c0 = 0.047e-6, r1 = 6.8e3, r2 = 6.8e3;
    const double cf = 6800e-12, cg = 330e-12;
    // Unknowns n1 (RC node), n2 (SK junction), v (output = + input). Source = 1 V.
    const cplx a[3][3] = { { 1.0 / r0 + s * c0 + 1.0 / r1, -1.0 / r1, 0.0 },
                           { -1.0 / r1, 1.0 / r1 + 1.0 / r2 + s * cf, -(1.0 / r2 + s * cf) },
                           { 0.0, -1.0 / r2, 1.0 / r2 + s * cg } };
    const cplx rhs[3] = { 1.0 / r0, 0.0, 0.0 };
    auto det = [] (const cplx m[3][3])
    {
        return m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1])
             - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0])
             + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
    };
    cplx m3[3][3];
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            m3[i][j] = j == 2 ? rhs[i] : a[i][j];
    return det (m3) / det (a);
}

static double firDb (const analogue::FirCoeffs& h, double hz)
{
    analogue::cplx acc = 0.0;
    for (int n = 0; n < analogue::kFirTaps; ++n)
        acc += (double) h[(size_t) n] * std::polar (1.0, -2.0 * kPi * hz * n / kCoreSampleRate);
    return 20.0 * std::log10 (std::abs (acc));
}

static void testAnalogueFilters()
{
    std::printf ("\n-- Analogue filter models (core-rate FIRs) --\n");
    using namespace analogue;

    double ladderErr = 0.0, inErr = 0.0, outErr = 0.0, inRipple = 0.0;
    for (double f = 50.0; f <= 15000.0; f += 50.0)
    {
        const double x = kPi * f / kCoreSampleRate;
        const cplx ladder = outputResponse (f) / (sallenKey ({ 0.0, 2.0 * kPi * f }, 2.4e3, 3.3e3, 6800e-12, 1000e-12)
                                                  * (std::sin (x) / x));
        ladderErr = std::max (ladderErr, std::abs (dbOf (ladder) - dbOf (outputLadderNodal (f))));
        inErr  = std::max (inErr,  std::abs (firDb (inputFir(), f)  - dbOf (inputResponse (f))));
        outErr = std::max (outErr, std::abs (firDb (outputFir(), f) - dbOf (outputResponse (f))));
        if (f <= 14500.0) inRipple = std::max (inRipple, std::abs (dbOf (inputResponse (f))));
    }
    std::printf ("  output cubic vs nodal %.4f dB, input FIR err %.2f dB, output FIR err %.2f dB, input ripple %.2f dB\n",
                 ladderErr, inErr, outErr, inRipple);
    check (ladderErr < 0.01, "Output RC + Sallen-Key cubic matches the nodal solve");
    check (inErr < 0.5, "Input FIR is within 0.5 dB of the circuit up to 15 kHz");
    check (outErr < 0.5, "Output FIR is within 0.5 dB of the circuit (with hold droop) up to 15 kHz");
    check (inRipple < 1.4, "Input filter is flat within +/-1.4 dB up to 14.5 kHz");
    check (dbOf (inputResponse (17000.0)) < -6.0 && dbOf (inputResponse (20000.0)) < -20.0,
           "Input filter cuts steeply above 15.5 kHz (< -6 dB at 17 kHz, < -20 dB at 20 kHz)");
    check (std::abs (firDb (inputFir(), 1000.0)) < 0.2 && std::abs (firDb (outputFir(), 1000.0)) < 0.2,
           "Both filters are at unity gain at 1 kHz");
}

/** Energy (dB) of the core's impulse response in [from, to) seconds, at a given Decay. */
template <typename Word>
static double tailEnergyDb (Program p, double decay, double from, double to, Word impulse)
{
    MidiverbCore<Word> core;
    core.reset();
    core.setProgram (p);
    core.setDecay (decay);
    double e = 0.0;
    const int n0 = (int) (from * kCoreSampleRate), n1 = (int) (to * kCoreSampleRate);
    for (int n = 0; n < n1; ++n)
    {
        const auto o = core.tick (n == 0 ? impulse : Word {});
        if (n >= n0) e += (double) o.left * o.left + (double) o.right * o.right;
    }
    return db (e);
}

static void testDecay()
{
    std::printf ("\n-- Decay --\n");

    // Returning to 100 % restores the factory arithmetic exactly (compare with a core never touched).
    {
        bool same = true;
        for (Program p : { Program::Bloom1_45, Program::ReverseRegen2_47, Program::ReverseRegen8_48, Program::Bloom2_49 })
        {
            MidiverbCore<int16_t> a, b;
            a.reset(); b.reset();
            a.setProgram (p); b.setProgram (p);
            b.setDecay (3.0);
            b.setDecay (1.0);
            Lcg rng { 1 };
            for (int n = 0; n < 200000; ++n)
            {
                const auto in = n < 100000 ? (int16_t) ((int) (rng.next() >> 19) - 4096) : (int16_t) 0;
                const auto oa = a.tick (in), ob = b.tick (in);
                same = same && oa.left == ob.left && oa.right == ob.right;
            }
        }
        check (same, "Decay back at 100 % is bit-identical to the factory program");
    }

    for (Program p : { Program::Bloom1_45, Program::ReverseRegen2_47, Program::ReverseRegen8_48 })
    {
        const double t0 = 2.0 * nominalDecaySeconds (p) / 4.0, t1 = t0 + 1.0;
        const double base = tailEnergyDb<float> (p, 1.0, t0, t1, 1000.0f);
        const double longer = tailEnergyDb<float> (p, 2.0, t0, t1, 1000.0f);
        const double shorter = tailEnergyDb<float> (p, 0.5, t0, t1, 1000.0f);
        std::printf ("  program %d (factory ~%.1f s): tail at %.1f s: x0.5 %.1f dB, x1 %.1f dB, x2 %.1f dB\n",
                     (int) p + 40, nominalDecaySeconds (p), t0, shorter, base, longer);
        check (longer > base + 6.0 && shorter < base - 6.0, "Decay lengthens and shortens the tail");
    }

    // One-shot programs ignore Decay.
    {
        bool same = true;
        for (Program p : { Program::Reverse400_40, Program::Reverse450_41, Program::Reverse150_44, Program::Reverse500_46 })
            same = same && tailEnergyDb<int16_t> (p, 1.0, 0.0, 1.0, (int16_t) 2000) == tailEnergyDb<int16_t> (p, 4.0, 0.0, 1.0, (int16_t) 2000);
        check (same, "One-shot programs (40-44, 46) are unaffected by Decay");
    }

    // Level compensation: with sustained noise, the reverb level stays near factory at any Decay.
    for (Program p : { Program::Bloom1_45, Program::ReverseRegen2_47, Program::ReverseRegen8_48 })
    {
        auto rmsDb = [p] (double decay)
        {
            MidiverbCore<float> core;
            core.reset();
            core.setProgram (p);
            core.setDecay (decay);
            Lcg rng { 7 };
            double e = 0.0;
            const int n = (int) (10.0 * kCoreSampleRate);
            for (int i = 0; i < n; ++i)
            {
                const float x = (float) ((int) (rng.next() >> 20) - 2048) * 0.5f * core.inputTrim();
                const auto o = core.tick (x);
                if (i > n / 2) e += (double) o.left * o.left + (double) o.right * o.right;
            }
            return db (e);
        };
        const double factory = rmsDb (1.0), longest = rmsDb (kMaxDecay);
        std::printf ("  program %d sustained-noise level at max Decay vs factory: %+.1f dB\n", (int) p + 40, longest - factory);
        check (std::abs (longest - factory) < 1.5, "Level compensation keeps long decays within 1.5 dB of factory level");
    }

    // Clip detection (drives the editor's clip light): program 48 clips its DAC on a hot input,
    // and a quiet input doesn't clip.
    for (Engine e : { Engine::Hardware, Engine::HiFi })
    {
        auto clips = [e] (float level)
        {
            auto b = makeBridge (48000.0, e, Program::ReverseRegen8_48);
            Lcg rng { 3 };
            for (int i = 0; i < 48000 * 4; ++i)
            {
                float l, r;
                b->process (level * ((float) (int) (rng.next() >> 16) / 32768.0f - 1.0f), l, r);
            }
            return b->takeClipped();
        };
        check (clips (0.7f) && ! clips (0.02f), e == Engine::Hardware ? "Clip flag: Hardware converters" : "Clip flag: Hi-Fi output past full scale");
    }

    // Maximum Decay still dies away (loop gain capped below 1), in both engines.
    for (Program p : { Program::Bloom1_45, Program::ReverseRegen8_48 })
    {
        const double early = tailEnergyDb<float> (p, kMaxDecay, 1.0, 2.0, 1000.0f);
        const double late = tailEnergyDb<float> (p, kMaxDecay, 60.0, 61.0, 1000.0f);
        const double lateInt = tailEnergyDb<int16_t> (p, kMaxDecay, 60.0, 61.0, (int16_t) 1000);
        const double earlyInt = tailEnergyDb<int16_t> (p, kMaxDecay, 1.0, 2.0, (int16_t) 1000);
        std::printf ("  program %d at max Decay: 1-2 s %.1f dB, 60-61 s %.1f dB (Hardware %.1f / %.1f dB)\n",
                     (int) p + 40, early, late, earlyInt, lateInt);
        check (late < early && lateInt <= earlyInt + 1.0, "Maximum Decay is stable (the tail still falls)");
    }
}

static void testDamping()
{
    std::printf ("\n-- Damping --\n");

    // Damping back at 50 % is bit-identical to the factory Bloom.
    {
        MidiverbCore<int16_t> a, b;
        a.reset(); b.reset();
        a.setProgram (Program::Bloom1_45); b.setProgram (Program::Bloom1_45);
        b.setDamping (0.9);
        b.setDamping (0.5);
        bool same = true;
        Lcg rng { 5 };
        for (int n = 0; n < 200000; ++n)
        {
            const auto in = n < 100000 ? (int16_t) ((int) (rng.next() >> 19) - 4096) : (int16_t) 0;
            const auto oa = a.tick (in), ob = b.tick (in);
            same = same && oa.left == ob.left && oa.right == ob.right;
        }
        check (same, "Damping back at 50 % is bit-identical to the factory program");
    }

    // Damping darkens the tail: the share of high-frequency energy (first difference) late in the
    // tail falls as damping rises, while the low-frequency decay stays put.
    {
        auto tail = [] (double pole, double& hfShare)
        {
            MidiverbCore<float> c;
            c.reset();
            c.setProgram (Program::Bloom1_45);
            c.setDamping (pole);
            double e = 0.0, d = 0.0;
            float prev = 0.0f;
            Lcg rng { 9 };
            const int n0 = (int) (3.0 * kCoreSampleRate), n1 = (int) (4.0 * kCoreSampleRate);
            for (int n = 0; n < n1; ++n)
            {
                const float x = n < 3000 ? (float) ((int) (rng.next() >> 20) - 2048) : 0.0f;
                const auto o = c.tick (x);
                if (n >= n0)
                {
                    e += (double) o.left * o.left;
                    d += (double) (o.left - prev) * (o.left - prev);
                }
                prev = o.left;
            }
            hfShare = db (d) - db (e);
            return db (e);
        };
        double hf0, hf5, hf9;
        const double e0 = tail (0.0, hf0), e5 = tail (0.5, hf5), e9 = tail (0.9, hf9);
        std::printf ("  Bloom tail 3-4 s: HF share %.1f / %.1f / %.1f dB at Damping 0 / 50 / 90 %%; level %.1f / %.1f / %.1f dB\n",
                     hf0, hf5, hf9, e0, e5, e9);
        check (hf0 > hf5 + 3.0 && hf5 > hf9 + 3.0, "Damping darkens the tail");
    }
}

/** How a program change sounds depends on the change: direction and depth from the old and new
    delay lengths, the rest from what's in the memory. */
static void testTransitionShapes()
{
    std::printf ("\n-- Program-change transition shapes --\n");
    MemoryStats full;  full.rms = 800.0f; full.brightness = 0.3f; full.fingerprint = 1234u;
    MemoryStats other; other.rms = 200.0f; other.brightness = 0.05f; other.fingerprint = 98765u;

    const auto toLonger  = ProgramTransition::shapeFor (Program::Reverse150_44, Program::Reverse500_46, full);
    const auto toShorter = ProgramTransition::shapeFor (Program::Reverse500_46, Program::Reverse150_44, full);
    const auto same      = ProgramTransition::shapeFor (Program::Bloom1_45, Program::Bloom2_49, full);
    const auto sameOther = ProgramTransition::shapeFor (Program::Bloom1_45, Program::Bloom2_49, other);
    std::printf ("  44->46 %+.1f st, %.0f ms;  46->44 %+.1f st, %.0f ms;  45->49 %+.1f st (other memory %+.1f st)\n",
                 toLonger.semitones, toLonger.length / kCoreSampleRate * 1000.0,
                 toShorter.semitones, toShorter.length / kCoreSampleRate * 1000.0, same.semitones, sameOther.semitones);
    std::printf ("  45->49 darkness %.0f / %.0f Hz, flutter %.1f / %.1f Hz\n",
                 same.darkHz, sameOther.darkHz, same.flutterHz, sameOther.flutterHz);
    check (toLonger.semitones < -1.0f, "towards a longer delay the pitch dips");
    check (toShorter.semitones > 1.0f, "towards a shorter delay the pitch rises");
    check (std::abs (same.semitones) < 1.5f, "between equal delays the bend is small");
    check (same.darkHz != sameOther.darkHz && same.flutterHz != sameOther.flutterHz,
           "different memory contents give a different transition");
    check (toShorter.startDelay > 0.0f && toLonger.startDelay == 0.0f, "only a rise starts behind live");

    int maxLen = 0;
    for (int a = 0; a < (int) Program::count; ++a)
        for (int b = 0; b < (int) Program::count; ++b)
            maxLen = std::max (maxLen, ProgramTransition::shapeFor ((Program) a, (Program) b, full).length);
    check (maxLen <= ProgramTransition::kMaxLength, "no transition is longer than kTransitionMaxSeconds");
}

/** Program change in a running Hardware bridge, for a dip (45 -> 46) and a rise (46 -> 44): the
    new program starts from cleared memory, the old one bends the right way and fades out, with no
    click. Three bridges get the same input: one changes with the transition, one without (a hard
    cut), one doesn't change. With minus without = the transition alone. */
static void testProgramChangeTransition()
{
    std::printf ("\n-- Program-change transition --\n");
    const double fs = 48000.0;
    const Program pairs[2][2] = { { Program::Bloom1_45, Program::Reverse500_46 },
                                  { Program::Reverse500_46, Program::Reverse150_44 } };
    for (int pi = 0; pi < 2; ++pi)
    {
        const Program from = pairs[pi][0], to = pairs[pi][1];
        std::unique_ptr<RateBridge> bridges[3] = { makeBridge (fs, Engine::Hardware, from),
                                                   makeBridge (fs, Engine::Hardware, from),
                                                   makeBridge (fs, Engine::Hardware, from) };
        RateBridge& withTransition = *bridges[0];
        RateBridge& hardCut = *bridges[1];
        float prev[3] = {};
        auto run = [&] (float x, float* outs)
        {
            for (int k = 0; k < 3; ++k)
            {
                float r;
                bridges[k]->process (x, outs[k], r);
            }
        };

        // Fill the memory with the tone (a smooth tail, so a cut stands out as a click and the
        // pitch can be read from zero crossings), then 50 ms of silence so no input is still in
        // flight in the resamplers at the change.
        for (int i = 0; i < (int) (1.5 * fs); ++i)
            run (tone150 (i, fs), prev);
        for (int i = 0; i < (int) (0.05 * fs); ++i)
            run (0.0f, prev);
        withTransition.takeClipped();

        withTransition.setProgram (to, true);
        hardCut.setProgram (to, false);
        const auto shape = withTransition.lastTransition();

        const int lat = withTransition.getLatencySamples();
        const int window = (int) (0.001 * fs);
        const int end = lat + (int) ((shape.length / kCoreSampleRate + 0.01) * fs);
        const int peak = lat + (int) (shape.peakAt * shape.length / kCoreSampleRate * fs), half = (int) (0.02 * fs);
        double step[3] = {}, energy = 0.0, after = 0.0, cutPeak = 0.0;
        int crossT = 0, crossSteady = 0;
        float prevT = 0.0f, prevS = 0.0f;
        for (int i = 0; i < (int) (1.0 * fs); ++i)
        {
            float y[3];
            run (0.0f, y);
            if (std::abs (i - lat) <= window)
                for (int k = 0; k < 3; ++k)
                    step[k] = std::max (step[k], (double) std::abs (y[k] - prev[k]));
            for (int k = 0; k < 3; ++k) prev[k] = y[k];

            const float tr = y[0] - y[1];
            const double d = std::abs (tr);
            if (i < end) energy += d * d;
            else         after = std::max (after, d);
            if (std::abs (i - peak) < half)
            {
                crossT += (tr >= 0.0f) != (prevT >= 0.0f);
                crossSteady += (y[2] >= 0.0f) != (prevS >= 0.0f);
            }
            prevT = tr;
            prevS = y[2];
            if (i > lat + (int) (0.01 * fs)) cutPeak = std::max (cutPeak, (double) std::abs (y[1]));
        }
        const double rmsDb = db (energy / std::max (1, end));
        const double bend = 12.0 * std::log2 (std::max (1, crossT) / (double) std::max (1, crossSteady));
        std::printf ("  %d->%d: shape %+.1f st over %.0f ms; measured %+.1f st at the peak; rms %.1f dBFS\n"
                     "      largest step at the change: transition %.4f, hard cut %.4f, no change %.4f; after %.2g\n",
                     40 + (int) from, 40 + (int) to, shape.semitones, shape.length / kCoreSampleRate * 1000.0,
                     bend, rmsDb, step[0], step[1], step[2], after);
        check (rmsDb > -40.0, "the transition is audible");
        check (bend * shape.semitones > 0.0 && std::abs (bend) > 0.4 * std::abs (shape.semitones),
               "the pitch bends the chosen way");
        check (! withTransition.takeClipped(), "the transition doesn't clip the converters");
        check (after < 1.0e-6, "the transition is over after its length");
        check (cutPeak < 1.0e-4, "without the transition, the new program starts from silence");
        check (step[0] <= 1.5 * step[2] + 1.0e-3, "the change doesn't click (no bigger step than with no change)");
        if (pi == 0)
            check (step[1] > 2.0 * step[2], "sanity: a hard cut would click");
    }
}

/** Two changes 30 ms apart (Hardware): the second arrives mid-dip, and the transition in progress
    must fade out rather than being cut. Compared with a bridge that only made the first change. */
static void testRapidProgramChanges()
{
    std::printf ("\n-- Rapid program changes --\n");
    const double fs = 48000.0;
    auto twiceBridge = makeBridge (fs, Engine::Hardware, Program::Bloom1_45);
    auto onceBridge = makeBridge (fs, Engine::Hardware, Program::Bloom1_45);
    RateBridge& twice = *twiceBridge;
    RateBridge& once = *onceBridge;
    float prev[2] = {};
    auto run = [&] (float x, float* outs)
    {
        float r;
        twice.process (x, outs[0], r);
        once.process (x, outs[1], r);
    };
    for (int i = 0; i < (int) (1.5 * fs); ++i)
        run (tone150 (i, fs), prev);
    for (int i = 0; i < (int) (0.05 * fs); ++i)
        run (0.0f, prev);

    twice.setProgram (Program::Bloom2_49, true);
    once.setProgram (Program::Bloom2_49, true);
    for (int i = 0; i < (int) (0.03 * fs); ++i)
        run (0.0f, prev);
    twice.setProgram (Program::ReverseRegen8_48, true);
    twice.takeClipped();

    const int lat = twice.getLatencySamples(), window = (int) (0.001 * fs);
    double step[2] = {};
    for (int i = 0; i < lat + 4 * window; ++i)
    {
        float y[2];
        run (0.0f, y);
        if (std::abs (i - lat) <= window)
            for (int k = 0; k < 2; ++k)
                step[k] = std::max (step[k], (double) std::abs (y[k] - prev[k]));
        prev[0] = y[0];
        prev[1] = y[1];
    }
    std::printf ("  largest step at the second change %.4f (single change: %.4f)\n", step[0], step[1]);
    check (step[0] <= 1.5 * step[1] + 1.0e-3, "a change mid-dip doesn't click");
    check (! twice.takeClipped(), "overlapping transitions don't clip");
}

/** Playing through a change: the tone continues across it. The new program starts from cleared
    memory, so its input must not switch on abruptly (each of its delay taps would step in later as
    a click). Measured over the second after the change, against bridges playing the old and the
    new program steadily (the louder of the two sets the reference). */
static void testChangeWhilePlaying()
{
    std::printf ("\n-- Program change while playing --\n");
    const double fs = 48000.0;
    const Program pairs[4][2] = { { Program::Bloom1_45, Program::Reverse500_46 },
                                  { Program::Reverse500_46, Program::Reverse150_44 },
                                  { Program::Reverse400_40, Program::ReverseRegen8_48 },
                                  { Program::ReverseRegen2_47, Program::Bloom2_49 } };
    for (Engine e : { Engine::Hardware, Engine::HiFi })
        for (const auto& pr : pairs)
        {
            auto changing = makeBridge (fs, e, pr[0]);
            auto steadyOld = makeBridge (fs, e, pr[0]);
            auto steadyNew = makeBridge (fs, e, pr[1]);
            ClickMeter mChanging, mOld, mNew;
            auto run = [&] (int i, bool measure)
            {
                float l, r;
                changing->process (tone150 (i, fs), l, r);
                mChanging.push (l, measure);
                steadyOld->process (tone150 (i, fs), l, r);
                mOld.push (l, measure);
                steadyNew->process (tone150 (i, fs), l, r);
                mNew.push (l, measure);
            };

            int i = 0;
            for (; i < (int) (1.5 * fs); ++i)
                run (i, false);
            changing->takeClipped();
            changing->setProgram (pr[1], true);
            for (const int stop = i + (int) fs; i < stop; ++i)
                run (i, true);

            const double reference = std::max (mNew.peak, mOld.peak);
            std::printf ("  %s %d->%d: largest 2nd difference %.5f (steady: old %.5f, new %.5f)\n",
                         engineName (e), 40 + (int) pr[0], 40 + (int) pr[1], mChanging.peak, mOld.peak, mNew.peak);
            check (mChanging.peak <= 1.5 * reference + 1.0e-4, "no click anywhere in the second after the change");
            check (! changing->takeClipped(), "no clipping");
        }
}

/** Hi-Fi program change: a plain clear, with the old program faded out and the new program's
    input faded in over 20 ms, and no pitch bend. */
static void testHiFiPlainChange()
{
    std::printf ("\n-- Hi-Fi program change --\n");
    auto b = makeBridge (48000.0, Engine::HiFi, Program::Reverse500_46);
    float l, r;
    for (int i = 0; i < 48000; ++i)
        b->process (0.3f * (float) std::sin (0.02 * i), l, r);
    b->setProgram (Program::Reverse150_44, true);
    const auto& shape = b->lastTransition();
    check (shape.plain && shape.semitones == 0.0f && shape.length == (int) (kTransitionFadeSeconds * kCoreSampleRate),
           "Hi-Fi: a program change is a plain 20 ms fade, with no pitch bend");
}

/** Engine switch: fades out, carries the memory across, fades in. No click while playing; the
    reverb tail continues across the switch; asking back mid-fade fades back up. */
static void testEngineSwitch()
{
    std::printf ("\n-- Engine switch --\n");
    const double fs = 48000.0;

    for (Engine from : { Engine::Hardware, Engine::HiFi })
    {
        const Engine to = from == Engine::Hardware ? Engine::HiFi : Engine::Hardware;

        // Playing through the switch, against both engines playing steadily.
        {
            auto sw = makeBridge (fs, from, Program::Bloom1_45);
            auto a = makeBridge (fs, from, Program::Bloom1_45);
            auto b = makeBridge (fs, to, Program::Bloom1_45);
            ClickMeter meters[3];
            RateBridge* bridges[3] = { sw.get(), a.get(), b.get() };
            int64_t minQ = 1 << 30;
            const int switchAt = (int) (1.5 * fs);
            // A click can only come from the switch itself: the 10 ms fade-out, the latency's
            // silence and the 10 ms fade-in, plus a margin. (Later, the carried-over tail plays
            // through the new engine; its level is checked below. The Hardware engine's grain
            // varies a little with it, and that isn't a click.)
            const int switchEnd = switchAt + (int) (0.07 * fs) + sw->getLatencySamples();
            for (int i = 0; i < (int) (2.5 * fs); ++i)
            {
                if (i == switchAt) sw->setEngine (to);
                for (int k = 0; k < 3; ++k)
                {
                    float l, r;
                    bridges[k]->process (tone150 (i, fs), l, r);
                    meters[k].push (l, k == 0 ? (i > switchAt && i <= switchEnd) : i > switchAt);
                }
                minQ = std::min (minQ, sw->queued());
            }
            const double ref = std::max (meters[1].peak, meters[2].peak);
            std::printf ("  %s -> %s while playing: largest 2nd difference %.5f (steady: %.5f / %.5f)\n",
                         engineName (from), engineName (to), meters[0].peak, meters[1].peak, meters[2].peak);
            check (meters[0].peak <= 1.5 * ref + 1.0e-4, "an engine switch doesn't click");
            check (sw->getEngine() == to && ! sw->switchingEngine(), "the switch completes");
            check (minQ >= 0, "the FIFO never underruns through a switch");
        }

        // The tail carries across: stop playing, switch while program 45 rings, and compare the
        // level 50-250 ms later with a bridge that was on the new engine all along.
        {
            auto sw = makeBridge (fs, from, Program::Bloom1_45);
            auto ref = makeBridge (fs, to, Program::Bloom1_45);
            double eSw = 0.0, eRef = 0.0;
            for (int i = 0; i < (int) (2.0 * fs); ++i)
            {
                const float x = i < (int) fs ? tone150 (i, fs) : 0.0f;
                if (i == (int) (1.3 * fs)) sw->setEngine (to);
                float ls, lr, r;
                sw->process (x, ls, r);
                ref->process (x, lr, r);
                if (i >= (int) (1.35 * fs) && i < (int) (1.55 * fs)) { eSw += ls * ls; eRef += lr * lr; }
            }
            const double rel = db (eSw / std::max (eRef, 1e-30));
            std::printf ("  %s -> %s tail level after the switch vs that engine all along: %+.1f dB\n",
                         engineName (from), engineName (to), rel);
            check (std::abs (rel) < 3.0, "the reverb tail carries across the switch");
        }
    }

    // Asking back mid-fade: the engine doesn't change, and the gain comes back up.
    auto b = makeBridge (fs, Engine::Hardware, Program::Bloom1_45);
    float l, r;
    for (int i = 0; i < 4800; ++i) b->process (tone150 (i, fs), l, r);
    b->setEngine (Engine::HiFi);
    for (int i = 0; i < 100; ++i) b->process (tone150 (i, fs), l, r);    // part-way through the fade-out
    b->setEngine (Engine::Hardware);
    for (int i = 0; i < 4800; ++i) b->process (tone150 (i, fs), l, r);
    check (b->getEngine() == Engine::Hardware && ! b->switchingEngine(), "asking back mid-fade cancels the switch");
}

/** Cross-compiler bit-exactness: the integer cores must give identical output on every compiler
    (Clang, MSVC, GCC). Each program runs a fixed pseudo-random 13-bit input at the factory
    settings and at non-factory Decay/Damping; the FNV-1a hash of every output word must match
    the value recorded on the reference build. Checked for both word types: the original 16-bit
    machine (which the pedal runs) and the plugin's Hardware engine (16 bits + kFineBits). If
    this fails on one platform only, its integer behaviour differs (truncation, shifts or
    wrap-around). */
template <typename Word>
static uint32_t integerCoreHash()
{
    uint32_t hash = 2166136261u;
    auto mix = [&hash] (Word w)
    {
        auto u = static_cast<uint32_t> (static_cast<int32_t> (w));
        for (size_t b = 0; b < sizeof (Word); ++b, u >>= 8)
            hash = (hash ^ (u & 0xffu)) * 16777619u;
    };
    for (int p = 0; p < (int) Program::count; ++p)
        for (int setting = 0; setting < 2; ++setting)
        {
            MidiverbCore<Word> core;
            core.reset();
            core.setProgram ((Program) p);
            core.setDecay (setting == 0 ? 1.0 : 2.5);
            core.setDamping (setting == 0 ? 0.5 : 0.7);
            Lcg rng { 0x1234u + (uint32_t) p };
            for (int i = 0; i < 20000; ++i)
            {
                // A burst of loud input, then silence so the tails and loops run on their own.
                const int in13 = i < 6000 ? static_cast<int32_t> (rng.next() >> 16) % 4096 : 0;
                const auto o = core.tick (static_cast<Word> (in13 * Arith<Word>::kUnit));
                mix (o.left);
                mix (o.right);
            }
        }
    return hash;
}

/** Noise of the integer cores: run each core and the exact float core on the same 13-bit input (a
    strummed chord about 20 dB below full scale), and compare. The difference is the rounding's
    grain. The Hardware engine's fine bits should take it well below the original 16-bit
    machine's, while leaving some (it's still the integer machine, not Hi-Fi). */
template <typename Word>
static double coreNoiseDb (Program p)
{
    MidiverbCore<Word> core;
    MidiverbCore<float> exact;
    core.reset();
    exact.reset();
    core.setProgram (p);
    exact.setProgram (p);
    double noise = 0.0, signal = 0.0;
    const int n = (int) (6.0 * kCoreSampleRate);
    for (int i = 0; i < n; ++i)
    {
        const double t = i / kCoreSampleRate, tt = std::fmod (t, 2.0);
        const double x = 400.0 * std::exp (-1.5 * tt)
                       * (std::sin (2.0 * kPi * 196.0 * t) + 0.7 * std::sin (2.0 * kPi * 247.0 * t) + 0.5 * std::sin (2.0 * kPi * 294.0 * t));
        const int in13 = (int) std::floor (x);   // the ADC truncates
        const auto o = core.tick (static_cast<Word> (in13 * Arith<Word>::kUnit));
        const auto e = exact.tick ((float) in13);
        const double unit = Arith<Word>::kUnit;
        // The 13-bit DAC: only whole core units reach the output.
        const double l = std::floor (o.left / unit), r = std::floor (o.right / unit);
        noise += (l - e.left) * (l - e.left) + (r - e.right) * (r - e.right);
        signal += (double) e.left * e.left + (double) e.right * e.right;
    }
    return 10.0 * std::log10 (noise / signal);
}

static void testCoreNoise()
{
    std::printf ("\n-- Integer core noise (below the signal) --\n");
    double leastGain = 1.0e9, quietest = -1.0e9;
    for (int p = 0; p < (int) Program::count; ++p)
    {
        const double n16 = coreNoiseDb<int16_t> ((Program) p), nHw = coreNoiseDb<HardwareWord> ((Program) p);
        std::printf ("  %-22s 16-bit %6.1f dB, Hardware engine %6.1f dB\n", kProgramNames[p], n16, nHw);
        leastGain = std::min (leastGain, n16 - nHw);
        quietest = std::max (quietest, nHw);
    }
    std::printf ("  Hardware is at least %.1f dB quieter than the 16-bit machine\n", leastGain);
    check (leastGain > 10.0, "the Hardware engine's grain is well below the original 16-bit machine's");
    check (quietest > -90.0, "but it keeps some grain (it's still the integer machine)");
}

/** Decay and Damping set together (as the plugin does, one shared calculation per change) give
    exactly the same sound as setting each on its own, in both engines. */
static void testSharedLoopSettings()
{
    std::printf ("\n-- Shared loop settings --\n");
    bool same = true;
    for (Engine e : { Engine::Hardware, Engine::HiFi })
        for (Program p : { Program::Bloom1_45, Program::ReverseRegen8_48 })
        {
            auto a = makeBridge (48000.0, e, p), b = makeBridge (48000.0, e, p);
            for (int i = 0; i < 48000; ++i)
            {
                if (i % 64 == 0)
                {
                    const double decay = 0.5 + 3.0 * i / 48000.0, damping = 0.2 + 0.6 * i / 48000.0;
                    a->setLoop (decay, damping);
                    b->setDecay (decay);
                    b->setDamping (damping);
                }
                if (i == 24000)
                {
                    a->setProgram (Program::Reverse400_40, true);
                    b->setProgram (Program::Reverse400_40, true);
                }
                float al, ar, bl, br;
                a->process (tone150 (i, 48000.0), al, ar);
                b->process (tone150 (i, 48000.0), bl, br);
                same = same && al == bl && ar == br;
            }
        }
    check (same, "Decay and Damping set together sound identical to setting each on its own, through a program change");
}

static void testCrossCompilerChecksum()
{
    std::printf ("\n-- Cross-compiler checksum (integer cores) --\n");
    // Both recorded on the reference build (macOS, Apple Clang).
    constexpr uint32_t kExpected16 = 0x6466a599u, kExpectedHardware = 0x24b76e55u;
    const uint32_t h16 = integerCoreHash<int16_t>(), hHw = integerCoreHash<HardwareWord>();
    std::printf ("  16-bit: 0x%08x (expected 0x%08x); Hardware engine: 0x%08x (expected 0x%08x)\n", h16, kExpected16, hHw, kExpectedHardware);
    check (h16 == kExpected16, "the original 16-bit core's output is identical to the reference build");
    check (hHw == kExpectedHardware, "the Hardware engine's core output is identical to the reference build");
}

int main()
{
    testCrossCompilerChecksum();
    testCoreNoise();
    testEnvelopes();
    testResampler();
    testBridgeLatency();
    testAnalogueFilters();
    testGrit();
    testDecay();
    testDamping();
    testTransitionShapes();
    testProgramChangeTransition();
    testRapidProgramChanges();
    testChangeWhilePlaying();
    testHiFiPlainChange();
    testEngineSwitch();
    testSharedLoopSettings();
    std::printf ("\n%d failure(s)\n", failures);
    return failures;
}
