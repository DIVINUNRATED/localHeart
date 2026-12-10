#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

// Icônes dessinées (24 x 24) et petits outils communs à l'interface
namespace icons
{
    inline juce::String u8 (const char* s) { return juce::String::fromUTF8 (s); }
    inline bool cmd (const juce::ModifierKeys& m) { return m.isCommandDown() || m.isCtrlDown(); }

    // --- Icônes ---------------------------------------------------------------
    inline juce::Path selectIcon()
    {
        juce::Path p;
        p.addRectangle (3.0f, 3.0f, 13.0f, 13.0f);
        p.startNewSubPath (12, 12); p.lineTo (21, 21);
        p.startNewSubPath (13, 19); p.lineTo (12, 12); p.lineTo (19, 13);
        return p;
    }
    inline juce::Path pencilIcon()
    {
        juce::Path p;
        p.startNewSubPath (4, 20); p.lineTo (5, 15); p.lineTo (16, 4); p.lineTo (20, 8); p.lineTo (9, 19); p.closeSubPath();
        p.startNewSubPath (13.5f, 6.5f); p.lineTo (17.5f, 10.5f);
        return p;
    }
    inline juce::Path scissorsIcon()
    {
        juce::Path p;
        p.addEllipse (3, 14, 6, 6); p.addEllipse (3, 4, 6, 6);
        p.startNewSubPath (8.2f, 8.5f); p.lineTo (21, 17);
        p.startNewSubPath (8.2f, 15.5f); p.lineTo (21, 7);
        return p;
    }
    inline juce::Path chopIcon()
    {
        juce::Path p;
        p.addRectangle (3.0f, 8.0f, 18.0f, 8.0f);
        p.startNewSubPath (9, 5); p.lineTo (9, 19);
        p.startNewSubPath (15, 5); p.lineTo (15, 19);
        return p;
    }
    inline juce::Path stretchIcon()
    {
        juce::Path p;
        p.startNewSubPath (3, 12); p.lineTo (21, 12);
        p.startNewSubPath (7, 8); p.lineTo (3, 12); p.lineTo (7, 16);
        p.startNewSubPath (17, 8); p.lineTo (21, 12); p.lineTo (17, 16);
        return p;
    }
    inline juce::Path loopIcon()
    {
        juce::Path p;
        p.addCentredArc (12, 12, 8, 6, 0.0f, 0.4f, juce::MathConstants<float>::pi - 0.4f, true);
        p.addCentredArc (12, 12, 8, 6, 0.0f, juce::MathConstants<float>::pi + 0.4f, juce::MathConstants<float>::twoPi - 0.4f, true);
        p.startNewSubPath (17, 4); p.lineTo (20, 7); p.lineTo (16, 9);
        p.startNewSubPath (7, 20); p.lineTo (4, 17); p.lineTo (8, 15);
        return p;
    }
    inline juce::Path zoomIcon (bool in)
    {
        juce::Path p;
        p.addEllipse (3, 3, 13, 13);
        p.startNewSubPath (14, 14); p.lineTo (21, 21);
        p.startNewSubPath (6.5f, 9.5f); p.lineTo (12.5f, 9.5f);
        if (in) { p.startNewSubPath (9.5f, 6.5f); p.lineTo (9.5f, 12.5f); }
        return p;
    }
    inline juce::Path fitIcon()
    {
        juce::Path p;
        p.startNewSubPath (7, 4); p.lineTo (3, 4); p.lineTo (3, 20); p.lineTo (7, 20);
        p.startNewSubPath (17, 4); p.lineTo (21, 4); p.lineTo (21, 20); p.lineTo (17, 20);
        p.startNewSubPath (8, 12); p.lineTo (16, 12);
        return p;
    }

