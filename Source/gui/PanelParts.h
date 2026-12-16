// Bloom Verb. Copyright (C) 2026 Blush Audio.
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
// Front-panel parts for the Bloom Verb editor, in the style of a late-80s rack unit:
// black knobs with tick rings, latching in/out push buttons, white keys with blue indicator LEDs,
// and a blue 7-segment display.
// Everything draws relative to its own bounds, so the panel scales cleanly.

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <vector>

namespace bv::gui
{

namespace colours
{
    inline const juce::Colour panel       { 0xff1f1f21 };
    inline const juce::Colour panelEdge   { 0xff2c2c2f };
    inline const juce::Colour silkscreen    { 0xffeeeeea };   // the wordmark's white
    inline const juce::Colour dimText       { 0xff8c8c90 };
    inline const juce::Colour ledRed        { 0xffff2a1a };
    inline const juce::Colour ledGreen      { 0xff36e06a };
    inline const juce::Colour segmentOn     { 0xff3fa2ff };   // blue LEDs and display segments
    inline const juce::Colour segmentOff    { 0xff0c1a30 };
    inline const juce::Colour segmentWindow { 0xff040a16 };
    inline const juce::Colour keyCap        { 0xffeeeeea };   // program keys and engine buttons
    inline const juce::Colour keyLegend     { 0xff1a1a1a };
    inline const juce::Colour accent        { 0xff9a5290 };   // Blush mauve
}

/** A brushed-metal finish to lay over the panel, as transparent white and black: fine horizontal
    streaks of slightly lighter and darker metal (up to 'brush' opacity), plus a fine, even
    surface grain (up to 'grain' opacity). Deterministic, so the panel looks the same every time. */
inline juce::Image makeBrushedTexture (int width, int height, float brush, float grain)
{
    juce::Image image (juce::Image::ARGB, width, height, true);
    juce::Image::BitmapData pixels (image, juce::Image::BitmapData::writeOnly);

    uint32_t state = 0x9e3779b9u;
    auto rnd = [&state]   // -1 .. 1
    {
        state = state * 1664525u + 1013904223u;
        return static_cast<float> (state >> 8) / 8388608.0f - 1.0f;
    };

    std::vector<float> row (static_cast<size_t> (width));
    for (int y = 0; y < height; ++y)
    {
        // Each row: long streaks (random values a random 20-140 px apart, joined smoothly),
        // its own overall shade, and a little fine grain.
        const float rowShade = 0.35f * rnd();
        int x = 0;
        float a = rnd();
        while (x < width)
        {
            const int len = 20 + static_cast<int> ((rnd() + 1.0f) * 60.0f);
            const float b = rnd();
            for (int i = 0; i < len && x < width; ++i, ++x)
            {
                const float t = static_cast<float> (i) / static_cast<float> (len);
                const float smooth = t * t * (3.0f - 2.0f * t);
                row[static_cast<size_t> (x)] = rowShade + 0.5f * (a + (b - a) * smooth) + 0.15f * rnd();
            }
            a = b;
        }

        for (int px = 0; px < width; ++px)
        {
            const float v = std::clamp (row[static_cast<size_t> (px)], -1.0f, 1.0f) * brush + rnd() * grain;
            const auto colour = v >= 0.0f ? juce::Colours::white : juce::Colours::black;
            pixels.setPixelColour (px, y, colour.withAlpha (std::min (1.0f, std::abs (v))));
        }
    }
    return image;
}

/** Bold italic panel lettering. */
inline juce::Font panelFont (float height, bool italic = true)
{
    return juce::Font (juce::FontOptions (height, italic ? juce::Font::bold | juce::Font::italic : juce::Font::bold));
}

//==============================================================================
class PanelLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float pos,
                           float startAngle, float endAngle, juce::Slider&) override
    {
        const auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height);
        const float outer = std::min (bounds.getWidth(), bounds.getHeight()) * 0.5f;
        const auto c = bounds.getCentre();
        const float knobR = outer * 0.70f;

        // Tick ring (11 marks).
        g.setColour (colours::silkscreen.withAlpha (0.85f));
        for (int i = 0; i <= 10; ++i)
        {
            const float a = startAngle + (endAngle - startAngle) * (float) i / 10.0f;
            const float r0 = outer * 0.80f, r1 = outer * ((i % 5 == 0) ? 0.98f : 0.92f);
            const auto dir = juce::Point<float> (std::sin (a), -std::cos (a));
            g.drawLine ({ c + dir * r0, c + dir * r1 }, std::max (1.0f, outer * 0.035f));
        }

        // Knob body: dark skirt, ribbed edge, slightly domed cap.
        g.setColour (juce::Colour (0xff0b0b0c));
        g.fillEllipse (juce::Rectangle<float> (knobR * 2.0f, knobR * 2.0f).withCentre (c));

        g.setColour (juce::Colour (0xff2a2a2d));
        const int ribs = 28;
        for (int i = 0; i < ribs; ++i)
        {
            const float a = juce::MathConstants<float>::twoPi * (float) i / (float) ribs;
            const auto dir = juce::Point<float> (std::sin (a), -std::cos (a));
            g.drawLine ({ c + dir * (knobR * 0.80f), c + dir * (knobR * 0.98f) }, std::max (0.8f, knobR * 0.04f));
        }

        const float capR = knobR * 0.74f;
        juce::ColourGradient cap (juce::Colour (0xff3b3b3f), c.x - capR * 0.4f, c.y - capR * 0.6f,
                                  juce::Colour (0xff111113), c.x + capR * 0.5f, c.y + capR * 0.8f, true);
        g.setGradientFill (cap);
        g.fillEllipse (juce::Rectangle<float> (capR * 2.0f, capR * 2.0f).withCentre (c));

        // White pointer line.
        const float a = startAngle + pos * (endAngle - startAngle);
        const auto dir = juce::Point<float> (std::sin (a), -std::cos (a));
        g.setColour (colours::silkscreen);
        g.drawLine ({ c + dir * (capR * 0.25f), c + dir * (knobR * 0.96f) }, std::max (1.5f, knobR * 0.10f));
    }

    /** Program keys: square-edged, matte white caps with a dark gap around them. */
    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&,
                               bool highlighted, bool down) override
    {
        const auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (juce::Colours::black);
        g.fillRect (r.expanded (1.5f));

        const auto face = down ? colours::keyCap.darker (0.18f) : (highlighted ? colours::keyCap.brighter (0.06f) : colours::keyCap);
        g.setGradientFill (juce::ColourGradient (face.brighter (0.08f), r.getX(), r.getY(),
                                                 face.darker (0.12f), r.getX(), r.getBottom(), false));
        g.fillRect (r.reduced (down ? 1.0f : 0.0f));
        g.setColour (juce::Colours::white.withAlpha (0.35f));
        g.drawLine (r.getX() + 1.0f, r.getY() + 1.0f, r.getRight() - 1.0f, r.getY() + 1.0f, 1.0f);
    }

    void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool down) override
    {
        g.setColour (colours::keyLegend);
        g.setFont (panelFont ((float) b.getHeight() * 0.5f, false));
        g.drawText (b.getButtonText(), b.getLocalBounds().translated (0, down ? 1 : 0), juce::Justification::centred, false);
    }
};

