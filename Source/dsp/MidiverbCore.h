// Bloom Verb. Copyright (C) 2026 Blush Audio.
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
// Midiverb II core running programs 40-49 at the native 31 250 Hz rate.

#include "BloomProgram.h"
#include "ReverseProgram.h"
#include "ShortReverseProgram.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace bv
{

/** Index order matches the plugin's "Program" parameter (factory numbers 40..49). */
enum class Program : int
{
    Reverse400_40 = 0,
    Reverse450_41,
    Reverse250_42,
    Reverse200_43,
    Reverse150_44,
    Bloom1_45,
    Reverse500_46,
    ReverseRegen2_47,
    ReverseRegen8_48,
    Bloom2_49,
    count
};

inline constexpr const char* kProgramNames[] = {
    "40 Reverse 400 ms",
    "41 Reverse 450 ms",
    "42 Reverse 250 ms",
    "43 Reverse 200 ms",
    "44 Reverse 150 ms",
    "45 Bloom 1 (8 s)",
    "46 Reverse 500 ms",
    "47 Reverse Regen 2 s",
    "48 Reverse Regen 8 s",
    "49 Bloom 2 (7 s)",
};

/** Programs with a recirculating loop, which the Decay control scales. The others are one-shot. */
inline constexpr bool hasDecay (Program p) noexcept
{
    return p == Program::Bloom1_45 || p == Program::Bloom2_49
        || p == Program::ReverseRegen2_47 || p == Program::ReverseRegen8_48;
}

/** Factory loop gain per pass (low frequencies for Bloom) and loop period in core samples. */
struct LoopSpec
{
    double gain;
    int periodSamples;
};

inline constexpr LoopSpec loopSpec (Program p) noexcept
{
    switch (p)
    {
        case Program::Bloom1_45:
        case Program::Bloom2_49:        return { 0.75, 13585 };   // 15 all-passes (13 583) + loop node + low-pass
        case Program::ReverseRegen2_47: return { 0.25, 11307 + 10 };
        case Program::ReverseRegen8_48: return { 0.75, 11298 + 1 };
        case Program::Reverse400_40:
        case Program::Reverse450_41:
        case Program::Reverse250_42:
        case Program::Reverse200_43:
        case Program::Reverse150_44:
        case Program::Reverse500_46:
        case Program::count:            break;
    }
    return { 0.0, 0 };
}

/** Factory decay time (RT60, low frequencies) implied by the loop, in seconds; 0 for one-shot programs.
    45/49: about 10.4 s; 47: about 1.8 s ("2 s"); 48: about 8.7 s ("8 s"). */
inline double nominalDecaySeconds (Program p) noexcept
{
    const auto s = loopSpec (p);
    if (s.gain <= 0.0) return 0.0;
    return 3.0 * (s.periodSamples / kCoreSampleRate) / -std::log10 (s.gain);
}

/** Decay control range, as a multiple of the factory decay time. */
inline constexpr double kMinDecay = 0.25;
inline constexpr double kMaxDecay = 8.0;
/** Loop gain ceiling, so the longest setting still dies away. */
inline constexpr double kMaxLoopGain = 0.995;
/** Bloom damping range (feedback low-pass pole); the factory value is 0.5. */
inline constexpr double kMaxDamping = 0.9;

/** Programs whose loop has a damping filter (the Damping control). */
inline constexpr bool hasDamping (Program p) noexcept
{
    return p == Program::Bloom1_45 || p == Program::Bloom2_49;
}

/** The loop coefficients that Decay and Damping set, worked out once per change. Every core and
    transition tail that needs them shares one calculation (the maths below includes a 256-point
    integral, so doing it per core on every automated block was costly). */
struct LoopSettings
{
    double decay = 1.0, damping = 0.5;
    int bloomFb = kBloomFeedbackNum, bloomLp = kBloomLowPassNum, regen2 = kRegen2Num, regen8 = kRegen8Num;
    float bloomTrim = 1.0f, regen2Trim = 1.0f, regen8Trim = 1.0f;

    /** Decay as a multiple of the factory time, damping as the Bloom low-pass pole; both clamped.
        1.0 and 0.5 give the factory programs exactly. */
    static LoopSettings make (double decay, double damping) noexcept
    {
        LoopSettings s;
        s.decay = std::clamp (decay, kMinDecay, kMaxDecay);
        s.damping = std::clamp (damping, 0.0, kMaxDamping);
        if (exactlyEqual (s.decay, 1.0) && exactlyEqual (s.damping, 0.5))
            return s;

        const double multiple = s.decay;
        auto gainFor = [multiple] (double factory) { return std::min (std::pow (factory, 1.0 / multiple), kMaxLoopGain); };
        auto q = [] (double c) { return static_cast<int> (std::lrint (c * kLoopQ)); };

        // Bloom: F(z) = 1.5 c z^-1 / (1 - p z^-1), so the low-frequency loop gain is 1.5 c / (1 - p).
        s.bloomLp = q (s.damping);
        const double p = (double) s.bloomLp / kLoopQ;
        s.bloomFb = -q (gainFor (0.75) * (1.0 - p) / 1.5);
        s.regen2  =  q (gainFor (0.25) * 2.0);   // loop gain = coefficient / 2
        s.regen8  =  q (gainFor (0.75));         // loop gain = coefficient

        // Level compensation: a longer loop stores more energy, so the reverb builds up louder
        // on sustained input (up to about +8 dB at the maximum). Trim the input by the ratio of
        // the loops' steady-state gains, so the level stays near factory. Only attenuate.
        static const double factoryBloom = bloomPower (0.25, 0.5);
        s.bloomTrim  = levelTrim (factoryBloom, bloomPower ((double) -s.bloomFb / kLoopQ, p));
        s.regen2Trim = levelTrim (flatPower (0.25), flatPower (s.regen2 / (2.0 * kLoopQ)));
        s.regen8Trim = levelTrim (flatPower (0.75), flatPower ((double) s.regen8 / kLoopQ));
        return s;
    }

    bool sameAs (double decayIn, double dampingIn) const noexcept
    {
        return exactlyEqual (std::clamp (decayIn, kMinDecay, kMaxDecay), decay)
            && exactlyEqual (std::clamp (dampingIn, 0.0, kMaxDamping), damping);
    }

private:
    /** Steady-state power gain of a loop for white noise: the mean over frequency of 1 / (1 - |G|^2).
        Bloom: G(f) = 1.5 c / (1 - p e^-jw) (the all-passes have unit gain). Reverse Regen: G flat. */
    static double flatPower (double g) noexcept { return 1.0 / (1.0 - g * g); }

    static double bloomPower (double c, double p) noexcept
    {
        constexpr int n = 256;
        double sum = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const double w = kPi * (i + 0.5) / n;
            const double den2 = 1.0 + p * p - 2.0 * p * std::cos (w);   // |1 - p e^-jw|^2
            sum += 1.0 / (1.0 - (1.5 * c) * (1.5 * c) / den2);
        }
        return sum / n;
    }

    /** sqrt (factory power / new power), capped at 1. */
    static float levelTrim (double factoryPower, double newPower) noexcept
    {
        return static_cast<float> (std::min (1.0, std::sqrt (factoryPower / newPower)));
    }
};

