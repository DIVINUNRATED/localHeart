#include "SoundDesign.h"

using namespace theme;
using namespace lh::mod;

namespace
{
    juce::String u8 (const char* s) { return juce::String::fromUTF8 (s); }

    const juce::Colour orange (0xffff7a1a);
    const juce::Colour modBody (0xff2a2a2d);
    const juce::Colour canvasBg (0xff18181a);

    const juce::Colour cableColours[] = { juce::Colour (0xffffc93c), juce::Colour (0xffff7a2b), juce::Colour (0xff4767ff),
                                          juce::Colour (0xff35d45a), juce::Colour (0xffff4b57), juce::Colour (0xffe9ebee),
                                          juce::Colour (0xffc46bff) };
    constexpr int numCableColours = 7;

    // Ailes : on rend transparent le fond blanc (remplissage depuis les bords)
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

    void screw (juce::Graphics& g, juce::Point<float> c)
    {
        juce::ColourGradient sg (juce::Colour (0xff9a9ea4), c.x - 3, c.y - 3, juce::Colour (0xff3c3f44), c.x + 3, c.y + 3, false);
        g.setGradientFill (sg);
        g.fillEllipse (c.x - 3.5f, c.y - 3.5f, 7.0f, 7.0f);
        g.setColour (juce::Colour (0xff222327));
        g.drawLine (c.x - 2.2f, c.y, c.x + 2.2f, c.y, 1.2f);
    }
}

//==============================================================================
WingsButton::WingsButton()
{
    wings = makeWings();
    setTooltip ("Sound design : rack modulaire");
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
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

    // halo
    if (amount > 0.01f)
    {
        juce::ColourGradient halo (juce::Colours::white.withAlpha (0.22f * amount), r.getCentreX(), r.getCentreY(),
                                   juce::Colours::transparentWhite, r.getRight(), r.getCentreY(), true);
        g.setGradientFill (halo);
        g.fillEllipse (r);
    }

    const float scale = juce::jmin (r.getWidth() / wings.getWidth(), r.getHeight() / wings.getHeight());
    const float w = wings.getWidth() * scale, h = wings.getHeight() * scale;
    const float x0 = r.getCentreX() - w * 0.5f, y0 = r.getCentreY() - h * 0.5f + std::sin (t) * 1.5f * amount;
    const float flap = std::sin (t) * 0.32f * amount;
    const int half = wings.getWidth() / 2;

    // aile gauche : tourne autour de son attache (au centre)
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
    const int cols = juce::jlimit (1, 3, (int) (area.getWidth() / 58.0f));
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
        for (int k = 0; k < (int) d.params.size(); ++k)
            if (knobBounds (i, k).reduced (4.0f, 14.0f).contains (p)) return { i, k };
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
    if (n == "OCTAVE" || n == "TUNE") return (v > 0 ? "+" : "") + juce::String ((int) std::round (v)) + (n == "TUNE" ? " st" : "");
    if (juce::String (d.unit) == "Hz") return v >= 1000.0f ? juce::String (v / 1000.0f, 1) + "k" : juce::String (v, v < 10.0f ? 2 : 0);
    if (juce::String (d.unit) == "s") return v < 1.0f ? juce::String ((int) (v * 1000.0f)) + "ms" : juce::String (v, 2) + "s";
    if (juce::String (d.unit) == "ct") return juce::String ((int) v) + " ct";
    if (juce::String (d.unit) == "x") return juce::String (v, 1) + "x";
    if (d.min < 0.0f) return juce::String (v, 2);
    return juce::String ((int) std::round (toNorm (d, v) * 100.0f)) + "%";
}

