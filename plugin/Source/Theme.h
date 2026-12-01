#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "BinaryData.h"

//==============================================================================
// Réglages d'interface de chaque utilisateur (gardés sur son ordinateur)
class UiSettings : public juce::ChangeBroadcaster
{
public:
    UiSettings()
    {
        juce::PropertiesFile::Options o;
        o.applicationName = "localHeart";
        o.filenameSuffix = "interface";
        o.folderName = "localHeart";
        o.osxLibrarySubFolder = "Application Support";
        props = std::make_unique<juce::PropertiesFile> (o);
    }

    int accent() const               { return props->getIntValue ("accent", 0); }
    float crackle() const            { return (float) props->getDoubleValue ("crackle", 0.6); }
    juce::String background() const  { return props->getValue ("background", {}); }
    float backgroundOpacity() const  { return (float) props->getDoubleValue ("bgOpacity", 0.35); }
    bool rackOnRight() const         { return props->getBoolValue ("rackRight", false); }
    juce::StringArray toolOrder() const
    {
        auto s = juce::StringArray::fromTokens (props->getValue ("toolOrder", "select,draw,cut,chop,stretch,|,x2,half,|,loop,zoomin,zoomout,fit"), ",", {});
        return s;
    }

    void set (const juce::String& key, const juce::var& v)
    {
        props->setValue (key, v);
        props->saveIfNeeded();
        sendChangeMessage();
    }

private:
    std::unique_ptr<juce::PropertiesFile> props;
};

//==============================================================================
// Direction artistique : vieux matériel de studio. Noir d'encre, vert bouteille,
// blanc os / ivoire, laque craquelée. Police machine à écrire + mono.
namespace theme
{
    const juce::Colour bg        (0xff0a0b09);
    const juce::Colour panel     (0xff101813);
    const juce::Colour panel2    (0xff16201a);
    const juce::Colour line      (0xff2a3a30);
    const juce::Colour lineSoft  (0xff1a251f);
    const juce::Colour green     (0xff1f4a35);
    const juce::Colour text      (0xffe9e3d2);   // blanc os
    const juce::Colour dim       (0xff9a9c8c);
    const juce::Colour faint     (0xff5c6255);
    const juce::Colour warn      (0xffd4a95a);   // ambre vieilli
    const juce::Colour ivory     (0xffeee5cc);

    // Couleurs d'accent au choix (Personnaliser)
    inline const juce::Colour* accents()
    {
        static const juce::Colour a[] = { juce::Colour (0xff7fae8c),    // sauge
                                          juce::Colour (0xffd9cfb4),    // os
                                          juce::Colour (0xffc9a25e),    // laiton
                                          juce::Colour (0xffb5624e),    // brique
                                          juce::Colour (0xff6f97a8) };  // bleu acier
        return a;
    }
    constexpr int numAccents = 5;

    inline juce::Colour accent()
    {
        static juce::SharedResourcePointer<UiSettings> ui;
        return accents()[juce::jlimit (0, numAccents - 1, ui->accent())];
    }
    inline juce::Colour greenHi() { return accent(); }
    inline juce::Colour mint()    { return accent().brighter (0.25f); }

    struct Fonts
    {
        Fonts()
        {
            typewriter = juce::Typeface::createSystemTypefaceFor (BinaryData::SpecialElite_ttf, BinaryData::SpecialElite_ttfSize);
            mono       = juce::Typeface::createSystemTypefaceFor (BinaryData::PlexMono400_ttf, BinaryData::PlexMono400_ttfSize);
            monoBold   = juce::Typeface::createSystemTypefaceFor (BinaryData::PlexMono600_ttf, BinaryData::PlexMono600_ttfSize);
        }
        juce::Typeface::Ptr typewriter, mono, monoBold;
    };

    inline Fonts& fonts() { static Fonts f; return f; }

    /** Texte courant (mono). weight >= 600 : gras */
    inline juce::Font font (float size, int weight = 400, float tracking = 0.0f)
    {
        auto tf = weight >= 600 ? fonts().monoBold : fonts().mono;
        return juce::Font (juce::FontOptions (tf).withHeight (size).withKerningFactor (tracking));
    }
    /** Titres, boutons, étiquettes : machine à écrire */
    inline juce::Font title (float size, float tracking = 0.0f)
    {
        return juce::Font (juce::FontOptions (fonts().typewriter).withHeight (size).withKerningFactor (tracking));
    }
    inline juce::Font caps (float size = 11.0f) { return title (size, 0.14f); }