    inline juce::Path brushIcon()
    {
        juce::Path p;
        p.startNewSubPath (20, 3); p.lineTo (10, 13);
        p.startNewSubPath (11, 12); p.lineTo (13, 14);
        p.startNewSubPath (9, 14); p.cubicTo (5, 14, 6, 19, 3, 21); p.cubicTo (8, 21, 11, 19, 11, 16); p.closeSubPath();
        return p;
    }
    inline juce::Path eraserIcon()
    {
        juce::Path p;
        p.startNewSubPath (9, 20); p.lineTo (3, 14); p.lineTo (13, 4); p.lineTo (20, 11); p.lineTo (11, 20); p.closeSubPath();
        p.startNewSubPath (8, 9); p.lineTo (15, 16);
        p.startNewSubPath (9, 20); p.lineTo (21, 20);
        return p;
    }
    inline juce::Path playIcon()     { juce::Path p; p.addTriangle (7, 4, 7, 20, 20, 12); return p; }
    inline juce::Path pauseIcon()    { juce::Path p; p.addRectangle (6.0f, 4.0f, 4.0f, 16.0f); p.addRectangle (14.0f, 4.0f, 4.0f, 16.0f); return p; }
    inline juce::Path stopIcon()     { juce::Path p; p.addRectangle (6.0f, 6.0f, 12.0f, 12.0f); return p; }
    inline juce::Path recordIcon()   { juce::Path p; p.addEllipse (6.0f, 6.0f, 12.0f, 12.0f); return p; }
    inline juce::Path metronomeIcon()
    {
        juce::Path p;
        p.startNewSubPath (9, 3); p.lineTo (15, 3); p.lineTo (19, 21); p.lineTo (5, 21); p.closeSubPath();
        p.startNewSubPath (12, 17); p.lineTo (18, 6);
        p.startNewSubPath (7, 15); p.lineTo (17, 15);
        return p;
    }
    inline juce::Path gearIcon()
    {
        juce::Path p;
        for (int i = 0; i < 8; ++i)
        {
            const float a = i * juce::MathConstants<float>::twoPi / 8.0f;
            p.startNewSubPath (12 + std::cos (a) * 6.5f, 12 + std::sin (a) * 6.5f);
            p.lineTo (12 + std::cos (a) * 10.0f, 12 + std::sin (a) * 10.0f);
        }
        p.addEllipse (5.5f, 5.5f, 13.0f, 13.0f);
        p.addEllipse (9.5f, 9.5f, 5.0f, 5.0f);
        return p;
    }
    inline juce::Path playlistIcon()
    {
        juce::Path p;
        p.addRectangle (3.0f, 4.0f, 9.0f, 5.0f); p.addRectangle (13.0f, 4.0f, 8.0f, 5.0f);
        p.addRectangle (6.0f, 11.0f, 11.0f, 5.0f);
        p.addRectangle (3.0f, 18.0f, 6.0f, 3.0f); p.addRectangle (11.0f, 18.0f, 10.0f, 3.0f);
        return p;
    }
    inline juce::Path rackIcon()
    {
        juce::Path p;
        for (int r = 0; r < 4; ++r)
        {
            p.addRectangle (3.0f, 4.0f + r * 4.5f, 5.0f, 3.0f);
            for (int c = 0; c < 4; ++c) p.addRectangle (10.0f + c * 3.0f, 4.0f + r * 4.5f, 2.0f, 3.0f);
        }
        return p;
    }
    inline juce::Path pianoIcon()
    {
        juce::Path p;
        p.addRectangle (3.0f, 4.0f, 18.0f, 16.0f);
        for (int i = 1; i < 6; ++i) { p.startNewSubPath (3.0f + i * 3.0f, 12.0f); p.lineTo (3.0f + i * 3.0f, 20.0f); }
        for (int i : { 1, 2, 4, 5 }) p.addRectangle (2.0f + i * 3.0f, 4.0f, 2.0f, 8.0f);
        return p;
    }
    inline juce::Path plugIcon()
    {
        juce::Path p;
        p.startNewSubPath (9, 3); p.lineTo (9, 8); p.startNewSubPath (15, 3); p.lineTo (15, 8);
        p.startNewSubPath (6, 8); p.lineTo (18, 8); p.lineTo (18, 12); p.cubicTo (18, 16, 15, 17, 12, 17); p.cubicTo (9, 17, 6, 16, 6, 12); p.closeSubPath();
        p.startNewSubPath (12, 17); p.lineTo (12, 21);
        return p;
    }
    inline juce::Path mixerIcon()
    {
        juce::Path p;
        for (int i = 0; i < 3; ++i)
        {
            const float x = 6.0f + i * 6.0f;
            p.startNewSubPath (x, 3.0f); p.lineTo (x, 21.0f);
            const float y = i == 0 ? 14.0f : i == 1 ? 7.0f : 11.0f;
            p.addRectangle (x - 2.5f, y, 5.0f, 4.0f);
        }
        return p;
    }
    inline juce::Path browserIcon()
    {
        juce::Path p;
        p.startNewSubPath (3, 6); p.lineTo (9, 6); p.lineTo (11, 8); p.lineTo (21, 8); p.lineTo (21, 19); p.lineTo (3, 19); p.closeSubPath();
        p.startNewSubPath (7, 12); p.lineTo (17, 12);
        p.startNewSubPath (7, 15.5f); p.lineTo (14, 15.5f);
        return p;
    }
    inline juce::Path wingIcon()
    {
        juce::Path p;
        p.startNewSubPath (12, 14); p.cubicTo (8, 6, 4, 6, 2, 8); p.cubicTo (5, 9, 6, 12, 12, 14);
        p.startNewSubPath (12, 14); p.cubicTo (16, 6, 20, 6, 22, 8); p.cubicTo (19, 9, 18, 12, 12, 14);
        p.addEllipse (10.0f, 13.0f, 4.0f, 6.0f);
        return p;
    }
    inline juce::Path dragIcon()
    {
        juce::Path p;
        p.startNewSubPath (12, 3); p.lineTo (12, 16);
        p.startNewSubPath (7, 11); p.lineTo (12, 16); p.lineTo (17, 11);
        p.startNewSubPath (4, 20); p.lineTo (20, 20);
        return p;
    }
    inline juce::Path magnetIcon()
    {
        juce::Path p;
        p.startNewSubPath (6, 4); p.lineTo (6, 13); p.cubicTo (6, 21, 18, 21, 18, 13); p.lineTo (18, 4);
        p.startNewSubPath (10, 4); p.lineTo (10, 13); p.cubicTo (10, 16, 14, 16, 14, 13); p.lineTo (14, 4);
        p.startNewSubPath (6, 7); p.lineTo (10, 7); p.startNewSubPath (14, 7); p.lineTo (18, 7);
        return p;
    }

    /** Dessine une icône 24 x 24 dans un rectangle */
    inline void draw (juce::Graphics& g, const juce::Path& icon, juce::Rectangle<float> r, juce::Colour c, bool filled = false, float stroke = 1.6f)
    {
        auto p = icon;
        const float s = juce::jmin (r.getWidth(), r.getHeight()) / 24.0f;
        p.applyTransform (juce::AffineTransform::scale (s).translated (r.getCentreX() - 12.0f * s, r.getCentreY() - 12.0f * s));
        g.setColour (c);
        if (filled) g.fillPath (p);
        else g.strokePath (p, juce::PathStrokeType (stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
}
