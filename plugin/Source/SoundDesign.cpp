#include "SoundDesign.h"
#include <set>

using namespace theme;
using namespace lh::mod;

namespace
{
    // --- Pip-Boy : phosphore vert, boîtier olive, boutons ambrés -------------
    const juce::Colour phos      (0xff3dff7f);   // trait lumineux
    const juce::Colour phosMid   (0xff23b558);
    const juce::Colour phosDim   (0xff16703a);
    const juce::Colour phosFaint (0xff0d3a1f);
    const juce::Colour screenBg  (0xff061409);
    const juce::Colour amber     (0xffffa526);

    // Câbles de patch : couleurs de vrais câbles
    const juce::Colour cableColours[] = { juce::Colour (0xffe5483c), juce::Colour (0xfff0b429), juce::Colour (0xff3f8fe8), juce::Colour (0xff3fcf6a),
                                          juce::Colour (0xffe9e9e3), juce::Colour (0xffa86ae0), juce::Colour (0xffff7b2c) };
    constexpr int numCableColours = 7;

    juce::Font pipFont (float size)   { return caps (size); }
    juce::Font pipValue (float size)  { return lcdFont (size); }

    /** Texte phosphore avec halo */
    void glowText (juce::Graphics& g, const juce::String& t, juce::Rectangle<float> r, juce::Font f,
                   juce::Justification j, juce::Colour c = phos)
    {
        g.setFont (f);
        g.setColour (c.withAlpha (0.22f));
        for (auto d : { juce::Point<float> (-1, 0), juce::Point<float> (1, 0), juce::Point<float> (0, -1), juce::Point<float> (0, 1) })
            g.drawText (t, r.translated (d.x, d.y), j, false);
        g.setColour (c);
        g.drawText (t, r, j, false);
    }

