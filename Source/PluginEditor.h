// Bloom Verb. Copyright (C) 2026 Blush Audio.
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
// Bloom Verb front panel, in the style of the Midiverb II: knobs with tick rings, OVLD and
// SIGNAL LEDs, a blue 7-segment program display (with a 14-segment readout line: the program's
// name, or for 3 s after a knob is turned, that knob's value), an interlocked pair of in/out push buttons for
// the engine (Hardware / Hi-Fi), and an RMX16-style 0-9 program keypad (white keys, a blue LED above each).
// Laid out on a fixed 1040 x 200 design grid and scaled to the window (fixed aspect ratio).

#include "PluginProcessor.h"
#include "gui/PanelParts.h"

class BloomVerbEditor final : public juce::AudioProcessorEditor,
                              private juce::Timer
{
public:
    explicit BloomVerbEditor (BloomVerbProcessor&);
    ~BloomVerbEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    static constexpr int kDesignWidth = 1040;
    static constexpr int kDesignHeight = 200;

private:
    void timerCallback() override;
    void refreshFromParameters();
    void updateReadout();
    juce::String knobReadout (int knob) const;
    void setProgram (int index);

    /** Design-grid rectangle -> current window coordinates. */
    juce::Rectangle<int> scaled (float x, float y, float w, float h) const;

    BloomVerbProcessor& audioProcessor;
    bv::gui::PanelLookAndFeel lookAndFeel;
    juce::Image wordmark;
    juce::Image brushed;   // panel grain, made once at twice the design size

    // Knobs
    juce::Slider inputKnob, mixKnob, decayKnob, dampingKnob;
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    std::unique_ptr<SliderAttachment> inputAttachment, mixAttachment, decayAttachment, dampingAttachment;

    // Indicators
    bv::gui::Led clipLed { bv::gui::colours::ledRed }, signalLed { bv::gui::colours::ledGreen };
    bv::gui::SevenSegmentDisplay display;

    // Engine: interlocked Hardware / Hi-Fi push buttons, each with a blue LED above it
    bv::gui::LatchButton hardwareButton, hifiButton;
    bv::gui::Led hardwareLed { bv::gui::colours::segmentOn, true }, hifiLed { bv::gui::colours::segmentOn, true };

    // Program keypad 40..49, each key with a rectangular LED above it
    std::array<juce::TextButton, 10> programKeys;
    std::array<std::unique_ptr<bv::gui::Led>, 10> programLeds;

    std::unique_ptr<juce::ParameterAttachment> programAttachment, engineAttachment;

    int program = (int) bv::Program::Bloom1_45;
    int engine = 0;
    int clipHoldTicks = 0, signalHoldTicks = 0;

    // Display readout: the knob last turned on the panel (-1: the program), shown until 'readoutUntil'.
    static constexpr juce::uint32 kReadoutHoldMs = 3000;
    int readoutKnob = -1;
    juce::uint32 readoutUntil = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BloomVerbEditor)
};
