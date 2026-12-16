// Bloom Verb. Copyright (C) 2026 Blush Audio.
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
// Host-rate wrapper around the Midiverb core. Two pipelines, one per engine:
//
//  Hardware: host mono in -> sinc resampler to 125 kHz -> [input circuit + sampling, which
//            aliases like the unit] -> [13-bit ADC] -> core @ 31 250 Hz (integer, with
//            kFineBits extra fractional bits: see DaspCore.h) -> [13-bit DAC, clip]
//            -> [hold + output circuit @ 125 kHz, images included] -> sinc to host (L, R)
//  Hi-Fi:    host mono in -> sinc resampler -> core (float) @ 31 250 Hz -> sinc resamplers
//            (L, R). No analogue filters; the sincs cut just under the core Nyquist.
//
// Both write into a fixed-latency FIFO. The resamplers add no delay of their own (outputs are
// centred on their input times), so the reported latency is the same for both engines.
//
// Program changes always start the new program from cleared memory, with its input faded in over
// 20 ms: the cleared memory would otherwise gate the input hard, and each delay tap would play
// that edge out later as a click. The old program's sound is handled by ProgramTransition.
//
// Engine switches fade: the old engine fades out over 10 ms, the delay memory carries across into
// the new engine (so the tail continues), the converters restart, and the new engine fades in
// over 10 ms once its output reaches the FIFO's read point.

