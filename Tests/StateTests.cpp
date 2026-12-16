// Bloom Verb. Copyright (C) 2026 Blush Audio.
// SPDX-License-Identifier: GPL-3.0-or-later

// Saved-session tests: sessions saved by older versions must still load (TODO 10).
//
// The fixture below is the exact state saved by the plugin as it was before PR #5 (commit
// 6c5f053), with Input Gain +12 dB, Output Gain -9 dB and the since-removed Input Source,
// External Feedback and Clear Memory parameters. Checks:
//   1. It loads: program, engine and mix are restored; the removed parameters are ignored, and
//      the new ones (Input, Decay, Damping) take their defaults. In particular the old Input Gain
//      must not leak into the new Input knob.
//   2. It sounds like a fresh instance set to the same program, engine and mix (unity gain).
//   3. A new instance starts with Mix at 100 %, and the Input knob has unity gain at its centre.
//   4. Version 1 sessions (no stateVersion; program list started at 45) still move up by five.

#include "PluginProcessor.h"

#include <cmath>
#include <cstdio>
#include <memory>
#include <random>

namespace
{

int failures = 0;

void check (bool ok, const char* what)
{
    std::printf ("%s  %s\n", ok ? "PASS" : "FAIL", what);
    if (! ok) ++failures;
}

constexpr const char* kSessionBeforePR5 = R"(<?xml version="1.0" encoding="UTF-8"?>
<BloomVerb stateVersion="2">
  <PARAM id="clearOnChange" value="1.0"/>
  <PARAM id="engine" value="1.0"/>
  <PARAM id="feedback" value="30.0"/>
  <PARAM id="inputGain" value="12.00000095367432"/>
  <PARAM id="inputSource" value="0.0"/>
  <PARAM id="mix" value="70.0"/>
  <PARAM id="outputGain" value="-9.0"/>
  <PARAM id="program" value="4.0"/>
</BloomVerb>)";

constexpr const char* kSessionVersion1 = R"(<?xml version="1.0" encoding="UTF-8"?>
<BloomVerb>
  <PARAM id="program" value="4.0"/>
  <PARAM id="mix" value="40.0"/>
</BloomVerb>)";

void load (juce::AudioProcessor& p, const char* xmlText)
{
    auto xml = juce::parseXML (juce::String (xmlText));
    juce::MemoryBlock mb;
    juce::AudioProcessor::copyXmlToBinary (*xml, mb);
    p.setStateInformation (mb.getData(), static_cast<int> (mb.getSize()));
}

juce::RangedAudioParameter* param (juce::AudioProcessor& p, const char* id)
{
    for (auto* prm : p.getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (prm); r != nullptr && r->getParameterID() == id)
            return r;
    return nullptr;
}

float plain (juce::AudioProcessor& p, const char* id)
{
    auto* r = param (p, id);
    return r != nullptr ? r->convertFrom0to1 (r->getValue()) : NAN;
}

void set (juce::AudioProcessor& p, const char* id, float value)
{
    auto* r = param (p, id);
    r->setValueNotifyingHost (r->convertTo0to1 (value));
}

bool near (float a, float b) { return std::abs (a - b) < 1.0e-3f; }

/** Two seconds of the same noise burst through a processor; returns the output. */
juce::AudioBuffer<float> render (juce::AudioProcessor& p)
{
    constexpr double rate = 48000.0;
    constexpr int block = 256, blocks = static_cast<int> (2.0 * rate / block);
    p.setPlayConfigDetails (2, 2, rate, block);
    p.prepareToPlay (rate, block);

    juce::AudioBuffer<float> out (2, block * blocks), buf (2, block);
    juce::MidiBuffer midi;
    std::mt19937 rng (7);
    std::uniform_real_distribution<float> noise (-0.3f, 0.3f);
    for (int b = 0; b < blocks; ++b)
    {
        for (int i = 0; i < block; ++i)
        {
            const float x = b * block + i < static_cast<int> (rate / 4) ? noise (rng) : 0.0f;
            buf.setSample (0, i, x);
            buf.setSample (1, i, x);
        }
        p.processBlock (buf, midi);
        for (int ch = 0; ch < 2; ++ch)
            out.copyFrom (ch, b * block, buf, ch, 0, block);
    }
    p.releaseResources();
    return out;
}

} // namespace