//==============================================================================
/** Indicator LED: round with a soft glow when lit, or a small rectangular window (above the keys). */
class Led final : public juce::Component
{
public:
    explicit Led (juce::Colour c, bool rectangular = false) : colour (c), rect (rectangular)
    {
        setInterceptsMouseClicks (false, false);
    }

    void setLit (bool on)
    {
        if (on != lit) { lit = on; repaint(); }
    }

    void paint (juce::Graphics& g) override
    {
        const auto b = getLocalBounds().toFloat();

        if (rect)
        {
            g.setColour (juce::Colours::black);
            g.fillRect (b);
            const auto lens = b.reduced (1.0f);
            g.setColour (lit ? colour : colour.darker (3.0f));
            g.fillRect (lens);
            if (lit)
            {
                g.setColour (juce::Colours::white.withAlpha (0.35f));
                g.fillRect (lens.withHeight (lens.getHeight() * 0.35f));
            }
            return;
        }

        const float d = std::min (b.getWidth(), b.getHeight());
        const auto core = juce::Rectangle<float> (d * 0.5f, d * 0.5f).withCentre (b.getCentre());

        if (lit)
        {
            juce::ColourGradient glow (colour.withAlpha (0.55f), b.getCentreX(), b.getCentreY(),
                                       colour.withAlpha (0.0f), b.getCentreX() + d * 0.5f, b.getCentreY(), true);
            g.setGradientFill (glow);
            g.fillEllipse (juce::Rectangle<float> (d, d).withCentre (b.getCentre()));
        }

        g.setColour (juce::Colours::black);
        g.fillEllipse (core.expanded (d * 0.06f));
        juce::ColourGradient lens (lit ? colour.brighter (0.6f) : colour.darker (2.2f), core.getX() + core.getWidth() * 0.35f, core.getY() + core.getHeight() * 0.3f,
                                   lit ? colour : colour.darker (3.5f), core.getRight(), core.getBottom(), true);
        g.setGradientFill (lens);
        g.fillEllipse (core);
    }

private:
    juce::Colour colour;
    bool rect = false;
    bool lit = false;
};

