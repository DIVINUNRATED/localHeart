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
// Direction artistique : matériel de studio. Châssis anthracite, modules en relief,
// plaque blanche, écrans LCD verts, LED et gros boutons ronds lumineux.
namespace theme
{
    const juce::Colour bg        (0xff16181c);   // châssis
    const juce::Colour moduleCol (0xff2a2e35);   // modules
    const juce::Colour panel     (0xff22262c);
    const juce::Colour panel2    (0xff31363e);   // touches
    const juce::Colour recessCol (0xff111316);
    const juce::Colour line      (0xff3a404a);
    const juce::Colour lineSoft  (0xff262a31);
    const juce::Colour green     (0xff2f7a45);
    const juce::Colour text      (0xffe9ebee);
    const juce::Colour dim       (0xff8e959f);
    const juce::Colour faint     (0xff5f6670);
    const juce::Colour warn      (0xffffb43c);
    const juce::Colour ivory     (0xfff2f3f5);
    const juce::Colour card      (0xffe8e9eb);   // plaque blanche
    const juce::Colour cardText  (0xff1c1f24);
    const juce::Colour lcdBg     (0xff07140b);
    const juce::Colour lcdGreen  (0xff6dff86);

    // Couleurs LED (pads)
    const juce::Colour ledGreen  (0xff35d45a);
    const juce::Colour ledRed    (0xffff4b57);
    const juce::Colour ledYellow (0xffffcc33);
    const juce::Colour ledOrange (0xffff7a2b);
    const juce::Colour ledBlue   (0xff4767ff);
    const juce::Colour ledCyan   (0xff2fd6c3);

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

