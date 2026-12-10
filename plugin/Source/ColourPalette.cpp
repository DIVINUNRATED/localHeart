#include "ColourPalette.h"
#include "Icons.h"

using namespace theme;
using icons::u8;

const std::vector<juce::Colour>& ColourPalette::swatches()
{
    static const std::vector<juce::Colour> list = []
    {
        std::vector<juce::Colour> v;
        // 7 tons par teinte, du clair au sombre (saturation, luminosité)
        const float tones[7][2] = { { 0.30f, 0.86f }, { 0.50f, 0.76f }, { 0.68f, 0.64f }, { 0.82f, 0.52f },
                                    { 0.85f, 0.40f }, { 0.80f, 0.29f }, { 0.70f, 0.18f } };
        for (auto& t : tones)
            for (int h = 0; h < cols; ++h)
                v.push_back (juce::Colour::fromHSL ((float) h / (float) cols, t[0], t[1], 1.0f));
        for (int i = 0; i < cols; ++i)                                      // gris, du blanc au noir
            v.push_back (juce::Colour::greyLevel (1.0f - (float) i / (float) (cols - 1)));
        return v;
    }();
    return list;
}

ColourPalette::ColourPalette (juce::Colour c, std::function<void (juce::Colour)> f, bool withAuto, bool live)
    : current (c.withAlpha (1.0f)), original (c.withAlpha (1.0f)), onPick (std::move (f)), offerAuto (withAuto), liveDrag (live)
{
    hue = current.getHue(); sat = current.getSaturation(); bri = current.getBrightness();
    hex.setFont (font (13.0f));
    hex.setInputRestrictions (7, "#0123456789abcdefABCDEF");
    hex.setText ("#" + current.toDisplayString (false), false);
    hex.setJustification (juce::Justification::centredLeft);
    hex.onReturnKey = [this]
    {
        auto t = hex.getText().trim().removeCharacters ("#");
        if (t.length() == 6) pick (juce::Colour ((juce::uint32) (0xff000000u | (juce::uint32) t.getHexValue32())), true);
    };
    hex.onFocusLost = hex.onReturnKey;
    addAndMakeVisible (hex);
    setSize (cols * cell + 24, 402 + (offerAuto ? 34 : 0));
}

void ColourPalette::show (juce::Colour current, std::function<void (juce::Colour)> onPick, juce::Component& target, bool offerAuto,
                          juce::Rectangle<int> screenArea, bool shared)
{
    auto p = std::make_unique<ColourPalette> (current, std::move (onPick), offerAuto, ! shared);
    auto* top = target.getTopLevelComponent();
    if (screenArea.isEmpty()) screenArea = target.getScreenBounds();
    p->setLookAndFeel (&target.getLookAndFeel());
    juce::CallOutBox::launchAsynchronously (std::move (p), top->getLocalArea (nullptr, screenArea), top);
}

juce::Rectangle<int> ColourPalette::swatchBounds (int i) const
{
    return { grid.getX() + (i % cols) * cell, grid.getY() + (i / cols) * cell, cell, cell };
}

juce::Rectangle<int> ColourPalette::recentBounds (int i) const
{
    return { recentRow.getX() + i * cell, recentRow.getY(), cell, cell };
}

void ColourPalette::resized()
{
    auto r = getLocalBounds().reduced (12, 10);
    r.removeFromTop (16);                                           // « NUANCIER »
    grid = r.removeFromTop (8 * cell).withWidth (cols * cell);
    r.removeFromTop (6);
    r.removeFromTop (14);                                           // « RÉCENTES »
    recentRow = r.removeFromTop (cell).withWidth (cols * cell);
    r.removeFromTop (10);
    r.removeFromTop (14);                                           // « SUR MESURE »
    auto custom = r.removeFromTop (124);
    hueBar = custom.removeFromRight (18);
    custom.removeFromRight (8);
    auto side = custom.removeFromRight (86);
    custom.removeFromRight (8);
    square = custom;
    preview = side.removeFromTop (60);
    side.removeFromTop (8);
    hex.setBounds (side.removeFromTop (26));
    if (offerAuto)
    {
        r.removeFromTop (8);
        autoBtn = r.removeFromTop (26);
    }
}