//==============================================================================
/** Latching in/out push button: a white square cap in a dark collar that sits flush
    with the collar when "in" and stands proud (with a shadow) when "out". Click to press. */
class LatchButton final : public juce::Component,
                          public juce::SettableTooltipClient
{
public:
    std::function<void()> onPress;

    LatchButton() { setMouseCursor (juce::MouseCursor::PointingHandCursor); }

    void setIn (bool isIn)
    {
        if (isIn != in) { in = isIn; repaint(); }
    }

    void mouseDown (const juce::MouseEvent&) override { held = true; repaint(); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        held = false;
        repaint();
        if (getLocalBounds().contains (e.getPosition()) && onPress) onPress();
    }

    void paint (juce::Graphics& g) override
    {
        const auto b = getLocalBounds().toFloat();
        const float u = b.getWidth() / 26.0f;   // design unit

        // Collar.
        g.setColour (juce::Colours::black);
        g.fillRoundedRectangle (b, 2.0f * u);
        g.setColour (juce::Colours::white.withAlpha (0.08f));
        g.drawRoundedRectangle (b.reduced (0.5f), 2.0f * u, 1.0f);

        const bool down = in || held;
        auto cap = b.reduced (3.0f * u);
        if (down)
            cap = cap.reduced (1.0f * u).translated (0.0f, 1.0f * u);
        else
        {
            g.setColour (juce::Colours::black.withAlpha (0.6f));
            g.fillRect (cap.translated (0.0f, 1.5f * u));
        }

        const auto face = down ? colours::keyCap.darker (0.22f) : colours::keyCap;
        g.setGradientFill (juce::ColourGradient (face.brighter (0.06f), cap.getX(), cap.getY(),
                                                 face.darker (0.14f), cap.getX(), cap.getBottom(), false));
        g.fillRect (cap);
        if (! down)
        {
            g.setColour (juce::Colours::white.withAlpha (0.5f));
            g.fillRect (cap.withHeight (1.0f * u));
        }
        else
        {
            g.setColour (juce::Colours::black.withAlpha (0.25f));
            g.fillRect (cap.withHeight (1.2f * u));   // collar's shadow falling on the recessed cap
        }
    }

private:
    bool in = false, held = false;
};

//==============================================================================
/** Two-digit blue 7-segment display in a recessed window. */
class SevenSegmentDisplay final : public juce::Component
{
public:
    std::function<void (int delta)> onStep;   // mouse wheel / drag steps the value

    void setValue (int v)
    {
        if (v != value) { value = v; repaint(); }
    }

    /** The readout line under the digits (14-segment characters: capitals, digits, + - % / ( ) . and a
        lowercase d; other lowercase letters show as capitals). */
    void setText (const juce::String& t)
    {
        if (t != text) { text = t; repaint(); }
    }

