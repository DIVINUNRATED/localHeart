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

    int accent() const               { return props->getIntValue ("accent2", 0); }
    float crackle() const            { return (float) props->getDoubleValue ("wear", 0.0); }
    juce::String background() const  { return props->getValue ("background", {}); }
    float backgroundOpacity() const  { return (float) props->getDoubleValue ("bgOpacity", 0.35); }
    int laneHeight() const           { return props->getIntValue ("laneH", 0); }
    bool rackOnRight() const         { return props->getBoolValue ("rackRight", false); }
    juce::StringArray toolOrder() const
    {
        return juce::StringArray::fromTokens (props->getValue ("toolOrder", "select,draw,cut,chop,stretch,|,x2,half,|,loop,zoomin,zoomout,fit"), ",", {});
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
// Direction artistique : écran de Pip-Boy. Phosphore vert sur fond vert très sombre,
// lignes de balayage, crochets, sélection en barre verte pleine (texte sombre).
namespace theme
{
    const juce::Colour bg        (0xff06170c);   // fond d'écran
    const juce::Colour moduleCol (0xff0a2213);
    const juce::Colour panel     (0xff081d10);
    const juce::Colour panel2    (0xff0c2716);   // fond des boutons / champs
    const juce::Colour recessCol (0xff041009);
    const juce::Colour line      (0xff1f8a45);   // traits
    const juce::Colour lineSoft  (0xff10411f);
    const juce::Colour green     (0xff1d7a3c);
    const juce::Colour text      (0xff52ff8f);   // phosphore
    const juce::Colour dim       (0xff2fb35e);
    const juce::Colour faint     (0xff1b6a37);
    const juce::Colour warn      (0xffffb641);   // ambre
    const juce::Colour ivory     (0xff9dffbf);
    const juce::Colour card      (0xff52ff8f);
    const juce::Colour cardText  (0xff06170c);
    const juce::Colour lcdBg     (0xff041009);
    const juce::Colour lcdGreen  (0xff52ff8f);
    const juce::Colour ink       (0xff06170c);   // texte sur sélection

    const juce::Colour ledGreen  (0xff52ff8f);
    const juce::Colour ledRed    (0xffff6a55);
    const juce::Colour ledYellow (0xffffd24a);
    const juce::Colour ledOrange (0xffffb641);
    const juce::Colour ledBlue   (0xff7dc8ff);
    const juce::Colour ledCyan   (0xff6affe2);

    inline const juce::Colour* accents()
    {
        static const juce::Colour a[] = { ledGreen, ledCyan, ledBlue, ledOrange, ledRed, ledYellow };
        return a;
    }
    constexpr int numAccents = 6;

    inline juce::Colour accent()
    {
        static juce::SharedResourcePointer<UiSettings> ui;
        return accents()[juce::jlimit (0, numAccents - 1, ui->accent())];
    }
    inline juce::Colour greenHi() { return accent(); }
    inline juce::Colour mint()    { return accent().brighter (0.2f); }

    /** Couleurs des participants / pistes : nuances lisibles sur l'écran vert */
    inline juce::Colour padColour (int i)
    {
        static const juce::Colour c[] = { ledGreen, ledOrange, ledCyan, juce::Colour (0xffd8ff6a), ledBlue, ledRed, juce::Colour (0xffc8a6ff), ledYellow };
        return c[((i % 8) + 8) % 8];
    }

    struct Fonts
    {
        Fonts()
        {
            ui      = juce::Typeface::createSystemTypefaceFor (BinaryData::Barlow400_ttf, BinaryData::Barlow400_ttfSize);
            uiBold  = juce::Typeface::createSystemTypefaceFor (BinaryData::Barlow600_ttf, BinaryData::Barlow600_ttfSize);
            cond    = juce::Typeface::createSystemTypefaceFor (BinaryData::BarlowCond600_ttf, BinaryData::BarlowCond600_ttfSize);
            lcd     = juce::Typeface::createSystemTypefaceFor (BinaryData::VT323_ttf, BinaryData::VT323_ttfSize);
        }
        juce::Typeface::Ptr ui, uiBold, cond, lcd;
    };
    inline Fonts& fonts() { static Fonts f; return f; }

    /** Texte : condensé (style Pip-Boy) */
    inline juce::Font font (float size, int weight = 400, float tracking = 0.0f)
    {
        return juce::Font (juce::FontOptions (weight >= 600 ? fonts().cond : fonts().ui).withHeight (weight >= 600 ? size * 1.12f : size).withKerningFactor (tracking));
    }
    inline juce::Font caps (float size = 11.0f)
    {
        return juce::Font (juce::FontOptions (fonts().cond).withHeight (size * 1.1f).withKerningFactor (0.06f));
    }
    inline juce::Font title (float size, float tracking = 0.0f)
    {
        return juce::Font (juce::FontOptions (fonts().cond).withHeight (size * 1.1f).withKerningFactor (tracking));
    }
    inline juce::Font lcdFont (float size) { return juce::Font (juce::FontOptions (fonts().cond).withHeight (size * 0.78f).withKerningFactor (0.04f)); }

    /** Trait lumineux */
    inline void glowStroke (juce::Graphics& g, const juce::Path& p, juce::Colour c, float w)
    {
        g.setColour (c.withAlpha (0.16f));
        g.strokePath (p, juce::PathStrokeType (w * 3.0f));
        g.setColour (c);
        g.strokePath (p, juce::PathStrokeType (w));
    }

    /** Cadre à crochets (coins) */
    inline void brackets (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, float arm = 12.0f, float w = 1.4f)
    {
        juce::Path p;
        p.startNewSubPath (r.getX(), r.getY() + arm); p.lineTo (r.getX(), r.getY()); p.lineTo (r.getX() + arm, r.getY());
        p.startNewSubPath (r.getRight() - arm, r.getY()); p.lineTo (r.getRight(), r.getY()); p.lineTo (r.getRight(), r.getY() + arm);
        p.startNewSubPath (r.getRight(), r.getBottom() - arm); p.lineTo (r.getRight(), r.getBottom()); p.lineTo (r.getRight() - arm, r.getBottom());
        p.startNewSubPath (r.getX() + arm, r.getBottom()); p.lineTo (r.getX(), r.getBottom()); p.lineTo (r.getX(), r.getBottom() - arm);
        glowStroke (g, p, c, w);
    }

    /** Zone de l'écran : fond à peine plus clair + crochets */
    inline void module (juce::Graphics& g, juce::Rectangle<float> r, float = 10.0f, juce::Colour = moduleCol)
    {
        g.setColour (text.withAlpha (0.03f));
        g.fillRect (r);
        brackets (g, r, dim, 18.0f, 1.5f);
    }

    /** Champ / zone creusée : fond sombre + filet vert */
    inline void recess (juce::Graphics& g, juce::Rectangle<float> r, float = 6.0f, juce::Colour c = recessCol)
    {
        g.setColour (c);
        g.fillRect (r);
        g.setColour (faint);
        g.drawRect (r, 1.0f);
    }

    inline void lcd (juce::Graphics& g, juce::Rectangle<float> r)
    {
        g.setColour (recessCol);
        g.fillRect (r);
        brackets (g, r, dim, 8.0f, 1.2f);
    }

    inline void lcdText (juce::Graphics& g, const juce::String& t, juce::Rectangle<int> r, float size,
                         juce::Justification j = juce::Justification::centred, juce::Colour c = lcdGreen)
    {
        g.setFont (lcdFont (size));
        g.setColour (c.withAlpha (0.2f));
        for (auto d : { juce::Point<int> (-1, 0), juce::Point<int> (1, 0), juce::Point<int> (0, -1), juce::Point<int> (0, 1) })
            g.drawText (t, r.translated (d.x, d.y), j, false);
        g.setColour (c);
        g.drawText (t, r, j, false);
    }

    /** Voyant : petit carré lumineux */
    inline void led (juce::Graphics& g, juce::Point<float> c, float radius, juce::Colour col, bool on = true)
    {
        auto r = juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre (c);
        if (on)
        {
            g.setColour (col.withAlpha (0.25f));
            g.fillRect (r.expanded (2.5f));
            g.setColour (col);
            g.fillRect (r);
        }
        else
        {
            g.setColour (col.withAlpha (0.5f));
            g.drawRect (r, 1.0f);
        }
    }

    /** Bouton rond (outils) : cercle vert ; allumé = plein (icône sombre) */
    inline void roundPad (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour col, bool on, bool over, bool down)
    {
        r = r.withSizeKeepingCentre (juce::jmin (r.getWidth(), r.getHeight()), juce::jmin (r.getWidth(), r.getHeight())).reduced (1.5f);
        if (on || down)
        {
            g.setColour (col.withAlpha (0.22f));
            g.fillEllipse (r.expanded (3.0f));
            g.setColour (col);
            g.fillEllipse (r);
        }
        else
        {
            g.setColour (col.withAlpha (over ? 0.16f : 0.05f));
            g.fillEllipse (r);
            juce::Path p;
            p.addEllipse (r);
            glowStroke (g, p, over ? col : col.withAlpha (0.7f), 1.3f);
        }
    }

    /** Bouton rectangulaire : contour vert ; plein = sélection (comme une ligne de menu choisie) */
    inline void key (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour base, bool down = false, float = 6.0f)
    {
        const bool filled = base.getPerceivedBrightness() > 0.45f || down;
        if (filled)
        {
            g.setColour (base.getPerceivedBrightness() > 0.45f ? base : text);
            g.fillRect (r);
        }
        else
        {
            g.setColour (base.withAlpha (0.6f));
            g.fillRect (r);
            g.setColour (dim);
            g.drawRect (r, 1.0f);
        }
    }

    inline void plate (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour base, bool sunken = false)
    {
        if (sunken) recess (g, r, 5.0f, base.darker (0.3f)); else key (g, r, base, false, 5.0f);
    }

    /** Lignes de balayage de l'écran (bandes horizontales) */
    inline void scanlines (juce::Graphics& g, juce::Rectangle<int> area)
    {
        auto clip = g.getClipBounds().getIntersection (area);
        if (clip.isEmpty()) return;
        g.setColour (juce::Colours::black.withAlpha (0.16f));
        for (int y = (clip.getY() / 4) * 4; y < clip.getBottom(); y += 4)
            g.fillRect (clip.getX(), y, clip.getWidth(), 2);
    }

    /** Transforme une image (fond blanc) en dessin phosphore de couleur c */
    inline juce::Image phosphorize (const juce::Image& src, juce::Colour c)
    {
        if (! src.isValid()) return {};
        juce::Image img (juce::Image::ARGB, src.getWidth(), src.getHeight(), true);
        juce::Image::BitmapData in (src, juce::Image::BitmapData::readOnly);
        juce::Image::BitmapData out (img, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < src.getHeight(); ++y)
            for (int x = 0; x < src.getWidth(); ++x)
            {
                const float b = in.getPixelColour (x, y).getPerceivedBrightness();
                const float a = juce::jlimit (0.0f, 1.0f, (0.97f - b) * 2.2f);   // le sombre devient lumineux
                out.setPixelColour (x, y, c.withAlpha (a));
            }
        return img;
    }

    inline juce::Image makeCrackle (int w, int h, float)
    {
        return juce::Image (juce::Image::ARGB, juce::jmax (8, w), juce::jmax (8, h), true);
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
        setColour (juce::TextEditor::backgroundColourId, recessCol);
        setColour (juce::TextEditor::textColourId, text);
        setColour (juce::TextEditor::outlineColourId, faint);
        setColour (juce::TextEditor::highlightColourId, green);
        setColour (juce::TextEditor::highlightedTextColourId, text);
        setColour (juce::CaretComponent::caretColourId, text);
        setColour (juce::Label::textColourId, text);
        setColour (juce::TextButton::buttonColourId, panel2);
        setColour (juce::TextButton::textColourOffId, text);
        setColour (juce::TextButton::textColourOnId, ink);
        setColour (juce::ComboBox::backgroundColourId, recessCol);
        setColour (juce::ComboBox::outlineColourId, faint);
        setColour (juce::ComboBox::textColourId, text);
        setColour (juce::ComboBox::arrowColourId, dim);
        setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff071c0e));
        setColour (juce::PopupMenu::textColourId, text);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, text);
        setColour (juce::PopupMenu::highlightedTextColourId, ink);
        setColour (juce::PopupMenu::headerTextColourId, dim);
        setColour (juce::ScrollBar::thumbColourId, faint);
        setColour (juce::TooltipWindow::backgroundColourId, juce::Colour (0xff071c0e));
        setColour (juce::TooltipWindow::textColourId, text);
        setColour (juce::TooltipWindow::outlineColourId, dim);
    }

    juce::Typeface::Ptr getTypefaceForFont (const juce::Font&) override { return theme::fonts().cond; }

    juce::Font getTextButtonFont (juce::TextButton&, int h) override   { return theme::caps (juce::jmin (14.5f, h * 0.48f)); }
    juce::Font getComboBoxFont (juce::ComboBox&) override               { return theme::caps (14.0f); }
    juce::Font getPopupMenuFont() override                              { return theme::caps (15.0f); }
    juce::Font getLabelFont (juce::Label& l) override                   { return l.getFont(); }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& base, bool over, bool down) override
    {
        using namespace theme;
        auto r = b.getLocalBounds().toFloat().reduced (1.0f, 1.5f);
        const bool primary = base != panel2 && base.getPerceivedBrightness() > 0.05f;   // bouton mis en avant
        if (! b.isEnabled())
        {
            g.setColour (faint.withAlpha (0.4f));
            g.drawRect (r, 1.0f);
            return;
        }
        if (b.getToggleState())
        {
            const auto on = b.findColour (juce::TextButton::buttonOnColourId);      // LIVE, LOCK IN allumés
            g.setColour (on.withAlpha (0.25f));
            g.fillRect (r.expanded (2.0f));
            g.setColour (over ? on.brighter (0.2f) : on);
            g.fillRect (r);
        }
        else if (over || down || primary)
        {
            g.setColour (text.withAlpha (0.18f));
            g.fillRect (r.expanded (2.0f));
            g.setColour (down ? text.brighter (0.2f) : text);
            g.fillRect (r);
        }
        else
        {
            g.setColour (text.withAlpha (0.04f));
            g.fillRect (r);
            g.setColour (dim);
            g.drawRect (r, 1.0f);
        }
    }

    void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool over, bool down) override
    {
        using namespace theme;
        const auto base = b.findColour (juce::TextButton::buttonColourId);
        const bool inverted = b.isEnabled() && (b.getToggleState() || over || down || (base != panel2 && base.getPerceivedBrightness() > 0.05f));
        g.setFont (getTextButtonFont (b, b.getHeight()));
        g.setColour (! b.isEnabled() ? dim.withMultipliedAlpha (0.75f) : inverted ? ink : b.findColour (juce::TextButton::textColourOffId));
        g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (6, 2), juce::Justification::centred, 1, 0.7f);
    }

    void fillTextEditorBackground (juce::Graphics& g, int w, int h, juce::TextEditor& ed) override
    {
        g.setColour (ed.findColour (juce::TextEditor::backgroundColourId));
        g.fillRect (0, 0, w, h);
    }

    void drawTextEditorOutline (juce::Graphics& g, int w, int h, juce::TextEditor& ed) override
    {
        theme::brackets (g, { 0.5f, 0.5f, (float) w - 1.0f, (float) h - 1.0f },
                         ed.hasKeyboardFocus (true) ? theme::text : theme::dim, 7.0f, ed.hasKeyboardFocus (true) ? 1.6f : 1.2f);
    }

    void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox&) override
    {
        g.setColour (theme::recessCol);
        g.fillRect (0, 0, w, h);
        theme::brackets (g, { 0.5f, 0.5f, (float) w - 1.0f, (float) h - 1.0f }, theme::dim, 7.0f, 1.2f);
        juce::Path p;
        const float cx = (float) w - 14.0f, cy = h * 0.5f;
        p.addTriangle (cx - 4.0f, cy - 2.0f, cx + 4.0f, cy - 2.0f, cx, cy + 3.0f);
        g.setColour (theme::text);
        g.fillPath (p);
    }

    void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override
    {
        label.setBounds (10, 1, box.getWidth() - 30, box.getHeight() - 2);
        label.setFont (getComboBoxFont (box));
    }

    void drawPopupMenuBackground (juce::Graphics& g, int w, int h) override
    {
        g.fillAll (findColour (juce::PopupMenu::backgroundColourId));
        theme::scanlines (g, { 0, 0, w, h });
        g.setColour (theme::dim);
        g.drawRect (0, 0, w, h);
    }

    void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float,
                           juce::Slider::SliderStyle, juce::Slider&) override
    {
        const float cy = y + h * 0.5f;
        g.setColour (theme::faint);
        g.drawRect ((float) x, cy - 4.0f, (float) w, 8.0f, 1.0f);
        g.setColour (theme::text);
        g.fillRect ((float) x + 2.0f, cy - 2.0f, pos - x - 2.0f, 4.0f);
        g.fillRect (pos - 3.0f, cy - 8.0f, 6.0f, 16.0f);
    }

    void drawScrollbar (juce::Graphics& g, juce::ScrollBar&, int x, int y, int w, int h, bool vertical,
                        int thumbStart, int thumbSize, bool over, bool) override
    {
        g.setColour (theme::lineSoft);
        g.fillRect (x, y, w, h);
        g.setColour (over ? theme::text : theme::dim);
        if (vertical) g.fillRect (x + 1, thumbStart, w - 2, thumbSize);
        else          g.fillRect (thumbStart, y + 1, thumbSize, h - 2);
    }
};