    /** Trait phosphore (halo + cœur) */
    void glowPath (juce::Graphics& g, const juce::Path& p, juce::Colour c, float w)
    {
        g.setColour (c.withAlpha (0.18f));
        g.strokePath (p, juce::PathStrokeType (w * 3.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (c);
        g.strokePath (p, juce::PathStrokeType (w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    /** Cadre à équerres (comme le « STATS » du Pip-Boy) */
    void bracketBox (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, float arm = 14.0f)
    {
        juce::Path p;
        p.startNewSubPath (r.getX(), r.getY() + arm); p.lineTo (r.getX(), r.getY()); p.lineTo (r.getX() + arm, r.getY());
        p.startNewSubPath (r.getRight() - arm, r.getY()); p.lineTo (r.getRight(), r.getY()); p.lineTo (r.getRight(), r.getY() + arm);
        p.startNewSubPath (r.getRight(), r.getBottom() - arm); p.lineTo (r.getRight(), r.getBottom()); p.lineTo (r.getRight() - arm, r.getBottom());
        p.startNewSubPath (r.getX() + arm, r.getBottom()); p.lineTo (r.getX(), r.getBottom()); p.lineTo (r.getX(), r.getBottom() - arm);
        glowPath (g, p, c, 1.6f);
    }

    void casingScrew (juce::Graphics& g, juce::Point<float> c, float r = 7.0f)
    {
        juce::ColourGradient sg (juce::Colour (0xffb7b29a), c.x - r, c.y - r, juce::Colour (0xff3b392c), c.x + r, c.y + r, false);
        g.setGradientFill (sg);
        g.fillEllipse (c.x - r, c.y - r, r * 2, r * 2);
        g.setColour (juce::Colour (0xff1e1d16));
        g.drawEllipse (c.x - r, c.y - r, r * 2, r * 2, 1.0f);
        g.drawLine (c.x - r * 0.6f, c.y - r * 0.6f, c.x + r * 0.6f, c.y + r * 0.6f, 1.6f);
        g.drawLine (c.x - r * 0.6f, c.y + r * 0.6f, c.x + r * 0.6f, c.y - r * 0.6f, 1.6f);
    }

    // Ailes : fond blanc rendu transparent (remplissage depuis les bords)
    juce::Image makeWings()
    {
        auto src = juce::ImageCache::getFromMemory (BinaryData::wings_png, BinaryData::wings_pngSize);
        if (! src.isValid()) return {};
        juce::Image img (juce::Image::ARGB, src.getWidth(), src.getHeight(), true);
        {
            juce::Graphics g (img);
            g.drawImageAt (src, 0, 0);
        }
        const int w = img.getWidth(), h = img.getHeight();
        juce::Image::BitmapData bd (img, juce::Image::BitmapData::readWrite);
        std::vector<char> seen ((size_t) (w * h), 0);
        std::vector<int> stack;
        auto isBg = [&] (int x, int y) { return bd.getPixelColour (x, y).getPerceivedBrightness() > 0.94f; };
        for (int x = 0; x < w; ++x) { stack.push_back (x); stack.push_back ((h - 1) * w + x); }
        for (int y = 0; y < h; ++y) { stack.push_back (y * w); stack.push_back (y * w + w - 1); }
        while (! stack.empty())
        {
            const int i = stack.back(); stack.pop_back();
            if (seen[(size_t) i]) continue;
            const int x = i % w, y = i / w;
            if (! isBg (x, y)) continue;
            seen[(size_t) i] = 1;
            bd.setPixelColour (x, y, juce::Colours::transparentBlack);
            if (x > 0) stack.push_back (i - 1);
            if (x < w - 1) stack.push_back (i + 1);
            if (y > 0) stack.push_back (i - w);
            if (y < h - 1) stack.push_back (i + w);
        }
        return img;
    }
}

//==============================================================================
WingsButton::WingsButton()
{
    wings = makeWings();
    setTooltip ("Sound design : rack modulaire");
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void WingsButton::setTint (juce::Colour c)
{
    // Version écran : les ailes deviennent du phosphore
    glow = c;
    if (! wings.isValid()) return;
    juce::Image::BitmapData bd (wings, juce::Image::BitmapData::readWrite);
    for (int y = 0; y < wings.getHeight(); ++y)
        for (int x = 0; x < wings.getWidth(); ++x)
        {
            auto px = bd.getPixelColour (x, y);
            if (px.getAlpha() == 0) continue;
            const float b = 0.35f + 0.65f * px.getPerceivedBrightness();
            bd.setPixelColour (x, y, c.withMultipliedBrightness (b).withAlpha (px.getFloatAlpha()));
        }
}

void WingsButton::mouseEnter (const juce::MouseEvent&) { hover = true; startTimerHz (60); }
void WingsButton::mouseExit (const juce::MouseEvent&)  { hover = false; }
void WingsButton::mouseUp (const juce::MouseEvent& e)  { if (contains (e.getPosition()) && onClick) onClick(); }

void WingsButton::timerCallback()
{
    amount += ((hover ? 1.0f : 0.0f) - amount) * 0.15f;
    t += 0.16f;
    if (! hover && amount < 0.01f) { amount = 0.0f; stopTimer(); }
    repaint();
}

void WingsButton::paint (juce::Graphics& g)
{
    if (! wings.isValid()) return;
    auto r = getLocalBounds().toFloat().reduced (2.0f);

    if (amount > 0.01f)
    {
        juce::ColourGradient halo (glow.withAlpha (0.22f * amount), r.getCentreX(), r.getCentreY(),
                                   glow.withAlpha (0.0f), r.getRight(), r.getCentreY(), true);
        g.setGradientFill (halo);
        g.fillEllipse (r);
    }

    const float scale = juce::jmin (r.getWidth() / wings.getWidth(), r.getHeight() / wings.getHeight());
    const float w = wings.getWidth() * scale, h = wings.getHeight() * scale;
    const float x0 = r.getCentreX() - w * 0.5f, y0 = r.getCentreY() - h * 0.5f + std::sin (t) * 1.5f * amount;
    const float flap = std::sin (t) * 0.32f * amount;
    const int half = wings.getWidth() / 2;
    {
        juce::Graphics::ScopedSaveState ss (g);
        g.addTransform (juce::AffineTransform::rotation (-flap, r.getCentreX(), r.getCentreY()));
        g.setOpacity (0.85f + 0.15f * amount);
        g.drawImage (wings, x0, y0, w * 0.5f, h, 0, 0, half, wings.getHeight());
    }
    {
        juce::Graphics::ScopedSaveState ss (g);
        g.addTransform (juce::AffineTransform::rotation (flap, r.getCentreX(), r.getCentreY()));
        g.setOpacity (0.85f + 0.15f * amount);
        g.drawImage (wings, x0 + w * 0.5f, y0, w * 0.5f, h, half, 0, wings.getWidth() - half, wings.getHeight());
    }
}

//==============================================================================
AmberButton::AmberButton (const juce::String& label, const juce::String& tip) : juce::Button (label)
{
    setTooltip (tip);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void AmberButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    auto b = getLocalBounds().toFloat();

    // Étiquette gravée au-dessus (comme STATS / ITEMS / DATA)
    auto labelArea = b.removeFromTop (20.0f);
    g.setFont (caps (14.0f));
    g.setColour (juce::Colours::black.withAlpha (0.55f));
    g.drawText (getButtonText(), labelArea.translated (0.0f, 1.0f), juce::Justification::centred);
    g.setColour (juce::Colour (0xffe7c46a).withAlpha (isEnabled() ? 0.95f : 0.4f));
    g.drawText (getButtonText(), labelArea, juce::Justification::centred);

    const float d = juce::jmin (b.getWidth(), b.getHeight()) - 4.0f;
    auto ring = juce::Rectangle<float> (d, d).withCentre (b.getCentre());

    // Bague métal sombre
    juce::Path outer;
    outer.addEllipse (ring);
    juce::DropShadow (juce::Colours::black.withAlpha (0.7f), 8, { 0, 4 }).drawForPath (g, outer);
    juce::ColourGradient rg (juce::Colour (0xff5a5646), ring.getX(), ring.getY(), juce::Colour (0xff17160f), ring.getX(), ring.getBottom(), false);
    g.setGradientFill (rg);
    g.fillEllipse (ring);
    g.setColour (juce::Colours::black);
    g.drawEllipse (ring, 1.2f);

    // Dôme ambré lumineux
    auto dome = ring.reduced (d * 0.14f).translated (0.0f, down ? 1.2f : 0.0f);
    const bool on = lit && isEnabled();
    auto base = on ? amber.brighter (over ? 0.15f : 0.0f) : juce::Colour (0xff5a3a12);
    if (on)
    {
        juce::ColourGradient halo (amber.withAlpha (over ? 0.55f : 0.35f), dome.getCentreX(), dome.getCentreY(),
                                   amber.withAlpha (0.0f), dome.getRight() + 14.0f, dome.getCentreY(), true);
        g.setGradientFill (halo);
        g.fillEllipse (dome.expanded (14.0f));
    }
    juce::ColourGradient dg (base.brighter (0.55f), dome.getCentreX() - dome.getWidth() * 0.15f, dome.getY() + dome.getHeight() * 0.25f,
                             base.darker (down ? 0.6f : 0.45f), dome.getRight(), dome.getBottom(), true);
    g.setGradientFill (dg);
    g.fillEllipse (dome);
    juce::ColourGradient core (juce::Colours::white.withAlpha (on ? 0.35f : 0.05f), dome.getCentreX(), dome.getCentreY() - dome.getHeight() * 0.1f,
                               juce::Colours::transparentWhite, dome.getRight(), dome.getCentreY(), true);
    g.setGradientFill (core);
    g.fillEllipse (dome.reduced (dome.getWidth() * 0.18f));
    g.setColour (juce::Colours::black.withAlpha (0.7f));
    g.drawEllipse (dome, 1.0f);
    g.setColour (juce::Colours::white.withAlpha (on ? 0.6f : 0.15f));
    g.fillEllipse (dome.getX() + dome.getWidth() * 0.25f, dome.getY() + dome.getHeight() * 0.12f, dome.getWidth() * 0.32f, dome.getHeight() * 0.18f);
}

//==============================================================================
void OutputGauge::setLevel (float l)
{
    level = l;
    const float target = juce::jlimit (0.0f, 1.0f, level);
    const float before = shown;
    shown += (target - shown) * (target > shown ? 0.5f : 0.12f);
    if (std::abs (shown - before) > 0.002f) repaint();
}

void OutputGauge::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat().reduced (3.0f);
    const float d = juce::jmin (b.getWidth(), b.getHeight());
    auto r = juce::Rectangle<float> (d, d).withCentre (b.getCentre());

    juce::Path bezel;
    bezel.addEllipse (r);
    juce::DropShadow (juce::Colours::black.withAlpha (0.6f), 8, { 0, 3 }).drawForPath (g, bezel);
    juce::ColourGradient bg (juce::Colour (0xffc9c3a8), r.getX(), r.getY(), juce::Colour (0xff4c4836), r.getRight(), r.getBottom(), false);
    g.setGradientFill (bg);
    g.fillEllipse (r);
    auto face = r.reduced (d * 0.08f);
    juce::ColourGradient fg (juce::Colour (0xfff1ecd6), face.getCentreX(), face.getY(), juce::Colour (0xffcfc8ab), face.getCentreX(), face.getBottom(), false);
    g.setGradientFill (fg);
    g.fillEllipse (face);

    const auto c = face.getCentre();
    const float rr = face.getWidth() * 0.42f;
    const float a0 = juce::MathConstants<float>::pi * -0.72f, a1 = juce::MathConstants<float>::pi * 0.72f;
    juce::Path red;
    red.addCentredArc (c.x, c.y, rr, rr, 0.0f, a0 + (a1 - a0) * 0.75f, a1, true);
    g.setColour (juce::Colour (0xffd23b2a));
    g.strokePath (red, juce::PathStrokeType (face.getWidth() * 0.07f));
    for (int i = 0; i <= 10; ++i)
    {
        const float a = a0 + (a1 - a0) * i / 10.0f;
        const float l = i % 5 == 0 ? 8.0f : 4.0f;
        g.setColour (juce::Colour (0xff2a271d));
        g.drawLine (c.x + std::sin (a) * rr, c.y - std::cos (a) * rr, c.x + std::sin (a) * (rr - l), c.y - std::cos (a) * (rr - l), 1.2f);
    }
    g.setColour (juce::Colour (0xff2a271d));
    g.setFont (caps (10.0f));
    g.drawText ("OUT x100", face.withTrimmedTop (face.getHeight() * 0.58f).withHeight (12.0f), juce::Justification::centred);

    const float a = a0 + (a1 - a0) * shown;
    g.setColour (juce::Colours::black.withAlpha (0.25f));
    g.drawLine (c.x + 1.5f, c.y + 2.0f, c.x + 1.5f + std::sin (a) * rr * 0.95f, c.y + 2.0f - std::cos (a) * rr * 0.95f, 2.4f);
    g.setColour (juce::Colour (0xff1b1a14));
    g.drawLine (c.x, c.y, c.x + std::sin (a) * rr * 0.95f, c.y - std::cos (a) * rr * 0.95f, 2.0f);
    g.setColour (juce::Colour (0xffd23b2a));
    g.drawLine (c.x + std::sin (a) * rr * 0.7f, c.y - std::cos (a) * rr * 0.7f, c.x + std::sin (a) * rr * 0.95f, c.y - std::cos (a) * rr * 0.95f, 2.0f);
    juce::ColourGradient hub (juce::Colour (0xff8e8a75), c.x - 4, c.y - 4, juce::Colour (0xff2a271d), c.x + 4, c.y + 4, false);
    g.setGradientFill (hub);
    g.fillEllipse (c.x - 6.0f, c.y - 6.0f, 12.0f, 12.0f);
    g.setColour (juce::Colours::white.withAlpha (0.12f));
    g.fillEllipse (face.getX() + face.getWidth() * 0.15f, face.getY() + face.getHeight() * 0.06f, face.getWidth() * 0.5f, face.getHeight() * 0.25f);
}

//==============================================================================
ModularCanvas::ModularCanvas (LocalHeartProcessor& p, Patch& pa) : proc (p), patch (pa)
{
    setOpaque (true);
    updateSize();
}

void ModularCanvas::updateSize()
{
    int w = 1500, h = 2 * moduleH + 80;
    for (auto& m : patch.modules)
    {
        w = juce::jmax (w, (int) m.x + defOf (m.type).width + 300);
        h = juce::jmax (h, (int) m.y + moduleH + 120);
    }
    setSize (w, h);
}

juce::Rectangle<float> ModularCanvas::moduleBounds (int i) const
{
    auto& m = patch.modules[(size_t) i];
    return { m.x, m.y, (float) defOf (m.type).width, (float) moduleH };
}

int ModularCanvas::moduleIndex (const juce::String& id) const
{
    for (size_t i = 0; i < patch.modules.size(); ++i) if (patch.modules[i].id == id) return (int) i;
    return -1;
}

juce::Point<float> ModularCanvas::jackPos (int i, bool output, int port) const
{
    auto b = moduleBounds (i);
    auto& d = defOf (patch.modules[(size_t) i].type);
    const int n = (int) (output ? d.outs.size() : d.ins.size());
    const float y = output ? b.getBottom() - 34.0f : b.getBottom() - 88.0f;
    const float spacing = juce::jmin (46.0f, (b.getWidth() - 24.0f) / juce::jmax (1, n));
    const float x0 = b.getCentreX() - spacing * (n - 1) * 0.5f;
    return { x0 + port * spacing, y };
}

juce::Rectangle<float> ModularCanvas::scopeBounds (int i) const
{
    auto b = moduleBounds (i);
    return { b.getX() + 12.0f, b.getY() + 40.0f, b.getWidth() - 24.0f, 120.0f };
}

juce::Rectangle<float> ModularCanvas::knobBounds (int i, int pi) const
{
    auto b = moduleBounds (i);
    auto& m = patch.modules[(size_t) i];
    auto& d = defOf (m.type);
    const int np = (int) d.params.size();
    auto area = juce::Rectangle<float> (b.getX() + 8.0f, b.getY() + 36.0f, b.getWidth() - 16.0f, b.getHeight() - 156.0f);
    if (m.type == Type::scope) area = { b.getX() + 8.0f, b.getY() + 166.0f, b.getWidth() - 16.0f, 60.0f };
    int cols = 1;
    {
        // Le nombre de colonnes qui donne les plus gros potards
        float best = -1.0f;
        for (int c = 1; c <= juce::jmin (4, juce::jmax (1, np)); ++c)
        {
            const int rows = (np + c - 1) / c;
            const float size = juce::jmin (area.getWidth() / (float) c - 14.0f, area.getHeight() / (float) juce::jmax (1, rows) - 32.0f, 46.0f);
            if (size > best + 0.5f) { best = size; cols = c; }
        }
    }
    if (d.skin != skinPhosphor)
    {
        // Appareil illustré : l'écran en haut, les boutons dessous (le synthé : clavier en bas)
        auto disp = displayBounds (i);
        if (d.display == dispKeys) area = { b.getX() + 10.0f, b.getY() + 38.0f, b.getWidth() - 20.0f, disp.getY() - b.getY() - 42.0f };
        else area = { b.getX() + 10.0f, disp.getBottom() + 4.0f, b.getWidth() - 20.0f, b.getBottom() - 120.0f - disp.getBottom() - 4.0f };
        cols = np >= 8 ? (np == 10 ? 5 : 4) : juce::jlimit (1, 5, np);
    }
    const int rows = (np + cols - 1) / juce::jmax (1, cols);
    const float cw = area.getWidth() / cols, ch = area.getHeight() / juce::jmax (1, rows);
    const int r = pi / cols, c = pi % cols;
    const int inRow = juce::jmin (cols, np - r * cols);
    const float offset = (cols - inRow) * cw * 0.5f;
    return { area.getX() + offset + c * cw, area.getY() + r * ch, cw, ch };
}

ModularCanvas::JackHit ModularCanvas::jackAt (juce::Point<float> p) const
{
    for (int i = (int) patch.modules.size() - 1; i >= 0; --i)
    {
        auto& d = defOf (patch.modules[(size_t) i].type);
        for (int k = 0; k < (int) d.ins.size(); ++k)
            if (jackPos (i, false, k).getDistanceFrom (p) < 12.0f) return { i, false, k };
        for (int k = 0; k < (int) d.outs.size(); ++k)
            if (jackPos (i, true, k).getDistanceFrom (p) < 12.0f) return { i, true, k };
    }
    return {};
}

ModularCanvas::KnobHit ModularCanvas::knobAt (juce::Point<float> p) const
{
    for (int i = (int) patch.modules.size() - 1; i >= 0; --i)
    {
        if (! moduleBounds (i).contains (p)) continue;
        auto& d = defOf (patch.modules[(size_t) i].type);
        if (d.type == Type::xy) return {};
        for (int k = 0; k < (int) d.params.size(); ++k)
            if (knobBounds (i, k).reduced (4.0f, d.skin != skinPhosphor ? 8.0f : 14.0f).contains (p)) return { i, k };
        return {};
    }
    return {};
}

int ModularCanvas::moduleAt (juce::Point<float> p) const
{
    for (int i = (int) patch.modules.size() - 1; i >= 0; --i)
        if (moduleBounds (i).contains (p)) return i;
    return -1;
}

float ModularCanvas::toNorm (const ParamDef& d, float v) const
{
    if (d.log) return std::log (v / d.min) / std::log (d.max / d.min);
    return (v - d.min) / (d.max - d.min);
}

float ModularCanvas::fromNorm (const ParamDef& d, float n) const
{
    n = juce::jlimit (0.0f, 1.0f, n);
    float v = d.log ? d.min * std::pow (d.max / d.min, n) : d.min + n * (d.max - d.min);
    if (d.steps > 1) v = d.min + std::round ((v - d.min) / (d.max - d.min) * (d.steps - 1)) * (d.max - d.min) / (d.steps - 1);
    return v;
}

juce::String ModularCanvas::valueText (const ParamDef& d, float v) const
{
    const juce::String n (d.name);
    if (n == "WAVE" || n == "SHAPE")
    {
        static const char* w[] = { "SIN", "TRI", "SAW", "SQR" };
        const float f = juce::jlimit (0.0f, 3.0f, v);
        const int a = (int) f;
        return std::abs (f - std::round (f)) < 0.08f ? juce::String (w[(int) std::round (f)]) : juce::String (w[a]) + ">" + w[juce::jmin (3, a + 1)];
    }
    if (n == "MODE") { static const char* m[] = { "LP", "BP", "HP" }; return m[juce::jlimit (0, 2, (int) std::round (v))]; }
    if (n == "OCTAVE" || n == "TUNE") return (v > 0 ? "+" : "") + juce::String ((int) std::round (v)) + (n == "TUNE" ? " ST" : "");
    if (juce::String (d.unit) == "st") return (v > 0.5f ? "+" : "") + juce::String ((int) std::round (v));
    if (n == "RATE" && d.steps == 3) { static const char* r[] = { "1/4", "1/8", "1/16" }; return r[juce::jlimit (0, 2, (int) std::round (v))]; }
    if (n == "SCALE") { static const char* sc[] = { "MAJ", "MIN", "PENTA", "BLUES", "CHRO" }; return sc[juce::jlimit (0, 4, (int) std::round (v))]; }
    if (n == "ROOT") { static const char* nt[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }; return nt[juce::jlimit (0, 11, (int) std::round (v))]; }
    if (n == "TYPE") { static const char* t[] = { "CHORUS", "FLANGER", "PHASER" }; return t[juce::jlimit (0, 2, (int) std::round (v))]; }
    if (juce::String (d.unit) == "dB") return juce::String ((int) std::round (v)) + " dB";
    if (juce::String (d.unit) == ":1") return juce::String (v, 1) + ":1";
    if (juce::String (d.unit) == "Hz") return v >= 1000.0f ? juce::String (v / 1000.0f, 1) + "K" : juce::String (v, v < 10.0f ? 2 : 0);
    if (juce::String (d.unit) == "s") return v < 1.0f ? juce::String ((int) (v * 1000.0f)) + "MS" : juce::String (v, 2) + "S";
    if (juce::String (d.unit) == "ct") return juce::String ((int) v) + " CT";
    if (juce::String (d.unit) == "x") return juce::String (v, 1) + "X";
    if (d.min < 0.0f) return juce::String (v, 2);
    return juce::String ((int) std::round (toNorm (d, v) * 100.0f)) + " %";
}


juce::Rectangle<float> ModularCanvas::displayBounds (int i) const
{
    auto b = moduleBounds (i);
    const auto& d = defOf (patch.modules[(size_t) i].type);
    float h = 0.0f;
    switch (d.display)
    {
        case dispReels: h = 104.0f; break;   case dispLeds: h = 70.0f; break;    case dispWave: h = 92.0f; break;
        case dispVu: h = 80.0f; break;       case dispXY: h = 156.0f; break;     case dispCalc: h = 112.0f; break;
        case dispLcd: h = 56.0f; break;      case dispVu2: h = 80.0f; break;     case dispConsole: h = 54.0f; break;
        case dispKeys: return { b.getX() + 10.0f, b.getBottom() - 166.0f, b.getWidth() - 20.0f, 40.0f };
        default: return {};
    }
    return { b.getX() + 10.0f, b.getY() + 38.0f, b.getWidth() - 20.0f, h };
}

namespace
{
    // Style « illustration » : aplats, gros contour sombre
    const juce::Colour inkLine (0xff141414);
    juce::Colour bodyFor (int skin)  { return skin == skinWhite ? juce::Colour (0xffeceae3) : skin == skinDark ? juce::Colour (0xff2c2d2f) : juce::Colour (0xff5b5e62); }
    juce::Colour labelFor (int skin) { return skin == skinWhite ? juce::Colour (0xff3a3a3a) : juce::Colour (0xffe9e9e6); }

    void outlineRect (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour fill, float radius = 4.0f, float w = 2.0f)
    {
        juce::ignoreUnused (w);
        // Encastré : ombre intérieure en haut, arête fine, reflet en bas
        juce::ColourGradient fg (fill.darker (0.12f), 0.0f, r.getY(), fill, 0.0f, r.getY() + juce::jmin (12.0f, r.getHeight() * 0.3f), false);
        g.setGradientFill (fg);
        g.fillRoundedRectangle (r, radius);
        g.setColour (juce::Colours::black.withAlpha (0.75f));
        g.drawRoundedRectangle (r, radius, 1.2f);
        g.setColour (juce::Colours::white.withAlpha (0.18f));
        g.drawLine (r.getX() + radius, r.getBottom() + 1.0f, r.getRight() - radius, r.getBottom() + 1.0f, 1.0f);
    }

    void vuMeter (juce::Graphics& g, juce::Rectangle<float> r, float level, const juce::String& label)
    {
        outlineRect (g, r, juce::Colour (0xfff3e9c6), 3.0f, 1.8f);
        const auto c = juce::Point<float> (r.getCentreX(), r.getBottom() - 6.0f);
        const float rad = juce::jmin (r.getWidth() * 0.45f, r.getHeight() - 14.0f);
        const float a0 = -0.8f, a1 = 0.8f;
        juce::Path scale, red;
        scale.addCentredArc (c.x, c.y, rad, rad, 0.0f, a0, a0 + (a1 - a0) * 0.72f, true);
        red.addCentredArc (c.x, c.y, rad, rad, 0.0f, a0 + (a1 - a0) * 0.72f, a1, true);
        g.setColour (juce::Colour (0xff2a2a2a));
        g.strokePath (scale, juce::PathStrokeType (1.4f));
        g.setColour (juce::Colour (0xffd8382c));
        g.strokePath (red, juce::PathStrokeType (3.0f));
        for (int k = 0; k <= 8; ++k)
        {
            const float a = a0 + (a1 - a0) * k / 8.0f;
            g.setColour (juce::Colour (0xff2a2a2a));
            g.drawLine (c.x + std::sin (a) * rad, c.y - std::cos (a) * rad, c.x + std::sin (a) * (rad - 5.0f), c.y - std::cos (a) * (rad - 5.0f), 1.0f);
        }
        const float a = a0 + (a1 - a0) * juce::jlimit (0.0f, 1.0f, level);
        g.setColour (inkLine);
        g.drawLine (c.x, c.y, c.x + std::sin (a) * rad * 0.98f, c.y - std::cos (a) * rad * 0.98f, 1.6f);
        g.setFont (caps (10.0f));
        g.drawText (label, r.withTrimmedTop (r.getHeight() * 0.42f).withHeight (12.0f), juce::Justification::centred);
    }
}

void ModularCanvas::paintDisplay (juce::Graphics& g, int i, juce::Rectangle<float> r)
{
    auto& m = patch.modules[(size_t) i];
    auto& d = defOf (m.type);
    auto& eng = proc.getModular();
    const double t = juce::Time::getMillisecondCounterHiRes() * 0.001;

    switch (d.display)
    {
        case dispReels:
        {
            // Deux bobines qui tournent pendant la lecture
            outlineRect (g, r, juce::Colour (0xffd9dde0), 4.0f);
            const float rad = juce::jmin (r.getHeight() * 0.42f, r.getWidth() * 0.22f);
            const float spin = proc.isPlaying() ? (float) std::fmod (t * 2.4, juce::MathConstants<double>::twoPi) : 0.0f;
            for (int k = 0; k < 2; ++k)
            {
                const auto c = juce::Point<float> (r.getX() + r.getWidth() * (k == 0 ? 0.27f : 0.73f), r.getCentreY() - 4.0f);
                g.setColour (juce::Colour (0xfffbfbf8));
                g.fillEllipse (c.x - rad, c.y - rad, rad * 2, rad * 2);
                g.setColour (inkLine);
                g.drawEllipse (c.x - rad, c.y - rad, rad * 2, rad * 2, 2.0f);
                g.setColour (juce::Colour (0xff5a5d60));
                for (int sp = 0; sp < 3; ++sp)
                {
                    const float a = spin * (k == 0 ? 1.0f : 1.15f) + sp * juce::MathConstants<float>::twoPi / 3.0f;
                    juce::Path blade;
                    blade.addRoundedRectangle (-rad * 0.12f, -rad * 0.85f, rad * 0.24f, rad * 0.5f, 3.0f);
                    g.fillPath (blade, juce::AffineTransform::rotation (a).translated (c.x, c.y));
                }
                g.setColour (inkLine);
                g.fillEllipse (c.x - rad * 0.16f, c.y - rad * 0.16f, rad * 0.32f, rad * 0.32f);
            }
            // tête de lecture + boutons verts
            g.setColour (juce::Colour (0xff6f7376));
            g.fillRect (r.getCentreX() - 18.0f, r.getBottom() - 16.0f, 36.0f, 8.0f);
            for (int k = 0; k < 6; ++k)
            {
                auto btn = juce::Rectangle<float> (r.getX() + 10.0f + k * 12.0f, r.getBottom() - 14.0f, 9.0f, 6.0f);
                g.setColour (k == 1 && proc.isPlaying() ? juce::Colour (0xff3ddc5a) : juce::Colour (0xff3f9e5a));
                g.fillRect (btn);
            }
            break;
        }
        case dispLeds:
        {
            // Afficheur à points rouges : le motif et le pas en cours
            outlineRect (g, r, juce::Colour (0xff0d0d0d), 3.0f);
            const int cur = eng.readStep (m.id);
            const float cw = (r.getWidth() - 16.0f) / 8.0f;
            for (int k = 0; k < 8; ++k)
            {
                const int level = juce::roundToInt ((m.params[(size_t) k] + 12.0f) / 24.0f * 6.0f);
                for (int row = 0; row < 7; ++row)
                {
                    const bool on = row <= level;
                    const float x = r.getX() + 8.0f + k * cw + cw * 0.5f, y = r.getBottom() - 9.0f - row * ((r.getHeight() - 16.0f) / 7.0f);
                    g.setColour (on ? (k == cur ? juce::Colour (0xffff6b4a) : juce::Colour (0xffc8261a)) : juce::Colour (0xff3a0f0b));
                    g.fillEllipse (x - 2.6f, y - 2.6f, 5.2f, 5.2f);
                }
            }
            break;
        }
        case dispWave:
        {
            // Écran bleu clair et onde verte (comme le rack blanc)
            outlineRect (g, r, juce::Colour (0xff9fd2e4), 3.0f);
            auto scr = r.reduced (7.0f);
            g.setColour (juce::Colour (0xff10261a));
            g.fillRect (scr);
            float buf[200];
            eng.readScope (m.id, buf, 200);
            juce::Path w;
            for (int k = 0; k < 200; ++k)
            {
                const float x = scr.getX() + scr.getWidth() * k / 199.0f;
                const float y = scr.getCentreY() - juce::jlimit (-1.0f, 1.0f, buf[k]) * scr.getHeight() * 0.45f;
                if (k == 0) w.startNewSubPath (x, y); else w.lineTo (x, y);
            }
            g.setColour (juce::Colour (0xff4ad86a));
            g.strokePath (w, juce::PathStrokeType (1.3f));
            break;
        }
        case dispVu:
            vuMeter (g, r.withSizeKeepingCentre (juce::jmin (r.getWidth(), 150.0f), r.getHeight()), eng.readMeter (m.id), "GR");
            break;
        case dispVu2:
        {
            auto left = r.withWidth (r.getWidth() * 0.5f - 4.0f);
            vuMeter (g, left, eng.readMeter (m.id, 0), "L");
            vuMeter (g, left.translated (r.getWidth() * 0.5f + 4.0f, 0.0f), eng.readMeter (m.id, 1), "R");
            break;
        }
        case dispConsole:
        {
            g.setColour (juce::Colour (0xffc8261a));
            for (int k = 0; k < 6; ++k) g.fillRect (r.getX() + 8.0f + k * 9.0f, r.getY() + 10.0f, 5.0f, 3.0f);
            vuMeter (g, r.withTrimmedLeft (r.getWidth() * 0.45f), eng.readMeter (m.id), "VU");
            break;
        }
        case dispXY:
        {
            // Écran à grille + sinus + point rouge déplaçable
            outlineRect (g, r, juce::Colour (0xff111213), 3.0f);
            auto scr = r.reduced (6.0f);
            g.setColour (juce::Colour (0xff3a3b3d));
            for (int k = 1; k < 8; ++k)
            {
                g.drawVerticalLine ((int) (scr.getX() + scr.getWidth() * k / 8.0f), scr.getY(), scr.getBottom());
                g.drawHorizontalLine ((int) (scr.getY() + scr.getHeight() * k / 8.0f), scr.getX(), scr.getRight());
            }
            juce::Path sine;
            for (int k = 0; k <= 60; ++k)
            {
                const float x = scr.getX() + scr.getWidth() * k / 60.0f;
                const float y = scr.getCentreY() - std::sin (k / 60.0f * juce::MathConstants<float>::twoPi * 2.0f) * scr.getHeight() * 0.18f * (0.4f + m.params[1]);
                if (k == 0) sine.startNewSubPath (x, y); else sine.lineTo (x, y);
            }
            g.setColour (juce::Colour (0xffff7a2b).withAlpha (0.6f));
            g.strokePath (sine, juce::PathStrokeType (1.4f));
            const float px = scr.getX() + scr.getWidth() * m.params[0], py = scr.getBottom() - scr.getHeight() * m.params[1];
            g.setColour (juce::Colours::white.withAlpha (0.25f));
            g.drawVerticalLine ((int) px, scr.getY(), scr.getBottom());
            g.drawHorizontalLine ((int) py, scr.getX(), scr.getRight());
            g.setColour (juce::Colour (0xffe8261a));
            g.fillEllipse (px - 7.0f, py - 7.0f, 14.0f, 14.0f);
            g.setColour (inkLine);
            g.drawEllipse (px - 7.0f, py - 7.0f, 14.0f, 14.0f, 1.5f);
            break;
        }
        case dispCalc:
        {
            // Petit écran vert + clavier (comme la « calculatrice »)
            static const char* scales[] = { "MAJEUR", "MINEUR", "PENTA", "BLUES", "CHROMA" };
            static const char* notes[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
            auto lcdR = r.withHeight (34.0f);
            outlineRect (g, lcdR, juce::Colour (0xffd9e6c8), 3.0f, 1.6f);
            g.setColour (juce::Colour (0xff1d2a12));
            g.setFont (lcdFont (19.0f));
            g.drawText (juce::String ("SO IS THAT ") + notes[juce::jlimit (0, 11, (int) std::round (m.params[1]))] + " " + scales[juce::jlimit (0, 4, (int) std::round (m.params[0]))] + " ?",
                        lcdR.reduced (6.0f, 0.0f), juce::Justification::centredLeft);
            auto pad = r.withTrimmedTop (42.0f);
            for (int row = 0; row < 3; ++row)
                for (int col = 0; col < 5; ++col)
                {
                    auto k = juce::Rectangle<float> (pad.getX() + col * pad.getWidth() / 5.0f + 4.0f, pad.getY() + row * pad.getHeight() / 3.0f + 3.0f,
                                                     pad.getWidth() / 5.0f - 8.0f, pad.getHeight() / 3.0f - 6.0f);
                    g.setColour (juce::Colour (0xffd0d2d4));
                    g.fillEllipse (k.withSizeKeepingCentre (juce::jmin (k.getWidth(), k.getHeight()), juce::jmin (k.getWidth(), k.getHeight())));
                    g.setColour (inkLine);
                    g.drawEllipse (k.withSizeKeepingCentre (juce::jmin (k.getWidth(), k.getHeight()), juce::jmin (k.getWidth(), k.getHeight())), 1.3f);
                }
            break;
        }
        case dispLcd:
        {
            static const char* modes[] = { "CHORUS", "FLANGER", "PHASER" };
            auto lcdR = r.withSizeKeepingCentre (r.getWidth() * 0.62f, r.getHeight() - 8.0f);
            outlineRect (g, lcdR, juce::Colour (0xffe9d35a), 3.0f, 1.8f);
            g.setColour (juce::Colour (0xff2b2610));
            g.setFont (lcdFont (24.0f));
            g.drawText (juce::String ("467 ") + modes[juce::jlimit (0, 2, (int) std::round (m.params[0]))], lcdR, juce::Justification::centred);
            g.setColour (juce::Colour (0xff3f9e5a));
            g.fillRect (r.getX() + 4.0f, r.getCentreY() - 6.0f, 14.0f, 12.0f);
            break;
        }
        case dispKeys:
        {
            // Clavier du synthé : une touche orange s'allume quand il joue
            outlineRect (g, r, juce::Colour (0xff3b3e42), 3.0f);
            const int n = 14;
            const float kw = (r.getWidth() - 8.0f) / n;
            const bool on = eng.readMeter (m.id) > 0.5f;
            for (int k = 0; k < n; ++k)
            {
                auto key = juce::Rectangle<float> (r.getX() + 4.0f + k * kw, r.getY() + 4.0f, kw - 2.0f, r.getHeight() - 8.0f);
                const bool orange = k == 7;
                g.setColour (orange ? (on ? juce::Colour (0xffffa53a) : juce::Colour (0xffd9822c)) : juce::Colour (0xff1c1d1f));
                g.fillRoundedRectangle (key, 2.0f);
                g.setColour (juce::Colour (0xff767a7e));
                g.drawRoundedRectangle (key, 2.0f, 1.0f);
            }
            break;
        }
        default: break;
    }
}

//==============================================================================
namespace
{
    // --- Matériel du rack : panneaux d'aluminium, vis, écrous, fiches ----------
    const juce::Colour silk (0xffd6ddd9);          // sérigraphie
    const juce::Colour panelTop (0xff32373c), panelBot (0xff1c1f23);

    void rackScrew (juce::Graphics& g, juce::Point<float> c, float r, float angle)
    {
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.fillEllipse (c.x - r - 0.5f, c.y - r + 0.8f, (r + 0.5f) * 2.0f, (r + 0.5f) * 2.0f);
        juce::ColourGradient sg (juce::Colour (0xffe6e8ea), c.x - r * 0.6f, c.y - r * 0.7f, juce::Colour (0xff62666b), c.x + r, c.y + r, true);
        g.setGradientFill (sg);
        g.fillEllipse (c.x - r, c.y - r, r * 2.0f, r * 2.0f);
        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.drawEllipse (c.x - r, c.y - r, r * 2.0f, r * 2.0f, 0.8f);
        juce::Path x;
        const float l = r * 0.62f;
        for (float a : { angle, angle + juce::MathConstants<float>::halfPi })
        {
            x.startNewSubPath (c.x - std::cos (a) * l, c.y - std::sin (a) * l);
            x.lineTo (c.x + std::cos (a) * l, c.y + std::sin (a) * l);
        }
        g.setColour (juce::Colour (0xff35383c));
        g.strokePath (x, juce::PathStrokeType (1.3f));
    }

    void hexNut (juce::Graphics& g, juce::Point<float> c, float r)
    {
        juce::Path hx;
        for (int k = 0; k < 6; ++k)
        {
            const float a = juce::MathConstants<float>::pi / 6.0f + (float) k * juce::MathConstants<float>::pi / 3.0f;
            const juce::Point<float> p (c.x + std::cos (a) * r, c.y + std::sin (a) * r);
            if (k == 0) hx.startNewSubPath (p); else hx.lineTo (p);
        }
        hx.closeSubPath();
        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.fillPath (hx, juce::AffineTransform::translation (0.0f, 1.6f));
        juce::ColourGradient ng (juce::Colour (0xffd6d9dc), c.x - r, c.y - r, juce::Colour (0xff595d62), c.x + r, c.y + r, false);
        g.setGradientFill (ng);
        g.fillPath (hx);
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.strokePath (hx, juce::PathStrokeType (0.8f));
    }

    /** Fiche jack au bout d'un câble : manchon de la couleur du câble, bout métallique */
    void cablePlug (juce::Graphics& g, juce::Point<float> e, juce::Colour col, float alpha)
    {
        g.setColour (juce::Colours::black.withAlpha (0.45f * alpha));
        g.fillEllipse (e.x - 7.0f, e.y - 5.0f, 15.0f, 15.0f);
        juce::ColourGradient bg (col.brighter (0.45f).withAlpha (alpha), e.x - 4.0f, e.y - 6.0f, col.darker (0.55f).withAlpha (alpha), e.x + 5.0f, e.y + 6.0f, false);
        g.setGradientFill (bg);
        g.fillEllipse (e.x - 7.5f, e.y - 7.5f, 15.0f, 15.0f);
        g.setColour (juce::Colours::black.withAlpha (0.7f * alpha));
        g.drawEllipse (e.x - 7.5f, e.y - 7.5f, 15.0f, 15.0f, 1.0f);
        // Stries du manchon
        g.setColour (juce::Colours::black.withAlpha (0.25f * alpha));
        for (int k = 0; k < 8; ++k)
        {
            const float a = (float) k * juce::MathConstants<float>::twoPi / 8.0f;
            g.drawLine (e.x + std::cos (a) * 4.5f, e.y + std::sin (a) * 4.5f, e.x + std::cos (a) * 7.0f, e.y + std::sin (a) * 7.0f, 1.0f);
        }
        juce::ColourGradient mg (juce::Colour (0xfff0f2f4).withAlpha (alpha), e.x - 2.0f, e.y - 3.0f, juce::Colour (0xff6d7177).withAlpha (alpha), e.x + 3.0f, e.y + 3.0f, false);
        g.setGradientFill (mg);
        g.fillEllipse (e.x - 3.4f, e.y - 3.4f, 6.8f, 6.8f);
    }

    /** Voyant rond (LED dans sa bague) */
    void panelLed (juce::Graphics& g, juce::Point<float> c, float r, juce::Colour col, bool on)
    {
        g.setColour (juce::Colour (0xff0d0f11));
        g.fillEllipse (c.x - r - 2.0f, c.y - r - 2.0f, (r + 2.0f) * 2.0f, (r + 2.0f) * 2.0f);
        if (on)
        {
            juce::ColourGradient halo (col.withAlpha (0.45f), c.x, c.y, col.withAlpha (0.0f), c.x + r * 3.2f, c.y, true);
            g.setGradientFill (halo);
            g.fillEllipse (c.x - r * 3.2f, c.y - r * 3.2f, r * 6.4f, r * 6.4f);
            juce::ColourGradient lg (col.brighter (0.8f), c.x - r * 0.3f, c.y - r * 0.4f, col.darker (0.2f), c.x + r, c.y + r, true);
            g.setGradientFill (lg);
        }
        else g.setColour (col.darker (0.9f));
        g.fillEllipse (c.x - r, c.y - r, r * 2.0f, r * 2.0f);
        g.setColour (juce::Colours::white.withAlpha (on ? 0.6f : 0.12f));
        g.fillEllipse (juce::Rectangle<float> (r * 0.8f, r * 0.5f).withCentre ({ c.x - r * 0.25f, c.y - r * 0.45f }));
    }

    /** Rail de rack (aluminium, trous filetés) sur toute la largeur */
    void rackRail (juce::Graphics& g, float top, float x0, float x1)
    {
        const juce::Rectangle<float> r (x0, top, x1 - x0, 14.0f);
        juce::ColourGradient rg (juce::Colour (0xff9aa0a6), 0.0f, top, juce::Colour (0xff3b3f44), 0.0f, top + 14.0f, false);
        rg.addColour (0.45, juce::Colour (0xff70767c));
        g.setGradientFill (rg);
        g.fillRect (r);
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.drawHorizontalLine ((int) top + 7, x0, x1);
        g.setColour (juce::Colours::white.withAlpha (0.25f));
        g.drawHorizontalLine ((int) top, x0, x1);
        for (float x = std::floor (x0 / 20.0f) * 20.0f + 10.0f; x < x1; x += 20.0f)
        {
            g.setColour (juce::Colour (0xff1a1c1f));
            g.fillEllipse (x - 2.2f, top + 4.8f, 4.4f, 4.4f);
        }
    }

    /** Corps d'un potard : ombre, jupe moletée, capuchon, repère. metal = capuchon alu (appareils sombres) */
    void hwKnob (juce::Graphics& g, juce::Rectangle<float> k, float ang, bool metal, juce::Colour mark)
    {
        const auto c = k.getCentre();
        const float rr = k.getWidth() * 0.5f, size = k.getWidth();
        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.fillEllipse (k.translated (1.5f, 3.0f));
        juce::ColourGradient skirt (metal ? juce::Colour (0xffc9cdd1) : juce::Colour (0xff42474d), k.getX(), k.getY(),
                                    metal ? juce::Colour (0xff53575c) : juce::Colour (0xff0f1113), k.getRight(), k.getBottom(), false);
        g.setGradientFill (skirt);
        g.fillEllipse (k);
        g.setColour (juce::Colours::black.withAlpha (metal ? 0.22f : 0.4f));
        for (int t = 0; t < 32; ++t)
        {
            const float a = (float) t * juce::MathConstants<float>::twoPi / 32.0f;
            g.drawLine (c.x + std::sin (a) * rr * 0.8f, c.y - std::cos (a) * rr * 0.8f, c.x + std::sin (a) * rr * 0.98f, c.y - std::cos (a) * rr * 0.98f, 1.0f);
        }
        const auto cap = k.reduced (size * 0.18f);
        juce::ColourGradient capG (metal ? juce::Colour (0xfff1f3f5) : juce::Colour (0xff5c636a), cap.getCentreX(), cap.getY(),
                                   metal ? juce::Colour (0xff8d9297) : juce::Colour (0xff1c1f23), cap.getCentreX(), cap.getBottom(), false);
        g.setGradientFill (capG);
        g.fillEllipse (cap);
        if (metal)
        {
            // Alu brossé en cercles
            g.setColour (juce::Colours::black.withAlpha (0.05f));
            for (float rad = cap.getWidth() * 0.12f; rad < cap.getWidth() * 0.5f; rad += 1.6f)
                g.drawEllipse (juce::Rectangle<float> (rad * 2.0f, rad * 2.0f).withCentre (c), 0.6f);
        }
        g.setColour (juce::Colours::white.withAlpha (metal ? 0.3f : 0.10f));
        g.fillEllipse (cap.withHeight (cap.getHeight() * 0.45f).reduced (cap.getWidth() * 0.14f, 0.0f));
        g.setColour (juce::Colours::black.withAlpha (0.75f));
        g.drawEllipse (k, 1.0f);
        g.setColour (mark);
        g.drawLine (c.x + std::sin (ang) * rr * 0.18f, c.y - std::cos (ang) * rr * 0.18f,
                    c.x + std::sin (ang) * rr * 0.92f, c.y - std::cos (ang) * rr * 0.92f, juce::jmax (1.8f, size * 0.06f));
    }

    float grain (float y, int seed)
    {
        const float v = std::sin (y * 12.9898f + (float) seed * 78.233f) * 43758.5453f;
        return v - std::floor (v);
    }
}

void ModularCanvas::paintDevice (juce::Graphics& g, int i)
{
    auto& m = patch.modules[(size_t) i];
    auto& d = defOf (m.type);
    auto b = moduleBounds (i);
    const auto body = bodyFor (d.skin), lab = labelFor (d.skin);
    const bool light = d.skin == skinWhite;

    // Boîtier : ombre douce, dégradé, biseau, arête fine
    g.setColour (juce::Colours::black.withAlpha (0.25f));
    g.fillRoundedRectangle (b.translated (6.0f, 10.0f).expanded (1.0f), 8.0f);
    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.fillRoundedRectangle (b.translated (3.0f, 5.0f), 7.0f);
    juce::ColourGradient bg (body.brighter (light ? 0.04f : 0.14f), 0.0f, b.getY(), body.darker (light ? 0.14f : 0.35f), 0.0f, b.getBottom(), false);
    g.setGradientFill (bg);
    g.fillRoundedRectangle (b, 6.0f);
    const int seed = m.id.hashCode();
    if (! light)
        for (float y = b.getY() + 3.0f; y < b.getBottom() - 3.0f; y += 2.0f)
        {
            g.setColour (juce::Colours::white.withAlpha (0.010f + 0.022f * grain (y - b.getY(), seed)));
            g.drawHorizontalLine ((int) y, b.getX() + 2.0f, b.getRight() - 2.0f);
        }
    g.setColour (juce::Colours::white.withAlpha (light ? 0.7f : 0.18f));
    g.drawLine (b.getX() + 6.0f, b.getY() + 1.0f, b.getRight() - 6.0f, b.getY() + 1.0f, 1.0f);
    g.setColour (juce::Colours::black.withAlpha (light ? 0.35f : 0.8f));
    g.drawRoundedRectangle (b, 6.0f, 1.0f);
    const float sa = (float) (seed % 7) * 0.35f;
    rackScrew (g, { b.getX() + 9.0f, b.getY() + 8.0f }, 4.0f, sa);
    rackScrew (g, { b.getRight() - 9.0f, b.getY() + 8.0f }, 4.0f, sa + 0.6f);
    rackScrew (g, { b.getX() + 9.0f, b.getBottom() - 8.0f }, 4.0f, sa + 1.1f);
    rackScrew (g, { b.getRight() - 9.0f, b.getBottom() - 8.0f }, 4.0f, sa + 0.3f);

    // Nom + marque (« HE » sur les sombres, « She » sur les clairs)
    g.setColour (lab);
    g.setFont (caps (16.0f));
    g.drawText (d.title, juce::Rectangle<float> (b.getX() + 18.0f, b.getY() + 7.0f, b.getWidth() - 76.0f, 22.0f), juce::Justification::centredLeft);
    auto brand = juce::Rectangle<float> (b.getRight() - 54.0f, b.getY() + 9.0f, 36.0f, 19.0f);
    if (light)
    {
        g.setColour (juce::Colour (0xff9c9c98));
        g.setFont (juce::Font (juce::FontOptions (fonts().uiBold).withHeight (17.0f)).italicised());
        g.drawText ("She", brand, juce::Justification::centredRight);
    }
    else
    {
        auto badge = brand.withTrimmedLeft (6.0f);
        juce::ColourGradient bgB (juce::Colour (0xfff7f7f4), 0.0f, badge.getY(), juce::Colour (0xffc9c9c4), 0.0f, badge.getBottom(), false);
        g.setGradientFill (bgB);
        g.fillRoundedRectangle (badge, 2.0f);
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.drawRoundedRectangle (badge, 2.0f, 0.8f);
        g.setColour (inkLine);
        g.setFont (title (15.0f));
        g.drawText ("HE", badge, juce::Justification::centred);
    }

    paintDisplay (g, i, displayBounds (i));

    // Boutons : potards (noirs sur clair, alu sur noir) ou faders
    if (m.type != Type::xy)
        for (int k = 0; k < (int) d.params.size(); ++k)
        {
            auto cell = knobBounds (i, k);
            auto& pd = d.params[(size_t) k];
            const float nv = juce::jlimit (0.0f, 1.0f, toNorm (pd, m.params[(size_t) k]));
            const bool hot = hoverKnob.module == i && hoverKnob.param == k;
            g.setColour (lab.withAlpha (0.85f));
            g.setFont (caps (10.5f));
            g.drawText (pd.name, cell.withHeight (12.0f), juce::Justification::centred);
            if (pd.fader)
            {
                auto slot = juce::Rectangle<float> (5.0f, cell.getHeight() - 30.0f).withCentre ({ cell.getCentreX(), cell.getCentreY() + 2.0f });
                g.setColour (lab.withAlpha (0.35f));
                for (int t = 0; t <= 10; ++t)
                {
                    const float ty = slot.getBottom() - slot.getHeight() * (float) t / 10.0f;
                    const float w = t % 5 == 0 ? 7.0f : 4.0f;
                    g.drawHorizontalLine ((int) ty, slot.getX() - w - 2.0f, slot.getX() - 2.0f);
                    g.drawHorizontalLine ((int) ty, slot.getRight() + 2.0f, slot.getRight() + w + 2.0f);
                }
                g.setColour (juce::Colour (0xff070808));
                g.fillRoundedRectangle (slot, 2.5f);
                const float y = slot.getBottom() - nv * slot.getHeight();
                auto cap = juce::Rectangle<float> (cell.getWidth() * 0.55f, 14.0f).withCentre ({ cell.getCentreX(), y });
                g.setColour (juce::Colours::black.withAlpha (0.5f));
                g.fillRoundedRectangle (cap.translated (0.0f, 2.5f), 2.0f);
                juce::ColourGradient cg (juce::Colour (0xfff0f1f2), 0.0f, cap.getY(), juce::Colour (0xff8e9296), 0.0f, cap.getBottom(), false);
                cg.addColour (0.48, juce::Colour (0xffc3c6c9));
                cg.addColour (0.52, juce::Colour (0xffdfe1e3));
                g.setGradientFill (cg);
                g.fillRoundedRectangle (cap, 2.0f);
                g.setColour (juce::Colours::black.withAlpha (0.6f));
                g.drawRoundedRectangle (cap, 2.0f, 0.8f);
                g.setColour (hot ? phos : juce::Colour (0xffd8382c));
                g.fillRect (cap.getX() + 3.0f, cap.getCentreY() - 1.0f, cap.getWidth() - 6.0f, 2.0f);
                continue;
            }
            const float size = juce::jmax (12.0f, juce::jmin (cell.getWidth() - 14.0f, cell.getHeight() - 28.0f, 42.0f));
            auto kr = juce::Rectangle<float> (size, size).withCentre ({ cell.getCentreX(), cell.getY() + 15.0f + size * 0.5f });
            const float a0 = juce::MathConstants<float>::pi * -0.75f, a1 = juce::MathConstants<float>::pi * 0.75f;
            const float ang = a0 + (a1 - a0) * nv;
            const auto c = kr.getCentre();
            for (int t = 0; t <= 10; ++t)
            {
                const float a = a0 + (a1 - a0) * (float) t / 10.0f, len = t % 5 == 0 ? 4.0f : 2.2f, rr = size * 0.5f;
                g.setColour (lab.withAlpha (0.45f));
                g.drawLine (c.x + std::sin (a) * (rr + 2.5f), c.y - std::cos (a) * (rr + 2.5f), c.x + std::sin (a) * (rr + 2.5f + len), c.y - std::cos (a) * (rr + 2.5f + len), 1.0f);
            }
            const bool metal = d.skin == skinDark;
            hwKnob (g, kr, ang, metal, hot ? phos : (metal ? juce::Colour (0xff1c1e21) : juce::Colour (0xffeef3f0)));
            g.setColour (hot ? (light ? juce::Colour (0xff1f7a3c) : phos) : lab);
            g.setFont (font (10.5f, 600));
            g.drawText (valueText (pd, m.params[(size_t) k]), juce::Rectangle<float> (cell.getX(), kr.getBottom() + 2.0f, cell.getWidth(), 12.0f), juce::Justification::centred);
        }

    // Prises : écrou, trou ; étiquette au-dessus (les sorties soulignées)
    auto isConnected = [&] (bool output, int port)
    {
        for (auto& c : patch.cables)
            if ((output && c.from == m.id && c.fromPort == port) || (! output && c.to == m.id && c.toPort == port)) return true;
        return false;
    };
    for (int pass = 0; pass < 2; ++pass)
    {
        const bool out = pass == 1;
        const int n = (int) (out ? d.outs.size() : d.ins.size());
        for (int k = 0; k < n; ++k)
        {
            auto c = jackPos (i, out, k);
            const auto lr = juce::Rectangle<float> (c.x - 22.0f, c.y - 25.0f, 44.0f, 12.0f);
            if (out)
            {
                g.setColour (lab);
                g.fillRoundedRectangle (lr.withSizeKeepingCentre (juce::jmin (40.0f, 10.0f + 7.0f * (float) juce::String (d.outs[(size_t) k]).length()), 12.0f), 2.0f);
                g.setColour (body);
            }
            else g.setColour (lab.withAlpha (0.85f));
            g.setFont (caps (10.0f));
            g.drawText (out ? d.outs[(size_t) k] : d.ins[(size_t) k], lr, juce::Justification::centred);
            paintJack (g, c, out, isConnected (out, k));
        }
    }
}

//==============================================================================
void ModularCanvas::paintKnob (juce::Graphics& g, juce::Rectangle<float> cell, const ParamDef& d, float v, bool hot)
{
    g.setColour (silk);
    g.setFont (caps (10.5f));
    g.drawText (d.name, cell.withHeight (13.0f), juce::Justification::centred);

    const float size = juce::jlimit (16.0f, 46.0f, juce::jmin (cell.getWidth() - 14.0f, cell.getHeight() - 32.0f));
    auto k = juce::Rectangle<float> (size, size).withCentre ({ cell.getCentreX(), cell.getY() + 17.0f + size * 0.5f + 1.0f });
    const float a0 = juce::MathConstants<float>::pi * -0.75f, a1 = juce::MathConstants<float>::pi * 0.75f;
    const float nv = juce::jlimit (0.0f, 1.0f, toNorm (d, v));
    const float ang = a0 + (a1 - a0) * nv;
    const auto c = k.getCentre();
    const float rr = size * 0.5f;

    // Graduations sérigraphiées (allumées jusqu'à la valeur)
    for (int t = 0; t <= 10; ++t)
    {
        const float a = a0 + (a1 - a0) * (float) t / 10.0f;
        const float len = (t % 5 == 0) ? 4.5f : 2.5f;
        const bool lit = d.min < 0.0f ? ((float) t >= juce::jmin (5.0f, nv * 10.0f) - 0.01f && (float) t <= juce::jmax (5.0f, nv * 10.0f) + 0.01f)
                                      : (float) t <= nv * 10.0f + 0.01f;
        g.setColour (lit ? phos : silk.withAlpha (0.4f));
        g.drawLine (c.x + std::sin (a) * (rr + 3.0f), c.y - std::cos (a) * (rr + 3.0f),
                    c.x + std::sin (a) * (rr + 3.0f + len), c.y - std::cos (a) * (rr + 3.0f + len), 1.2f);
    }
    hwKnob (g, k, ang, false, hot ? phos : juce::Colour (0xffeef3f0));

    if (hot) glowText (g, valueText (d, v), { cell.getX(), k.getBottom() + 3.0f, cell.getWidth(), 14.0f }, pipValue (13.0f), juce::Justification::centred);
    else
    {
        g.setColour (phosMid);
        g.setFont (pipValue (13.0f));
        g.drawText (valueText (d, v), juce::Rectangle<float> (cell.getX(), k.getBottom() + 3.0f, cell.getWidth(), 14.0f), juce::Justification::centred);
    }
}

void ModularCanvas::paintJack (juce::Graphics& g, juce::Point<float> c, bool output, bool connected)
{
    juce::ignoreUnused (output, connected);      // branchée : la fiche du câble la recouvre
    hexNut (g, c, 10.5f);
    juce::ColourGradient rg (juce::Colour (0xffa2a6aa), c.x, c.y - 6.5f, juce::Colour (0xff383b3f), c.x, c.y + 6.5f, false);
    g.setGradientFill (rg);
    g.fillEllipse (c.x - 6.5f, c.y - 6.5f, 13.0f, 13.0f);
    g.setColour (juce::Colours::black);
    g.fillEllipse (c.x - 4.3f, c.y - 4.3f, 8.6f, 8.6f);
}

void ModularCanvas::paintCable (juce::Graphics& g, juce::Point<float> a, juce::Point<float> b, juce::Colour col, bool ghost)
{
    const float dist = a.getDistanceFrom (b);
    const float sag = 30.0f + dist * 0.28f;
    juce::Path p;
    p.startNewSubPath (a);
    p.cubicTo (a.translated (0.0f, sag), b.translated (0.0f, sag), b);
    const float alpha = ghost ? 0.6f : 1.0f;
    const juce::PathStrokeType::JointStyle j = juce::PathStrokeType::curved;
    const auto cap = juce::PathStrokeType::rounded;
    // Ombre portée sur les panneaux, gaine, reflet
    g.setColour (juce::Colours::black.withAlpha (0.32f * alpha));
    g.strokePath (p, juce::PathStrokeType (7.0f, j, cap), juce::AffineTransform::translation (3.0f, 7.0f));
    g.setColour (col.darker (0.9f).withAlpha (alpha));
    g.strokePath (p, juce::PathStrokeType (6.6f, j, cap));
    g.setColour (col.withAlpha (alpha));
    g.strokePath (p, juce::PathStrokeType (4.6f, j, cap));
    g.setColour (col.brighter (0.7f).withAlpha (0.5f * alpha));
    g.strokePath (p, juce::PathStrokeType (1.2f, j, cap), juce::AffineTransform::translation (-0.8f, -1.1f));
    cablePlug (g, a, col, alpha);
    cablePlug (g, b, col, alpha);
}

void ModularCanvas::paintModule (juce::Graphics& g, int i)
{
    auto& m = patch.modules[(size_t) i];
    auto& d = defOf (m.type);
    auto b = moduleBounds (i);
    if (d.skin != skinPhosphor) { paintDevice (g, i); return; }

    // Panneau : aluminium anodisé brossé, ombre, biseau
    g.setColour (juce::Colours::black.withAlpha (0.25f));
    g.fillRect (b.translated (6.0f, 10.0f).expanded (1.0f));
    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.fillRect (b.translated (3.0f, 5.0f));
    juce::ColourGradient pg (panelTop, 0.0f, b.getY(), panelBot, 0.0f, b.getBottom(), false);
    g.setGradientFill (pg);
    g.fillRect (b);
    const int seed = m.id.hashCode();
    for (float y = b.getY() + 1.0f; y < b.getBottom() - 1.0f; y += 2.0f)
    {
        g.setColour (juce::Colours::white.withAlpha (0.012f + 0.03f * grain (y - b.getY(), seed)));
        g.drawHorizontalLine ((int) y, b.getX() + 1.0f, b.getRight() - 1.0f);
    }
    g.setColour (juce::Colours::white.withAlpha (0.16f));
    g.drawHorizontalLine ((int) b.getY(), b.getX(), b.getRight());
    g.drawVerticalLine ((int) b.getX(), b.getY(), b.getBottom());
    g.setColour (juce::Colours::black.withAlpha (0.75f));
    g.drawVerticalLine ((int) b.getRight() - 1, b.getY(), b.getBottom());
    g.drawHorizontalLine ((int) b.getBottom() - 1, b.getX(), b.getRight());

    // Vis de fixation
    const float sa = (float) (seed % 7) * 0.35f;
    rackScrew (g, { b.getX() + 9.0f, b.getY() + 8.0f }, 4.0f, sa);
    rackScrew (g, { b.getRight() - 9.0f, b.getY() + 8.0f }, 4.0f, sa + 0.6f);
    rackScrew (g, { b.getX() + 9.0f, b.getBottom() - 8.0f }, 4.0f, sa + 1.1f);
    rackScrew (g, { b.getRight() - 9.0f, b.getBottom() - 8.0f }, 4.0f, sa + 0.3f);

    // Nom sérigraphié
    glowText (g, d.title, { b.getX() + 18.0f, b.getY() + 3.0f, b.getWidth() - 36.0f, 20.0f }, pipFont (18.0f), juce::Justification::centredLeft);
    g.setColour (silk.withAlpha (0.7f));
    g.setFont (pipFont (9.5f));
    g.drawText (juce::String (d.subtitle).toUpperCase(), juce::Rectangle<float> (b.getX() + 18.0f, b.getY() + 19.0f, b.getWidth() - 36.0f, 11.0f), juce::Justification::centredLeft);
    g.setColour (silk.withAlpha (0.28f));
    g.drawHorizontalLine ((int) b.getY() + 32, b.getX() + 8.0f, b.getRight() - 8.0f);

    if (m.type == Type::scope)
    {
        // Écran cathodique : lunette, verre bombé, trace phosphore
        auto sr = scopeBounds (i);
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.fillRoundedRectangle (sr.expanded (5.0f).translated (0.0f, 2.0f), 6.0f);
        juce::ColourGradient bz (juce::Colour (0xff4a4f55), 0.0f, sr.getY() - 5.0f, juce::Colour (0xff141619), 0.0f, sr.getBottom() + 5.0f, false);
        g.setGradientFill (bz);
        g.fillRoundedRectangle (sr.expanded (5.0f), 6.0f);
        juce::ColourGradient tube (juce::Colour (0xff0b2412), sr.getCentreX(), sr.getCentreY(), juce::Colour (0xff020804), sr.getX(), sr.getY(), true);
        g.setGradientFill (tube);
        g.fillRoundedRectangle (sr, 8.0f);
        g.setColour (phosFaint);
        for (int k = 1; k < 4; ++k) g.drawHorizontalLine ((int) (sr.getY() + sr.getHeight() * (float) k / 4.0f), sr.getX() + 4.0f, sr.getRight() - 4.0f);
        for (int k = 1; k < 6; ++k) g.drawVerticalLine ((int) (sr.getX() + sr.getWidth() * (float) k / 6.0f), sr.getY() + 4.0f, sr.getBottom() - 4.0f);
        float buf[256];
        proc.getModular().readScope (m.id, buf, 256);
        juce::Path wave;
        for (int k = 0; k < 256; ++k)
        {
            const float x = sr.getX() + 6.0f + (sr.getWidth() - 12.0f) * (float) k / 255.0f;
            const float y = sr.getCentreY() - juce::jlimit (-1.0f, 1.0f, buf[k]) * (sr.getHeight() * 0.42f);
            if (k == 0) wave.startNewSubPath (x, y); else wave.lineTo (x, y);
        }
        glowPath (g, wave, phos, 1.6f);
        juce::ColourGradient glass (juce::Colours::white.withAlpha (0.10f), sr.getX(), sr.getY(), juce::Colours::transparentWhite, sr.getX(), sr.getCentreY(), false);
        g.setGradientFill (glass);
        g.fillRoundedRectangle (sr.reduced (3.0f).withHeight (sr.getHeight() * 0.48f), 6.0f);
        g.setColour (juce::Colours::black.withAlpha (0.8f));
        g.drawRoundedRectangle (sr, 8.0f, 1.5f);
    }

    if (m.type == Type::output)
    {
        // Barre de LED (12 segments)
        const float lvl = proc.getModular().getOutputLevel();
        auto mr = juce::Rectangle<float> (b.getCentreX() - 9.0f, b.getY() + 116.0f, 18.0f, 92.0f);
        g.setColour (juce::Colour (0xff0b0c0e));
        g.fillRoundedRectangle (mr.expanded (3.0f), 3.0f);
        for (int k = 0; k < 12; ++k)
        {
            const float th = (float) (k + 1) / 12.0f;
            auto seg = juce::Rectangle<float> (mr.getX() + 2.0f, mr.getBottom() - 3.0f - (float) (k + 1) * 7.2f, mr.getWidth() - 4.0f, 5.0f);
            const auto col = k >= 10 ? juce::Colour (0xffff4a3a) : k >= 8 ? amber : phos;
            const bool on = lvl >= th * 0.95f;
            if (on)
            {
                g.setColour (col.withAlpha (0.3f));
                g.fillRoundedRectangle (seg.expanded (2.0f), 2.0f);
            }
            g.setColour (on ? col : col.darker (0.9f).withAlpha (0.8f));
            g.fillRoundedRectangle (seg, 1.0f);
        }
    }

    if (m.type == Type::keys)
    {
        const bool on = proc.isPlaying() || proc.getAuditionPitch() >= 0;
        panelLed (g, { b.getCentreX(), b.getY() + 150.0f }, 5.0f, phos, on);
    }

    for (int k = 0; k < (int) d.params.size(); ++k)
        paintKnob (g, knobBounds (i, k), d.params[(size_t) k], m.params[(size_t) k], hoverKnob.module == i && hoverKnob.param == k);

    // Sorties : pavé clair inversé, comme sur les vrais modules
    if (! d.outs.empty())
    {
        auto first = jackPos (i, true, 0), last = jackPos (i, true, (int) d.outs.size() - 1);
        auto plate = juce::Rectangle<float> (first.x - 21.0f, first.y - 27.0f, last.x - first.x + 42.0f, 45.0f);
        juce::ColourGradient og (juce::Colour (0xffd3dad6), 0.0f, plate.getY(), juce::Colour (0xffa6aeaa), 0.0f, plate.getBottom(), false);
        g.setGradientFill (og);
        g.fillRoundedRectangle (plate, 3.0f);
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.drawRoundedRectangle (plate, 3.0f, 0.8f);
    }
    auto isConnected = [&] (bool output, int port)
    {
        for (auto& c : patch.cables)
            if ((output && c.from == m.id && c.fromPort == port) || (! output && c.to == m.id && c.toPort == port)) return true;
        return false;
    };
    g.setFont (pipFont (10.5f));
    for (int k = 0; k < (int) d.ins.size(); ++k)
    {
        auto c = jackPos (i, false, k);
        g.setColour (silk);
        g.drawText (d.ins[(size_t) k], juce::Rectangle<float> (c.x - 22.0f, c.y - 26.0f, 44.0f, 12.0f), juce::Justification::centred);
        paintJack (g, c, false, isConnected (false, k));
    }
    for (int k = 0; k < (int) d.outs.size(); ++k)
    {
        auto c = jackPos (i, true, k);
        g.setColour (juce::Colour (0xff1a1d20));
        g.drawText (d.outs[(size_t) k], juce::Rectangle<float> (c.x - 22.0f, c.y - 25.0f, 44.0f, 12.0f), juce::Justification::centred);
        paintJack (g, c, true, isConnected (true, k));
    }
}

void ModularCanvas::paint (juce::Graphics& g)
{
    auto clip = g.getClipBounds();
    // Intérieur du rack : fond sombre, rails à chaque rangée de modules
    juce::ColourGradient bgG (juce::Colour (0xff101315), 0.0f, 0.0f, juce::Colour (0xff07090a), 0.0f, (float) getHeight(), false);
    g.setGradientFill (bgG);
    g.fillRect (clip);
    std::set<int> rows;
    for (auto& m : patch.modules) rows.insert (juce::roundToInt (m.y));
    for (int y : rows)
    {
        rackRail (g, (float) y - 13.0f, (float) clip.getX(), (float) clip.getRight());
        rackRail (g, (float) (y + moduleH) - 1.0f, (float) clip.getX(), (float) clip.getRight());
    }

    for (int i = 0; i < (int) patch.modules.size(); ++i)
        if (moduleBounds (i).expanded (24.0f).intersects (clip.toFloat()))
            paintModule (g, i);

    for (auto& c : patch.cables)
    {
        const int a = moduleIndex (c.from), b = moduleIndex (c.to);
        if (a < 0 || b < 0) continue;
        paintCable (g, jackPos (a, true, c.fromPort), jackPos (b, false, c.toPort), cableColours[((c.colour % numCableColours) + numCableColours) % numCableColours]);
    }
    if (drag == Drag::cable && cableFrom.module >= 0)
        paintCable (g, jackPos (cableFrom.module, cableFrom.output, cableFrom.port), cableEnd,
                    cableColours[cableColour % numCableColours], true);
}

void ModularCanvas::repaintLive()
{
    for (int i = 0; i < (int) patch.modules.size(); ++i)
    {
        auto t = patch.modules[(size_t) i].type;
        if (t == Type::scope)  repaint (scopeBounds (i).expanded (4.0f).toNearestInt());
        if (t == Type::output) repaint (moduleBounds (i).withTrimmedTop (108.0f).withHeight (106.0f).toNearestInt());
        if (t == Type::keys)   repaint (juce::Rectangle<int> (36, 36).withCentre ({ (int) moduleBounds (i).getCentreX(), (int) moduleBounds (i).getY() + 150 }));
        const int disp = defOf (t).display;
        const bool live = disp == dispWave || disp == dispVu || disp == dispVu2 || disp == dispConsole || disp == dispLeds || disp == dispKeys
                          || (disp == dispReels && proc.isPlaying());
        if (live) repaint (displayBounds (i).expanded (3.0f).toNearestInt());
    }
}

//==============================================================================
void ModularCanvas::mouseMove (const juce::MouseEvent& e)
{
    const auto k = knobAt (e.position);
    if (k.module != hoverKnob.module || k.param != hoverKnob.param)
    {
        if (hoverKnob.module >= 0) repaint (knobBounds (hoverKnob.module, hoverKnob.param).expanded (6.0f).toNearestInt());
        hoverKnob = k;
        if (k.module >= 0) repaint (knobBounds (k.module, k.param).expanded (6.0f).toNearestInt());
    }
    if (jackAt (e.position).module >= 0)                setMouseCursor (juce::MouseCursor::CrosshairCursor);
    else if (k.module >= 0)                             setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
    else if (moduleAt (e.position) >= 0 && e.position.y < moduleBounds (moduleAt (e.position)).getY() + 32.0f)
                                                        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    else                                                setMouseCursor (juce::MouseCursor::NormalCursor);
}

void ModularCanvas::mouseDown (const juce::MouseEvent& e)
{
    const auto jack = jackAt (e.position);

    if (e.mods.isPopupMenu())
    {
        if (jack.module >= 0)
        {
            auto& id = patch.modules[(size_t) jack.module].id;
            patch.cables.erase (std::remove_if (patch.cables.begin(), patch.cables.end(), [&] (const Cable& c)
            {
                return jack.output ? (c.from == id && c.fromPort == jack.port) : (c.to == id && c.toPort == jack.port);
            }), patch.cables.end());
            repaint();
            if (onChanged) onChanged (true);
        }
        else if (const int m = moduleAt (e.position); m >= 0)
            showModuleMenu (m);
        return;
    }

    if (jack.module >= 0)
    {
        drag = Drag::cable;
        cableEnd = e.position;
        auto& id = patch.modules[(size_t) jack.module].id;
        if (! jack.output)
        {
            for (int k = (int) patch.cables.size() - 1; k >= 0; --k)
            {
                auto c = patch.cables[(size_t) k];
                if (c.to == id && c.toPort == jack.port)
                {
                    patch.cables.erase (patch.cables.begin() + k);
                    cableFrom = { moduleIndex (c.from), true, c.fromPort };
                    cableColour = c.colour;
                    repaint();
                    if (onChanged) onChanged (true);
                    return;
                }
            }
        }
        cableFrom = jack;
        cableColour = (int) patch.cables.size() % numCableColours;
        return;
    }

    if (const int xm = moduleAt (e.position); xm >= 0 && patch.modules[(size_t) xm].type == Type::xy
        && displayBounds (xm).reduced (6.0f).contains (e.position))
    {
        drag = Drag::xy;
        dragModule = xm;
        mouseDrag (e);
        return;
    }

    if (const auto k = knobAt (e.position); k.module >= 0)
    {
        drag = Drag::knob;
        dragKnob = k;
        auto& d = defOf (patch.modules[(size_t) k.module].type).params[(size_t) k.param];
        dragStartNorm = toNorm (d, patch.modules[(size_t) k.module].params[(size_t) k.param]);
        return;
    }

    if (const int m = moduleAt (e.position); m >= 0)
    {
        drag = Drag::module;
        dragModule = m;
        dragOffset = e.position - moduleBounds (m).getPosition();
        return;
    }

    drag = Drag::pan;
    panStartMouse = e.getScreenPosition();
    if (auto* vp = findParentComponentOfClass<juce::Viewport>()) panStartView = vp->getViewPosition();
}

void ModularCanvas::mouseDrag (const juce::MouseEvent& e)
{
    switch (drag)
    {
        case Drag::cable:
        {
            const auto old = cableEnd;
            cableEnd = e.position;
            auto from = jackPos (cableFrom.module, cableFrom.output, cableFrom.port);
            repaint (juce::Rectangle<float> (from, old).getUnion (juce::Rectangle<float> (from, cableEnd)).expanded (24.0f, 260.0f).toNearestInt());
            if (auto* vp = findParentComponentOfClass<juce::Viewport>())
                vp->autoScroll (e.getEventRelativeTo (vp).x, e.getEventRelativeTo (vp).y, 30, 12);
            break;
        }
        case Drag::knob:
        {
            auto& m = patch.modules[(size_t) dragKnob.module];
            auto& d = defOf (m.type).params[(size_t) dragKnob.param];
            const float sens = e.mods.isShiftDown() ? 1000.0f : 220.0f;
            m.params[(size_t) dragKnob.param] = fromNorm (d, dragStartNorm - e.getDistanceFromDragStartY() / sens);
            repaint (knobBounds (dragKnob.module, dragKnob.param).expanded (8.0f).toNearestInt());
            if (onChanged) onChanged (false);
            break;
        }
        case Drag::module:
        {
            auto& m = patch.modules[(size_t) dragModule];
            m.x = juce::jmax (0.0f, std::round ((e.position.x - dragOffset.x) / 4.0f) * 4.0f);
            m.y = juce::jmax (0.0f, std::round ((e.position.y - dragOffset.y) / 4.0f) * 4.0f);
            repaint();
            break;
        }
        case Drag::pan:
            if (auto* vp = findParentComponentOfClass<juce::Viewport>())
                vp->setViewPosition (panStartView - (e.getScreenPosition() - panStartMouse));
            break;
        case Drag::xy:
        {
            auto scr = displayBounds (dragModule).reduced (6.0f);
            auto& m = patch.modules[(size_t) dragModule];
            m.params[0] = juce::jlimit (0.0f, 1.0f, (e.position.x - scr.getX()) / scr.getWidth());
            m.params[1] = juce::jlimit (0.0f, 1.0f, (scr.getBottom() - e.position.y) / scr.getHeight());
            repaint (displayBounds (dragModule).expanded (4.0f).toNearestInt());
            if (onChanged) onChanged (false);
            break;
        }
        case Drag::none: break;
    }
}

void ModularCanvas::mouseUp (const juce::MouseEvent& e)
{
    if (drag == Drag::cable && cableFrom.module >= 0)
    {
        const auto target = jackAt (e.position);
        if (target.module >= 0 && target.output != cableFrom.output && target.module != cableFrom.module)
        {
            const auto& out = cableFrom.output ? cableFrom : target;
            const auto& in  = cableFrom.output ? target : cableFrom;
            patch.cables.push_back ({ patch.modules[(size_t) out.module].id, out.port, patch.modules[(size_t) in.module].id, in.port, cableColour });
            if (onChanged) onChanged (true);
        }
        repaint();
    }
    else if (drag == Drag::module)
    {
        updateSize();
        if (onChanged) onChanged (false);
    }
    else if (drag == Drag::knob || drag == Drag::xy)
    {
        if (onChanged) onChanged (false);
    }
    drag = Drag::none;
    cableFrom = {};
}

void ModularCanvas::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (const auto k = knobAt (e.position); k.module >= 0)
    {
        auto& m = patch.modules[(size_t) k.module];
        m.params[(size_t) k.param] = defOf (m.type).params[(size_t) k.param].def;
        repaint();
        if (onChanged) onChanged (false);
    }
}

void ModularCanvas::showModuleMenu (int mi)
{
    juce::PopupMenu menu;
    menu.addItem (1, "Dupliquer");
    menu.addItem (2, "Remettre les boutons");
    menu.addSeparator();
    menu.addItem (3, "Supprimer le module");
    const auto id = patch.modules[(size_t) mi].id;
    juce::Component::SafePointer<ModularCanvas> safe (this);
    menu.showMenuAsync ({}, [safe, id] (int r)
    {
        if (safe == nullptr || r == 0) return;
        auto& p = safe->patch;
        auto* m = p.find (id);
        if (m == nullptr) return;
        if (r == 1)
        {
            auto copy = *m;
            auto& added = p.add (copy.type, copy.x + 30.0f, copy.y + 30.0f);
            added.params = copy.params;
        }
        else if (r == 2)
        {
            for (size_t k = 0; k < m->params.size(); ++k) m->params[k] = defOf (m->type).params[k].def;
        }
        else if (r == 3)
        {
            p.cables.erase (std::remove_if (p.cables.begin(), p.cables.end(), [&] (const Cable& c) { return c.from == id || c.to == id; }), p.cables.end());
            p.modules.erase (std::remove_if (p.modules.begin(), p.modules.end(), [&] (const ModuleState& s) { return s.id == id; }), p.modules.end());
        }
        safe->updateSize();
        safe->repaint();
        if (safe->onChanged) safe->onChanged (r != 2);
    });
}

//==============================================================================
SoundDesignPage::SoundDesignPage (LocalHeartProcessor& p)
    : proc (p), canvas (p, patch),
      addBtn ("MODULE", "Ajouter un module"),
      presetBtn ("PRESET", juce::String::fromUTF8 ("Charger un son pr\xc3\xaat (Basse, Pad, Lead, Pluck\xe2\x80\xa6)")),
      defaultBtn (juce::String::fromUTF8 ("D\xc3\x89PART"), juce::String::fromUTF8 ("Revenir au patch de d\xc3\xa9part")),
      clearBtn (juce::String::fromUTF8 ("C\xc3\x82" "BLES"), juce::String::fromUTF8 ("D\xc3\xa9" "brancher tous les c\xc3\xa2" "bles")),
      activeBtn ("ACTIF", juce::String::fromUTF8 ("Allumer / couper le synth\xc3\xa9 (sinon : piano int\xc3\xa9gr\xc3\xa9)")),
      backBtn ("RETOUR", "Retour au piano roll")
{
    setOpaque (true);
    wings.setTint (phos);
    wings.onClick = [this] { if (onClose) onClose(); };
    wings.setTooltip ("Retour au piano roll");
    addAndMakeVisible (wings);
    addAndMakeVisible (gauge);

    backBtn.onClick = [this] { if (onClose) onClose(); };
    addBtn.onClick = [this] { showAddMenu(); };
    presetBtn.onClick = [this] { showPresetMenu(); };
    defaultBtn.onClick = [this]
    {
        patch = Patch::makeDefault();
        canvas.updateSize();
        canvas.repaint();
        commit (true);
    };
    clearBtn.onClick = [this] { patch.cables.clear(); canvas.repaint(); commit (true); };
    activeBtn.onClick = [this] { patch.active = ! patch.active; commit (true); repaint(); };
    for (auto* b : { &addBtn, &presetBtn, &defaultBtn, &clearBtn, &activeBtn, &backBtn }) addAndMakeVisible (b);

    canvas.onChanged = [this] (bool structural) { commit (structural); };
    viewport.setViewedComponent (&canvas, false);
    viewport.setScrollBarsShown (true, true);
    viewport.setScrollBarThickness (8);
    viewport.getHorizontalScrollBar().setColour (juce::ScrollBar::thumbColourId, phosDim);
    viewport.getVerticalScrollBar().setColour (juce::ScrollBar::thumbColourId, phosDim);
    addAndMakeVisible (viewport);

    proc.addChangeListener (this);
}

SoundDesignPage::~SoundDesignPage()
{
    proc.removeChangeListener (this);
}

void SoundDesignPage::open()
{
    patch = proc.getPatch();
    if (! proc.hasPatch())
        proc.setPatch (patch);
    activeBtn.lit = patch.active;
    canvas.updateSize();
    canvas.repaint();
    repaint();
    startTimerHz (30);
}

void SoundDesignPage::commit (bool structural)
{
    juce::ignoreUnused (structural);
    proc.setPatch (patch);
    activeBtn.lit = patch.active;
    activeBtn.repaint();
    repaint (headerArea);
}

void SoundDesignPage::changeListenerCallback (juce::ChangeBroadcaster*)
{
    remoteDirty = true;
}

void SoundDesignPage::timerCallback()
{
    if (! isVisible()) { stopTimer(); return; }
    if (remoteDirty && ! canvas.isInteracting())
    {
        remoteDirty = false;
        auto fresh = proc.getPatch();
        if (fresh.toJson() != patch.toJson())
        {
            patch = fresh;
            activeBtn.lit = patch.active;
            canvas.updateSize();
            canvas.repaint();
            repaint();
        }
    }
    canvas.repaintLive();
    gauge.setLevel (proc.getModular().getOutputLevel());
    repaint (headerArea.withTrimmedLeft (headerArea.getWidth() / 2));   // statistiques (sortie %)
}

void SoundDesignPage::showAddMenu()
{
    juce::PopupMenu menu;
    int id = 1;
    for (auto& d : allDefs())
        menu.addItem (id++, juce::String (d.title) + "   " + d.subtitle);
    juce::Component::SafePointer<SoundDesignPage> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&addBtn), [safe] (int r)
    {
        if (safe == nullptr || r <= 0) return;
        auto view = safe->viewport.getViewPosition();
        safe->patch.add (allDefs()[(size_t) r - 1].type, (float) view.x + 40.0f, (float) view.y + 24.0f);
        safe->canvas.updateSize();
        safe->canvas.repaint();
        safe->commit (true);
    });
}

void SoundDesignPage::showPresetMenu()
{
    juce::PopupMenu menu;
    auto names = Patch::presetNames();
    for (int i = 0; i < names.size(); ++i)
        menu.addItem (i + 1, names[i]);
    juce::Component::SafePointer<SoundDesignPage> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&presetBtn), [safe] (int r)
    {
        if (safe == nullptr || r <= 0) return;
        safe->patch = Patch::makePreset (r - 1);
        safe->canvas.updateSize();
        safe->canvas.repaint();
        safe->commit (true);
        safe->repaint();
    });
}

void SoundDesignPage::resized()
{
    auto b = getLocalBounds();
    buttonBar = b.removeFromBottom (118);
    screen = b.reduced (30, 24).withTrimmedBottom (-6);

    auto inner = screen.reduced (18, 14);
    headerArea = inner.removeFromTop (64);
    footerArea = inner.removeFromBottom (26);
    viewport.setBounds (inner.reduced (2, 6));
    wings.setBounds (headerArea.withWidth (96).reduced (0, 4));

    // Boîtier : cadran à gauche, boutons ambrés au centre
    auto bar = buttonBar.reduced (30, 8);
    gauge.setBounds (bar.removeFromLeft (104).withSizeKeepingCentre (100, 100));
    bar.removeFromLeft (30);
    const int bw = 86, gap = 22;
    const int total = 6 * bw + 5 * gap;
    auto row = bar.withSizeKeepingCentre (juce::jmin (total, bar.getWidth()), 100);
    for (auto* btn : { &addBtn, &presetBtn, &defaultBtn, &clearBtn, &activeBtn, &backBtn })
    {
        btn->setBounds (row.removeFromLeft (bw));
        row.removeFromLeft (gap);
    }

    // Boîtier dessiné une fois (métal olive usé, vis, grilles)
    casing = juce::Image (juce::Image::ARGB, juce::jmax (1, getWidth()), juce::jmax (1, getHeight()), true);
    juce::Graphics g (casing);
    auto all = getLocalBounds().toFloat();
    juce::ColourGradient metal (juce::Colour (0xff6e6950), 0.0f, 0.0f, juce::Colour (0xff34322a), 0.0f, all.getBottom(), false);
    metal.addColour (0.5, juce::Colour (0xff57533f));
    g.setGradientFill (metal);
    g.fillRect (all);
    juce::Random rng (42);
    for (int k = 0; k < getWidth() * getHeight() / 60; ++k)
    {
        const float x = rng.nextFloat() * all.getWidth(), y = rng.nextFloat() * all.getHeight();
        g.setColour ((rng.nextBool() ? juce::Colours::black : juce::Colour (0xffd8d2b4)).withAlpha (0.05f + rng.nextFloat() * 0.06f));
        g.fillRect (x, y, 1.0f + rng.nextFloat() * 2.0f, 1.0f);
    }
    for (int k = 0; k < 14; ++k)
    {
        const float x = rng.nextFloat() * all.getWidth(), y = rng.nextFloat() * all.getHeight(), r = 30.0f + rng.nextFloat() * 120.0f;
        juce::ColourGradient st (juce::Colour (0xff2b2a20).withAlpha (0.18f), x, y, juce::Colours::transparentBlack, x + r, y, true);
        g.setGradientFill (st);
        g.fillEllipse (x - r, y - r, r * 2, r * 2);
    }
    auto bezel = screen.toFloat().expanded (10.0f);
    juce::Path bz;
    bz.addRoundedRectangle (bezel, 26.0f);
    g.setColour (juce::Colour (0xff1e1d16));
    g.fillPath (bz);
    juce::ColourGradient lip (juce::Colours::black.withAlpha (0.6f), 0.0f, bezel.getY(), juce::Colour (0xff8b866a).withAlpha (0.4f), 0.0f, bezel.getBottom(), false);
    g.setGradientFill (lip);
    g.strokePath (bz, juce::PathStrokeType (3.0f));
    for (auto c : { juce::Point<float> (14, 14), juce::Point<float> (all.getRight() - 14, 14),
                    juce::Point<float> (14, all.getBottom() - 14), juce::Point<float> (all.getRight() - 14, all.getBottom() - 14) })
        casingScrew (g, c);
    for (int k = 0; k < 7; ++k)
    {
        auto slot = juce::Rectangle<float> (all.getRight() - 150.0f + k * 16.0f, (float) buttonBar.getY() + 26.0f, 7.0f, 64.0f);
        g.setColour (juce::Colour (0xff1c1b14));
        g.fillRoundedRectangle (slot, 3.5f);
        g.setColour (juce::Colour (0xff8b866a).withAlpha (0.35f));
        g.drawLine (slot.getX() + 1.0f, slot.getBottom() + 1.0f, slot.getRight() - 1.0f, slot.getBottom() + 1.0f, 1.0f);
    }
    auto plateR = juce::Rectangle<float> (all.getCentreX() - 100.0f, 2.0f, 200.0f, 20.0f);   // gravé en haut du boîtier
    g.setFont (title (15.0f, 0.04f));
    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.drawText ("localHeart  LH-3000", plateR.translated (0, 1), juce::Justification::centred);
    g.setColour (juce::Colour (0xffd9d2b0).withAlpha (0.6f));
    g.drawText ("localHeart  LH-3000", plateR, juce::Justification::centred);
}

void SoundDesignPage::paint (juce::Graphics& g)
{
    g.drawImageAt (casing, 0, 0);

    auto s = screen.toFloat();
    juce::Path crt;
    crt.addRoundedRectangle (s, 22.0f);
    juce::ColourGradient glowBg (juce::Colour (0xff0c2a14), s.getCentreX(), s.getCentreY(), screenBg, s.getX(), s.getY(), true);
    g.setGradientFill (glowBg);
    g.fillPath (crt);

    // En-tête : SOUND DESIGN + ligne à équerre + stats (comme STATS / RAM / CPU)
    auto h = headerArea.toFloat();
    glowText (g, "SOUND DESIGN", { h.getX() + 104.0f, h.getY() + 4.0f, 260.0f, 30.0f }, pipFont (30.0f), juce::Justification::centredLeft);
    g.setColour (phosMid);
    g.setFont (pipFont (12.0f));
    g.drawText (juce::String ("RACK MODULAIRE  -  PISTE ") + proc.getTrackId().toUpperCase() + juce::String::fromUTF8 ("  -  PARTAG\xc3\x89 AVEC LA ROOM"),
                juce::Rectangle<float> (h.getX() + 106.0f, h.getY() + 36.0f, 460.0f, 16.0f), juce::Justification::centredLeft);
    juce::Path line;
    line.startNewSubPath (h.getX() + 104.0f, h.getBottom() - 2.0f);
    line.lineTo (h.getRight(), h.getBottom() - 2.0f);
    line.lineTo (h.getRight(), h.getBottom() - 12.0f);
    glowPath (g, line, phosMid, 1.4f);

    const float statW = 128.0f;
    const juce::String stats[] = { "MOD " + juce::String ((int) patch.modules.size()),
                                   juce::String::fromUTF8 ("C\xc3\x82" "BLES ") + juce::String ((int) patch.cables.size()),
                                   "OUT " + juce::String ((int) std::round (proc.getModular().getOutputLevel() * 100.0f)) + " %" };
    for (int i = 0; i < 3; ++i)
    {
        auto box = juce::Rectangle<float> (h.getRight() - (3 - i) * (statW + 10.0f), h.getY() + 6.0f, statW, 28.0f);
        juce::Path br;
        br.startNewSubPath (box.getX(), box.getBottom()); br.lineTo (box.getX(), box.getY()); br.lineTo (box.getRight(), box.getY()); br.lineTo (box.getRight(), box.getBottom());
        glowPath (g, br, phosDim, 1.2f);
        glowText (g, stats[i], box.reduced (8.0f, 0.0f), pipValue (22.0f), juce::Justification::centredLeft);
    }
    const bool pluginLoaded = false;
    const juce::String state = patch.active && proc.getTrack().hasInstrument()
                                 ? juce::String::fromUTF8 ("SYNTH\xc3\x89 ACTIF  +  INSTRUMENTS DU RACK EN COUCHE")
                             : patch.active ? juce::String::fromUTF8 ("SYNTH\xc3\x89 ACTIF") + (patch.presetName.isNotEmpty() ? "  -  " + patch.presetName.toUpperCase() : juce::String())
                                            : juce::String::fromUTF8 ("SYNTH\xc3\x89 COUP\xc3\x89  -  PIANO INT\xc3\x89GR\xc3\x89");
    glowText (g, state, { h.getRight() - 3 * (statW + 10.0f), h.getY() + 38.0f, 3 * (statW + 10.0f) - 10.0f, 18.0f }, pipFont (12.0f),
              juce::Justification::centredRight, pluginLoaded ? amber : phosMid);

    auto f = footerArea.toFloat();
    juce::Path fl;
    fl.startNewSubPath (f.getX(), f.getY()); fl.lineTo (f.getX(), f.getCentreY()); fl.lineTo (f.getX() + 14.0f, f.getCentreY());
    fl.startNewSubPath (f.getRight() - 14.0f, f.getCentreY()); fl.lineTo (f.getRight(), f.getCentreY()); fl.lineTo (f.getRight(), f.getY());
    glowPath (g, fl, phosMid, 1.4f);
    glowText (g, juce::String::fromUTF8 ("Prise \xe2\x86\x92 prise  \xe2\x80\x94  Clic droit : d\xc3\xa9" "brancher  \xe2\x80\x94  Double-clic : valeur d'origine  \xe2\x80\x94  Maj : r\xc3\xa9glage fin  \xe2\x80\x94  Titre : d\xc3\xa9placer"),
              f.reduced (22.0f, 0.0f), pipFont (13.0f), juce::Justification::centred, phosMid);
}

void SoundDesignPage::paintOverChildren (juce::Graphics& g)
{
    // Effets d'écran : lignes de balayage, vignette, reflet du verre
    auto s = screen.toFloat();
    auto clip = g.getClipBounds().toFloat().getIntersection (s);
    if (clip.isEmpty()) return;
    juce::ColourGradient vig (juce::Colours::transparentBlack, s.getCentreX(), s.getCentreY(),
                              juce::Colours::black.withAlpha (0.3f), s.getX() - 40.0f, s.getY() - 40.0f, true);
    g.setGradientFill (vig);
    g.fillRect (clip);
    juce::ColourGradient glass (juce::Colours::white.withAlpha (0.05f), s.getX(), s.getY(), juce::Colours::transparentWhite, s.getX(), s.getY() + s.getHeight() * 0.4f, false);
    g.setGradientFill (glass);
    g.fillRect (clip.getIntersection (s.withHeight (s.getHeight() * 0.4f)));
}