    void paint (juce::Graphics& g) override
    {
        const auto b = getLocalBounds().toFloat();
        const float corner = b.getHeight() * 0.06f;

        // Bezel and filter window.
        g.setColour (juce::Colour (0xff0a0a0b));
        g.fillRoundedRectangle (b, corner);
        const auto window = b.reduced (b.getHeight() * 0.08f);
        g.setColour (colours::segmentWindow);
        g.fillRoundedRectangle (window, corner);

        // Two large digits, and under them a line of small 14-segment characters.
        const float pad = window.getHeight() * 0.09f;
        const float textH = window.getHeight() * 0.18f;
        const float digitH = window.getHeight() - textH - pad * 3.0f;
        const float digitW = digitH * 0.55f;
        const float gap = digitW * 0.32f;
        const float totalW = digitW * 2.0f + gap;
        auto origin = juce::Point<float> (window.getCentreX() - totalW * 0.5f, window.getY() + pad);

        drawDigit (g, (value / 10) % 10, { origin.x, origin.y, digitW, digitH });
        drawDigit (g, value % 10, { origin.x + digitW + gap, origin.y, digitW, digitH });

        drawText (g, window.reduced (pad, 0.0f).withTop (window.getBottom() - pad - textH).withHeight (textH));

        // Glass sheen.
        juce::ColourGradient sheen (juce::Colours::white.withAlpha (0.07f), window.getX(), window.getY(),
                                    juce::Colours::transparentWhite, window.getX(), window.getCentreY(), false);
        g.setGradientFill (sheen);
        g.fillRoundedRectangle (window.withHeight (window.getHeight() * 0.5f), corner);
    }

    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
    {
        if (onStep && w.deltaY != 0.0f) onStep (w.deltaY > 0.0f ? 1 : -1);
    }

    void mouseDown (const juce::MouseEvent& e) override { dragStartY = e.position.y; }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        const float step = getHeight() * 0.25f;
        if (onStep && std::abs (e.position.y - dragStartY) > step)
        {
            onStep (e.position.y < dragStartY ? 1 : -1);
            dragStartY = e.position.y;
        }
    }