    //==========================================================================
    // Texture de laque craquelée, générée une fois (grain + craquelures + taches + vignette)
    inline juce::Image makeCrackle (int w, int h, float intensity)
    {
        w = juce::jmax (8, w); h = juce::jmax (8, h);
        juce::Image img (juce::Image::ARGB, w, h, true);
        juce::Random rng (1337);

        {
            juce::Graphics g (img);
            // Taches et usure
            for (int i = 0; i < 9; ++i)
            {
                const float cx = rng.nextFloat() * w, cy = rng.nextFloat() * h, r = 120.0f + rng.nextFloat() * 380.0f;
                juce::ColourGradient grad (juce::Colour (0xff4a5a3e).withAlpha (0.16f * intensity), cx, cy,
                                           juce::Colours::transparentBlack, cx + r, cy, true);
                g.setGradientFill (grad);
                g.fillEllipse (cx - r, cy - r, r * 2, r * 2);
            }

            // Craquelures : traits qui avancent en zigzag et se divisent
            const int cracks = (int) (w * h / 5200.0f * intensity);
            for (int i = 0; i < cracks; ++i)
            {
                float x = rng.nextFloat() * w, y = rng.nextFloat() * h;
                float a = rng.nextFloat() * juce::MathConstants<float>::twoPi;
                const int steps = 4 + rng.nextInt (16);
                juce::Path p;
                p.startNewSubPath (x, y);
                for (int s = 0; s < steps; ++s)
                {
                    a += (rng.nextFloat() - 0.5f) * 1.1f;
                    const float len = 5.0f + rng.nextFloat() * 13.0f;
                    x += std::cos (a) * len;
                    y += std::sin (a) * len;
                    p.lineTo (x, y);
                    if (rng.nextFloat() < 0.12f)   // embranchement
                    {
                        const float a2 = a + (rng.nextBool() ? 1.0f : -1.0f) * (0.7f + rng.nextFloat() * 0.8f);
                        const float l2 = 6.0f + rng.nextFloat() * 18.0f;
                        p.startNewSubPath (x, y);
                        p.lineTo (x + std::cos (a2) * l2, y + std::sin (a2) * l2);
                        p.startNewSubPath (x, y);
                    }
                }
                g.setColour (juce::Colours::black.withAlpha (0.7f * intensity));
                g.strokePath (p, juce::PathStrokeType (1.3f));
                g.setColour (juce::Colour (0xffe9e3d2).withAlpha (0.11f * intensity));
                g.strokePath (p, juce::PathStrokeType (0.8f), juce::AffineTransform::translation (0.9f, 1.0f));
            }

            // Vignette
            juce::ColourGradient vig (juce::Colours::transparentBlack, w * 0.5f, h * 0.45f,
                                      juce::Colours::black.withAlpha (0.55f), 0.0f, 0.0f, true);
            g.setGradientFill (vig);
            g.fillRect (0, 0, w, h);
        }

        // Grain
        juce::Image::BitmapData bd (img, juce::Image::BitmapData::readWrite);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
            {
                const float n = rng.nextFloat();
                if (n < 0.5f) continue;
                auto c = bd.getPixelColour (x, y);
                const float amt = (n - 0.5f) * 0.10f * intensity;
                bd.setPixelColour (x, y, c.overlaidWith (n > 0.85f ? juce::Colour (0xffe9e3d2).withAlpha (amt * 0.5f)
                                                                    : juce::Colours::black.withAlpha (amt)));
            }
        return img;
    }

    /** Plaque en relief (boutons, champs) */
    inline void plate (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour base, bool sunken = false)
    {
        juce::ColourGradient grad (sunken ? base.darker (0.35f) : base.brighter (0.10f), r.getX(), r.getY(),
                                   sunken ? base.brighter (0.05f) : base.darker (0.30f), r.getX(), r.getBottom(), false);
        g.setGradientFill (grad);
        g.fillRoundedRectangle (r, 2.5f);
        g.setColour (juce::Colours::black.withAlpha (0.85f));
        g.drawRoundedRectangle (r, 2.5f, 1.0f);
        g.setColour (juce::Colours::white.withAlpha (sunken ? 0.03f : 0.08f));
        g.drawLine (r.getX() + 3.0f, r.getY() + 1.5f, r.getRight() - 3.0f, r.getY() + 1.5f, 1.0f);
        if (sunken)
        {
            g.setColour (juce::Colours::black.withAlpha (0.35f));
            g.drawLine (r.getX() + 2.0f, r.getY() + 2.5f, r.getRight() - 2.0f, r.getY() + 2.5f, 2.0f);
        }
    }
}

