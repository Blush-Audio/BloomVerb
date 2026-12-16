// Bloom Verb. Copyright (C) 2026 Blush Audio.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "PluginEditor.h"
#include "BinaryData.h"

using namespace bv::gui;

namespace
{
    // Knob columns on the design grid.
    constexpr float kKnobX[4] = { 290.0f, 372.0f, 454.0f, 536.0f };
    constexpr float kKnobCentreY = 96.0f, kKnobSize = 74.0f;

    // Keypad.
    constexpr float kKeyX0 = 868.0f, kKeySize = 26.0f, kKeyGap = 6.0f;
    constexpr float kKeyRowY[2] = { 62.0f, 112.0f };
    constexpr float kKeyLedH = 4.0f, kKeyLedGap = 4.0f;   // LED strip above each key

    // Engine buttons: Hardware / Hi-Fi side by side, level with the knob centres.
    constexpr float kButtonSize = 26.0f;
    constexpr float kEngineX[2] = { 790.0f, 834.0f };    // centres
    constexpr float kEngineY = kKnobCentreY - kButtonSize * 0.5f;

    // Section titles over the display, the engine buttons and the keypad share one line.
    constexpr float kTitleCentreY = 44.0f;

    // Program display.
    constexpr float kDisplayX = 630.0f, kDisplayY = 56.0f, kDisplayW = 124.0f, kDisplayH = 88.0f;

    float keyX (int column) { return kKeyX0 + (float) column * (kKeySize + kKeyGap); }

    juce::String programLegend (int index)
    {
        // "45 Bloom 1 (8 s)" -> "BLOOM 1 (8 S)"; "47 Reverse Regen 2 s" -> "REV REGEN 2 S" (fits the display)
        return juce::String (bv::kProgramNames[index]).fromFirstOccurrenceOf (" ", false, false).toUpperCase()
                   .replace ("REVERSE REGEN", "REV REGEN");
    }
}

BloomVerbEditor::BloomVerbEditor (BloomVerbProcessor& p)
    : AudioProcessorEditor (&p), audioProcessor (p)
{
    setLookAndFeel (&lookAndFeel);
    wordmark = juce::ImageCache::getFromMemory (BloomVerbAssets::wordmark_png, BloomVerbAssets::wordmark_pngSize);
    brushed = makeBrushedTexture (kDesignWidth * 2, kDesignHeight * 2, 0.04f, 0.02f);

    auto& apvts = audioProcessor.apvts;

    // ---- Knobs ---------------------------------------------------------------
    juce::Slider* knobs[4] = { &inputKnob, &mixKnob, &decayKnob, &dampingKnob };
    for (int i = 0; i < 4; ++i)
    {
        auto* knob = knobs[i];
        knob->setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        knob->setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        knob->setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
        knob->onValueChange = [this, i, knob]
        {
            // Turned on the panel (drag, wheel, double-click): show its value for 3 s. Host
            // automation moves the knob without the mouse on it, and leaves the display alone.
            if (knob->isMouseOverOrDragging())
            {
                readoutKnob = i;
                readoutUntil = juce::Time::getMillisecondCounter() + kReadoutHoldMs;
            }
            updateReadout();
        };
        addAndMakeVisible (knob);
    }
    inputAttachment   = std::make_unique<SliderAttachment> (apvts, ParamIds::input, inputKnob);
    mixAttachment     = std::make_unique<SliderAttachment> (apvts, ParamIds::mix, mixKnob);
    decayAttachment   = std::make_unique<SliderAttachment> (apvts, ParamIds::decay, decayKnob);
    dampingAttachment = std::make_unique<SliderAttachment> (apvts, ParamIds::damping, dampingKnob);

    // ---- Lights, display and engine buttons --------------------------------------
    for (auto* c : std::initializer_list<juce::Component*> { &clipLed, &signalLed, &display,
                                                             &hardwareButton, &hifiButton, &hardwareLed, &hifiLed })
        addAndMakeVisible (c);

    display.onStep = [this] (int delta) { setProgram (juce::jlimit (0, (int) bv::Program::count - 1, program + delta)); };

    // ---- Program keys -----------------------------------------------------------
    for (int i = 0; i < (int) programKeys.size(); ++i)
    {
        auto& key = programKeys[(size_t) i];
        key.setButtonText (juce::String (i));
        key.setTooltip (bv::kProgramNames[i]);
        key.onClick = [this, i] { setProgram (i); };
        addAndMakeVisible (key);

        programLeds[(size_t) i] = std::make_unique<Led> (colours::segmentOn, true);
        addAndMakeVisible (*programLeds[(size_t) i]);
    }

    auto* programParam = apvts.getParameter (ParamIds::program);
    auto* engineParam = apvts.getParameter (ParamIds::engine);

    programAttachment = std::make_unique<juce::ParameterAttachment> (*programParam, [this] (float v)
    {
        program = juce::jlimit (0, (int) bv::Program::count - 1, (int) std::lround (v));
        readoutKnob = -1;   // a program change shows the new program's name at once
        refreshFromParameters();
    });
    engineAttachment = std::make_unique<juce::ParameterAttachment> (*engineParam, [this] (float v)
    {
        engine = (int) std::lround (v);
        refreshFromParameters();
    });

    hardwareButton.onPress = [this] { engineAttachment->setValueAsCompleteGesture (0.0f); };
    hifiButton.onPress     = [this] { engineAttachment->setValueAsCompleteGesture (1.0f); };
    hardwareButton.setTooltip ("Hardware engine: 13-bit core with the analogue circuits");
    hifiButton.setTooltip ("Hi-Fi engine: clean float core, no analogue filtering");

    programAttachment->sendInitialUpdate();
    engineAttachment->sendInitialUpdate();

    // ---- Window: scales with a fixed aspect ratio ------------------------------
    setResizable (true, true);
    setResizeLimits (kDesignWidth * 3 / 4, kDesignHeight * 3 / 4, kDesignWidth * 2, kDesignHeight * 2);
    getConstrainer()->setFixedAspectRatio ((double) kDesignWidth / kDesignHeight);
    setSize (kDesignWidth, kDesignHeight);

    startTimerHz (30);
}