    /** Couleur de pad pour un index (pistes, participants) */
    inline juce::Colour padColour (int i)
    {
        static const juce::Colour c[] = { ledGreen, ledRed, ledYellow, ledOrange, ledBlue, ledCyan, juce::Colour (0xffc46bff), juce::Colour (0xffff6fb5) };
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

    inline juce::Font font (float size, int weight = 400, float tracking = 0.0f)
    {
        return juce::Font (juce::FontOptions (weight >= 600 ? fonts().uiBold : fonts().ui).withHeight (size).withKerningFactor (tracking));
    }
    /** Petites étiquettes sérigraphiées (capitales condensées) */
    inline juce::Font caps (float size = 11.0f)
    {
        return juce::Font (juce::FontOptions (fonts().cond).withHeight (size).withKerningFactor (0.12f));
    }
    inline juce::Font title (float size, float tracking = 0.0f)
    {
        return juce::Font (juce::FontOptions (fonts().uiBold).withHeight (size).withKerningFactor (tracking));
    }
    inline juce::Font lcdFont (float size) { return juce::Font (juce::FontOptions (fonts().lcd).withHeight (size)); }

    //==========================================================================
    /** Module en relief (ombre portée, dégradé, liseré clair en haut) */
    inline void module (juce::Graphics& g, juce::Rectangle<float> r, float radius = 10.0f, juce::Colour c = moduleCol)
    {
        juce::Path p;
        p.addRoundedRectangle (r, radius);
        juce::DropShadow (juce::Colours::black.withAlpha (0.55f), 18, { 0, 6 }).drawForPath (g, p);
        juce::ColourGradient grad (c.brighter (0.06f), 0.0f, r.getY(), c.darker (0.12f), 0.0f, r.getBottom(), false);
        g.setGradientFill (grad);
        g.fillPath (p);
        g.setColour (juce::Colours::white.withAlpha (0.07f));
        g.drawLine (r.getX() + radius, r.getY() + 0.8f, r.getRight() - radius, r.getY() + 0.8f, 1.0f);
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.strokePath (p, juce::PathStrokeType (1.0f));
    }

    /** Zone creusée (écran, champ) */
    inline void recess (juce::Graphics& g, juce::Rectangle<float> r, float radius = 6.0f, juce::Colour c = recessCol)
    {
        g.setColour (c);
        g.fillRoundedRectangle (r, radius);
        juce::ColourGradient in (juce::Colours::black.withAlpha (0.45f), 0.0f, r.getY(), juce::Colours::transparentBlack, 0.0f, r.getY() + 8.0f, false);
        g.setGradientFill (in);
        g.fillRoundedRectangle (r, radius);
        g.setColour (juce::Colours::black.withAlpha (0.8f));
        g.drawRoundedRectangle (r, radius, 1.0f);
        g.setColour (juce::Colours::white.withAlpha (0.06f));
        g.drawLine (r.getX() + radius, r.getBottom() + 0.5f, r.getRight() - radius, r.getBottom() + 0.5f, 1.0f);
    }

    /** Écran LCD vert (avec lignes de balayage et reflet) */
    inline void lcd (juce::Graphics& g, juce::Rectangle<float> r)
    {
        recess (g, r, 5.0f, juce::Colour (0xff050806));
        auto s = r.reduced (3.0f);
        juce::ColourGradient scr (lcdBg.brighter (0.15f), s.getCentreX(), s.getCentreY(), lcdBg, s.getX(), s.getY(), true);
        g.setGradientFill (scr);
        g.fillRoundedRectangle (s, 3.0f);
        g.setColour (juce::Colours::black.withAlpha (0.18f));
        for (float y = s.getY(); y < s.getBottom(); y += 2.0f)
            g.drawHorizontalLine ((int) y, s.getX(), s.getRight());
        g.setColour (juce::Colours::white.withAlpha (0.035f));
        g.fillRoundedRectangle (s.withHeight (s.getHeight() * 0.45f), 3.0f);
    }

    /** Texte LCD lumineux */
    inline void lcdText (juce::Graphics& g, const juce::String& t, juce::Rectangle<int> r, float size,
                         juce::Justification j = juce::Justification::centred, juce::Colour c = lcdGreen)
    {
        g.setFont (lcdFont (size));
        g.setColour (c.withAlpha (0.18f));
        for (auto d : { juce::Point<int> (-1, 0), juce::Point<int> (1, 0), juce::Point<int> (0, -1), juce::Point<int> (0, 1) })
            g.drawText (t, r.translated (d.x, d.y), j, false);
        g.setColour (c);
        g.drawText (t, r, j, false);
    }

    /** LED ronde (allumée = halo) */
    inline void led (juce::Graphics& g, juce::Point<float> c, float radius, juce::Colour col, bool on = true)
    {
        if (on)
        {
            juce::ColourGradient halo (col.withAlpha (0.45f), c.x, c.y, col.withAlpha (0.0f), c.x + radius * 3.2f, c.y, true);
            g.setGradientFill (halo);
            g.fillEllipse (c.x - radius * 3.2f, c.y - radius * 3.2f, radius * 6.4f, radius * 6.4f);
        }
        auto body = on ? col : col.withSaturation (0.25f).withBrightness (0.25f);
        juce::ColourGradient dome (body.brighter (0.5f), c.x - radius * 0.4f, c.y - radius * 0.5f, body.darker (0.4f), c.x + radius, c.y + radius, true);
        g.setGradientFill (dome);
        g.fillEllipse (c.x - radius, c.y - radius, radius * 2, radius * 2);
        g.setColour (juce::Colours::black.withAlpha (0.7f));
        g.drawEllipse (c.x - radius, c.y - radius, radius * 2, radius * 2, 1.0f);
        g.setColour (juce::Colours::white.withAlpha (on ? 0.55f : 0.2f));
        g.fillEllipse (c.x - radius * 0.55f, c.y - radius * 0.7f, radius * 0.7f, radius * 0.45f);
    }

    /** Gros bouton rond (pad) : bague métal + dôme coloré allumé ou éteint */
    inline void roundPad (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour col, bool on, bool over, bool down)
    {
        r = r.withSizeKeepingCentre (juce::jmin (r.getWidth(), r.getHeight()), juce::jmin (r.getWidth(), r.getHeight()));
        juce::Path outer;
        outer.addEllipse (r);
        juce::DropShadow (juce::Colours::black.withAlpha (0.6f), 8, { 0, 3 }).drawForPath (g, outer);
        juce::ColourGradient ring (juce::Colour (0xff5a616b), r.getX(), r.getY(), juce::Colour (0xff15171a), r.getX(), r.getBottom(), false);
        g.setGradientFill (ring);
        g.fillEllipse (r);

        auto d = r.reduced (r.getWidth() * 0.11f).translated (0.0f, down ? 0.8f : 0.0f);
        if (on)
        {
            juce::ColourGradient halo (col.withAlpha (0.35f), d.getCentreX(), d.getCentreY(), col.withAlpha (0.0f), d.getRight() + 10.0f, d.getCentreY(), true);
            g.setGradientFill (halo);
            g.fillEllipse (d.expanded (10.0f));
        }
        auto body = on ? col : juce::Colour (0xff2c3038).brighter (over ? 0.12f : 0.0f);
        juce::ColourGradient dome (body.brighter (on ? 0.45f : 0.25f), d.getX() + d.getWidth() * 0.3f, d.getY() + d.getHeight() * 0.25f,
                                   body.darker (on ? 0.35f : 0.5f), d.getRight(), d.getBottom(), true);
        g.setGradientFill (dome);
        g.fillEllipse (d);
        g.setColour (juce::Colours::black.withAlpha (0.65f));
        g.drawEllipse (d, 1.0f);
        g.setColour (juce::Colours::white.withAlpha (on ? 0.45f : 0.12f));
        g.fillEllipse (d.getX() + d.getWidth() * 0.22f, d.getY() + d.getHeight() * 0.1f, d.getWidth() * 0.46f, d.getHeight() * 0.28f);
    }

    /** Touche rectangulaire (boutons, champs relevés) */
    inline void key (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour base, bool down = false, float radius = 6.0f)
    {
        juce::Path p;
        p.addRoundedRectangle (r, radius);
        if (! down) juce::DropShadow (juce::Colours::black.withAlpha (0.5f), 6, { 0, 2 }).drawForPath (g, p);
        juce::ColourGradient grad (base.brighter (down ? 0.0f : 0.12f), 0.0f, r.getY(), base.darker (down ? 0.05f : 0.25f), 0.0f, r.getBottom(), false);
        g.setGradientFill (grad);
        g.fillPath (p);
        g.setColour (juce::Colours::white.withAlpha (down ? 0.03f : 0.10f));
        g.drawLine (r.getX() + radius, r.getY() + 1.0f, r.getRight() - radius, r.getY() + 1.0f, 1.0f);
        g.setColour (juce::Colours::black.withAlpha (0.75f));
        g.strokePath (p, juce::PathStrokeType (1.0f));
    }

    // Compatibilité avec l'ancien code
    inline void plate (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour base, bool sunken = false)
    {
        if (sunken) recess (g, r, 5.0f, base.darker (0.3f)); else key (g, r, base, false, 5.0f);
    }

    /** Usure légère (grain), optionnelle */
    inline juce::Image makeCrackle (int w, int h, float intensity)
    {
        w = juce::jmax (8, w); h = juce::jmax (8, h);
        juce::Image img (juce::Image::ARGB, w, h, true);
        if (intensity < 0.02f) return img;
        juce::Random rng (1337);
        juce::Image::BitmapData bd (img, juce::Image::BitmapData::readWrite);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
            {
                const float n = rng.nextFloat();
                if (n < 0.6f) continue;
                bd.setPixelColour (x, y, (n > 0.92f ? juce::Colours::white : juce::Colours::black).withAlpha ((n - 0.6f) * 0.12f * intensity));
            }
        return img;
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
        setColour (juce::TextEditor::outlineColourId, line);
        setColour (juce::TextEditor::highlightColourId, green);
        setColour (juce::CaretComponent::caretColourId, lcdGreen);
        setColour (juce::Label::textColourId, text);
        setColour (juce::TextButton::buttonColourId, panel2);
        setColour (juce::TextButton::textColourOffId, text);
        setColour (juce::TextButton::textColourOnId, text);
        setColour (juce::ComboBox::backgroundColourId, recessCol);
        setColour (juce::ComboBox::outlineColourId, line);
        setColour (juce::ComboBox::textColourId, text);
        setColour (juce::ComboBox::arrowColourId, dim);
        setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff23272d));
        setColour (juce::PopupMenu::textColourId, text);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, juce::Colour (0xff3a414b));
        setColour (juce::PopupMenu::highlightedTextColourId, text);
        setColour (juce::ScrollBar::thumbColourId, juce::Colour (0xff4a515c));
        setColour (juce::TooltipWindow::backgroundColourId, juce::Colour (0xff23272d));
        setColour (juce::TooltipWindow::textColourId, text);
        setColour (juce::TooltipWindow::outlineColourId, line);
    }

    juce::Typeface::Ptr getTypefaceForFont (const juce::Font& f) override
    {
        return f.isBold() ? theme::fonts().uiBold : theme::fonts().ui;
    }

    juce::Font getTextButtonFont (juce::TextButton&, int h) override   { return theme::caps (juce::jmin (14.0f, h * 0.46f)); }
    juce::Font getComboBoxFont (juce::ComboBox&) override               { return theme::font (13.0f, 600); }
    juce::Font getPopupMenuFont() override                              { return theme::font (14.0f); }
    juce::Font getLabelFont (juce::Label& l) override                   { return l.getFont(); }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& base, bool over, bool down) override
    {
        auto c = base;
        if (! b.isEnabled()) c = c.withMultipliedSaturation (0.5f).darker (0.4f);
        if (over && b.isEnabled()) c = c.brighter (0.08f);
        theme::key (g, b.getLocalBounds().toFloat().reduced (1.0f, 1.5f), c, down);
    }

    void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool down) override
    {
        g.setFont (getTextButtonFont (b, b.getHeight()));
        g.setColour (b.findColour (juce::TextButton::textColourOffId).withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.4f));
        g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (6, 2).translated (0, down ? 1 : 0),
                          juce::Justification::centred, 1, 0.7f);
    }

    void fillTextEditorBackground (juce::Graphics& g, int w, int h, juce::TextEditor& ed) override
    {
        theme::recess (g, { 0.5f, 0.5f, (float) w - 1.0f, (float) h - 1.0f }, 6.0f, ed.findColour (juce::TextEditor::backgroundColourId));
    }

    void drawTextEditorOutline (juce::Graphics& g, int w, int h, juce::TextEditor& ed) override
    {
        if (ed.hasKeyboardFocus (true))
        {
            g.setColour (theme::accent().withAlpha (0.8f));
            g.drawRoundedRectangle (0.5f, 0.5f, (float) w - 1.0f, (float) h - 1.0f, 6.0f, 1.2f);
        }
    }

    void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox&) override
    {
        theme::recess (g, { 0.5f, 0.5f, (float) w - 1.0f, (float) h - 1.0f });
        juce::Path p;
        const float cx = (float) w - 14.0f, cy = h * 0.5f;
        p.addTriangle (cx - 4.0f, cy - 2.0f, cx + 4.0f, cy - 2.0f, cx, cy + 3.0f);
        g.setColour (theme::dim);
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
        g.setColour (juce::Colours::black);
        g.drawRect (0, 0, w, h);
    }

    void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float,
                           juce::Slider::SliderStyle, juce::Slider&) override
    {
        const float cy = y + h * 0.5f;
        theme::recess (g, { (float) x, cy - 3.0f, (float) w, 6.0f }, 3.0f);
        g.setColour (theme::accent());
        g.fillRoundedRectangle ((float) x + 1.0f, cy - 1.5f, pos - x - 1.0f, 3.0f, 1.5f);
        theme::roundPad (g, { pos - 9.0f, cy - 9.0f, 18.0f, 18.0f }, theme::accent(), false, false, false);
    }
};