//==============================================================================
void ModularCanvas::paintKnob (juce::Graphics& g, juce::Rectangle<float> cell, const ParamDef& d, float v, juce::Colour acc)
{
    g.setColour (dim);
    g.setFont (caps (11.0f));
    g.drawText (d.name, cell.withHeight (14.0f), juce::Justification::centred);

    const float size = juce::jmin (cell.getWidth() - 14.0f, cell.getHeight() - 34.0f, 58.0f);
    auto k = juce::Rectangle<float> (size, size).withCentre ({ cell.getCentreX(), cell.getY() + 16.0f + size * 0.5f + 2.0f });
    const float a0 = juce::MathConstants<float>::pi * -0.75f, a1 = juce::MathConstants<float>::pi * 0.75f;
    const float nv = toNorm (d, v);
    const float ang = a0 + (a1 - a0) * nv;

    // graduations
    const float rr = size * 0.5f + 5.0f;
    for (int t = 0; t <= 10; ++t)
    {
        const float a = a0 + (a1 - a0) * t / 10.0f;
        const float len = (t % 5 == 0) ? 4.0f : 2.0f;
        g.setColour (t <= nv * 10.0f + 0.01f ? acc.withAlpha (0.9f) : faint);
        g.drawLine (k.getCentreX() + std::sin (a) * rr, k.getCentreY() - std::cos (a) * rr,
                    k.getCentreX() + std::sin (a) * (rr + len), k.getCentreY() - std::cos (a) * (rr + len), 1.4f);
    }
    // arc de valeur
    juce::Path arc;
    const float zero = d.min < 0.0f ? 0.0f : a0;
    arc.addCentredArc (k.getCentreX(), k.getCentreY(), size * 0.5f + 2.0f, size * 0.5f + 2.0f, 0.0f,
                       d.min < 0.0f ? juce::jmin (zero, ang) : a0, d.min < 0.0f ? juce::jmax (zero, ang) : ang, true);
    g.setColour (acc);
    g.strokePath (arc, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // corps du potard : blanc, capuchon sombre
    juce::Path body;
    body.addEllipse (k);
    juce::DropShadow (juce::Colours::black.withAlpha (0.6f), 6, { 0, 3 }).drawForPath (g, body);
    juce::ColourGradient gr (juce::Colour (0xfff7f7f8), k.getX(), k.getY(), juce::Colour (0xffb9bbbf), k.getX(), k.getBottom(), false);
    g.setGradientFill (gr);
    g.fillEllipse (k);
    auto cap = k.reduced (size * 0.2f);
    juce::ColourGradient cg (juce::Colour (0xff3a3b3f), cap.getX(), cap.getY(), juce::Colour (0xff131315), cap.getX(), cap.getBottom(), false);
    g.setGradientFill (cg);
    g.fillEllipse (cap);
    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.drawEllipse (k, 1.0f);
    // index
    g.setColour (juce::Colours::white);
    g.drawLine (k.getCentreX() + std::sin (ang) * size * 0.12f, k.getCentreY() - std::cos (ang) * size * 0.12f,
                k.getCentreX() + std::sin (ang) * size * 0.32f, k.getCentreY() - std::cos (ang) * size * 0.32f, 2.2f);
    g.setColour (juce::Colours::black);
    g.drawLine (k.getCentreX() + std::sin (ang) * size * 0.36f, k.getCentreY() - std::cos (ang) * size * 0.36f,
                k.getCentreX() + std::sin (ang) * size * 0.48f, k.getCentreY() - std::cos (ang) * size * 0.48f, 2.4f);

    g.setColour (text);
    g.setFont (font (12.0f, 600));
    g.drawText (valueText (d, v), juce::Rectangle<float> (cell.getX(), k.getBottom() + 4.0f, cell.getWidth(), 14.0f), juce::Justification::centred);
}

void ModularCanvas::paintJack (juce::Graphics& g, juce::Point<float> c, bool output, bool connected)
{
    juce::Path hex;
    for (int i = 0; i < 6; ++i)
    {
        const float a = juce::MathConstants<float>::pi / 3.0f * i + 0.52f;
        const auto pt = juce::Point<float> (c.x + std::cos (a) * 10.0f, c.y + std::sin (a) * 10.0f);
        if (i == 0) hex.startNewSubPath (pt); else hex.lineTo (pt);
    }
    hex.closeSubPath();
    juce::ColourGradient ng (juce::Colour (0xffc9ccd1), c.x - 8, c.y - 8, juce::Colour (0xff5b5f66), c.x + 8, c.y + 8, false);
    g.setGradientFill (ng);
    g.fillPath (hex);
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.strokePath (hex, juce::PathStrokeType (1.0f));
    g.setColour (juce::Colour (0xff050506));
    g.fillEllipse (c.x - 5.0f, c.y - 5.0f, 10.0f, 10.0f);
    if (output)
    {
        g.setColour (orange.withAlpha (connected ? 0.9f : 0.5f));
        g.drawEllipse (c.x - 12.5f, c.y - 12.5f, 25.0f, 25.0f, 1.5f);
    }
}

void ModularCanvas::paintCable (juce::Graphics& g, juce::Point<float> a, juce::Point<float> b, juce::Colour col, bool ghost)
{
    const float dist = a.getDistanceFrom (b);
    const float sag = 30.0f + dist * 0.28f;
    juce::Path p;
    p.startNewSubPath (a);
    p.cubicTo (a.translated (0.0f, sag), b.translated (0.0f, sag), b);
    g.setColour (juce::Colours::black.withAlpha (ghost ? 0.2f : 0.45f));
    g.strokePath (p, juce::PathStrokeType (7.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded),
                  juce::AffineTransform::translation (0.0f, 3.0f));
    g.setColour (col.darker (0.5f).withAlpha (ghost ? 0.5f : 1.0f));
    g.strokePath (p, juce::PathStrokeType (6.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (col.withAlpha (ghost ? 0.6f : 0.95f));
    g.strokePath (p, juce::PathStrokeType (4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (juce::Colours::white.withAlpha (ghost ? 0.1f : 0.25f));
    g.strokePath (p, juce::PathStrokeType (1.2f), juce::AffineTransform::translation (-0.8f, -1.0f));
    for (auto e : { a, b })   // fiches
    {
        g.setColour (col.darker (0.3f));
        g.fillEllipse (e.x - 7.0f, e.y - 7.0f, 14.0f, 14.0f);
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.drawEllipse (e.x - 7.0f, e.y - 7.0f, 14.0f, 14.0f, 1.0f);
        g.setColour (juce::Colours::white.withAlpha (0.35f));
        g.fillEllipse (e.x - 4.0f, e.y - 5.0f, 5.0f, 3.0f);
    }
}

void ModularCanvas::paintModule (juce::Graphics& g, int i)
{
    auto& m = patch.modules[(size_t) i];
    auto& d = defOf (m.type);
    auto b = moduleBounds (i);

    juce::Path body;
    body.addRoundedRectangle (b, 9.0f);
    juce::DropShadow (juce::Colours::black.withAlpha (0.65f), 16, { 0, 6 }).drawForPath (g, body);
    juce::ColourGradient grad (modBody.brighter (0.07f), 0.0f, b.getY(), modBody.darker (0.15f), 0.0f, b.getBottom(), false);
    g.setGradientFill (grad);
    g.fillPath (body);
    g.setColour (juce::Colours::black.withAlpha (0.7f));
    g.strokePath (body, juce::PathStrokeType (1.0f));
    g.setColour (juce::Colours::white.withAlpha (0.06f));
    g.drawLine (b.getX() + 9.0f, b.getY() + 1.0f, b.getRight() - 9.0f, b.getY() + 1.0f, 1.0f);

    // en-tête : voyant orange + nom
    led (g, { b.getX() + 16.0f, b.getY() + 17.0f }, 5.0f, orange, true);
    g.setColour (text);
    g.setFont (caps (16.0f));
    g.drawText (d.title, juce::Rectangle<float> (b.getX() + 28.0f, b.getY() + 6.0f, b.getWidth() - 36.0f, 22.0f), juce::Justification::centredLeft);
    g.setColour (faint);
    g.setFont (font (9.5f));
    g.drawText (d.subtitle, juce::Rectangle<float> (b.getX() + 28.0f, b.getY() + 6.0f, b.getWidth() - 36.0f, 22.0f), juce::Justification::centredRight);
    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.drawHorizontalLine ((int) b.getY() + 32, b.getX() + 6.0f, b.getRight() - 6.0f);

    screw (g, { b.getX() + 9.0f, b.getBottom() - 9.0f });
    screw (g, { b.getRight() - 9.0f, b.getBottom() - 9.0f });

    // Écran du scope
    if (m.type == Type::scope)
    {
        auto sr = scopeBounds (i);
        recess (g, sr, 6.0f, juce::Colour (0xff0c0b10));
        g.setColour (juce::Colours::white.withAlpha (0.05f));
        for (int k = 1; k < 4; ++k) g.drawHorizontalLine ((int) (sr.getY() + sr.getHeight() * k / 4.0f), sr.getX(), sr.getRight());
        for (int k = 1; k < 6; ++k) g.drawVerticalLine ((int) (sr.getX() + sr.getWidth() * k / 6.0f), sr.getY(), sr.getBottom());
        float buf[256];
        proc.getModular().readScope (m.id, buf, 256);
        juce::Path wave;
        for (int k = 0; k < 256; ++k)
        {
            const float x = sr.getX() + 4.0f + (sr.getWidth() - 8.0f) * k / 255.0f;
            const float y = sr.getCentreY() - juce::jlimit (-1.0f, 1.0f, buf[k]) * (sr.getHeight() * 0.42f);
            if (k == 0) wave.startNewSubPath (x, y); else wave.lineTo (x, y);
        }
        g.setColour (orange.withAlpha (0.25f));
        g.strokePath (wave, juce::PathStrokeType (4.0f));
        g.setColour (juce::Colour (0xffffa25a));
        g.strokePath (wave, juce::PathStrokeType (1.6f));
    }

    // Vumètre de sortie
    if (m.type == Type::output)
    {
        const float lvl = proc.getModular().getOutputLevel();
        auto mr = juce::Rectangle<float> (b.getCentreX() - 8.0f, b.getY() + 120.0f, 16.0f, 90.0f);
        recess (g, mr, 4.0f);
        for (int k = 0; k < 12; ++k)
        {
            const float th = (k + 1) / 12.0f;
            auto seg = juce::Rectangle<float> (mr.getX() + 3.0f, mr.getBottom() - 4.0f - (k + 1) * 7.0f, mr.getWidth() - 6.0f, 5.0f);
            const auto c = k >= 10 ? ledRed : k >= 7 ? ledYellow : ledGreen;
            g.setColour (lvl >= th * 0.95f ? c : c.withAlpha (0.12f));
            g.fillRoundedRectangle (seg, 1.5f);
        }
    }

    // Voyant de note pour KEYS
    if (m.type == Type::keys)
        led (g, { b.getCentreX(), b.getY() + 150.0f }, 6.0f, ledGreen, proc.isPlaying() || proc.getAuditionPitch() >= 0);

    for (int k = 0; k < (int) d.params.size(); ++k)
        paintKnob (g, knobBounds (i, k), d.params[(size_t) k], m.params[(size_t) k], orange);

    // Prises : entrées puis sorties (plaque orange)
    if (! d.outs.empty())
    {
        auto first = jackPos (i, true, 0), last = jackPos (i, true, (int) d.outs.size() - 1);
        auto plate = juce::Rectangle<float> (first.x - 22.0f, first.y - 26.0f, last.x - first.x + 44.0f, 44.0f);
        g.setColour (orange.withAlpha (0.16f));
        g.fillRoundedRectangle (plate, 6.0f);
        g.setColour (orange.withAlpha (0.5f));
        g.drawRoundedRectangle (plate, 6.0f, 1.0f);
    }
    auto isConnected = [&] (bool output, int port)
    {
        for (auto& c : patch.cables)
            if ((output && c.from == m.id && c.fromPort == port) || (! output && c.to == m.id && c.toPort == port)) return true;
        return false;
    };
    g.setFont (caps (10.0f));
    for (int k = 0; k < (int) d.ins.size(); ++k)
    {
        auto c = jackPos (i, false, k);
        g.setColour (dim);
        g.drawText (d.ins[(size_t) k], juce::Rectangle<float> (c.x - 22.0f, c.y - 26.0f, 44.0f, 12.0f), juce::Justification::centred);
        paintJack (g, c, false, isConnected (false, k));
    }
    for (int k = 0; k < (int) d.outs.size(); ++k)
    {
        auto c = jackPos (i, true, k);
        g.setColour (orange.brighter (0.3f));
        g.drawText (d.outs[(size_t) k], juce::Rectangle<float> (c.x - 22.0f, c.y - 24.0f, 44.0f, 12.0f), juce::Justification::centred);
        paintJack (g, c, true, isConnected (true, k));
    }
}

void ModularCanvas::paint (juce::Graphics& g)
{
    auto clip = g.getClipBounds();
    g.fillAll (canvasBg);

    // Rails du rack (comme un boîtier Eurorack)
    for (int row = 0; row < getHeight() / (moduleH + 32) + 1; ++row)
    {
        const float y0 = 24.0f + row * (moduleH + 32.0f) - 10.0f;
        for (float y : { y0, y0 + moduleH + 4.0f })
        {
            juce::ColourGradient rail (juce::Colour (0xff4a4d52), 0.0f, y, juce::Colour (0xff232427), 0.0f, y + 6.0f, false);
            g.setGradientFill (rail);
            g.fillRect ((float) clip.getX(), y, (float) clip.getWidth(), 6.0f);
            g.setColour (juce::Colour (0xff111113));
            for (float x = (float) (clip.getX() / 24 * 24); x < clip.getRight(); x += 24.0f)
                g.fillEllipse (x + 10.0f, y + 1.5f, 3.0f, 3.0f);
        }
    }

    for (int i = 0; i < (int) patch.modules.size(); ++i)
        if (moduleBounds (i).expanded (24.0f).intersects (clip.toFloat()))
            paintModule (g, i);

    // Câbles par-dessus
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
        if (t == Type::scope)  repaint (scopeBounds (i).expanded (2.0f).toNearestInt());
        if (t == Type::output) repaint (moduleBounds (i).withTrimmedTop (110.0f).withHeight (110.0f).toNearestInt());
        if (t == Type::keys)   repaint (juce::Rectangle<int> (16, 16).withCentre ({ (int) moduleBounds (i).getCentreX(), (int) moduleBounds (i).getY() + 150 }));
    }
}

//==============================================================================
void ModularCanvas::mouseMove (const juce::MouseEvent& e)
{
    hover = e.position;
    if (jackAt (e.position).module >= 0)                setMouseCursor (juce::MouseCursor::CrosshairCursor);
    else if (knobAt (e.position).module >= 0)           setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
    else if (moduleAt (e.position) >= 0 && e.position.y < moduleBounds (moduleAt (e.position)).getY() + 32.0f)
                                                        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    else                                                setMouseCursor (juce::MouseCursor::NormalCursor);
}

void ModularCanvas::mouseDown (const juce::MouseEvent& e)
{
    const auto jack = jackAt (e.position);

    if (e.mods.isPopupMenu())
    {
        if (jack.module >= 0)   // clic droit sur une prise : on la débranche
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
            // Une entrée déjà branchée : on reprend le dernier câble (pour le rebrancher ailleurs)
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

    // Fond : déplacer la vue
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
            repaint (juce::Rectangle<float> (from, old).getUnion (juce::Rectangle<float> (from, cableEnd)).expanded (20.0f, 260.0f).toNearestInt());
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
            Cable c { patch.modules[(size_t) out.module].id, out.port, patch.modules[(size_t) in.module].id, in.port, cableColour };
            patch.cables.push_back (c);
            if (onChanged) onChanged (true);
        }
        repaint();
    }
    else if (drag == Drag::module)
    {
        updateSize();
        if (onChanged) onChanged (false);
    }
    else if (drag == Drag::knob)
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
SoundDesignPage::SoundDesignPage (LocalHeartProcessor& p) : proc (p), canvas (p, patch)
{
    setOpaque (true);
    wings.onClick = [this] { if (onClose) onClose(); };
    wings.setTooltip ("Retour au piano roll");
    addAndMakeVisible (wings);

    backBtn.setButtonText (u8 ("\xe2\x86\x90 Piano roll"));
    backBtn.onClick = [this] { if (onClose) onClose(); };
    addBtn.setButtonText ("+ Module");
    addBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff8a4310));
    addBtn.onClick = [this] { showAddMenu(); };
    defaultBtn.setButtonText (u8 ("Patch de d\xc3\xa9part"));
    defaultBtn.onClick = [this]
    {
        patch = Patch::makeDefault();
        canvas.updateSize();
        canvas.repaint();
        commit (true);
    };
    clearBtn.setButtonText (u8 ("D\xc3\xa9" "brancher tout"));
    clearBtn.onClick = [this] { patch.cables.clear(); canvas.repaint(); commit (true); };
    for (auto* b : { &backBtn, &addBtn, &defaultBtn, &clearBtn }) addAndMakeVisible (b);

    canvas.onChanged = [this] (bool structural) { commit (structural); };
    viewport.setViewedComponent (&canvas, false);
    viewport.setScrollBarsShown (true, true);
    viewport.setScrollBarThickness (9);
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
        proc.setPatch (patch);        // première ouverture : le patch de départ remplace le piano intégré
    canvas.updateSize();
    canvas.repaint();
    repaint();
    startTimerHz (30);
}

void SoundDesignPage::commit (bool structural)
{
    juce::ignoreUnused (structural);
    proc.setPatch (patch);
    repaint (lcdArea);
}

void SoundDesignPage::changeListenerCallback (juce::ChangeBroadcaster*)
{
    remoteDirty = true;   // traité dans le timer (pas pendant qu'on tourne un bouton)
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
            canvas.updateSize();
            canvas.repaint();
            repaint();
        }
    }
    canvas.repaintLive();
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

void SoundDesignPage::mouseDown (const juce::MouseEvent& e)
{
    if (activeArea.contains (e.getPosition()))
    {
        patch.active = ! patch.active;
        commit (true);
        repaint();
    }
}

void SoundDesignPage::resized()
{
    auto r = getLocalBounds();
    auto head = r.removeFromTop (78).reduced (16, 14);
    wings.setBounds (head.removeFromLeft (110));
    head.removeFromLeft (230);                      // titre
    backBtn.setBounds (head.removeFromRight (130));
    head.removeFromRight (12);
    activeArea = head.removeFromRight (120);
    head.removeFromRight (12);
    lcdArea = head.removeFromRight (juce::jmin (380, head.getWidth() - 470));
    head.removeFromRight (12);
    addBtn.setBounds (head.removeFromLeft (120));
    head.removeFromLeft (8);
    defaultBtn.setBounds (head.removeFromLeft (150));
    head.removeFromLeft (8);
    clearBtn.setBounds (head.removeFromLeft (160));
    viewport.setBounds (r.reduced (10, 0).withTrimmedBottom (10));
}

void SoundDesignPage::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff121214));
    auto head = getLocalBounds().removeFromTop (78);
    juce::ColourGradient hg (juce::Colour (0xff26262a), 0.0f, 0.0f, juce::Colour (0xff1a1a1d), 0.0f, (float) head.getBottom(), false);
    g.setGradientFill (hg);
    g.fillRect (head);
    g.setColour (juce::Colours::black);
    g.drawHorizontalLine (head.getBottom() - 1, 0.0f, (float) getWidth());

    g.setColour (text);
    g.setFont (caps (24.0f));
    g.drawText ("SOUND DESIGN", 136, 16, 230, 28, juce::Justification::centredLeft);
    g.setColour (dim);
    g.setFont (font (11.5f));
    g.drawText (juce::String ("Rack modulaire  ") + u8 ("\xc2\xb7") + "  piste " + proc.getTrackId() + "  " + u8 ("\xc2\xb7") + u8 ("  partag\xc3\xa9 avec la room"),
                136, 44, 330, 16, juce::Justification::centredLeft);

    // Pad ACTIF
    roundPad (g, activeArea.withWidth (40).toFloat(), juce::Colour (0xffff7a1a), patch.active, false, false);
    g.setColour (patch.active ? text : dim);
    g.setFont (caps (13.0f));
    g.drawText (patch.active ? "ACTIF" : "COUPE", activeArea.withTrimmedLeft (48), juce::Justification::centredLeft);

    // Écran d'info
    if (! lcdArea.isEmpty())
    {
        lcd (g, lcdArea.toFloat());
        juce::String msg;
        if (proc.getTrack().slots[0].used)
            msg = "INSTRUMENT CHARGE : PATCH IGNORE";
        else if (! patch.active)
            msg = "PATCH COUPE : PIANO INTEGRE";
        else
            msg = juce::String ((int) patch.modules.size()) + " MOD  " + juce::String ((int) patch.cables.size()) + " CABLES";
        lcdText (g, msg, lcdArea.reduced (10, 0), 18.0f, juce::Justification::centredLeft);
    }
}