BloomVerbEditor::~BloomVerbEditor()
{
    setLookAndFeel (nullptr);
}

void BloomVerbEditor::setProgram (int index)
{
    programAttachment->setValueAsCompleteGesture ((float) index);
}

juce::String BloomVerbEditor::knobReadout (int knob) const
{
    const auto prog = (bv::Program) program;
    switch (knob)
    {
        case 0: return juce::String::formatted ("INPUT %+.1f dB", inputKnob.getValue());
        case 1: return juce::String::formatted ("MIX %d %%", (int) std::lround (mixKnob.getValue()));
        case 2:
        {
            if (! bv::hasDecay (prog)) return "NO LOOP";
            const double multiple = audioProcessor.getDecayMultiple();
            if (std::pow (bv::loopSpec (prog).gain, 1.0 / multiple) >= bv::kMaxLoopGain) return "DECAY FREEZE";
            return juce::String::formatted ("DECAY %.1f S", bv::nominalDecaySeconds (prog) * multiple);
        }
        case 3:
            return bv::hasDamping (prog) ? juce::String::formatted ("DAMPING %d %%", (int) std::lround (dampingKnob.getValue()))
                                         : juce::String ("BLOOM ONLY");
        default: return {};
    }
}

void BloomVerbEditor::updateReadout()
{
    display.setText (readoutKnob >= 0 ? knobReadout (readoutKnob) : programLegend (program));
}

void BloomVerbEditor::refreshFromParameters()
{
    display.setValue (40 + program);
    updateReadout();

    hardwareButton.setIn (engine == 0);
    hifiButton.setIn (engine == 1);
    hardwareLed.setLit (engine == 0);
    hifiLed.setLit (engine == 1);
    for (int i = 0; i < 10; ++i)
        programLeds[(size_t) i]->setLit (i == program);

    const auto prog = (bv::Program) program;
    const bool decays = bv::hasDecay (prog), damps = bv::hasDamping (prog);
    decayKnob.setEnabled (decays);
    decayKnob.setAlpha (decays ? 1.0f : 0.3f);
    dampingKnob.setEnabled (damps);
    dampingKnob.setAlpha (damps ? 1.0f : 0.3f);

    repaint();
}

juce::Rectangle<int> BloomVerbEditor::scaled (float x, float y, float w, float h) const
{
    const float s = (float) getWidth() / (float) kDesignWidth;
    return juce::Rectangle<float> (x * s, y * s, w * s, h * s).getSmallestIntegerContainer();
}