#include "AnalogueFilters.h"
#include "MidiverbCore.h"
#include "ProgramTransition.h"
#include "SincResampler.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace bv
{

enum class Engine : int
{
    Hardware = 0,   // integer DASP model (16-bit words + fine bits), 13-bit converters, analogue circuits with aliasing
    HiFi            // same topology in floating point, no quantisation or wrap, no analogue filters
};

/** Engine switch: fade-out and fade-in time each. */
inline constexpr double kEngineFadeSeconds = 0.01;

class RateBridge
{
public:
    void prepare (double hostRate)
    {
        using analogue::kGritRate;

        (void) LoopSettings::make (2.0, 0.4);   // set up its one-off table now, not on the audio thread

        // Hi-Fi: host <-> core directly, cutoff just under the core Nyquist.
        const double fcHiFi = 0.49 * std::min (hostRate, kCoreSampleRate);
        down.prepare (hostRate, kCoreSampleRate, fcHiFi);
        upL.prepare (kCoreSampleRate, hostRate, fcHiFi);
        upR.prepare (kCoreSampleRate, hostRate, fcHiFi);

        // Hardware: host <-> 125 kHz, passing the whole host band (the circuits do the filtering).
        const double fcHw = 0.49 * std::min (hostRate, kGritRate);
        downHw.prepare (hostRate, kGritRate, fcHw);
        upHwL.prepare (kGritRate, hostRate, fcHw);
        upHwR.prepare (kGritRate, hostRate, fcHw);
        gritIn.prepare();
        gritOutL.prepare();
        gritOutR.prepare();

        // Worst-case buffering, in host samples: both sinc kernels' half-widths, plus two periods
        // of each lower rate in the chain, plus a margin. The larger of the two pipelines is used
        // for both, so switching engine never changes the reported latency.
        const double z = SincKernel::kZeroCrossings;
        const double hiFi = z * hostRate / fcHiFi + 2.0 * hostRate / kCoreSampleRate;
        const double hw = z * hostRate / fcHw + 2.0 * hostRate / kCoreSampleRate + 2.0 * hostRate / kGritRate;
        latency = static_cast<int> (std::ceil (std::max (hiFi, hw))) + 4;
        switchStep = static_cast<float> (1.0 / (kEngineFadeSeconds * hostRate));

        const int burst = static_cast<int> (hostRate / kCoreSampleRate) + 1;
        int size = 64;
        while (size < latency + 64 + burst * 4) size <<= 1;
        fifoL.assign (static_cast<size_t> (size), 0.0f);
        fifoR.assign (static_cast<size_t> (size), 0.0f);
        fifoMask = size - 1;

        reset();
    }

    void reset() noexcept
    {
        // Any engine switch in progress completes at once.
        engine = targetEngine;
        switchPhase = SwitchPhase::None;
        switchGain = 1.0f;
        coreInt.reset();
        coreFloat.reset();
        trim = coreInt.inputTrim();
        resetPipeline();
        immediateEngine = true;
    }

    /** Restart the converters, resamplers, FIFO and transitions; the cores' memories are kept. */
    void resetPipeline() noexcept
    {
        down.reset();
        upL.reset();
        upR.reset();
        downHw.reset();
        upHwL.reset();
        upHwR.reset();
        gritIn.reset();
        gritOutL.reset();
        gritOutR.reset();
        for (auto& t : transitions) t.stop();
        handoffLeft = 0;
        historyL.fill (0.0f);
        historyR.fill (0.0f);
        historyWrite = 0;
        inputFadePos = kInputFadeLength;
        std::fill (fifoL.begin(), fifoL.end(), 0.0f);
        std::fill (fifoR.begin(), fifoR.end(), 0.0f);
        readPos = 0;
        writePos = latency;   // pre-filled with 'latency' zeros
    }

    int getLatencySamples() const noexcept { return latency; }

    /** Switch program. The new program always starts from cleared memory. With 'transition' (any
        change but the first after prepare), its input fades in and the old program's sound plays
        out through a ProgramTransition. */
    void setProgram (Program p, bool transition) noexcept
    {
        if (transition)
        {
            inputFadePos = 0;

            // A transition still playing hands off: it fades out over kHandoffLength.
            if (transitions[current].active())
            {
                current ^= 1;
                handoffLeft = kHandoffLength;
            }
            if (engine == Engine::Hardware)
                transitions[current].start (coreInt, p, historyL, historyR, historyWrite, false);
            else
                transitions[current].start (coreFloat, p, historyL, historyR, historyWrite, true);
        }

        coreInt.setProgram (p);
        coreFloat.setProgram (p);
        coreInt.reset();
        coreFloat.reset();
    }

    /** The shape of the most recent program-change transition. */
    const TransitionShape& lastTransition() const noexcept { return transitions[current].shape(); }

    /** True while a program-change transition is playing. */
    bool transitioning() const noexcept { return transitions[current].active() || handoffLeft > 0; }

    /** Decay as a multiple of the factory decay time (1.0 = factory), and Bloom damping (feedback
        low-pass pole, 0.5 = factory). Only programs with a loop use them. Cheap when nothing has
        changed; when something has, the coefficients are worked out once and shared by both
        engines' cores and the transition tails. */
    void setLoop (double multiple, double pole) noexcept
    {
        if (loops.sameAs (multiple, pole))
            return;
        loops = LoopSettings::make (multiple, pole);
        coreInt.setLoops (loops);
        coreFloat.setLoops (loops);
        for (auto& t : transitions) t.setLoops (loops);
    }

    void setDecay (double multiple) noexcept { setLoop (multiple, loops.damping); }
    void setDamping (double pole) noexcept   { setLoop (loops.decay, pole); }

    /** Choose the engine. Straight after prepare() or reset() it switches at once; otherwise it
        fades (see the top of this file). Asking for the current engine mid-fade fades back. */
    void setEngine (Engine e) noexcept
    {
        if (immediateEngine)
        {
            if (e != engine)
            {
                switchEngineNow (e);
                switchPhase = SwitchPhase::None;
                switchGain = 1.0f;
            }
            targetEngine = engine;
            return;
        }
        if (e == targetEngine) return;
        targetEngine = e;
        if (e != engine)
            switchPhase = SwitchPhase::FadeOut;   // fades down from wherever the gain is
        else
            switchPhase = SwitchPhase::FadeIn;    // asked back mid-fade, before the switch: fade back up
    }

    Engine getEngine() const noexcept { return engine; }
    bool switchingEngine() const noexcept { return switchPhase != SwitchPhase::None; }

    /** One host sample in (mono), one stereo wet sample out. */
    void process (float monoIn, float& wetL, float& wetR) noexcept
    {
        if (engine == Engine::Hardware)
            processHardware (monoIn);
        else
            processHiFi (monoIn);

        wetL = fifoL[static_cast<size_t> (readPos & fifoMask)];
        wetR = fifoR[static_cast<size_t> (readPos & fifoMask)];
        ++readPos;
        immediateEngine = false;

        if (switchPhase != SwitchPhase::None)
        {
            const float g = fadeUp (switchGain);
            wetL *= g;
            wetR *= g;
            advanceEngineSwitch();
        }
    }

    /** True if a converter clipped since the last call (Hardware: the ADC or DAC hit full scale;
        Hi-Fi: the core output went past full scale). Clears the flag. */
    bool takeClipped() noexcept
    {
        const bool c = clipped;
        clipped = false;
        return c;
    }

    /** Diagnostic: how many samples are queued ahead of the reader (should stay >= 1). */
    int64_t queued() const noexcept { return writePos - readPos; }

private:
    void processHiFi (float monoIn) noexcept
    {
        float coreIn[16];
        const int n = down.push (monoIn, coreIn, 16);

        for (int i = 0; i < n; ++i)
        {
            const float in = coreIn[i] * nextTrim() * 4096.0f;
            auto o = coreFloat.tick (in * nextInputFade());
            remember (o.left, o.right);
            if (transitioning())
            {
                float gl, gr;
                nextTransition (in, gl, gr);
                o.left += gl;
                o.right += gr;
            }
            if (std::abs (o.left) > 4096.0f || std::abs (o.right) > 4096.0f)
                clipped = true;
            float bufL[16], bufR[16];
            const int nl = upL.push (o.left / 4096.0f, bufL, 16);
            const int nr = upR.push (o.right / 4096.0f, bufR, 16);
            writeFifo (bufL, bufR, std::min (nl, nr));
        }
    }

    void processHardware (float monoIn) noexcept
    {
        float in125[16];
        const int n = downHw.push (monoIn, in125, 16);

        for (int i = 0; i < n; ++i)
        {
            float x;
            if (! gritIn.push (in125[i], x))
                continue;

            float l, r;
            runHardwareCore (x, l, r);

            float heldL[analogue::kOversample], heldR[analogue::kOversample];
            gritOutL.push (l, heldL);
            gritOutR.push (r, heldR);

            for (int p = 0; p < analogue::kOversample; ++p)
            {
                float bufL[16], bufR[16];
                const int nl = upHwL.push (heldL[p], bufL, 16);
                const int nr = upHwR.push (heldR[p], bufR, 16);
                writeFifo (bufL, bufR, std::min (nl, nr));
            }
        }
    }

    void writeFifo (const float* l, const float* r, int n) noexcept
    {
        for (int j = 0; j < n; ++j)
        {
            fifoL[static_cast<size_t> (writePos & fifoMask)] = l[j];
            fifoR[static_cast<size_t> (writePos & fifoMask)] = r[j];
            ++writePos;
        }
    }

    void runHardwareCore (float x, float& l, float& r) noexcept
    {
        x *= nextTrim();

        bool adcClipped = false, unused = false;
        const int in13 = adc (x, adcClipped);
        const int fed = inputFadePos < kInputFadeLength ? adc (x * nextInputFade(), unused) : in13;
        const auto o = coreInt.tick (static_cast<HardwareWord> (fed * kHwUnit));
        remember (static_cast<float> (o.left) / kHwUnit, static_cast<float> (o.right) / kHwUnit);

        // The 13-bit DAC takes the word's top bits (the fine bits fall away), then -> 16-bit
        // with clipping (some programs have gain > 1).
        int l16 = (o.left >> kFineBits) * 8, r16 = (o.right >> kFineBits) * 8;
        if (transitioning())
        {
            float gl, gr;
            nextTransition (static_cast<float> (in13), gl, gr);
            l16 += static_cast<int> (std::lrint (gl * 8.0f));
            r16 += static_cast<int> (std::lrint (gr * 8.0f));
        }
        l = static_cast<float> (std::clamp (l16, -32768, 32767)) / 32768.0f;
        r = static_cast<float> (std::clamp (r16, -32768, 32767)) / 32768.0f;

        if (adcClipped || l16 > 32767 || l16 < -32768 || r16 > 32767 || r16 < -32768)
            clipped = true;
    }

    /** Decay level compensation (MidiverbCore::inputTrim), smoothed at the core rate (~16 ms).
        It settles to exactly 1 at Decay 100 %, keeping the factory arithmetic. */
    float nextTrim() noexcept
    {
        const float target = coreInt.inputTrim();
        trim += (target - trim) * 0.002f;
        if (std::abs (target - trim) < 1.0e-6f)
            trim = target;
        return trim;
    }

    /** One host sample of an engine switch: fade out, switch, wait for the new engine's output to
        reach the FIFO's read point, fade in. */
    void advanceEngineSwitch() noexcept
    {
        switch (switchPhase)
        {
            case SwitchPhase::FadeOut:
                switchGain -= switchStep;
                if (switchGain <= 0.0f)
                {
                    switchGain = 0.0f;
                    switchEngineNow (targetEngine);
                    switchPhase = SwitchPhase::Silent;
                    silentLeft = latency;
                }
                break;
            case SwitchPhase::Silent:
                if (--silentLeft <= 0)
                    switchPhase = SwitchPhase::FadeIn;
                break;
            case SwitchPhase::FadeIn:
                switchGain += switchStep;
                if (switchGain >= 1.0f)
                {
                    switchGain = 1.0f;
                    switchPhase = SwitchPhase::None;
                }
                break;
            case SwitchPhase::None:
                break;
        }
    }

    /** Switch engine, carrying the delay memory across so the reverb continues. */
    void switchEngineNow (Engine e) noexcept
    {
        if (e == Engine::HiFi)
            coreFloat.copyMemoryFrom (coreInt);
        else
            coreInt.copyMemoryFrom (coreFloat);
        engine = e;
        resetPipeline();
    }

    /** The new program's input fade-in after a change; 1 otherwise. */
    float nextInputFade() noexcept
    {
        if (inputFadePos >= kInputFadeLength) return 1.0f;
        return fadeUp (static_cast<float> (inputFadePos++) / static_cast<float> (kInputFadeLength));
    }

    /** The 16-bit ADC, truncated to the core's 13 bits by an arithmetic shift, as on the unit.
        Returns core units. */
    static int adc (float x, bool& clips) noexcept
    {
        const long raw = std::lrint (x * 32768.0f);
        const long s16 = std::clamp (raw, -32768L, 32767L);
        clips = raw != s16;
        return static_cast<int> (s16) >> 3;
    }

    static constexpr int kHwUnit = Arith<HardwareWord>::kUnit;

    /** Keep the core output's recent history, for a transition that starts behind live. */
    void remember (float l, float r) noexcept
    {
        historyL[static_cast<size_t> (historyWrite)] = l;
        historyR[static_cast<size_t> (historyWrite)] = r;
        historyWrite = (historyWrite + 1) & (ProgramTransition::kBufferSize - 1);
    }

    /** One core-rate sample of the program-change transitions: the current one, plus the one
        before it fading out if a change arrived while it was still playing. */
    void nextTransition (float input, float& l, float& r) noexcept
    {
        l = r = 0.0f;
        if (transitions[current].active())
            transitions[current].next (input, l, r);

        if (handoffLeft > 0)
        {
            auto& previous = transitions[current ^ 1];
            if (previous.active())
            {
                float pl, pr;
                previous.next (input, pl, pr);
                const float fade = fadeDown (static_cast<float> (kHandoffLength - handoffLeft)
                                             / static_cast<float> (kHandoffLength));
                l += pl * fade;
                r += pr * fade;
            }
            if (--handoffLeft == 0)
                previous.stop();
        }
    }

    static constexpr int kHandoffLength = static_cast<int> (kTransitionHandoffSeconds * kCoreSampleRate);
    static constexpr int kInputFadeLength = static_cast<int> (kTransitionFadeSeconds * kCoreSampleRate);

    float trim = 1.0f;
    bool clipped = false;

    // Program changes: the current transition, and the one before it while it hands off.
    std::array<ProgramTransition, 2> transitions;
    size_t current = 0;
    int handoffLeft = 0;
    ProgramTransition::History historyL {}, historyR {};
    int historyWrite = 0;
    int inputFadePos = kInputFadeLength;

    // Engine switching.
    enum class SwitchPhase { None, FadeOut, Silent, FadeIn };
    SwitchPhase switchPhase = SwitchPhase::None;
    Engine engine = Engine::Hardware, targetEngine = Engine::Hardware;
    float switchGain = 1.0f, switchStep = 1.0f;
    int silentLeft = 0;
    bool immediateEngine = true;

    SincResampler down, upL, upR;          // Hi-Fi: host <-> core
    SincResampler downHw, upHwL, upHwR;    // Hardware: host <-> 125 kHz
    analogue::GritInput gritIn;
    analogue::GritOutput gritOutL, gritOutR;
    LoopSettings loops;
    MidiverbCore<HardwareWord> coreInt;
    MidiverbCore<float> coreFloat;

    std::vector<float> fifoL, fifoR;
    int64_t fifoMask = 0, readPos = 0, writePos = 0;
    int latency = 0;
};

} // namespace bv
