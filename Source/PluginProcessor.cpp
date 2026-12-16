// Bloom Verb. Copyright (C) 2026 Blush Audio.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "PluginProcessor.h"
#include "PluginEditor.h"

BloomVerbProcessor::BloomVerbProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "BloomVerb", createParameterLayout())
{
    pProgram  = apvts.getRawParameterValue (ParamIds::program);
    pEngine   = apvts.getRawParameterValue (ParamIds::engine);
    pInput    = apvts.getRawParameterValue (ParamIds::input);
    pMix      = apvts.getRawParameterValue (ParamIds::mix);
    pDecay    = apvts.getRawParameterValue (ParamIds::decay);
    pDamping  = apvts.getRawParameterValue (ParamIds::damping);
}

juce::AudioProcessorValueTreeState::ParameterLayout BloomVerbProcessor::createParameterLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;

    StringArray programs;
    for (auto* n : bv::kProgramNames) programs.add (n);

    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ParamIds::program, 1 }, "Program", programs,
                                                        (int) bv::Program::Bloom1_45));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ParamIds::engine, 1 }, "Engine",
                                                        StringArray { "Hardware", "Hi-Fi" }, 0));
    {
        // Input level into the reverb only (the dry path is taken before it, as on the unit).
        // 0 dB = factory level, bit-exact, at the knob's centre: the left half sweeps -24..0 dB
        // and the right half 0..+6 dB, each linear in dB.
        NormalisableRange<float> range (
            -24.0f, 6.0f,
            [] (float start, float end, float p) { return p < 0.5f ? start * (1.0f - 2.0f * p) : end * (2.0f * p - 1.0f); },
            [] (float start, float end, float v) { return v < 0.0f ? 0.5f * (1.0f - v / start) : 0.5f + 0.5f * v / end; },
            [] (float start, float end, float v) { return juce::jlimit (start, end, std::round (v * 10.0f) / 10.0f); });
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamIds::input, 1 }, "Input", range, 0.0f,
                                                           AudioParameterFloatAttributes().withLabel ("dB")));
    }
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamIds::mix, 1 }, "Mix",
                                                       NormalisableRange<float> (0.0f, 100.0f, 0.1f), 100.0f,   // fully wet on first load
                                                       AudioParameterFloatAttributes().withLabel ("%")));
    {
        // Multiple of the program's factory decay time; 100 % = factory (bit-exact).
        // Only programs with a loop (45, 47, 48, 49) use it; the editor greys it out for the rest.
        NormalisableRange<float> range ((float) (bv::kMinDecay * 100.0), (float) (bv::kMaxDecay * 100.0), 1.0f);
        range.setSkewForCentre (100.0f);
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamIds::decay, 1 }, "Decay", range, 100.0f,
                                                           AudioParameterFloatAttributes().withLabel ("%")));
    }
    {
        // Bloom (45, 49) only: the feedback low-pass pole as a percentage; 50 % = factory (bit-exact).
        // Skewed so the factory setting sits at the knob's centre.
        NormalisableRange<float> range (0.0f, (float) (bv::kMaxDamping * 100.0), 1.0f);
        range.setSkewForCentre (50.0f);
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamIds::damping, 1 }, "Damping", range, 50.0f,
                                                           AudioParameterFloatAttributes().withLabel ("%")));
    }
    return layout;
}

bool BloomVerbProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet();
    const auto out = layouts.getMainOutputChannelSet();
    const auto mono = juce::AudioChannelSet::mono();
    const auto stereo = juce::AudioChannelSet::stereo();

    // Follow the channel: mono -> mono, stereo -> stereo, plus mono -> stereo
    // (a mono track into a stereo insert, as Logic offers). No stereo -> mono.
    return (in == mono && out == mono) || (in == stereo && out == stereo) || (in == mono && out == stereo);
}

void BloomVerbProcessor::prepareToPlay (double sampleRate, int)
{
    bridge.prepare (sampleRate);
    currentProgram = -1;
    setLatencySamples (bridge.getLatencySamples());

    dryDelay.setSize (2, bridge.getLatencySamples() + 1);
    dryDelay.clear();
    dryWritePos = 0;

    mix.reset (sampleRate, 0.05);
    inputGain.reset (sampleRate, 0.05);
    inputGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (pInput->load()));
    mix.setCurrentAndTargetValue (pMix->load() * 0.01f);
}

void BloomVerbProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numIn = getTotalNumInputChannels();
    const int numOut = getTotalNumOutputChannels();
    const int numSamples = buffer.getNumSamples();

    // ---- Block-rate parameters -----------------------------------------------
    const int prog = juce::jlimit (0, (int) bv::Program::count - 1, (int) pProgram->load());
    if (prog != currentProgram)
    {
        // The first program after prepare starts silent; later changes play a transition.
        bridge.setProgram ((bv::Program) prog, currentProgram >= 0);
        currentProgram = prog;
    }

    bridge.setEngine (pEngine->load() > 0.5f ? bv::Engine::HiFi : bv::Engine::Hardware);
    bridge.setLoop (bv::hasDecay ((bv::Program) prog) ? getDecayMultiple() : 1.0,
                    bv::hasDamping ((bv::Program) prog) ? pDamping->load() * 0.01 : 0.5);

    mix.setTargetValue (pMix->load() * 0.01f);
    inputGain.setTargetValue (pInput->load() == 0.0f ? 1.0f : juce::Decibels::decibelsToGain (pInput->load()));

    // ---- Per-sample processing ----------------------------------------------
    const float* inL = buffer.getReadPointer (0);
    const float* inR = numIn > 1 ? buffer.getReadPointer (1) : inL;
    float* outL = buffer.getWritePointer (0);
    float* outR = numOut > 1 ? buffer.getWritePointer (1) : nullptr;

    const int delayLen = dryDelay.getNumSamples();
    float* dryL = dryDelay.getWritePointer (0);
    float* dryR = dryDelay.getWritePointer (1);

    const bool mixMoving = mix.isSmoothing();
    float dryGain = std::cos (mix.getCurrentValue() * juce::MathConstants<float>::halfPi);
    float wetGain = std::sin (mix.getCurrentValue() * juce::MathConstants<float>::halfPi);

    float blockPeak = 0.0f;
    for (int i = 0; i < numSamples; ++i)
    {
        const float xl = inL[i];
        const float xr = inR[i];

        // The Midiverb II is mono in, stereo out. A stereo input is summed into the one
        // engine; on a mono input inR aliases inL, so this is just the input.
        const float mono = 0.5f * (xl + xr) * inputGain.getNextValue();
        blockPeak = std::max (blockPeak, std::abs (mono));

        float wetL, wetR;
        bridge.process (mono, wetL, wetR);

        // Dry signal delayed by the reported latency.
        const int readPos = dryWritePos + 1 == delayLen ? 0 : dryWritePos + 1;
        dryL[dryWritePos] = xl;
        dryR[dryWritePos] = xr;
        const float dl = dryL[readPos];
        const float dr = dryR[readPos];
        dryWritePos = readPos;

        // Equal-power mix. While Mix is still, the gains are the block's constants.
        if (mixMoving)
        {
            const float m = mix.getNextValue();
            dryGain = std::cos (m * juce::MathConstants<float>::halfPi);
            wetGain = std::sin (m * juce::MathConstants<float>::halfPi);
        }

        const float yl = dl * dryGain + wetL * wetGain;
        const float yr = dr * dryGain + wetR * wetGain;

        if (outR != nullptr)
        {
            outL[i] = yl;
            outR[i] = yr;
        }
        else
        {
            outL[i] = 0.5f * (yl + yr);
        }
    }

    if (bridge.takeClipped())
        clipFlag.store (true);

    if (blockPeak > inputPeak.load())
        inputPeak.store (blockPeak);

    for (int ch = std::max (numIn, 2); ch < numOut; ++ch)
        buffer.clear (ch, 0, numSamples);
}

juce::AudioProcessorEditor* BloomVerbProcessor::createEditor()
{
    return new BloomVerbEditor (*this);
}

// State version history:
//   1 (no attribute): Program list was 45..49 (index 0 = program 45).
//   2: Program list is 40..49, so old indices move up by 5.
static constexpr int kStateVersion = 2;
static const juce::Identifier kStateVersionAttr { "stateVersion" };

void BloomVerbProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty (kStateVersionAttr, kStateVersion, nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void BloomVerbProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType()))
        return;

    auto state = juce::ValueTree::fromXml (*xml);
    const int version = state.getProperty (kStateVersionAttr, 1);

    if (version < 2)
    {
        constexpr int kProgramsAddedBefore45 = (int) bv::Program::Bloom1_45;
        for (auto param : state)
            if (param.getProperty ("id").toString() == ParamIds::program)
                param.setProperty ("value", (double) param.getProperty ("value") + kProgramsAddedBefore45, nullptr);
    }

    state.setProperty (kStateVersionAttr, kStateVersion, nullptr);
    apvts.replaceState (state);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new BloomVerbProcessor();
}