void BloomVerbEditor::resized()
{
    juce::Slider* knobs[4] = { &inputKnob, &mixKnob, &decayKnob, &dampingKnob };
    for (int i = 0; i < 4; ++i)
        knobs[i]->setBounds (scaled (kKnobX[i] - kKnobSize * 0.5f, kKnobCentreY - kKnobSize * 0.5f, kKnobSize, kKnobSize));

    clipLed.setBounds (scaled (586.0f, 64.0f, 20.0f, 20.0f));
    signalLed.setBounds (scaled (586.0f, 122.0f, 20.0f, 20.0f));

    display.setBounds (scaled (kDisplayX, kDisplayY, kDisplayW, kDisplayH));

    auto placeButton = [this] (bv::gui::LatchButton& button, bv::gui::Led& led, float cx, float y)
    {
        button.setBounds (scaled (cx - kButtonSize * 0.5f, y, kButtonSize, kButtonSize));
        led.setBounds (scaled (cx - kButtonSize * 0.25f, y - kKeyLedGap - kKeyLedH, kButtonSize * 0.5f, kKeyLedH));
    };
    placeButton (hardwareButton, hardwareLed, kEngineX[0], kEngineY);
    placeButton (hifiButton, hifiLed, kEngineX[1], kEngineY);

    for (int i = 0; i < 10; ++i)
    {
        const float x = keyX (i % 5), y = kKeyRowY[i / 5];
        programKeys[(size_t) i].setBounds (scaled (x, y, kKeySize, kKeySize));
        programLeds[(size_t) i]->setBounds (scaled (x + kKeySize * 0.25f, y - kKeyLedGap - kKeyLedH, kKeySize * 0.5f, kKeyLedH));
    }
}

