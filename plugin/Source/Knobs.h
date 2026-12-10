#pragma once
// Potards et petits éléments « matériel » : corps sombre avec reflet, repère, arc de la valeur.
#include <juce_gui_basics/juce_gui_basics.h>
#include "Theme.h"

namespace knobs
{
/** Dessine un potard dans r. norm 0..1 ; bipolar : l'arc part du milieu */
inline void draw (juce::Graphics& g, juce::Rectangle<float> r, float norm, bool bipolar, juce::Colour accent, bool hot = false)
{
    using namespace theme;
    const float d = juce::jmin (r.getWidth(), r.getHeight());
    auto c = r.withSizeKeepingCentre (d, d).reduced (d * 0.06f);
    const float a0 = juce::MathConstants<float>::pi * 1.25f, a1 = juce::MathConstants<float>::pi * 2.75f;
    const float ang = a0 + juce::jlimit (0.0f, 1.0f, norm) * (a1 - a0);
    const auto ctr = c.getCentre();
    const float rad = c.getWidth() * 0.5f;

    // Piste de l'arc
    juce::Path track;
    track.addCentredArc (ctr.x, ctr.y, rad, rad, 0.0f, a0, a1, true);
    g.setColour (recessCol);
    g.strokePath (track, juce::PathStrokeType (juce::jmax (2.0f, d * 0.08f), juce::PathStrokeType::curved, juce::PathStrokeType::butt));
    juce::Path val;
    const float from = bipolar ? (a0 + a1) * 0.5f : a0;
    val.addCentredArc (ctr.x, ctr.y, rad, rad, 0.0f, juce::jmin (from, ang), juce::jmax (from, ang), true);
    g.setColour (accent.withAlpha (hot ? 1.0f : 0.85f));
    g.strokePath (val, juce::PathStrokeType (juce::jmax (2.0f, d * 0.08f), juce::PathStrokeType::curved, juce::PathStrokeType::butt));

    // Corps : jupe, puis capuchon avec reflet
    auto body = c.reduced (d * 0.12f);
    g.setColour (juce::Colours::black.withAlpha (0.55f));
    g.fillEllipse (body.translated (0.0f, d * 0.04f));
    juce::ColourGradient skirt (juce::Colour (0xff3a3f44), body.getX(), body.getY(), juce::Colour (0xff121417), body.getRight(), body.getBottom(), false);
    g.setGradientFill (skirt);
    g.fillEllipse (body);
    auto cap = body.reduced (body.getWidth() * 0.14f);
    juce::ColourGradient capG (juce::Colour (0xff4b5157), cap.getCentreX(), cap.getY(), juce::Colour (0xff1c1f23), cap.getCentreX(), cap.getBottom(), false);
    g.setGradientFill (capG);
    g.fillEllipse (cap);
    g.setColour (juce::Colours::white.withAlpha (0.07f));
    g.fillEllipse (cap.withHeight (cap.getHeight() * 0.45f).reduced (cap.getWidth() * 0.12f, 0.0f));
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.drawEllipse (body, 1.0f);

    // Repère
    const float r0 = body.getWidth() * 0.12f, r1 = body.getWidth() * 0.46f;
    const juce::Point<float> p0 (ctr.x + std::sin (ang) * r0, ctr.y - std::cos (ang) * r0), p1 (ctr.x + std::sin (ang) * r1, ctr.y - std::cos (ang) * r1);
    g.setColour (hot ? ivory : accent);
    g.drawLine ({ p0, p1 }, juce::jmax (1.6f, d * 0.07f));
}

/** Look des curseurs rotatifs : potard matériel + valeur en dessous */
class Look : public LHLookAndFeel
{
public:
    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float, juce::Slider& s) override
    {
        const bool bip = s.getProperties().getWithDefault ("bipolar", false);
        draw (g, juce::Rectangle<int> (x, y, w, h).toFloat(), pos, bip, theme::text, s.isMouseOverOrDragging());
    }
    juce::Label* createSliderTextBox (juce::Slider& s) override
    {
        auto* l = LHLookAndFeel::createSliderTextBox (s);
        l->setFont (juce::FontOptions (11.0f));
        l->setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);
        l->setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
        l->setColour (juce::Label::textColourId, theme::dim);
        return l;
    }
};
}