template <typename Word>
class MidiverbCore
{
public:
    void reset() noexcept { mem.clear(); }
    void setProgram (Program p) noexcept { program = p; }

    /** Take over another core's delay memory, as when the unit changes program without clearing. */
    template <typename Other>
    void copyMemoryFrom (const MidiverbCore<Other>& other) noexcept { mem.copyFrom (other.memory()); }
    const DaspMemory<Word>& memory() const noexcept { return mem; }

    /** Decay as a multiple of the factory decay time (1.0 = factory, bit-exact). Scales the loop
        gain per pass: g = g_factory ^ (1 / multiple), capped at kMaxLoopGain. */
    void setDecay (double multiple) noexcept { setLoops (LoopSettings::make (multiple, loops.damping)); }

    /** Bloom damping: the pole of the feedback low-pass, 0 (none) .. kMaxDamping. The factory
        value is 1/2 (bit-exact). The loop coefficient is rescaled so the low-frequency loop gain
        (and so the Decay time) is unchanged; only how fast the highs die away changes. */
    void setDamping (double pole) noexcept { setLoops (LoopSettings::make (loops.decay, pole)); }

    /** Both at once, already worked out (so several cores can share one calculation). */
    void setLoops (const LoopSettings& s) noexcept { loops = s; }
    const LoopSettings& getLoops() const noexcept { return loops; }

    /** Input gain to apply before this core (1 at Decay 100 %, and for one-shot programs). */
    float inputTrim() const noexcept
    {
        switch (program)
        {
            case Program::Bloom1_45:
            case Program::Bloom2_49:        return loops.bloomTrim;
            case Program::ReverseRegen2_47: return loops.regen2Trim;
            case Program::ReverseRegen8_48: return loops.regen8Trim;
            case Program::Reverse400_40:
            case Program::Reverse450_41:
            case Program::Reverse250_42:
            case Program::Reverse200_43:
            case Program::Reverse150_44:
            case Program::Reverse500_46:
            case Program::count:            break;
        }
        return 1.0f;
    }
    Program getProgram() const noexcept { return program; }

    /** One sample of the machine: mono word in, stereo words out. */
    StereoWord<Word> tick (Word input) noexcept
    {
        StereoWord<Word> out;
        switch (program)
        {
            case Program::Reverse400_40:    out = tickReverse (kReverse400, mem, input); break;
            case Program::Reverse450_41:    out = tickShortReverse (kReverse450, mem, input); break;
            case Program::Reverse250_42:    out = tickShortReverse (kReverse250, mem, input); break;
            case Program::Reverse200_43:    out = tickShortReverse (kReverse200, mem, input); break;
            case Program::Reverse150_44:    out = tickShortReverse (kReverse150, mem, input); break;
            case Program::Bloom1_45:        out = tickBloom (kBloom1, mem, input, loops.bloomFb, loops.bloomLp); break;
            case Program::Bloom2_49:        out = tickBloom (kBloom2, mem, input, loops.bloomFb, loops.bloomLp); break;
            case Program::Reverse500_46:    out = tickReverse (kReverse500, mem, input); break;
            case Program::ReverseRegen2_47: out = tickReverse (kReverseRegen2, mem, input, loops.regen2); break;
            case Program::ReverseRegen8_48: out = tickReverse (kReverseRegen8, mem, input, loops.regen8); break;
            case Program::count:            break;
        }
        mem.advance();
        return out;
    }

private:
    DaspMemory<Word> mem;
    Program program = Program::Bloom1_45;
    LoopSettings loops;
};

static_assert (std::size (kProgramNames) == static_cast<size_t> (Program::count), "one name per program");

} // namespace bv