void ColourPalette::paint (juce::Graphics& g)
{
    g.fillAll (panel);
    auto head = [&] (const juce::String& t, int y)
    {
        g.setColour (dim);
        g.setFont (caps (11.0f));
        g.drawText (t, 12, y, getWidth() - 24, 14, juce::Justification::centredLeft);
    };
    head ("NUANCIER", grid.getY() - 16);
    head (u8 ("RÉCENTES"), recentRow.getY() - 14);
    head ("SUR MESURE", square.getY() - 14);

    const auto& sw = swatches();
    for (int i = 0; i < (int) sw.size(); ++i)
    {
        auto b = swatchBounds (i).reduced (1);
        g.setColour (sw[(size_t) i]);
        g.fillRect (b);
        if (sw[(size_t) i].getARGB() == current.getARGB() || i == hoverSwatch)
        {
            g.setColour (sw[(size_t) i].getPerceivedBrightness() > 0.55f ? juce::Colours::black : juce::Colours::white);
            g.drawRect (b, i == hoverSwatch ? 1 : 2);
        }
    }
    const auto rec = recent();
    for (int i = 0; i < cols; ++i)
    {
        auto b = recentBounds (i).reduced (1);
        if (i < rec.size())
        {
            g.setColour (juce::Colour::fromString (rec[i]));
            g.fillRect (b);
            if (i == hoverRecent) { g.setColour (text); g.drawRect (b, 1); }
        }
        else
        {
            g.setColour (faint);
            g.drawRect (b, 1);
        }
    }

    // Carré saturation / luminosité pour la teinte en cours
    if (! squareImg.isValid() || squareImg.getWidth() != square.getWidth() || std::abs (squareHue - hue) > 1.0e-4f)
    {
        squareHue = hue;
        squareImg = juce::Image (juce::Image::RGB, juce::jmax (1, square.getWidth()), juce::jmax (1, square.getHeight()), false);
        juce::Image::BitmapData bd (squareImg, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < bd.height; ++y)
            for (int x = 0; x < bd.width; ++x)
                bd.setPixelColour (x, y, juce::Colour (hue, (float) x / (float) juce::jmax (1, bd.width - 1),
                                                       1.0f - (float) y / (float) juce::jmax (1, bd.height - 1), 1.0f));
    }
    g.drawImageAt (squareImg, square.getX(), square.getY());
    g.setColour (faint);
    g.drawRect (square, 1);
    const auto sp = juce::Point<float> (square.getX() + sat * (square.getWidth() - 1), square.getY() + (1.0f - bri) * (square.getHeight() - 1));
    g.setColour (juce::Colours::black);
    g.drawEllipse (juce::Rectangle<float> (10, 10).withCentre (sp), 2.0f);
    g.setColour (juce::Colours::white);
    g.drawEllipse (juce::Rectangle<float> (7, 7).withCentre (sp), 1.0f);

    for (int y = 0; y < hueBar.getHeight(); ++y)
    {
        g.setColour (juce::Colour ((float) y / (float) hueBar.getHeight(), 0.9f, 1.0f, 1.0f));
        g.fillRect (hueBar.getX(), hueBar.getY() + y, hueBar.getWidth(), 1);
    }
    g.setColour (text);
    const int hy = hueBar.getY() + (int) (hue * hueBar.getHeight());
    g.drawRect (hueBar.getX() - 2, hy - 2, hueBar.getWidth() + 4, 5, 2);

    // Avant / après
    auto pv = preview;
    g.setColour (original);
    g.fillRect (pv.removeFromBottom (pv.getHeight() / 2));
    g.setColour (current);
    g.fillRect (pv);
    g.setColour (faint);
    g.drawRect (preview, 1);

    if (offerAuto)
    {
        g.setColour (recessCol);
        g.fillRect (autoBtn);
        g.setColour (text);
        g.drawRect (autoBtn, 1);
        g.setFont (caps (12.0f));
        g.drawText (u8 ("COULEUR AUTOMATIQUE"), autoBtn, juce::Justification::centred);
    }
}