int main()
{
    juce::ScopedJuceInitialiser_GUI juceInit;

    // ---- 1. A session saved before PR #5 loads ------------------------------
    // On the heap: each processor holds a RateBridge (~0.5 MB), and Windows stacks are 1 MB.
    auto oldPtr = std::make_unique<BloomVerbProcessor>();
    auto& old = *oldPtr;
    load (old, kSessionBeforePR5);
    char msg[160];
    std::snprintf (msg, sizeof msg, "pre-PR #5 session: program index %.0f, engine %.0f, mix %.1f (want 4, 1, 70)",
                   plain (old, ParamIds::program), plain (old, ParamIds::engine), plain (old, ParamIds::mix));
    check (near (plain (old, ParamIds::program), 4.0f) && near (plain (old, ParamIds::engine), 1.0f)
               && near (plain (old, ParamIds::mix), 70.0f), msg);
    std::snprintf (msg, sizeof msg, "  old Input Gain (+12 dB) ignored: Input %.1f dB (want default 0)", plain (old, ParamIds::input));
    check (near (plain (old, ParamIds::input), 0.0f), msg);
    std::snprintf (msg, sizeof msg, "  new parameters at defaults: Decay %.0f %%, Damping %.0f %%",
                   plain (old, ParamIds::decay), plain (old, ParamIds::damping));
    check (near (plain (old, ParamIds::decay), 100.0f) && near (plain (old, ParamIds::damping), 50.0f), msg);

    // ---- 2. ...and sounds like a fresh instance with the same settings -------
    auto freshPtr = std::make_unique<BloomVerbProcessor>();
    auto& fresh = *freshPtr;
    set (fresh, ParamIds::program, 4.0f);
    set (fresh, ParamIds::engine, 1.0f);
    set (fresh, ParamIds::mix, 70.0f);
    const auto a = render (old);
    const auto b = render (fresh);
    float maxDiff = 0.0f, peak = 0.0f;
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < a.getNumSamples(); ++i)
        {
            maxDiff = std::max (maxDiff, std::abs (a.getSample (ch, i) - b.getSample (ch, i)));
            peak = std::max (peak, std::abs (b.getSample (ch, i)));
        }
    std::snprintf (msg, sizeof msg, "  plays at unity gain: max difference from a fresh instance %.1e (peak %.2f)", maxDiff, peak);
    check (maxDiff == 0.0f && peak > 0.01f, msg);

    // ---- 3. Defaults of a new instance ----------------------------------------
    auto newPtr = std::make_unique<BloomVerbProcessor>();
    const float newMix = plain (*newPtr, ParamIds::mix);
    std::snprintf (msg, sizeof msg, "new instance: Mix %.0f %% (want 100: fully wet on first load)", newMix);
    check (near (newMix, 100.0f), msg);

    // Input: 0 dB (unity) at the knob's centre, -24 and +6 dB at the ends, 0.1 dB steps.
    auto* input = param (*newPtr, ParamIds::input);
    std::snprintf (msg, sizeof msg, "Input knob: centre %.2f dB, quarter %.1f dB, ends %.1f / %.1f dB, default at %.2f of the travel",
                   input->convertFrom0to1 (0.5f), input->convertFrom0to1 (0.25f),
                   input->convertFrom0to1 (0.0f), input->convertFrom0to1 (1.0f), input->getValue());
    check (near (input->convertFrom0to1 (0.5f), 0.0f) && near (input->convertFrom0to1 (0.25f), -12.0f)
               && near (input->convertFrom0to1 (0.0f), -24.0f) && near (input->convertFrom0to1 (1.0f), 6.0f)
               && near (input->getValue(), 0.5f) && near (input->convertTo0to1 (3.0f), 0.75f), msg);

    // ---- 4. Version 1 sessions: program list started at 45 ------------------
    auto v1Ptr = std::make_unique<BloomVerbProcessor>();
    auto& v1 = *v1Ptr;
    load (v1, kSessionVersion1);
    std::snprintf (msg, sizeof msg, "version 1 session: program index %.0f (want 9 = program 49), mix %.1f",
                   plain (v1, ParamIds::program), plain (v1, ParamIds::mix));
    check (near (plain (v1, ParamIds::program), 9.0f) && near (plain (v1, ParamIds::mix), 40.0f), msg);

    std::printf ("\n%s (%d failure%s)\n", failures == 0 ? "ALL PASSED" : "FAILED", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