private:
    void drawDigit (juce::Graphics& g, int d, juce::Rectangle<float> r) const
    {
        //  segments: a top, b top-right, c bottom-right, d bottom, e bottom-left, f top-left, g middle
        static constexpr uint8_t masks[10] = { 0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f };
        const uint8_t m = masks[std::clamp (d, 0, 9)];

        const float t = r.getWidth() * 0.18f;     // segment thickness
        const float w = r.getWidth(), h = r.getHeight();
        const float slant = 0.10f;               // italic lean, as on real LED digits

        auto seg = [&] (float x0, float y0, float x1, float y1, bool on)
        {
            // A hexagonal bar from (x0,y0) to (x1,y1), with pointed ends.
            juce::Path p;
            const bool horizontal = std::abs (y1 - y0) < 1.0e-3f;
            const float ht = t * 0.5f, inset = t * 0.12f;
            if (horizontal)
            {
                p.startNewSubPath (x0 + inset, y0);
                p.lineTo (x0 + inset + ht, y0 - ht);
                p.lineTo (x1 - inset - ht, y1 - ht);
                p.lineTo (x1 - inset, y1);
                p.lineTo (x1 - inset - ht, y1 + ht);
                p.lineTo (x0 + inset + ht, y0 + ht);
            }
            else
            {
                p.startNewSubPath (x0, y0 + inset);
                p.lineTo (x0 + ht, y0 + inset + ht);
                p.lineTo (x1 + ht, y1 - inset - ht);
                p.lineTo (x1, y1 - inset);
                p.lineTo (x1 - ht, y1 - inset - ht);
                p.lineTo (x0 - ht, y0 + inset + ht);
            }
            p.closeSubPath();
            // Lean right: x' = x - slant * y, re-centred, then moved into place.
            p.applyTransform (juce::AffineTransform::shear (-slant, 0.0f).translated (slant * h * 0.5f, 0.0f)
                                                          .translated (r.getX(), r.getY()));
            if (on)
            {
                // Soft LED bloom around lit segments.
                g.setColour (colours::segmentOn.withAlpha (0.18f));
                g.strokePath (p, juce::PathStrokeType (t * 0.9f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                g.setColour (colours::segmentOn);
                g.fillPath (p);
            }
            else
            {
                g.setColour (colours::segmentOff);
                g.fillPath (p);
            }
        };

        const float l = t * 0.5f, rr = w - t * 0.5f, top = t * 0.5f, mid = h * 0.5f, bot = h - t * 0.5f;
        seg (l, top, rr, top, m & 0x01);   // a
        seg (rr, top, rr, mid, m & 0x02);  // b
        seg (rr, mid, rr, bot, m & 0x04);  // c
        seg (l, bot, rr, bot, m & 0x08);   // d
        seg (l, mid, l, bot, m & 0x10);    // e
        seg (l, top, l, mid, m & 0x20);    // f
        seg (l, mid, rr, mid, m & 0x40);   // g
    }

    /** 14-segment character cells, centred. A '.' takes a half-width cell of its own, with a
        large dot, so "+6.0" can't be misread as "+60". Unused cells show their unlit segments. */
    void drawText (juce::Graphics& g, juce::Rectangle<float> area) const
    {
        static constexpr int kCells = 14;
        const float cellW = area.getWidth() / static_cast<float> (kCells);
        const float charH = area.getHeight();
        const float charW = std::min (cellW * 0.80f, charH * 0.62f);
        const float dotW = cellW * 0.5f;

        // Lay out the text: characters one cell wide, points half a cell; at most 14 cells.
        struct Item { uint16_t mask; bool point; };
        std::vector<Item> items;
        float width = 0.0f;
        for (auto c : text)
        {
            const bool point = c == '.';
            const float w = point ? 0.5f : 1.0f;
            if (width + w > static_cast<float> (kCells)) break;
            items.push_back ({ point ? uint16_t (0) : glyph (c), point });
            width += w;
        }

        // Centred: unused whole cells either side show their unlit segments.
        const float start = std::floor ((static_cast<float> (kCells) - width) * 0.5f);
        auto cellX = [&] (float unit) { return area.getX() + cellW * unit; };

        for (int k = 0; k < static_cast<int> (start); ++k)
            drawAlnum (g, 0, { cellX (static_cast<float> (k)) + (cellW - charW) * 0.5f, area.getY(), charW, charH });

        float unit = start;
        for (const auto& item : items)
        {
            if (item.point)
            {
                drawPoint (g, { cellX (unit), area.getY(), dotW, charH }, charW);
                unit += 0.5f;
            }
            else
            {
                drawAlnum (g, item.mask, { cellX (unit) + (cellW - charW) * 0.5f, area.getY(), charW, charH });
                unit += 1.0f;
            }
        }

        for (int k = static_cast<int> (std::ceil (unit)); k < kCells; ++k)
            drawAlnum (g, 0, { cellX (static_cast<float> (k)) + (cellW - charW) * 0.5f, area.getY(), charW, charH });
    }

    /** A decimal point, lit, centred at the foot of its half-width cell. */
    static void drawPoint (juce::Graphics& g, juce::Rectangle<float> cell, float charW)
    {
        const float d = charW * 0.30f;
        const auto dot = juce::Rectangle<float> (d, d).withCentre ({ cell.getCentreX(), cell.getBottom() - d * 0.5f });
        g.setColour (colours::segmentOn.withAlpha (0.18f));
        g.fillEllipse (dot.expanded (d * 0.35f));
        g.setColour (colours::segmentOn);
        g.fillEllipse (dot);
    }

    // Segment bits: 0 a (top), 1 b, 2 c (right), 3 d (bottom), 4 e, 5 f (left), 6 g1, 7 g2 (middle
    // halves), 8 h (diagonal to top left), 9 i (upper centre), 10 j (diagonal to top right),
    // 11 l (diagonal to bottom left), 12 m (lower centre), 13 n (diagonal to bottom right).
    static uint16_t glyph (juce::juce_wchar c)
    {
        // Lowercase letters with their own form (the 'd' of dB); others show as capitals.
        if (c == 'd') return 2 | 4 | 8 | 16 | 64 | 128;   // b c d e g1 g2
        c = juce::CharacterFunctions::toUpperCase (c);

        enum : uint16_t { a = 1, b = 2, c_ = 4, d = 8, e = 16, f = 32, g1 = 64, g2 = 128,
                          h = 256, i = 512, j = 1024, l = 2048, m = 4096, n = 8192 };
        switch (c)
        {
            case '0': return a | b | c_ | d | e | f | j | l;
            case '1': return b | c_ | j;
            case '2': return a | b | g1 | g2 | e | d;
            case '3': return a | b | g2 | c_ | d;
            case '4': return f | g1 | g2 | b | c_;
            case '5': return a | f | g1 | g2 | c_ | d;
            case '6': return a | f | e | d | c_ | g1 | g2;
            case '7': return a | b | c_;
            case '8': return a | b | c_ | d | e | f | g1 | g2;
            case '9': return a | b | c_ | d | f | g1 | g2;
            case 'A': return a | b | c_ | e | f | g1 | g2;
            case 'B': return a | b | c_ | d | g2 | i | m;
            case 'C': return a | d | e | f;
            case 'D': return a | b | c_ | d | i | m;
            case 'E': return a | d | e | f | g1;
            case 'F': return a | e | f | g1;
            case 'G': return a | c_ | d | e | f | g2;
            case 'H': return b | c_ | e | f | g1 | g2;
            case 'I': return a | d | i | m;
            case 'J': return b | c_ | d | e;
            case 'K': return e | f | g1 | j | n;
            case 'L': return d | e | f;
            case 'M': return b | c_ | e | f | h | j;
            case 'N': return b | c_ | e | f | h | n;
            case 'O': return a | b | c_ | d | e | f;
            case 'P': return a | b | e | f | g1 | g2;
            case 'Q': return a | b | c_ | d | e | f | n;
            case 'R': return a | b | e | f | g1 | g2 | n;
            case 'S': return a | f | g1 | n | d;    // the diagonal tells it apart from 5
            case 'T': return a | i | m;
            case 'U': return b | c_ | d | e | f;
            case 'V': return e | f | l | j;
            case 'W': return b | c_ | e | f | l | n;
            case 'X': return h | j | l | n;
            case 'Y': return h | j | m;
            case 'Z': return a | d | j | l;
            case '+': return g1 | g2 | i | m;
            case '-': return g1 | g2;
            case '%': return f | c_ | j | l | g1 | g2;
            case '/': return j | l;
            case '(': return j | n;
            case ')': return h | l;
            default:  return 0;
        }
    }

    void drawAlnum (juce::Graphics& g, uint16_t mask, juce::Rectangle<float> r) const
    {
        const float w = r.getWidth(), h = r.getHeight();
        const float t = w * 0.15f;                // stroke width
        const float slant = 0.10f;
        const float l = t * 0.5f, rr = w - t * 0.5f, top = t * 0.5f, mid = h * 0.5f, bot = h - t * 0.5f, cx = w * 0.5f;
        const float gapS = t * 0.75f;            // gap where segments meet

        struct Seg { float x0, y0, x1, y1; };
        const Seg segs[14] = {
            { l + gapS, top, rr - gapS, top },           // a
            { rr, top + gapS, rr, mid - gapS },          // b
            { rr, mid + gapS, rr, bot - gapS },          // c
            { l + gapS, bot, rr - gapS, bot },           // d
            { l, mid + gapS, l, bot - gapS },            // e
            { l, top + gapS, l, mid - gapS },            // f
            { l + gapS, mid, cx - gapS * 0.5f, mid },    // g1
            { cx + gapS * 0.5f, mid, rr - gapS, mid },   // g2
            { l + gapS, top + gapS, cx - gapS * 0.6f, mid - gapS },   // h
            { cx, top + gapS, cx, mid - gapS },          // i
            { rr - gapS, top + gapS, cx + gapS * 0.6f, mid - gapS },  // j
            { cx - gapS * 0.6f, mid + gapS, l + gapS, bot - gapS },   // l
            { cx, mid + gapS, cx, bot - gapS },          // m
            { cx + gapS * 0.6f, mid + gapS, rr - gapS, bot - gapS },  // n
        };

        const auto lean = juce::AffineTransform::shear (-slant, 0.0f).translated (slant * h * 0.5f, 0.0f)
                                                    .translated (r.getX(), r.getY());
        const juce::PathStrokeType stroke (t, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded);

        juce::Path lit, unlit;
        for (int k = 0; k < 14; ++k)
        {
            juce::Path p;
            p.startNewSubPath (segs[k].x0, segs[k].y0);
            p.lineTo (segs[k].x1, segs[k].y1);
            (mask & (1u << k) ? lit : unlit).addPath (p);
        }
        g.setColour (colours::segmentOff.withAlpha (0.55f));   // fainter than the digits' ghosts: small text reads better
        g.strokePath (unlit, stroke, lean);

        g.setColour (colours::segmentOn.withAlpha (0.18f));
        g.strokePath (lit, juce::PathStrokeType (t * 2.0f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded), lean);
        g.setColour (colours::segmentOn);
        g.strokePath (lit, stroke, lean);
    }

    int value = 45;
    juce::String text;
    float dragStartY = 0.0f;
};

} // namespace bv::gui
