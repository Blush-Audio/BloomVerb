// Bloom Verb. Copyright (C) 2026 Blush Audio.
// SPDX-License-Identifier: GPL-3.0-or-later

// Renders the Bloom Verb editor to a PNG, without a host. Developer tool for GUI review.
// Usage: BloomVerbSnapshot out.png [program index 0-9] [engine 0/1] [scale] ["display readout"]
// The optional readout replaces the display's text line, to review a knob readout without a mouse.
#include "PluginProcessor.h"
#include "gui/PanelParts.h"

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;

    if (argc < 2)
    {
        std::fprintf (stderr, "usage: %s out.png [program 0-9] [engine 0/1] [scale] [readout]\n", argv[0]);
        return 1;
    }

    BloomVerbProcessor processor;
    auto setParam = [&processor] (const char* id, float value)
    {
        if (auto* p = processor.apvts.getParameter (id))
            p->setValueNotifyingHost (p->convertTo0to1 (value));
    };
    if (argc > 2) setParam (ParamIds::program, (float) std::atoi (argv[2]));
    if (argc > 3) setParam (ParamIds::engine, (float) std::atoi (argv[3]));
    const float scale = argc > 4 ? (float) std::atof (argv[4]) : 2.0f;

    std::unique_ptr<juce::AudioProcessorEditor> editor (processor.createEditor());
    if (argc > 5)
        for (auto* child : editor->getChildren())
            if (auto* display = dynamic_cast<::bv::gui::SevenSegmentDisplay*> (child))
                display->setText (argv[5]);

    const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, scale);
    juce::File out (juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]));
    out.deleteFile();
    juce::FileOutputStream stream (out);
    if (! stream.openedOk() || ! juce::PNGImageFormat().writeImageToStream (image, stream))
    {
        std::fprintf (stderr, "could not write %s\n", argv[1]);
        return 1;
    }
    std::printf ("wrote %s (%dx%d)\n", out.getFullPathName().toRawUTF8(), image.getWidth(), image.getHeight());
    return 0;
}
