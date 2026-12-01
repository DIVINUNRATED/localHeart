#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "BinaryData.h"

// Direction artistique localHeart : noir, vert sombre, blanc. Police : Inter.
namespace theme
{
    const juce::Colour bg        (0xff070908);   // fond
    const juce::Colour panel     (0xff0c100e);   // panneaux
    const juce::Colour panel2    (0xff111714);   // champs, boutons
    const juce::Colour line      (0xff1b2a22);   // contours
    const juce::Colour lineSoft  (0xff131d18);
    const juce::Colour green     (0xff1d5c41);   // vert sombre
    const juce::Colour greenHi   (0xff2f8a62);
    const juce::Colour mint      (0xff9fe0bd);   // vert clair (accents)
    const juce::Colour text      (0xfff1f2ee);   // blanc cassé
    const juce::Colour dim       (0xff7f8c85);
    const juce::Colour faint     (0xff4a5751);
    const juce::Colour warn      (0xffe2c27c);

    struct Fonts
    {
        Fonts()
        {
            regular  = juce::Typeface::createSystemTypefaceFor (BinaryData::Inter400_ttf, BinaryData::Inter400_ttfSize);
            medium   = juce::Typeface::createSystemTypefaceFor (BinaryData::Inter500_ttf, BinaryData::Inter500_ttfSize);
            semibold = juce::Typeface::createSystemTypefaceFor (BinaryData::Inter600_ttf, BinaryData::Inter600_ttfSize);
            bold     = juce::Typeface::createSystemTypefaceFor (BinaryData::Inter700_ttf, BinaryData::Inter700_ttfSize);
        }
        juce::Typeface::Ptr regular, medium, semibold, bold;
    };

    inline Fonts& fonts()
    {
        static Fonts f;
        return f;
    }

    /** weight : 400, 500, 600 ou 700 */
    inline juce::Font font (float size, int weight = 400, float tracking = 0.0f)
    {
        auto& f = fonts();
        auto tf = weight >= 700 ? f.bold : weight >= 600 ? f.semibold : weight >= 500 ? f.medium : f.regular;
        return juce::Font (juce::FontOptions (tf).withHeight (size).withKerningFactor (tracking));
    }

    /** Petit titre en capitales espacées */
    inline juce::Font caps (float size = 10.0f) { return font (size, 600, 0.12f); }
}

class LHLookAndFeel : public juce::LookAndFeel_V4
{
public:
    LHLookAndFeel()
    {
        using namespace theme;
        setColour (juce::ResizableWindow::backgroundColourId, bg);
        setColour (juce::TextEditor::backgroundColourId, panel2);
        setColour (juce::TextEditor::textColourId, text);
        setColour (juce::TextEditor::outlineColourId, line);
        setColour (juce::TextEditor::focusedOutlineColourId, greenHi);
        setColour (juce::TextEditor::highlightColourId, green);
        setColour (juce::CaretComponent::caretColourId, mint);
        setColour (juce::Label::textColourId, text);
        setColour (juce::TextButton::buttonColourId, panel2);
        setColour (juce::TextButton::textColourOffId, text);
        setColour (juce::TextButton::textColourOnId, text);
        setColour (juce::ComboBox::backgroundColourId, panel2);
        setColour (juce::ComboBox::outlineColourId, line);
        setColour (juce::ComboBox::textColourId, text);
        setColour (juce::ComboBox::arrowColourId, dim);
        setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff0e1411));
        setColour (juce::PopupMenu::textColourId, text);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, green);
        setColour (juce::PopupMenu::highlightedTextColourId, text);
        setColour (juce::ScrollBar::thumbColourId, line.brighter (0.4f));
        setColour (juce::TooltipWindow::backgroundColourId, juce::Colour (0xff0e1411));
        setColour (juce::TooltipWindow::textColourId, text);
        setColour (juce::TooltipWindow::outlineColourId, line);
    }

    juce::Typeface::Ptr getTypefaceForFont (const juce::Font& f) override
    {
        auto& fs = theme::fonts();
        return f.isBold() ? fs.semibold : fs.regular;
    }

    juce::Font getTextButtonFont (juce::TextButton&, int h) override   { return theme::font (juce::jmin (13.5f, h * 0.48f), 500); }
    juce::Font getComboBoxFont (juce::ComboBox&) override               { return theme::font (13.0f, 500); }
    juce::Font getPopupMenuFont() override                              { return theme::font (13.5f, 400); }
    juce::Font getLabelFont (juce::Label& l) override                   { return l.getFont(); }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& base,
                               bool over, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        auto c = base;
        if (! b.isEnabled()) c = c.withMultipliedAlpha (0.5f);
        if (down) c = c.brighter (0.12f);
        else if (over) c = c.brighter (0.06f);
        g.setColour (c);
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (over && b.isEnabled() ? theme::greenHi : theme::line);
        g.drawRoundedRectangle (r, 6.0f, 1.0f);
    }

    void fillTextEditorBackground (juce::Graphics& g, int w, int h, juce::TextEditor& ed) override
    {
        g.setColour (ed.findColour (juce::TextEditor::backgroundColourId));
        g.fillRoundedRectangle (0.0f, 0.0f, (float) w, (float) h, 6.0f);
    }

    void drawTextEditorOutline (juce::Graphics& g, int w, int h, juce::TextEditor& ed) override
    {
        g.setColour (ed.hasKeyboardFocus (true) ? theme::greenHi : theme::line);
        g.drawRoundedRectangle (0.5f, 0.5f, (float) w - 1.0f, (float) h - 1.0f, 6.0f, 1.0f);
    }

    void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) override
    {
        auto r = juce::Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
        g.setColour (theme::panel2);
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (box.isMouseOver (true) ? theme::greenHi : theme::line);
        g.drawRoundedRectangle (r, 6.0f, 1.0f);
        juce::Path p;
        const float cx = (float) w - 14.0f, cy = h * 0.5f;
        p.startNewSubPath (cx - 4.0f, cy - 2.0f);
        p.lineTo (cx, cy + 2.0f);
        p.lineTo (cx + 4.0f, cy - 2.0f);
        g.setColour (theme::dim);
        g.strokePath (p, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override
    {
        label.setBounds (8, 1, box.getWidth() - 28, box.getHeight() - 2);
        label.setFont (getComboBoxFont (box));
    }

    void drawPopupMenuBackground (juce::Graphics& g, int w, int h) override
    {
        g.fillAll (findColour (juce::PopupMenu::backgroundColourId));
        g.setColour (theme::line);
        g.drawRect (0, 0, w, h);
    }
};