void BloomVerbEditor::paint (juce::Graphics& g)
{
    const float s = (float) getWidth() / (float) kDesignWidth;
    g.addTransform (juce::AffineTransform::scale (s));
    const float W = (float) kDesignWidth, H = (float) kDesignHeight;

    // ---- Panel --------------------------------------------------------------------
    juce::ColourGradient face (colours::panel.brighter (0.06f), 0.0f, 0.0f, colours::panel.darker (0.15f), 0.0f, H, false);
    g.setGradientFill (face);
    g.fillRect (0.0f, 0.0f, W, H);
    g.drawImage (brushed, { 0.0f, 0.0f, W, H });
    g.setColour (colours::panelEdge);
    g.drawLine (0.0f, 1.0f, W, 1.0f, 2.0f);
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.drawLine (0.0f, H - 1.0f, W, H - 1.0f, 2.0f);

    // Rack screws.
    for (auto pt : { juce::Point<float> (14.0f, 18.0f), { 14.0f, H - 18.0f }, { W - 14.0f, 18.0f }, { W - 14.0f, H - 18.0f } })
    {
        g.setColour (juce::Colour (0xff0d0d0e));
        g.fillEllipse (juce::Rectangle<float> (11.0f, 11.0f).withCentre (pt));
        g.setColour (juce::Colour (0xff5a5a5e));
        g.fillEllipse (juce::Rectangle<float> (9.0f, 9.0f).withCentre (pt));
        g.setColour (juce::Colour (0xff1a1a1c));
        g.drawLine ({ pt.translated (-3.5f, 0.0f), pt.translated (3.5f, 0.0f) }, 1.5f);
    }

    // ---- Brand block --------------------------------------------------------------
    if (wordmark.isValid())
    {
        g.setColour (colours::silkscreen);   // the black wordmark, reversed out of the dark panel
        const float w = 168.0f, h = w * (float) wordmark.getHeight() / (float) wordmark.getWidth();
        g.drawImage (wordmark, { 36.0f, 40.0f, w, h }, juce::RectanglePlacement::centred, true);
    }
    g.setColour (colours::silkscreen);
    g.setFont (panelFont (25.0f));
    g.drawText ("BLOOM VERB", juce::Rectangle<float> (36.0f, 104.0f, 190.0f, 28.0f), juce::Justification::centredLeft);
    g.setColour (colours::accent);
    g.fillRect (36.0f, 134.0f, 168.0f, 2.0f);
    g.setColour (colours::dimText);
    g.setFont (panelFont (9.5f, false));
    g.drawText ("DIGITAL REVERB  /  PROGRAMS 40-49", juce::Rectangle<float> (36.0f, 141.0f, 190.0f, 14.0f), juce::Justification::centredLeft);

    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.drawLine (240.0f, 28.0f, 240.0f, H - 28.0f, 1.0f);

    // ---- Knob legends (their values show in the display while they're turned) -------
    const auto prog = (bv::Program) program;
    const bool active[4] = { true, true, bv::hasDecay (prog), bv::hasDamping (prog) };
    const juce::String legends[4] = { "INPUT", "MIX", "DECAY", "DAMPING" };

    for (int i = 0; i < 4; ++i)
    {
        const auto col = juce::Rectangle<float> (kKnobX[i] - 40.0f, 0.0f, 80.0f, H);
        g.setColour (colours::silkscreen.withAlpha (active[i] ? 1.0f : 0.35f));
        g.setFont (panelFont (13.0f));
        g.drawText (legends[i], col.withY (30.0f).withHeight (16.0f), juce::Justification::centred);
    }

    // ---- LED legends ----------------------------------------------------------------
    g.setColour (colours::silkscreen);
    g.setFont (panelFont (10.0f));
    g.drawText ("OVLD", juce::Rectangle<float> (566.0f, 48.0f, 60.0f, 14.0f), juce::Justification::centred);
    g.drawText ("SIGNAL", juce::Rectangle<float> (566.0f, 106.0f, 60.0f, 14.0f), juce::Justification::centred);

    // ---- Display legends ----------------------------------------------------------
    g.setFont (panelFont (10.0f));
    g.drawText ("PROGRAM", juce::Rectangle<float> (kDisplayX, kTitleCentreY - 7.0f, kDisplayW, 14.0f), juce::Justification::centred);

    // ---- Button legends: titles above, names under each button --------------------
    g.setColour (colours::silkscreen);
    g.setFont (panelFont (10.0f));
    const float engineMid = (kEngineX[0] + kEngineX[1]) * 0.5f;
    g.drawText ("ENGINE", juce::Rectangle<float> (engineMid - 40.0f, kTitleCentreY - 7.0f, 80.0f, 14.0f), juce::Justification::centred);
    g.setFont (panelFont (7.5f, false));
    g.drawText ("HARDWARE", juce::Rectangle<float> (kEngineX[0] - 24.0f, kEngineY + kButtonSize + 3.0f, 48.0f, 11.0f), juce::Justification::centred);
    g.drawText ("HI-FI", juce::Rectangle<float> (kEngineX[1] - 24.0f, kEngineY + kButtonSize + 3.0f, 48.0f, 11.0f), juce::Justification::centred);

    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.drawLine (860.0f, 28.0f, 860.0f, H - 28.0f, 1.0f);

    // ---- Keypad group legends, printed over and under the keys --------------------
    auto bracket = [&g] (float x0, float x1, float y, const juce::String& text)
    {
        g.setFont (panelFont (8.5f, false));
        const float tw = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), text) + 8.0f;
        const float mid = (x0 + x1) * 0.5f;
        if (x1 - x0 > tw + 6.0f)
        {
            g.drawLine (x0, y, mid - tw * 0.5f, y, 1.0f);
            g.drawLine (mid + tw * 0.5f, y, x1, y, 1.0f);
        }
        g.drawText (text, juce::Rectangle<float> (mid - 40.0f, y - 7.0f, 80.0f, 14.0f), juce::Justification::centred);
    };

    g.setColour (colours::silkscreen.withAlpha (0.85f));
    bracket (keyX (0), keyX (4) + kKeySize, kTitleCentreY, "REVERSE");
    const float under = kKeyRowY[1] + kKeySize + 10.0f;
    bracket (keyX (0), keyX (0) + kKeySize, under, "BLOOM");
    bracket (keyX (1), keyX (1) + kKeySize, under, "REV");
    bracket (keyX (2), keyX (3) + kKeySize, under, "REGEN");
    bracket (keyX (4), keyX (4) + kKeySize, under, "BLOOM");
}

void BloomVerbEditor::timerCallback()
{
    // Back to the program's name 3 s after the last knob turn.
    if (readoutKnob >= 0 && (juce::int32) (juce::Time::getMillisecondCounter() - readoutUntil) >= 0)
    {
        readoutKnob = -1;
        updateReadout();
    }

    // Clip light: lit when either converter clipped recently (~300 ms hold).
    if (audioProcessor.takeClipFlag()) clipHoldTicks = 9;
    else if (clipHoldTicks > 0) --clipHoldTicks;
    clipLed.setLit (clipHoldTicks > 0);

    // Signal light: input into the reverb above -40 dBFS (~150 ms hold).
    if (audioProcessor.takeInputPeak() > 0.01f) signalHoldTicks = 5;
    else if (signalHoldTicks > 0) --signalHoldTicks;
    signalLed.setLit (signalHoldTicks > 0);
}