juce::StringArray ColourPalette::recent() const
{
    auto l = juce::StringArray::fromTokens (ui->getString ("recentColours"), ",", {});
    l.removeEmptyStrings();
    return l;
}

void ColourPalette::remember (juce::Colour c)
{
    auto l = recent();
    l.removeString (c.toString());
    l.insert (0, c.toString());
    while (l.size() > cols) l.remove (cols);
    ui->setQuiet ("recentColours", l.joinIntoString (","));
}

void ColourPalette::pick (juce::Colour c, bool keep)
{
    current = c.withAlpha (1.0f);
    hue = current.getHue(); sat = current.getSaturation(); bri = current.getBrightness();
    hex.setText ("#" + current.toDisplayString (false), false);
    if (keep) remember (current);
    if (onPick) onPick (current);
    repaint();
}

void ColourPalette::dragAt (juce::Point<int> p)
{
    if (drag == Drag::square)
    {
        sat = juce::jlimit (0.0f, 1.0f, (float) (p.x - square.getX()) / (float) juce::jmax (1, square.getWidth() - 1));
        bri = 1.0f - juce::jlimit (0.0f, 1.0f, (float) (p.y - square.getY()) / (float) juce::jmax (1, square.getHeight() - 1));
    }
    else if (drag == Drag::hue)
        hue = juce::jlimit (0.0f, 0.999f, (float) (p.y - hueBar.getY()) / (float) juce::jmax (1, hueBar.getHeight()));
    else return;
    current = juce::Colour (hue, sat, bri, 1.0f);
    hex.setText ("#" + current.toDisplayString (false), false);
    if (onPick && liveDrag) onPick (current);
    repaint();
}

void ColourPalette::mouseDown (const juce::MouseEvent& e)
{
    const auto p = e.getPosition();
    const auto& sw = swatches();
    for (int i = 0; i < (int) sw.size(); ++i)
        if (swatchBounds (i).contains (p)) { pick (sw[(size_t) i], true); return; }
    const auto rec = recent();
    for (int i = 0; i < rec.size(); ++i)
        if (recentBounds (i).contains (p)) { pick (juce::Colour::fromString (rec[i]), true); return; }
    if (square.expanded (4).contains (p)) { drag = Drag::square; dragAt (p); return; }
    if (hueBar.expanded (4).contains (p)) { drag = Drag::hue; dragAt (p); return; }
    if (offerAuto && autoBtn.contains (p))
    {
        if (onPick) onPick (juce::Colour());
        if (auto* box = findParentComponentOfClass<juce::CallOutBox>()) box->dismiss();
    }
}

void ColourPalette::mouseDrag (const juce::MouseEvent& e) { dragAt (e.getPosition()); }

void ColourPalette::mouseUp (const juce::MouseEvent&)
{
    if (drag != Drag::none)
    {
        remember (current);
        if (onPick && ! liveDrag) onPick (current);
    }
    drag = Drag::none;
}

void ColourPalette::mouseMove (const juce::MouseEvent& e)
{
    int hs = -1, hr = -1;
    for (int i = 0; i < (int) swatches().size(); ++i) if (swatchBounds (i).contains (e.getPosition())) hs = i;
    for (int i = 0; i < cols; ++i) if (recentBounds (i).contains (e.getPosition())) hr = i;
    if (hs != hoverSwatch || hr != hoverRecent) { hoverSwatch = hs; hoverRecent = hr; repaint(); }
}

void ColourPalette::mouseExit (const juce::MouseEvent&)
{
    hoverSwatch = hoverRecent = -1;
    repaint();
}