//==============================================================================
class LHLookAndFeel : public juce::LookAndFeel_V4
{
public:
    LHLookAndFeel()
    {
        using namespace theme;
        setColour (juce::ResizableWindow::backgroundColourId, bg);
        setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff0c120e));
        setColour (juce::TextEditor::textColourId, text);
        setColour (juce::TextEditor::outlineColourId, line);
        setColour (juce::TextEditor::highlightColourId, green);
        setColour (juce::Label::textColourId, text);
        setColour (juce::TextButton::buttonColourId, panel2);
        setColour (juce::TextButton::textColourOffId, text);
        setColour (juce::TextButton::textColourOnId, text);
        setColour (juce::ComboBox::backgroundColourId, panel2);
        setColour (juce::ComboBox::outlineColourId, line);
        setColour (juce::ComboBox::textColourId, text);
        setColour (juce::ComboBox::arrowColourId, dim);
        setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff111813));
        setColour (juce::PopupMenu::textColourId, text);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, green);
        setColour (juce::PopupMenu::highlightedTextColourId, text);
        setColour (juce::ScrollBar::thumbColourId, line.brighter (0.5f));
        setColour (juce::TooltipWindow::backgroundColourId, juce::Colour (0xff111813));
        setColour (juce::TooltipWindow::textColourId, text);
        setColour (juce::TooltipWindow::outlineColourId, line);
        setColour (juce::Slider::thumbColourId, ivory);
        setColour (juce::Slider::trackColourId, green);
        setColour (juce::Slider::backgroundColourId, juce::Colour (0xff0c120e));
        setColour (juce::ToggleButton::textColourId, text);
        setColour (juce::ToggleButton::tickColourId, ivory);
        setColour (juce::ToggleButton::tickDisabledColourId, faint);
    }

    juce::Typeface::Ptr getTypefaceForFont (const juce::Font& f) override
    {
        return f.isBold() ? theme::fonts().monoBold : theme::fonts().mono;
    }

    juce::Font getTextButtonFont (juce::TextButton&, int h) override   { return theme::title (juce::jmin (15.0f, h * 0.5f), 0.04f); }
    juce::Font getComboBoxFont (juce::ComboBox&) override               { return theme::font (12.5f, 600); }
    juce::Font getPopupMenuFont() override                              { return theme::font (13.0f); }
    juce::Font getLabelFont (juce::Label& l) override                   { return l.getFont(); }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& base, bool over, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        auto c = base;
        if (! b.isEnabled()) c = c.withMultipliedAlpha (0.45f);
        if (over && b.isEnabled()) c = c.brighter (0.08f);
        theme::plate (g, r, c, down);
    }

    void fillTextEditorBackground (juce::Graphics& g, int w, int h, juce::TextEditor& ed) override
    {
        theme::plate (g, { 0.5f, 0.5f, (float) w - 1.0f, (float) h - 1.0f }, ed.findColour (juce::TextEditor::backgroundColourId), true);
    }

    void drawTextEditorOutline (juce::Graphics& g, int w, int h, juce::TextEditor& ed) override
    {
        if (ed.hasKeyboardFocus (true))
        {
            g.setColour (theme::accent().withAlpha (0.7f));
            g.drawRoundedRectangle (0.5f, 0.5f, (float) w - 1.0f, (float) h - 1.0f, 2.5f, 1.0f);
        }
    }

    void drawComboBox (juce::Graphics& g, int w, int h, bool down, int, int, int, int, juce::ComboBox&) override
    {
        theme::plate (g, { 0.5f, 0.5f, (float) w - 1.0f, (float) h - 1.0f }, theme::panel2, down);
        juce::Path p;
        const float cx = (float) w - 14.0f, cy = h * 0.5f;
        p.addTriangle (cx - 4.0f, cy - 2.0f, cx + 4.0f, cy - 2.0f, cx, cy + 3.0f);
        g.setColour (theme::dim);
        g.fillPath (p);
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

    void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float,
                           juce::Slider::SliderStyle, juce::Slider&) override
    {
        const float cy = y + h * 0.5f;
        theme::plate (g, { (float) x, cy - 3.0f, (float) w, 6.0f }, juce::Colour (0xff0c120e), true);
        g.setColour (theme::accent().withAlpha (0.7f));
        g.fillRect ((float) x + 2.0f, cy - 1.0f, pos - x - 2.0f, 2.0f);
        theme::plate (g, { pos - 6.0f, cy - 9.0f, 12.0f, 18.0f }, theme::ivory.darker (0.15f));
    }
};
