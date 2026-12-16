// Bloom Verb. Copyright (C) 2026 Blush Audio.
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "dsp/RateBridge.h"

namespace ParamIds
{
    inline constexpr const char* program = "program";
    inline constexpr const char* engine  = "engine";
    inline constexpr const char* input   = "input";
    inline constexpr const char* mix     = "mix";
    inline constexpr const char* decay   = "decay";
    inline constexpr const char* damping = "damping";
}

class BloomVerbProcessor final : public juce::AudioProcessor
{
public:
    BloomVerbProcessor();
    ~BloomVerbProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 15.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    /** The program currently selected (for the editor). */
    bv::Program getSelectedProgram() const noexcept
    {
        return (bv::Program) juce::jlimit (0, (int) bv::Program::count - 1, (int) pProgram->load());
    }

    /** Peak input level (into the reverb) since the editor last asked (for the signal light). */
    float takeInputPeak() noexcept { return inputPeak.exchange (0.0f); }

    /** True if the converters clipped since the editor last asked (for the clip light). */
    bool takeClipFlag() noexcept { return clipFlag.exchange (false); }

    /** Current Decay setting as a multiple of the factory decay time. */
    double getDecayMultiple() const noexcept { return pDecay->load() * 0.01; }

    juce::AudioProcessorValueTreeState apvts;

private:
    bv::RateBridge bridge;

    std::atomic<float>* pProgram = nullptr;
    std::atomic<float>* pEngine = nullptr;
    std::atomic<float>* pInput = nullptr;
    std::atomic<float>* pMix = nullptr;
    std::atomic<float>* pDecay = nullptr;
    std::atomic<float>* pDamping = nullptr;

    int currentProgram = -1;

    juce::SmoothedValue<float> mix, inputGain;
    std::atomic<bool> clipFlag { false };
    std::atomic<float> inputPeak { 0.0f };

    // Dry path delayed by the bridge latency so dry and wet stay aligned.
    juce::AudioBuffer<float> dryDelay;
    int dryWritePos = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BloomVerbProcessor)
};
