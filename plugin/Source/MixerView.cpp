#include "MixerView.h"
#include "FstPreset.h"
#include "ColourPalette.h"
#include "Icons.h"
#include "DragTypes.h"
#include "BuiltinFx.h"
#include "Knobs.h"
#include <complex>

using namespace theme;
using icons::u8;

namespace
{
struct StripLayout { juce::Rectangle<int> num, mute, solo, name, pan, sep, phase, swap, fader, meter, send, route; };

StripLayout layoutOf (juce::Rectangle<int> r)
{
    StripLayout l;
    l.num = r.removeFromTop (18);
    auto leds = r.removeFromTop (18).reduced (5, 2);
    l.mute = leds.removeFromLeft (leds.getWidth() / 2);
    l.solo = leds.withTrimmedLeft (2);
    l.name = r.removeFromTop (78).reduced (5, 2);
    l.pan = r.removeFromTop (28);
    l.sep = r.removeFromTop (28);
    auto btn = r.removeFromTop (18).reduced (5, 2);
    l.phase = btn.removeFromLeft (btn.getWidth() / 2).withTrimmedRight (1);
    l.swap = btn.withTrimmedLeft (1);
    l.route = r.removeFromBottom (20).reduced (5, 2);
    l.send = r.removeFromBottom (28);
    auto area = r.reduced (5, 8);
    l.meter = area.removeFromRight (juce::jmax (10, area.getWidth() / 4));
    area.removeFromRight (3);
    l.fader = area;
    return l;
}

juce::String dbText (float pos)
{
    const float db = lh::faderDb (pos);
    if (db <= -100.0f) return u8 ("-∞ dB");
    return (db > 0.05f ? "+" : "") + juce::String (db, 1) + " dB";
}

juce::String panText (float p)
{
    if (std::abs (p) < 0.005f) return "Centre";
    return juce::String (juce::roundToInt (std::abs (p) * 100.0f)) + (p < 0 ? " % G" : " % D");
}

juce::String sepText (float s)
{
    if (std::abs (s) < 0.005f) return u8 ("telle quelle");
    return s < 0.0f ? juce::String (juce::roundToInt (-s * 100.0f)) + u8 (" % vers le mono")
                    : juce::String (juce::roundToInt (s * 100.0f)) + u8 (" % plus large");
}

juce::String hzText (float f)
{
    if (f < 1000.0f) return juce::String (juce::roundToInt (f));
    const float k = f / 1000.0f;
    return (std::abs (k - std::round (k)) < 0.05f || k >= 10.0f ? juce::String (juce::roundToInt (k)) : juce::String (k, 1)) + "k";
}

/** Même échelle que le fader : le haut du VU-mètre arrive au fader quand le signal est au niveau qu'il indique */
float posOfGain (float g)  { return g <= 1.0e-6f ? 0.0f : juce::jlimit (0.0f, 1.0f, 0.8f * std::pow (g, 1.0f / 2.6f)); }
float posOfDb (float db)   { return posOfGain (juce::Decibels::decibelsToGain (db, -120.0f)); }

float eqDefault (int band, int which)
{
    const auto d = lh::defaultEq()[(size_t) band];
    return which == 0 ? d.gain : which == 1 ? d.freq : d.q;
}

/** Réponse de l'EQ de l'insert à la fréquence f (dB) */
double eqResponseDb (const lh::Insert& in, double f)
{
    constexpr double sr = 48000.0;
    const auto z = std::polar (1.0, -juce::MathConstants<double>::twoPi * f / sr);
    double db = 0.0;
    for (int band = 0; band < 3; ++band)
    {
        const auto& e = in.eq[(size_t) band];
        if (std::abs (e.gain) <= 0.01f) continue;
        const double fc = juce::jlimit (20.0, sr * 0.45, (double) e.freq);
        const float gf = juce::Decibels::decibelsToGain (e.gain);
        const auto c = band == 0 ? juce::IIRCoefficients::makeLowShelf (sr, fc, e.q, gf)
                     : band == 1 ? juce::IIRCoefficients::makePeakFilter (sr, fc, e.q, gf)
                                 : juce::IIRCoefficients::makeHighShelf (sr, fc, e.q, gf);
        const auto num = (double) c.coefficients[0] + (double) c.coefficients[1] * z + (double) c.coefficients[2] * z * z;
        const auto den = 1.0 + (double) c.coefficients[3] * z + (double) c.coefficients[4] * z * z;
        db += 20.0 * std::log10 (std::max (1.0e-9, std::abs (num / den)));
    }
    return db;
}

/** Voyant rond (comme ceux des tranches de FL) */
void roundLed (juce::Graphics& g, juce::Point<float> c, float rad, juce::Colour col, bool on)
{
    const auto r = juce::Rectangle<float> (rad * 2.0f, rad * 2.0f).withCentre (c);
    g.setColour (juce::Colours::black.withAlpha (0.75f));
    g.fillEllipse (r.expanded (1.5f));
    if (on)
    {
        g.setColour (col.withAlpha (0.22f));
        g.fillEllipse (r.expanded (3.5f));
        juce::ColourGradient lg (col.brighter (0.7f), c.x - rad * 0.3f, c.y - rad * 0.35f, col.darker (0.25f), c.x + rad, c.y + rad, true);
        g.setGradientFill (lg);
    }
    else g.setColour (col.darker (0.9f).withAlpha (0.9f));
    g.fillEllipse (r);
    g.setColour (juce::Colours::white.withAlpha (on ? 0.55f : 0.10f));
    g.fillEllipse (juce::Rectangle<float> (rad * 0.8f, rad * 0.5f).withCentre ({ c.x - rad * 0.25f, c.y - rad * 0.45f }));
}

/** Petite touche en plastique : grise, ou allumée (couleur) */
void smallKey (juce::Graphics& g, juce::Rectangle<float> r, bool on, juce::Colour accent, bool over)
{
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.fillRoundedRectangle (r.translated (0.0f, 1.0f), 2.0f);
    juce::ColourGradient kg (on ? accent.brighter (0.25f) : juce::Colour (over ? 0xff474d54 : 0xff3a3f45), r.getX(), r.getY(),
                             on ? accent.darker (0.35f) : juce::Colour (0xff1a1d21), r.getX(), r.getBottom(), false);
    g.setGradientFill (kg);
    g.fillRoundedRectangle (r, 2.0f);
    g.setColour (juce::Colours::white.withAlpha (on ? 0.35f : 0.10f));
    g.drawHorizontalLine ((int) r.getY() + 1, r.getX() + 2.0f, r.getRight() - 2.0f);
    g.setColour (juce::Colours::black.withAlpha (0.75f));
    g.drawRoundedRectangle (r, 2.0f, 1.0f);
}

juce::File presetDir (const juce::String& pluginName)
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
        .getChildFile ("localHeart").getChildFile ("Presets").getChildFile (juce::File::createLegalFileName (pluginName));
}
} // namespace

//==============================================================================
MixerView::MixerView (LocalHeartProcessor& p) : proc (p), session (p.getSession()), mixer (p.getMixer())
{
    hbar.setAutoHide (false);
    hbar.addListener (this);
    addAndMakeVisible (hbar);
    session.addChangeListener (this);
    startTimerHz (30);
}

MixerView::~MixerView()
{
    stopTimer();
    session.removeChangeListener (this);
}

void MixerView::select (int idx)
{
    if (session.findInsert (idx) == nullptr) idx = 0;
    if (idx == selected) return;
    selected = idx;
    fxScroll = 0;
    showAll = false;
    // Qu'on la voie
    auto r = stripBounds (idx);
    const auto area = stripsArea().withTrimmedLeft (masterW + 4);
    if (idx != 0 && (r.getX() < area.getX() || r.getRight() > area.getRight()))
    {
        scrollX = juce::jmax (0, scrollX + (r.getX() < area.getX() ? r.getX() - area.getX() : r.getRight() - area.getRight()));
        updateScroll();
    }
    repaint();
}

void MixerView::changeListenerCallback (juce::ChangeBroadcaster*)
{
    if (session.findInsert (selected) == nullptr) selected = 0;
    updateScroll();
    repaint();
}

void MixerView::resized()
{
    hbar.setBounds (masterW + 4, getHeight() - barH, getWidth() - fxW - masterW - 4, barH);
    updateScroll();
}

void MixerView::updateScroll()
{
    const int content = totalStrips() * stripW;
    const int visible = juce::jmax (1, stripsArea().getWidth() - masterW - 4);
    scrollX = juce::jlimit (0, juce::jmax (0, content - visible), scrollX);
    hbar.setRangeLimits (0.0, (double) juce::jmax (content, visible), juce::dontSendNotification);
    hbar.setCurrentRange ((double) scrollX, (double) visible, juce::dontSendNotification);
}

void MixerView::scrollBarMoved (juce::ScrollBar*, double start)
{
    scrollX = (int) start;
    repaint();
}

//==============================================================================
int MixerView::totalStrips() const
{
    const int n = (int) session.insertOrder().size() - 1;
    const int fit = juce::jmax (0, stripsArea().getWidth() - masterW - 4) / stripW;
    return juce::jmin (lh::kMaxInserts - 1, juce::jmax (fit, n + 8));
}

juce::Rectangle<int> MixerView::positionBounds (int pos) const
{
    return { masterW + 4 + (pos - 1) * stripW - scrollX, 0, stripW, stripsArea().getHeight() };
}

juce::Rectangle<int> MixerView::stripBounds (int idx) const
{
    if (idx == 0) return { scaleW, 0, masterW - scaleW, stripsArea().getHeight() };
    const auto order = session.insertOrder();
    for (size_t k = 1; k < order.size(); ++k)
        if (order[k] == idx) return positionBounds ((int) k);
    return {};
}

juce::Rectangle<int> MixerView::addBounds() const
{
    return positionBounds ((int) session.insertOrder().size());
}

juce::Rectangle<int> MixerView::faderBounds (int idx) const    { return layoutOf (stripBounds (idx)).fader; }
juce::Rectangle<int> MixerView::meterBounds (int idx) const    { return layoutOf (stripBounds (idx)).meter; }
juce::Rectangle<int> MixerView::panBounds (int idx) const      { return layoutOf (stripBounds (idx)).pan; }
juce::Rectangle<int> MixerView::sepBounds (int idx) const      { return layoutOf (stripBounds (idx)).sep; }
juce::Rectangle<int> MixerView::phaseBounds (int idx) const    { return layoutOf (stripBounds (idx)).phase; }
juce::Rectangle<int> MixerView::swapBounds (int idx) const     { return layoutOf (stripBounds (idx)).swap; }
juce::Rectangle<int> MixerView::nameBounds (int idx) const     { return layoutOf (stripBounds (idx)).name; }
juce::Rectangle<int> MixerView::muteBounds (int idx) const     { return layoutOf (stripBounds (idx)).mute; }
juce::Rectangle<int> MixerView::soloBounds (int idx) const     { return layoutOf (stripBounds (idx)).solo; }
juce::Rectangle<int> MixerView::routeBounds (int idx) const    { return layoutOf (stripBounds (idx)).route; }
juce::Rectangle<int> MixerView::sendKnobBounds (int idx) const { return layoutOf (stripBounds (idx)).send; }

float MixerView::faderValueAt (int idx, int y) const
{
    const auto f = faderBounds (idx);
    return juce::jlimit (0.0f, 1.0f, (float) (f.getBottom() - 7 - y) / (float) juce::jmax (1, f.getHeight() - 14));
}

int MixerView::faderY (int idx, float v) const
{
    const auto f = faderBounds (idx);
    return f.getBottom() - 7 - juce::roundToInt (v * (float) (f.getHeight() - 14));
}

int MixerView::shownSlots() const
{
    if (showAll) return lh::kFxSlots;
    if (auto* in = session.findInsert (selected))
        for (int p = lh::kFxShown; p < lh::kFxSlots; ++p)
            if (in->fx[(size_t) in->chain[(size_t) p]].used) return lh::kFxSlots;
    return lh::kFxShown;
}

juce::Rectangle<int> MixerView::inputBounds() const
{
    const auto a = fxArea();
    return { a.getX() + 70, headH + 12 - fxScroll, a.getWidth() - 78, 20 };
}

juce::Rectangle<int> MixerView::slotBounds (int pos) const
{
    const auto a = fxArea();
    return { a.getX() + 8, headH + 42 + pos * slotH - fxScroll, a.getWidth() - 16, slotH - 2 };
}

int MixerView::eqY() const
{
    return slotBounds (shownSlots()).getY() + (shownSlots() < lh::kFxSlots ? 20 : 0) + 8;
}

juce::Rectangle<int> MixerView::eqGraphBounds() const
{
    return { fxArea().getX() + 8, eqY() + 20, fxW - 16, 84 };
}

juce::Rectangle<int> MixerView::eqKnobBounds (int band, int which) const
{
    const int gw = (fxW - 16) / 3, kw = gw / 3;
    return { fxArea().getX() + 8 + band * gw + which * kw, eqY() + 122, kw, 26 };
}

int MixerView::eqXOf (float hz) const
{
    const auto gr = eqGraphBounds();
    const float t = std::log (juce::jlimit (20.0f, 20000.0f, hz) / 20.0f) / std::log (1000.0f);
    return gr.getX() + 6 + juce::roundToInt (t * (float) (gr.getWidth() - 12));
}

int MixerView::eqYOf (float db) const
{
    const auto gr = eqGraphBounds();
    return gr.getCentreY() - juce::roundToInt (juce::jlimit (-lh::kEqMaxDb, lh::kEqMaxDb, db) / lh::kEqMaxDb * (float) (gr.getHeight() / 2 - 8));
}

float MixerView::eqFreqAt (int x) const
{
    const auto gr = eqGraphBounds();
    const float t = juce::jlimit (0.0f, 1.0f, (float) (x - gr.getX() - 6) / (float) juce::jmax (1, gr.getWidth() - 12));
    return 20.0f * std::pow (1000.0f, t);
}

float MixerView::eqGainAt (int y) const
{
    const auto gr = eqGraphBounds();
    const float db = (float) (gr.getCentreY() - y) / (float) juce::jmax (1, gr.getHeight() / 2 - 8) * lh::kEqMaxDb;
    return juce::jlimit (-lh::kEqMaxDb, lh::kEqMaxDb, std::abs (db) < 0.4f ? 0.0f : db);
}

juce::Point<int> MixerView::eqHandle (int band) const
{
    auto* in = session.findInsert (selected);
    const auto e = in != nullptr ? in->eq[(size_t) band] : lh::defaultEq()[(size_t) band];
    return { eqXOf (e.freq), eqYOf (e.gain) };
}

std::vector<int> MixerView::sendTargets() const
{
    std::vector<int> out;
    if (auto* in = session.findInsert (selected))
        for (int i : session.insertOrder())
            if (in->sends.count (i) > 0) out.push_back (i);
    return out;
}

juce::StringArray MixerView::tracksOf (int idx) const
{
    juce::StringArray out;
    for (auto& [id, t] : session.getTracks())
        if (t.hasContent() || id == proc.getTrackId())
            if ((session.findInsert (t.insert) != nullptr ? t.insert : 0) == idx) out.add (id);
    return out;
}

int MixerView::sectionY (int which) const
{
    const int y = eqY() + 166;
    if (which == 0 || selected == 0) return y;
    return y + 20 + ((int) sendTargets().size() + 1) * 22 + 10;
}

int MixerView::fxContentHeight() const
{
    return sectionY (1) + fxScroll + 20 + (tracksOf (selected).size() + 1) * 20 + 12;
}

juce::Colour MixerView::insertColour (int idx) const
{
    if (auto* in = session.findInsert (idx); in != nullptr && in->colour != 0) return juce::Colour (in->colour);
    return idx == 0 ? text : padColour (idx - 1);
}

int MixerView::createUpTo (int pos)
{
    int n = (int) session.insertOrder().size() - 1, last = -1;
    pos = juce::jmin (pos, lh::kMaxInserts - 1);
    proc.beginEdit();
    while (n < pos)
    {
        const int idx = proc.mixAddInsert();
        if (idx <= 0) break;
        last = idx;
        ++n;
    }
    proc.endEdit();
    if (last > 0) { updateScroll(); select (last); }
    return last;
}

//==============================================================================
MixerView::Hit MixerView::hitTest (juce::Point<int> p) const
{
    Hit h;
    // Colonne de l'insert choisi
    if (fxArea().contains (p))
    {
        h.idx = selected;
        if (p.y < headH + 6) { h.zone = Zone::fxHead; return h; }
        auto* in = session.findInsert (selected);
        if (in == nullptr) return h;
        if (inputBounds().contains (p)) { h.zone = Zone::input; return h; }
        const int n = shownSlots();
        for (int pos = 0; pos < n; ++pos)
            if (slotBounds (pos).contains (p))
            {
                h.pos = pos;
                h.zone = slotLedBounds (pos).contains (p) ? Zone::slotLed : slotWetBounds (pos).contains (p) ? Zone::slotWet : Zone::slotName;
                return h;
            }
        if (n < lh::kFxSlots && slotBounds (n).withHeight (18).contains (p)) { h.zone = Zone::moreSlots; return h; }
        // Égaliseur : la poignée la plus proche
        if (eqGraphBounds().contains (p))
        {
            float best = 1.0e9f;
            for (int band = 0; band < 3; ++band)
                if (const float d = eqHandle (band).toFloat().getDistanceFrom (p.toFloat()); d < best) { best = d; h.pos = band; }
            h.zone = Zone::eqBand;
            return h;
        }
        for (int band = 0; band < 3; ++band)
            for (int which = 0; which < 3; ++which)
                if (eqKnobBounds (band, which).contains (p)) { h.zone = Zone::eqKnob; h.pos = band * 3 + which; return h; }
        const auto x0 = fxArea().getX() + 8, w = fxW - 16;
        int y = sectionY (0) + 20;
        if (selected != 0)
        {
            for (int to : sendTargets())
            {
                juce::Rectangle<int> row (x0, y, w, 20);
                if (row.contains (p))
                {
                    h.pos = to;
                    h.zone = p.x > row.getRight() - 20 ? Zone::sendDel : p.x > row.getRight() - 48 ? Zone::sendSc : Zone::sendLevel;
                    return h;
                }
                y += 22;
            }
            if (juce::Rectangle<int> (x0, y, w, 20).contains (p)) { h.zone = Zone::sendAdd; return h; }
        }
        y = sectionY (1) + 20;
        for (auto& t : tracksOf (selected))
        {
            if (juce::Rectangle<int> (x0, y, w, 18).contains (p)) { h.zone = Zone::trackRow; h.track = t; return h; }
            y += 20;
        }
        if (juce::Rectangle<int> (x0, y, w, 20).contains (p)) h.zone = Zone::trackAdd;
        return h;
    }
    if (! stripsArea().contains (p) || p.x < scaleW) return h;
    // Tranches vides : les inserts pas encore créés
    if (p.x >= masterW + 4)
    {
        const int pos = (p.x - masterW - 4 + scrollX) / stripW + 1;
        const int n = (int) session.insertOrder().size() - 1;
        if (pos > n && pos <= totalStrips())
        {
            h.pos = pos;
            h.zone = selected != 0 && layoutOf (positionBounds (pos)).route.contains (p) ? Zone::addRoute : Zone::add;
            return h;
        }
    }
    for (int idx : session.insertOrder())
    {
        auto r = stripBounds (idx);
        if (! r.contains (p) || (idx != 0 && p.x < masterW + 4)) continue;
        h.idx = idx;
        const auto l = layoutOf (r);
        const bool routing = selected != 0 && idx != selected;
        const auto* src = session.findInsert (selected);
        const bool sent = routing && src != nullptr && src->sends.count (idx) > 0;
        if (l.num.contains (p) || l.name.contains (p)) h.zone = Zone::head;
        else if (idx != 0 && l.mute.contains (p)) h.zone = Zone::mute;
        else if (idx != 0 && l.solo.contains (p)) h.zone = Zone::solo;
        else if (l.pan.contains (p)) h.zone = Zone::pan;
        else if (l.sep.contains (p)) h.zone = Zone::sep;
        else if (l.phase.contains (p)) h.zone = Zone::phase;
        else if (l.swap.contains (p)) h.zone = Zone::swap;
        else if (routing && l.route.contains (p)) h.zone = Zone::route;
        else if (sent && l.send.contains (p)) h.zone = Zone::routeLevel;
        else if (l.meter.contains (p)) h.zone = Zone::meter;
        else if (l.fader.expanded (0, 6).contains (p)) h.zone = Zone::fader;
        else h.zone = Zone::head;          // reste de la tranche : la choisir
        return h;
    }
    return h;
}

//==============================================================================
void MixerView::paintKnob (juce::Graphics& g, juce::Rectangle<int> r, float norm, bool centred, juce::Colour c, bool hot)
{
    knobs::draw (g, r.toFloat().withSizeKeepingCentre (22.0f, 22.0f), norm, centred, c, hot);
}

void MixerView::paint (juce::Graphics& g)
{
    g.fillAll (recessCol);
    const auto sa = stripsArea();
    {
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (sa.withTrimmedLeft (masterW + 4));
        const auto order = session.insertOrder();
        const int total = totalStrips();
        for (int pos = 1; pos <= total; ++pos)
        {
            const auto r = positionBounds (pos);
            if (r.getRight() < masterW || r.getX() > sa.getRight() || ! g.clipRegionIntersects (r)) continue;
            paintStrip (g, pos < (int) order.size() ? order[(size_t) pos] : -1, r, pos);
        }
        // Insert glissé : où il va arriver
        if (dragging && drag.zone == Zone::head && dropPos >= 0)
        {
            g.setColour (warn);
            g.fillRect (masterW + 4 + dropPos * stripW - scrollX - 2, 0, 3, sa.getHeight());
        }
    }
    // Entre le Master et les inserts : une fente
    juce::ColourGradient gap (juce::Colours::black, (float) masterW, 0.0f, recessCol, (float) masterW + 4.0f, 0.0f, false);
    g.setGradientFill (gap);
    g.fillRect (masterW, 0, 4, sa.getHeight());
    if (g.clipRegionIntersects ({ 0, 0, scaleW, sa.getHeight() })) paintScale (g);
    if (g.clipRegionIntersects (stripBounds (0))) paintStrip (g, 0, stripBounds (0), 0);
    g.setColour (panel);
    g.fillRect (0, sa.getBottom(), masterW + 4, barH);
    if (g.clipRegionIntersects (fxArea())) paintFxColumn (g);
}

void MixerView::paintScale (juce::Graphics& g)
{
    const auto r = juce::Rectangle<int> (0, 0, scaleW, stripsArea().getHeight());
    juce::ColourGradient bgG (moduleCol.darker (0.2f), 0.0f, 0.0f, panel.darker (0.5f), 0.0f, (float) r.getBottom(), false);
    g.setGradientFill (bgG);
    g.fillRect (r);
    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.drawVerticalLine (r.getRight() - 1, 0.0f, (float) r.getBottom());
    g.setColour (dim);
    g.setFont (caps (9.5f));
    g.drawText ("dB", r.withHeight (18), juce::Justification::centred);
    g.setFont (font (9.0f));
    for (float db : { 5.0f, 0.0f, -5.0f, -10.0f, -15.0f, -20.0f, -30.0f, -40.0f, -60.0f })
    {
        const int y = faderY (0, posOfDb (db));
        g.setColour (db == 0.0f ? text : dim);
        g.drawText (db > 0.0f ? "+" + juce::String ((int) db) : juce::String ((int) db), juce::Rectangle<int> (0, y - 6, scaleW - 7, 12), juce::Justification::centredRight);
        g.setColour (db == 0.0f ? dim : faint);
        g.drawHorizontalLine (y, (float) scaleW - 5.0f, (float) scaleW - 1.0f);
    }
}

void MixerView::paintStrip (juce::Graphics& g, int idx, juce::Rectangle<int> r, int number)
{
    const auto* in = idx >= 0 ? session.findInsert (idx) : nullptr;
    if (idx >= 0 && in == nullptr) return;
    const bool empty = in == nullptr;
    const lh::Insert ghost = lh::Insert::makeDefault (number);     // tranche vide : réglages par défaut
    const auto& x = empty ? ghost : *in;
    const auto l = layoutOf (r);
    const auto col = empty ? faint : insertColour (idx);
    const bool sel = ! empty && idx == selected;
    const bool soloed = ! empty && session.getSoloInserts().count (idx) > 0;
    const bool over = empty ? ((hover.zone == Zone::add || hover.zone == Zone::addRoute) && hover.pos == number) : hover.idx == idx && ! fxArea().contains (getMouseXYRelative());
    auto hot = [&] (Zone z) { return ! empty && ((drag.zone == z && drag.idx == idx) || (hover.zone == z && hover.idx == idx)); };

    // Pendant la lecture, seuls les vu-mètres bougent : on ne redessine que ce qui touche la zone demandée
    auto touched = [&g] (juce::Rectangle<int> z) { return g.clipRegionIntersects (z.expanded (4)); };

    // Corps : métal sombre, biseauté
    {
        const auto body = r.toFloat();
        juce::ColourGradient bodyG (moduleCol.brighter (0.12f), body.getX(), body.getY(), panel.darker (0.4f), body.getX(), body.getBottom(), false);
        g.setGradientFill (bodyG);
        g.fillRect (body);
        if (sel) { g.setColour (text.withAlpha (0.08f)); g.fillRect (body); }
        else if (over) { g.setColour (text.withAlpha (0.035f)); g.fillRect (body); }
        g.setColour (juce::Colours::white.withAlpha (0.06f));
        g.drawVerticalLine (r.getX(), 0.0f, (float) r.getBottom());
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.drawVerticalLine (r.getRight() - 1, 0.0f, (float) r.getBottom());
    }

    // Numéro
    if (touched (l.num))
    {
        auto nb = l.num.reduced (4, 2);
        g.setColour (recessCol);
        g.fillRect (nb);
        g.setColour (col.withAlpha (empty ? 0.4f : 1.0f));
        g.fillRect (nb.removeFromTop (2));
        g.setColour (sel ? text : (empty ? faint : dim));
        g.setFont (caps (11.0f));
        g.drawText (number == 0 ? juce::String ("M") : juce::String (number), nb, juce::Justification::centred);
    }

    // Voyant : allumé = l'insert joue ; à côté, le solo
    if (idx != 0 && touched (l.mute.getUnion (l.solo)))
    {
        roundLed (g, l.mute.toFloat().getCentre(), 4.5f, ledGreen, ! x.muted && ! empty);
        const auto sb = l.solo.toFloat().withSizeKeepingCentre (juce::jmin (16.0f, (float) l.solo.getWidth()), 12.0f);
        smallKey (g, sb, soloed, warn, hot (Zone::solo));
        g.setColour (soloed ? ink : (empty ? faint : dim));
        g.setFont (caps (9.5f));
        g.drawText ("S", sb, juce::Justification::centred);
    }

    // Nom, écrit à la verticale
    if (touched (l.name))
    {
        const auto nr = l.name.toFloat();
        g.setColour (col.withAlpha (sel ? 0.5f : (empty ? 0.05f : 0.2f)));
        g.fillRect (nr);
        g.setColour (col.withAlpha (empty ? 0.25f : 0.75f));
        g.drawRect (nr, 1.0f);
        juce::Graphics::ScopedSaveState ss (g);
        g.addTransform (juce::AffineTransform::rotation (-juce::MathConstants<float>::halfPi, nr.getCentreX(), nr.getCentreY()));
        const auto tr = juce::Rectangle<float> (nr.getHeight() - 6.0f, nr.getWidth()).withCentre (nr.getCentre());
        // Première tranche vide : le bouton « + » pour ajouter un insert (les suivantes au survol)
        const bool addHere = empty && (number == (int) session.insertOrder().size() || over);
        g.setColour (sel ? ivory : (addHere ? (over ? text : dim) : (empty ? faint : text)));
        g.setFont (caps (12.0f));
        if (! addHere) g.drawFittedText (x.name, tr.toNearestInt(), juce::Justification::centred, 1, 0.7f);
    }
    if (empty && (number == (int) session.insertOrder().size() || over))
    {
        // Gros « + » rond au-dessus du nom
        const auto c = l.name.toFloat().getCentre();
        const auto disc = juce::Rectangle<float> (26.0f, 26.0f).withCentre (c);
        g.setColour (recessCol);
        g.fillEllipse (disc);
        g.setColour (over ? text : dim);
        g.drawEllipse (disc, 1.5f);
        g.fillRoundedRectangle (juce::Rectangle<float> (13.0f, 2.4f).withCentre (c), 1.0f);
        g.fillRoundedRectangle (juce::Rectangle<float> (2.4f, 13.0f).withCentre (c), 1.0f);
    }

    // Pan, séparation stéréo
    if (touched (l.pan)) knobs::draw (g, l.pan.toFloat().withSizeKeepingCentre (24.0f, 24.0f), (x.pan + 1.0f) * 0.5f, true, empty ? faint : text, hot (Zone::pan));
    if (touched (l.sep)) knobs::draw (g, l.sep.toFloat().withSizeKeepingCentre (24.0f, 24.0f), (x.sep + 1.0f) * 0.5f, true, empty ? faint : ivory, hot (Zone::sep));

    // Polarité (Ø) et gauche / droite (⇄)
    if (touched (l.phase.getUnion (l.swap)))
    {
        const auto pb = l.phase.toFloat(), sw = l.swap.toFloat();
        smallKey (g, pb, x.phase, warn, hot (Zone::phase));
        smallKey (g, sw, x.swapLR, warn, hot (Zone::swap));
        g.setColour (x.phase ? ink : (empty ? faint : dim));
        const auto pc = pb.getCentre();
        g.drawEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre (pc), 1.2f);
        g.drawLine (pc.x - 4.5f, pc.y + 4.5f, pc.x + 4.5f, pc.y - 4.5f, 1.2f);
        g.setColour (x.swapLR ? ink : (empty ? faint : dim));
        const auto sc = sw.getCentre();
        juce::Path ar;
        ar.addArrow ({ sc.x - 5.0f, sc.y - 2.0f, sc.x + 5.0f, sc.y - 2.0f }, 1.0f, 4.0f, 3.0f);
        ar.addArrow ({ sc.x + 5.0f, sc.y + 2.5f, sc.x - 5.0f, sc.y + 2.5f }, 1.0f, 4.0f, 3.0f);
        g.fillPath (ar);
    }

    // Fader : graduations, rainure, capuchon
    const auto f = l.fader;
    const int cx = f.getCentreX();
    auto yOf = [&] (float v) { return f.getBottom() - 7 - juce::roundToInt (v * (float) (f.getHeight() - 14)); };
    for (float db : { 5.0f, 0.0f, -5.0f, -10.0f, -20.0f, -30.0f, -40.0f, -60.0f })
    {
        const int y = yOf (posOfDb (db));
        const int w = db == 0.0f ? 6 : 3;
        g.setColour (db == 0.0f ? dim : faint);
        g.drawHorizontalLine (y, (float) f.getX(), (float) (f.getX() + w));
        g.drawHorizontalLine (y, (float) (f.getRight() - w), (float) f.getRight());
    }
    {
        const auto groove = juce::Rectangle<float> ((float) cx - 2.0f, (float) f.getY() + 4.0f, 4.0f, (float) f.getHeight() - 8.0f);
        g.setColour (juce::Colours::black.withAlpha (0.9f));
        g.fillRoundedRectangle (groove, 2.0f);
        g.setColour (juce::Colours::white.withAlpha (0.07f));
        g.drawVerticalLine ((int) groove.getRight(), groove.getY() + 2.0f, groove.getBottom() - 2.0f);
    }
    {
        const int fy = yOf (x.vol);
        const float cw = (float) juce::jmin (f.getWidth() - 2, idx == 0 ? 40 : 26), chh = 15.0f;
        const juce::Rectangle<float> cap ((float) cx - cw * 0.5f, (float) fy - chh * 0.5f, cw, chh);
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.fillRoundedRectangle (cap.translated (0.0f, 2.5f), 2.0f);
        juce::ColourGradient capG (juce::Colour (0xff5a6067), cap.getX(), cap.getY(), juce::Colour (0xff17191c), cap.getX(), cap.getBottom(), false);
        capG.addColour (0.46, juce::Colour (0xff2d3136));
        capG.addColour (0.54, juce::Colour (0xff40464d));
        g.setGradientFill (capG);
        g.fillRoundedRectangle (cap, 2.0f);
        g.setColour (juce::Colours::white.withAlpha (0.22f));
        g.drawHorizontalLine ((int) cap.getY() + 1, cap.getX() + 2.0f, cap.getRight() - 2.0f);
        g.setColour (empty ? faint : (hot (Zone::fader) || sel ? col.brighter (0.2f) : col));
        g.fillRect (cap.withSizeKeepingCentre (cap.getWidth() - 6.0f, 2.0f));
        g.setColour (juce::Colours::black.withAlpha (0.8f));
        g.drawRoundedRectangle (cap, 2.0f, 1.0f);
        if (hot (Zone::fader))
        {
            g.setColour (text);
            g.setFont (font (9.5f));
            g.drawText (dbText (x.vol), juce::Rectangle<int> (r.getX(), fy - 22, r.getWidth(), 12), juce::Justification::centred);
        }
    }

    // VU-mètre stéréo (crêtes, même échelle que le fader) + voyant de saturation
    {
        auto m = l.meter;
        const auto clipBox = m.removeFromTop (5);
        g.setColour (! empty && mixer.hasClipped (idx) ? ledRed : juce::Colours::black.withAlpha (0.6f));
        g.fillRect (clipBox);
        m.removeFromTop (2);
        g.setColour (juce::Colours::black);
        g.fillRect (m);
        g.setColour (juce::Colours::white.withAlpha (0.05f));
        g.drawRect (m.expanded (1), 1);
        const int y0db = yOf (0.8f), yTop = yOf (1.0f), yWarn = yOf (posOfDb (-6.0f));
        for (int c = 0; c < 2 && ! empty; ++c)
        {
            auto bar = m.reduced (1, 1);
            bar = c == 0 ? bar.removeFromLeft (bar.getWidth() / 2) : bar.withTrimmedLeft (bar.getWidth() / 2 + 1);
            const auto& mt = meters[(size_t) idx];
            const float p = posOfGain (mt.level[c]);
            if (p > 0.0f)
            {
                const int top = juce::jmax (bar.getY(), yOf (p));
                const float span = (float) juce::jmax (1, bar.getBottom() - yTop);
                juce::ColourGradient mg (ledRed, 0.0f, (float) yTop, text.darker (0.35f), 0.0f, (float) bar.getBottom(), false);
                mg.addColour (juce::jlimit (0.01, 0.98, (double) (y0db - yTop) / span), warn);
                mg.addColour (juce::jlimit (0.02, 0.99, (double) (yWarn - yTop) / span), text);
                g.setGradientFill (mg);
                g.fillRect (bar.withTop (top));
            }
            if (mt.hold[c] > 1.0e-4f)
            {
                g.setColour (mt.hold[c] > 1.0f ? ledRed : ivory);
                g.drawHorizontalLine (juce::jmax (bar.getY(), yOf (posOfGain (mt.hold[c]))), (float) bar.getX(), (float) bar.getRight());
            }
        }
        // Segments de LED
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        for (int y = m.getBottom() - 3; y > m.getY(); y -= 3) g.drawHorizontalLine (y, (float) m.getX(), (float) m.getRight());
    }

    // Routage : l'insert choisi envoie-t-il ici ? (flèche, et le niveau de l'envoi au-dessus)
    if (selected != 0 && idx != selected && touched (l.route.getUnion (l.send.withTrimmedTop (-16))))
    {
        auto* src = session.findInsert (selected);
        const auto it = src != nullptr && ! empty ? src->sends.find (idx) : std::map<int, lh::Send>::const_iterator();
        const bool on = src != nullptr && ! empty && it != src->sends.end();
        const bool loop = ! on && ! empty && session.wouldLoop (selected, idx);
        const auto ab = l.route.toFloat().withSizeKeepingCentre (16.0f, 12.0f);
        juce::Path arrow;
        arrow.addTriangle (ab.getX(), ab.getBottom(), ab.getRight(), ab.getBottom(), ab.getCentreX(), ab.getY());
        const bool arrowHot = empty ? (hover.zone == Zone::addRoute && hover.pos == number) : hot (Zone::route);
        if (on) { g.setColour (it->second.sidechain ? warn : text); g.fillPath (arrow); }
        else { g.setColour (loop ? lineSoft : (arrowHot ? text : faint)); g.strokePath (arrow, juce::PathStrokeType (1.4f)); }
        if (on)
        {
            knobs::draw (g, l.send.toFloat().withSizeKeepingCentre (22.0f, 22.0f), it->second.level, false,
                         it->second.sidechain ? warn : text, hot (Zone::routeLevel));
            if (hot (Zone::routeLevel))
            {
                g.setColour (text);
                g.setFont (font (9.0f));
                g.drawText (it->second.sidechain ? juce::String ("SC") : dbText (it->second.level), l.send.translated (0, -14).withHeight (12), juce::Justification::centred);
            }
        }
    }

    if (sel)
    {
        g.setColour (text);
        g.drawRect (r, 1);
    }
}

void MixerView::paintEq (juce::Graphics& g, const lh::Insert& in)
{
    const auto gr = eqGraphBounds();
    g.setColour (juce::Colours::black);
    g.fillRect (gr);
    g.setColour (juce::Colours::white.withAlpha (0.05f));
    g.drawRect (gr.expanded (1), 1);
    // Grille
    g.setFont (font (8.5f));
    for (float hz : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
    {
        const int x = eqXOf (hz);
        const bool major = hz == 100.0f || hz == 1000.0f || hz == 10000.0f;
        g.setColour (major ? lineSoft : lineSoft.withAlpha (0.5f));
        g.drawVerticalLine (x, (float) gr.getY() + 1.0f, (float) gr.getBottom() - 1.0f);
        if (major)
        {
            g.setColour (faint);
            g.drawText (hzText (hz), x + 2, gr.getBottom() - 11, 30, 10, juce::Justification::centredLeft);
        }
    }
    for (float db : { -12.0f, 0.0f, 12.0f })
    {
        g.setColour (db == 0.0f ? faint : lineSoft.withAlpha (0.6f));
        g.drawHorizontalLine (eqYOf (db), (float) gr.getX() + 1.0f, (float) gr.getRight() - 1.0f);
    }
    // Courbe
    juce::Path curve, fill;
    const int x0 = gr.getX() + 2, x1 = gr.getRight() - 2;
    for (int xx = x0; xx <= x1; xx += 2)
    {
        const float db = (float) eqResponseDb (in, eqFreqAt (xx));
        const float y = (float) eqYOf (db);
        if (xx == x0) { curve.startNewSubPath ((float) xx, y); fill.startNewSubPath ((float) xx, (float) eqYOf (0.0f)); }
        else curve.lineTo ((float) xx, y);
        fill.lineTo ((float) xx, y);
    }
    fill.lineTo ((float) x1, (float) eqYOf (0.0f));
    fill.closeSubPath();
    const bool active = in.eqActive();
    g.setColour (text.withAlpha (active ? 0.14f : 0.05f));
    g.fillPath (fill);
    g.setColour (active ? text : dim);
    g.strokePath (curve, juce::PathStrokeType (1.6f));
    // Poignées
    const char* names[] = { "1", "2", "3" };
    for (int band = 0; band < 3; ++band)
    {
        const auto hp = eqHandle (band).toFloat();
        const bool hotB = (drag.zone == Zone::eqBand && drag.pos == band) || (hover.zone == Zone::eqBand && hover.pos == band);
        const auto hr = juce::Rectangle<float> (12.0f, 12.0f).withCentre (hp);
        g.setColour (juce::Colours::black.withAlpha (0.7f));
        g.fillEllipse (hr.expanded (1.5f));
        g.setColour (hotB ? ivory : (std::abs (in.eq[(size_t) band].gain) > 0.01f ? text : dim));
        g.fillEllipse (hr);
        g.setColour (ink);
        g.setFont (caps (9.0f));
        g.drawText (names[band], hr, juce::Justification::centred);
    }
    // Potards : gain, fréquence, largeur de chaque bande
    const juce::String bn[] = { "1  GRAVE", u8 ("2  MÉDIUM"), "3  AIGU" };
    const int gw = (fxW - 16) / 3;
    for (int band = 0; band < 3; ++band)
    {
        const auto& e = in.eq[(size_t) band];
        g.setColour (dim);
        g.setFont (caps (9.5f));
        g.drawText (bn[band], fxArea().getX() + 8 + band * gw, eqY() + 107, gw, 12, juce::Justification::centred);
        for (int which = 0; which < 3; ++which)
        {
            const auto kb = eqKnobBounds (band, which);
            const bool hotK = (drag.zone == Zone::eqKnob && drag.pos == band * 3 + which) || (hover.zone == Zone::eqKnob && hover.pos == band * 3 + which);
            const float norm = which == 0 ? (e.gain + lh::kEqMaxDb) / (2.0f * lh::kEqMaxDb)
                             : which == 1 ? std::log (e.freq / 20.0f) / std::log (1000.0f)
                                          : std::log (e.q / 0.2f) / std::log (30.0f);
            knobs::draw (g, kb.toFloat().withSizeKeepingCentre (22.0f, 22.0f), norm, which == 0, which == 0 ? text : ivory, hotK);
            g.setColour (hotK ? text : faint);
            g.setFont (font (8.5f));
            const juce::String v = which == 0 ? (e.gain > 0.05f ? "+" : "") + juce::String (e.gain, std::abs (e.gain) < 10.0f ? 1 : 0)
                                 : which == 1 ? hzText (e.freq) : juce::String (e.q, 2);
            g.drawText (v, kb.withY (kb.getBottom()).withHeight (11).expanded (3, 0), juce::Justification::centred);
        }
    }
}

juce::String MixerView::inputText() const
{
    auto* ai = proc.findAudioInput();
    if (ai == nullptr || ai->routeInsert.load() != selected) return u8 ("(aucune)");
    const int m = ai->routeChans.load();
    juce::String t = m == 1 ? u8 ("Entrée 1") : m == 2 ? u8 ("Entrée 2") : u8 ("Entrées 1 + 2");
    if (! ai->isOpen()) t << u8 ("  (fermée)");
    return t;
}

void MixerView::paintFxColumn (juce::Graphics& g)
{
    const auto a = fxArea();
    juce::ColourGradient colG (moduleCol.brighter (0.06f), (float) a.getX(), 0.0f, panel.darker (0.3f), (float) a.getX(), (float) a.getBottom(), false);
    g.setGradientFill (colG);
    g.fillRect (a);
    g.setColour (juce::Colours::black.withAlpha (0.7f));
    g.drawVerticalLine (a.getX(), 0.0f, (float) getHeight());
    g.setColour (juce::Colours::white.withAlpha (0.05f));
    g.drawVerticalLine (a.getX() + 1, 0.0f, (float) getHeight());
    auto* in = session.findInsert (selected);
    if (in == nullptr) return;

    {
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (a.withTrimmedTop (headH + 6));
        const int x0 = a.getX() + 8, w = fxW - 16;

        // Entrée audio
        {
            const auto ib = inputBounds();
            g.setColour (dim);
            g.setFont (caps (10.5f));
            g.drawText (u8 ("ENTRÉE"), x0, ib.getY(), 60, ib.getHeight(), juce::Justification::centredLeft);
            g.setColour (juce::Colours::black);
            g.fillRect (ib);
            g.setColour (hover.zone == Zone::input ? dim : lineSoft);
            g.drawRect (ib, 1);
            const auto t = inputText();
            g.setColour (t.startsWith ("(") ? faint : text);
            g.setFont (font (11.5f));
            g.drawFittedText (t, ib.reduced (6, 0).withTrimmedRight (12), juce::Justification::centredLeft, 1, 0.8f);
            juce::Path tri;
            const auto tc = juce::Point<float> ((float) ib.getRight() - 9.0f, (float) ib.getCentreY());
            tri.addTriangle (tc.x - 4.0f, tc.y - 2.0f, tc.x + 4.0f, tc.y - 2.0f, tc.x, tc.y + 3.0f);
            g.setColour (dim);
            g.fillPath (tri);
        }

        // Emplacements d'effets
        const int n = shownSlots();
        for (int pos = 0; pos < n; ++pos)
        {
            const int slot = in->chain[(size_t) pos];
            const auto& fx = in->fx[(size_t) slot];
            auto r = slotBounds (pos);
            const auto st = mixer.status (selected, slot);
            const bool hov = hover.zone == Zone::slotName && hover.pos == pos;
            juce::ColourGradient sg (fx.used ? panel2.brighter (0.08f) : panel.darker (0.2f), (float) r.getX(), (float) r.getY(),
                                     fx.used ? panel2.darker (0.3f) : panel.darker (0.45f), (float) r.getX(), (float) r.getBottom(), false);
            g.setGradientFill (sg);
            g.fillRect (r);
            g.setColour (hov ? dim : juce::Colours::black.withAlpha (0.6f));
            g.drawRect (r, 1);
            roundLed (g, slotLedBounds (pos).getCentre().toFloat(), 4.0f, st == lh::MixerEngine::FxStatus::missing ? warn : ledGreen, fx.used && fx.on);
            auto nameArea = r.withTrimmedLeft (22).withTrimmedRight (28);
            g.setFont (font (12.0f));
            if (! fx.used)
            {
                g.setColour (faint);
                g.drawText ("Emplacement " + juce::String (pos + 1), nameArea, juce::Justification::centredLeft);
            }
            else
            {
                juce::String name = fx.pluginName();
                if (st == lh::MixerEngine::FxStatus::missing) name << u8 ("  (absent)");
                else if (st == lh::MixerEngine::FxStatus::loading) name << u8 ("  …");
                g.setColour (st == lh::MixerEngine::FxStatus::missing ? warn : (fx.on ? text : dim));
                g.drawFittedText (name, nameArea, juce::Justification::centredLeft, 1, 0.75f);
            }
            paintKnob (g, slotWetBounds (pos), fx.used ? fx.mix : 1.0f, false, fx.used && fx.on ? text : faint,
                       (drag.zone == Zone::slotWet && drag.pos == pos) || (hover.zone == Zone::slotWet && hover.pos == pos));
        }
        if (dragging && drag.zone == Zone::slotName && dropPos >= 0)
        {
            const auto rr = slotBounds (dropPos);
            g.setColour (warn);
            g.drawRect (rr, 2);
        }
        if (n < lh::kFxSlots)
        {
            g.setColour (hover.zone == Zone::moreSlots ? text : dim);
            g.setFont (font (11.0f));
            g.drawText ("+ " + juce::String (lh::kFxSlots - n) + " emplacements", slotBounds (n).withHeight (18), juce::Justification::centredLeft);
        }

        auto sectionTitle = [&] (int y, const juce::String& t)
        {
            g.setColour (dim);
            g.setFont (caps (11.5f));
            g.drawText (t, x0, y, w, 16, juce::Justification::centredLeft);
            g.setColour (lineSoft);
            g.drawHorizontalLine (y + 17, (float) x0, (float) (x0 + w));
        };

        // Égaliseur
        sectionTitle (eqY(), in->eqActive() ? u8 ("ÉGALISEUR  ·  ACTIF") : u8 ("ÉGALISEUR"));
        paintEq (g, *in);

        // Envois
        int y = sectionY (0);
        if (selected != 0)
        {
            sectionTitle (y, u8 ("ENVOIS (ROUTAGE)"));
            y += 20;
            for (int to : sendTargets())
            {
                const auto& s = in->sends.at (to);
                juce::Rectangle<int> row (x0, y, w, 20);
                g.setColour (s.sidechain ? warn : text);
                g.setFont (font (11.5f));
                const auto* dst = session.findInsert (to);
                g.drawFittedText (u8 ("→ ") + (to == 0 ? juce::String ("M") : juce::String (session.insertNumber (to))) + "  " + (dst != nullptr ? dst->name : juce::String (to)),
                                  row.withWidth (110), juce::Justification::centredLeft, 1, 0.7f);
                auto bar = juce::Rectangle<int> (row.getX() + 112, row.getY() + 6, row.getWidth() - 112 - 52, 8);
                g.setColour (juce::Colours::black);
                g.fillRect (bar);
                g.setColour (s.sidechain ? warn : text);
                g.fillRect (bar.withWidth (juce::roundToInt (s.level * (float) bar.getWidth())));
                auto sc = juce::Rectangle<int> (row.getRight() - 46, row.getY() + 2, 24, 16);
                smallKey (g, sc.toFloat(), s.sidechain, warn, hover.zone == Zone::sendSc && hover.pos == to);
                g.setColour (s.sidechain ? ink : dim);
                g.setFont (caps (9.5f));
                g.drawText ("SC", sc, juce::Justification::centred);
                g.setColour (hover.zone == Zone::sendDel && hover.pos == to ? warn : dim);
                g.setFont (font (13.0f));
                g.drawText (u8 ("×"), juce::Rectangle<int> (row.getRight() - 18, row.getY(), 18, 20), juce::Justification::centred);
                y += 22;
            }
            g.setColour (hover.zone == Zone::sendAdd ? text : dim);
            g.setFont (font (11.5f));
            g.drawText (u8 ("+ Envoyer vers…"), x0, y, w, 20, juce::Justification::centredLeft);
        }

        // Pistes qui arrivent ici
        y = sectionY (1);
        sectionTitle (y, u8 ("PISTES DU CHANNEL RACK"));
        y += 20;
        for (auto& t : tracksOf (selected))
        {
            g.setColour (t == proc.getTrackId() ? text : dim);
            g.setFont (font (11.5f));
            g.drawText (juce::String::fromUTF8 ("♪ ") + t, x0, y, w, 18, juce::Justification::centredLeft);
            y += 20;
        }
        g.setColour (hover.zone == Zone::trackAdd ? text : dim);
        g.setFont (font (11.5f));
        g.drawText (u8 ("+ Envoyer une piste ici…"), x0, y, w, 20, juce::Justification::centredLeft);
    }

    // En-tête : insert choisi
    auto head = juce::Rectangle<int> (a.getX(), 0, a.getWidth(), headH + 6);
    juce::ColourGradient hg (panel2.brighter (0.1f), 0.0f, 0.0f, panel2.darker (0.3f), 0.0f, (float) head.getBottom(), false);
    g.setGradientFill (hg);
    g.fillRect (head);
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.drawHorizontalLine (head.getBottom() - 1, (float) head.getX(), (float) head.getRight());
    g.setColour (insertColour (selected));
    g.fillRect (head.removeFromLeft (5));
    g.setColour (text);
    g.setFont (caps (13.0f));
    g.drawFittedText ((selected == 0 ? juce::String ("MASTER") : juce::String (session.insertNumber (selected)) + "  " + in->name.toUpperCase())
                          + u8 ("  ·  EFFETS ") + juce::String (in->usedFx()),
                      head.reduced (8, 0), juce::Justification::centredLeft, 1, 0.7f);
}

//==============================================================================
void MixerView::timerCallback()
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    const bool showing = isShowing();
    for (auto& [idx, in] : session.getInserts())
    {
        auto& m = meters[(size_t) idx];
        bool changed = false;
        auto shownAt = [] (float gain) { return gain > 0.0f ? juce::roundToInt (posOfGain (gain) * 400.0f) : -1; };
        for (int c = 0; c < 2; ++c)
        {
            const float p = mixer.takePeak (idx, c);
            const float next = juce::jmax (p, m.level[c] * 0.8f);
            if (shownAt (next) != shownAt (m.level[c])) changed = true;          // même pixel : rien à redessiner
            m.level[c] = next < 1.0e-5f ? 0.0f : next;
            if (p >= m.hold[c]) { m.hold[c] = p; m.holdAt[c] = now; }
            else if (now - m.holdAt[c] > 1500.0 && m.hold[c] > 0.0f) { m.hold[c] = m.hold[c] * 0.85f < 1.0e-4f ? 0.0f : m.hold[c] * 0.85f; changed = true; }
        }
        if (! changed || ! showing) continue;
        // Seulement la partie visible : une tranche défilée hors de l'écran passerait sous la colonne d'effets
        const auto seen = idx == 0 ? stripsArea() : stripsArea().withTrimmedLeft (masterW + 4);
        if (const auto z = meterBounds (idx).expanded (2, 8).getIntersection (seen); ! z.isEmpty()) repaint (z);
    }
}

//==============================================================================
void MixerView::edit (int idx, const std::function<void (lh::Insert&)>& fn)
{
    auto* in = session.findInsert (idx);
    if (in == nullptr) return;
    auto next = *in;
    fn (next);
    proc.mixSetInsert (idx, next);
}

void MixerView::setEq (int idx, int band, int which, float value)
{
    if (! juce::isPositiveAndBelow (band, 3)) return;
    edit (idx, [band, which, value] (lh::Insert& x)
    {
        auto& b = x.eq[(size_t) band];
        if (which == 0) b.gain = juce::jlimit (-lh::kEqMaxDb, lh::kEqMaxDb, std::abs (value) < 0.05f ? 0.0f : value);
        else if (which == 1) b.freq = juce::jlimit (20.0f, 20000.0f, value);
        else b.q = juce::jlimit (0.2f, 6.0f, value);
    });
}

void MixerView::setInput (int idx, int mode)
{
    auto& ai = proc.getAudioInput();
    if (mode < 0)
    {
        if (ai.routeInsert.load() == idx) ai.routeInsert = -1;
    }
    else
    {
        if (! ai.isOpen() && onOpenAudioInput) onOpenAudioInput();
        ai.routeChans = juce::jlimit (0, 2, mode);
        ai.routeInsert = idx;
    }
    ui->setQuiet ("audioIn.insert", ai.routeInsert.load());
    ui->setQuiet ("audioIn.chans", ai.routeChans.load());
    repaint();
}

void MixerView::showInputMenu()
{
    auto* ai = proc.findAudioInput();
    const bool here = ai != nullptr && ai->routeInsert.load() == selected;
    const int mode = here ? ai->routeChans.load() : -1;
    juce::PopupMenu m;
    m.addItem (1, u8 ("(aucune)"), true, ! here);
    m.addSeparator();
    m.addItem (2, u8 ("Entrées 1 + 2 (stéréo)"), true, mode == 0);
    m.addItem (3, u8 ("Entrée 1 (mono)"), true, mode == 1);
    m.addItem (4, u8 ("Entrée 2 (mono)"), true, mode == 2);
    m.addSeparator();
    m.addItem (5, u8 ("Carte son, gain, enregistrement…"));
    const int idx = selected;
    juce::Component::SafePointer<MixerView> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (inputBounds().translated (getScreenX(), getScreenY())), [safe, idx] (int r)
    {
        if (safe == nullptr || r == 0) return;
        if (r == 5) { if (safe->onAudioSettings) safe->onAudioSettings(); return; }
        safe->setInput (idx, r - 2);
    });
}

void MixerView::mouseMove (const juce::MouseEvent& e)
{
    const auto h = hitTest (e.getPosition());
    if (h.zone != hover.zone || h.idx != hover.idx || h.pos != hover.pos)
    {
        hover = h;
        repaint();
    }
}

void MixerView::mouseExit (const juce::MouseEvent&)
{
    hover = {};
    repaint();
}

void MixerView::mouseDown (const juce::MouseEvent& e)
{
    drag = hitTest (e.getPosition());
    downPos = e.getPosition();
    dragging = false;
    dropPos = -1;
    editOpen = false;
    auto* in = session.findInsert (drag.idx);
    const bool right = e.mods.isPopupMenu();
    auto beginDrag = [&] (float v) { dragStart = v; proc.beginEdit(); editOpen = true; };

    switch (drag.zone)
    {
        case Zone::head:
            select (drag.idx);
            if (right) { showInsertMenu (drag.idx); drag = {}; }
            break;
        case Zone::pan:     select (drag.idx); if (in != nullptr) beginDrag (in->pan); break;
        case Zone::sep:     select (drag.idx); if (in != nullptr) beginDrag (in->sep); break;
        case Zone::phase:   edit (drag.idx, [] (lh::Insert& x) { x.phase = ! x.phase; }); break;
        case Zone::swap:    edit (drag.idx, [] (lh::Insert& x) { x.swapLR = ! x.swapLR; }); break;
        case Zone::input:   showInputMenu(); break;
        case Zone::eqBand:
            if (auto* x = session.findInsert (selected))
            {
                beginDrag (x->eq[(size_t) drag.pos].gain);
                // La poignée saute sous la souris si on clique à côté
                if (eqHandle (drag.pos).toFloat().getDistanceFrom (e.position) > 8.0f)
                {
                    setEq (selected, drag.pos, 1, eqFreqAt (e.x));
                    setEq (selected, drag.pos, 0, eqGainAt (e.y));
                }
            }
            break;
        case Zone::eqKnob:
            if (auto* x = session.findInsert (selected))
            {
                const auto& b = x->eq[(size_t) (drag.pos / 3)];
                const int which = drag.pos % 3;
                beginDrag (which == 0 ? b.gain : which == 1 ? b.freq : b.q);
            }
            break;
        case Zone::addRoute:
        {
            const int from = selected;
            const int idx = createUpTo (drag.pos);
            if (idx > 0)
            {
                select (from);
                if (! session.wouldLoop (from, idx)) proc.mixSetSend (from, idx, true, 0.8f, false);
            }
            break;
        }
        case Zone::fader:   select (drag.idx); if (in != nullptr) beginDrag (in->vol); break;
        case Zone::mute:    edit (drag.idx, [] (lh::Insert& x) { x.muted = ! x.muted; }); break;
        case Zone::solo:    session.toggleInsertSolo (drag.idx, ! e.mods.isCommandDown()); repaint(); break;
        case Zone::meter:   mixer.resetClip (drag.idx); meters[(size_t) drag.idx] = {}; repaint(); break;
        case Zone::route:
        {
            auto* src = session.findInsert (selected);
            if (src == nullptr) break;
            if (right) { showSendMenu (drag.idx); break; }
            if (src->sends.count (drag.idx) > 0) proc.mixSetSend (selected, drag.idx, false, 0.8f, false);
            else proc.mixSetSend (selected, drag.idx, true, 0.8f, false);
            break;
        }
        case Zone::routeLevel:
            if (auto* src = session.findInsert (selected); src != nullptr && src->sends.count (drag.idx) > 0)
            {
                if (right) showSendMenu (drag.idx);
                else beginDrag (src->sends.at (drag.idx).level);
            }
            break;
        case Zone::add:
            createUpTo (drag.pos);
            drag = {};
            break;
        case Zone::slotLed:
            if (auto* x = session.findInsert (selected))
            {
                const int slot = x->chain[(size_t) drag.pos];
                if (x->fx[(size_t) slot].used) proc.mixFxOpt (selected, slot, ! x->fx[(size_t) slot].on, x->fx[(size_t) slot].mix);
            }
            break;
        case Zone::slotName:
            if (right) { showSlotMenu (drag.pos); drag = {}; }
            break;
        case Zone::slotWet:
            if (auto* x = session.findInsert (selected))
            {
                const int slot = x->chain[(size_t) drag.pos];
                if (x->fx[(size_t) slot].used) beginDrag (x->fx[(size_t) slot].mix);
                else drag.zone = Zone::slotName;
            }
            break;
        case Zone::moreSlots: showAll = true; repaint(); break;
        case Zone::sendLevel:
            if (auto* x = session.findInsert (selected); x != nullptr && x->sends.count (drag.pos) > 0)
            {
                if (right) showSendMenu (drag.pos);
                else beginDrag (x->sends.at (drag.pos).level);
            }
            break;
        case Zone::sendSc:
            if (auto* x = session.findInsert (selected); x != nullptr && x->sends.count (drag.pos) > 0)
                proc.mixSetSend (selected, drag.pos, true, x->sends.at (drag.pos).level, ! x->sends.at (drag.pos).sidechain);
            break;
        case Zone::sendDel:  proc.mixSetSend (selected, drag.pos, false, 0.8f, false); break;
        case Zone::sendAdd:  showAddSendMenu(); break;
        case Zone::trackRow:
        {
            juce::PopupMenu m;
            m.addItem (1, "Ouvrir la piste");
            if (selected != 0) m.addItem (2, u8 ("Renvoyer au Master"));
            const auto track = drag.track;
            juce::Component::SafePointer<MixerView> safe (this);
            m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [safe, track] (int r)
            {
                if (safe == nullptr) return;
                if (r == 1) safe->proc.openTrack (track);
                if (r == 2) safe->proc.setInsertOf (track, 0);
            });
            break;
        }
        case Zone::trackAdd: showAddTrackMenu(); break;
        case Zone::fxHead: case Zone::none: break;
    }
}

void MixerView::mouseDrag (const juce::MouseEvent& e)
{
    const int dx = e.getDistanceFromDragStartX(), dy = e.getDistanceFromDragStartY();
    const float fine = e.mods.isShiftDown() ? 0.2f : 1.0f;
    switch (drag.zone)
    {
        case Zone::head:
            if (drag.idx > 0 && (dragging || std::abs (dx) > 6))
            {
                dragging = true;
                const int n = (int) session.insertOrder().size() - 1;
                dropPos = juce::jlimit (0, n, juce::roundToInt ((float) (e.x - masterW - 4 + scrollX) / (float) stripW));
                repaint();
            }
            break;
        case Zone::pan:
        {
            const float v = juce::jlimit (-1.0f, 1.0f, dragStart - (float) dy * 0.01f * fine);
            edit (drag.idx, [v] (lh::Insert& x) { x.pan = std::abs (v) < 0.02f ? 0.0f : v; });
            break;
        }
        case Zone::sep:
        {
            const float v = juce::jlimit (-1.0f, 1.0f, dragStart - (float) dy * 0.01f * fine);
            edit (drag.idx, [v] (lh::Insert& x) { x.sep = std::abs (v) < 0.02f ? 0.0f : v; });
            break;
        }
        case Zone::eqBand:
            setEq (selected, drag.pos, 1, eqFreqAt (e.x));
            setEq (selected, drag.pos, 0, eqGainAt (e.y));
            break;
        case Zone::eqKnob:
        {
            const int band = drag.pos / 3, which = drag.pos % 3;
            const float v = which == 0 ? dragStart - (float) dy * 0.15f * fine
                          : which == 1 ? dragStart * std::pow (2.0f, -(float) dy / 40.0f * fine)
                                       : dragStart * std::pow (2.0f, -(float) dy / 60.0f * fine);
            setEq (selected, band, which, v);
            break;
        }
        case Zone::fader:
        {
            const float range = (float) juce::jmax (40, faderBounds (drag.idx).getHeight() - 12);
            float v = juce::jlimit (0.0f, 1.0f, dragStart - (float) dy / range * fine);
            if (std::abs (v - 0.8f) < 0.006f) v = 0.8f;      // cran à 0 dB
            edit (drag.idx, [v] (lh::Insert& x) { x.vol = v; });
            break;
        }
        case Zone::routeLevel:
        {
            auto* src = session.findInsert (selected);
            if (src == nullptr || src->sends.count (drag.idx) == 0) break;
            const float v = juce::jlimit (0.0f, 1.0f, dragStart - (float) dy * 0.006f * fine);
            proc.mixSetSend (selected, drag.idx, true, v, src->sends.at (drag.idx).sidechain);
            break;
        }
        case Zone::sendLevel:
        {
            auto* src = session.findInsert (selected);
            if (src == nullptr || src->sends.count (drag.pos) == 0) break;
            const float v = juce::jlimit (0.0f, 1.0f, dragStart + (float) dx * 0.006f * fine);
            proc.mixSetSend (selected, drag.pos, true, v, src->sends.at (drag.pos).sidechain);
            break;
        }
        case Zone::slotWet:
            if (auto* x = session.findInsert (selected))
            {
                const int slot = x->chain[(size_t) drag.pos];
                proc.mixFxOpt (selected, slot, x->fx[(size_t) slot].on, juce::jlimit (0.0f, 1.0f, dragStart - (float) dy * 0.008f * fine));
            }
            break;
        case Zone::slotName:
            if (auto* x = session.findInsert (selected); x != nullptr && x->fx[(size_t) x->chain[(size_t) drag.pos]].used && (dragging || std::abs (dy) > 5))
            {
                dragging = true;
                const int n = shownSlots();
                dropPos = juce::jlimit (0, n - 1, (e.y - slotBounds (0).getY()) / slotH);
                repaint();
            }
            break;
        default: break;
    }
}

void MixerView::mouseUp (const juce::MouseEvent& e)
{
    if (editOpen) proc.endEdit();
    editOpen = false;
    if (drag.zone == Zone::head && dragging && dropPos >= 0)
    {
        const auto order = session.insertOrder();
        const int cur = (int) (std::find (order.begin(), order.end(), drag.idx) - order.begin()) - 1;
        const int target = dropPos > cur ? dropPos - 1 : dropPos;
        if (target != cur) proc.mixMoveInsert (drag.idx, target);
    }
    else if (drag.zone == Zone::slotName)
    {
        if (dragging && dropPos >= 0 && dropPos != drag.pos) proc.mixMoveFx (selected, drag.pos, dropPos);
        else if (! dragging && e.mouseWasClicked())
        {
            auto* x = session.findInsert (selected);
            const int slot = x != nullptr ? x->chain[(size_t) drag.pos] : -1;
            if (x != nullptr && x->fx[(size_t) slot].used && mixer.status (selected, slot) == lh::MixerEngine::FxStatus::local)
                mixer.openFx (selected, slot);                        // clic : la fenêtre de l'effet
            else if (x != nullptr && ! x->fx[(size_t) slot].used)
                showFxChoice (selected, slot, slotBounds (drag.pos).translated (getScreenX(), getScreenY()));
            else
                showSlotMenu (drag.pos);
        }
    }
    drag = {};
    dragging = false;
    dropPos = -1;
    repaint();
}

void MixerView::mouseDoubleClick (const juce::MouseEvent& e)
{
    const auto h = hitTest (e.getPosition());
    switch (h.zone)
    {
        case Zone::head:  if (h.idx > 0) renameInsert (h.idx); break;
        case Zone::fader: edit (h.idx, [] (lh::Insert& x) { x.vol = 0.8f; }); break;
        case Zone::pan:   edit (h.idx, [] (lh::Insert& x) { x.pan = 0.0f; }); break;
        case Zone::sep:   edit (h.idx, [] (lh::Insert& x) { x.sep = 0.0f; }); break;
        case Zone::eqBand: setEq (selected, h.pos, 0, 0.0f); break;
        case Zone::eqKnob: setEq (selected, h.pos / 3, h.pos % 3, eqDefault (h.pos / 3, h.pos % 3)); break;
        case Zone::slotWet:
            if (auto* x = session.findInsert (selected))
            {
                const int slot = x->chain[(size_t) h.pos];
                if (x->fx[(size_t) slot].used) proc.mixFxOpt (selected, slot, x->fx[(size_t) slot].on, 1.0f);
            }
            break;
        case Zone::routeLevel:
            if (auto* src = session.findInsert (selected); src != nullptr && src->sends.count (h.idx) > 0)
                proc.mixSetSend (selected, h.idx, true, 0.8f, src->sends.at (h.idx).sidechain);
            break;
        default: break;
    }
}

void MixerView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const auto h = hitTest (e.getPosition());
    const float d = (w.deltaY != 0.0f ? w.deltaY : w.deltaX) * (w.isReversed ? -1.0f : 1.0f);
    if (h.zone == Zone::fader)
    {
        edit (h.idx, [d] (lh::Insert& x) { x.vol = juce::jlimit (0.0f, 1.0f, x.vol + d * 0.05f); });
        return;
    }
    if (h.zone == Zone::pan)
    {
        edit (h.idx, [d] (lh::Insert& x) { x.pan = juce::jlimit (-1.0f, 1.0f, x.pan + d * 0.1f); });
        return;
    }
    if (h.zone == Zone::sep)
    {
        edit (h.idx, [d] (lh::Insert& x) { x.sep = juce::jlimit (-1.0f, 1.0f, x.sep + d * 0.1f); });
        return;
    }
    if ((h.zone == Zone::eqBand || h.zone == Zone::eqKnob) && session.findInsert (selected) != nullptr)
    {
        const int band = h.zone == Zone::eqBand ? h.pos : h.pos / 3, which = h.zone == Zone::eqBand ? 2 : h.pos % 3;
        const auto& b = session.findInsert (selected)->eq[(size_t) band];
        const float v = which == 0 ? b.gain + d * 2.0f : which == 1 ? b.freq * std::pow (2.0f, d) : b.q * std::pow (2.0f, d);
        setEq (selected, band, which, v);
        return;
    }
    if (fxArea().contains (e.getPosition()))
    {
        fxScroll = juce::jlimit (0, juce::jmax (0, fxContentHeight() - getHeight()), fxScroll - juce::roundToInt (w.deltaY * 120.0f));
        repaint();
        return;
    }
    scrollX -= juce::roundToInt ((w.deltaX != 0.0f ? w.deltaX : w.deltaY) * 160.0f);
    updateScroll();
    repaint();
}

juce::String MixerView::getTooltip()
{
    const auto h = hitTest (getMouseXYRelative());
    auto* in = session.findInsert (h.idx);
    switch (h.zone)
    {
        case Zone::head:  return h.idx == 0 ? u8 ("Master : tout finit ici. Clic droit : options")
                                            : u8 ("Clic : choisir. Double-clic : renommer. Glisser : déplacer. Clic droit : couleur, routage, supprimer");
        case Zone::pan:   return in != nullptr ? "Pan : " + panText (in->pan) + u8 (" (double-clic : centre)") : juce::String();
        case Zone::sep:   return in != nullptr ? u8 ("Séparation stéréo : ") + sepText (in->sep) + u8 (". À gauche : vers le mono ; à droite : plus large (double-clic : telle quelle)") : juce::String();
        case Zone::phase: return u8 ("Inverser la polarité (la phase) de l'insert");
        case Zone::swap:  return u8 ("Inverser la gauche et la droite");
        case Zone::input: return u8 ("Entrée audio (micro, guitare, entrées analogiques) qui arrive dans cet insert, avec ses effets. Seulement chez toi");
        case Zone::eqBand: return u8 ("Égaliseur : glisser la poignée (fréquence, gain). Molette : largeur. Double-clic : gain à 0");
        case Zone::eqKnob: return juce::StringArray { "Gain (dB)", u8 ("Fréquence"), "Largeur (Q)" }[h.pos % 3] + u8 (" de la bande ") + juce::String (h.pos / 3 + 1) + u8 (" (double-clic : valeur de départ)");
        case Zone::addRoute: return u8 ("Créer cet insert et y envoyer l'insert choisi");
        case Zone::fader: return in != nullptr ? "Volume : " + dbText (in->vol) + u8 (" (double-clic : 0 dB, Maj : précis)") : juce::String();
        case Zone::mute:  return u8 ("Allumé = l'insert joue. Clic : le couper (pour toute la room)");
        case Zone::solo:  return u8 ("Solo (seulement chez toi). Cmd/Ctrl+clic : en ajouter un autre");
        case Zone::meter: return u8 ("Crêtes gauche / droite. Le voyant rouge = saturation ; clic pour l'effacer");
        case Zone::route:
        {
            auto* src = session.findInsert (selected);
            if (src == nullptr || in == nullptr) return {};
            if (src->sends.count (h.idx) > 0) return u8 ("« ") + src->name + u8 (" » est envoyé vers « ") + in->name + u8 (" ». Clic : couper l'envoi. Clic droit : sidechain");
            if (session.wouldLoop (selected, h.idx)) return u8 ("Impossible : cet envoi ferait une boucle");
            return u8 ("Clic : envoyer « ") + src->name + u8 (" » vers « ") + in->name + u8 (" ». Clic droit : en sidechain");
        }
        case Zone::routeLevel: return u8 ("Niveau de l'envoi (glisser ; double-clic : 0 dB)");
        case Zone::add:        return u8 ("Ajouter un insert (clic)");
        case Zone::slotLed:    return u8 ("Allumé = l'effet agit. Clic : le contourner");
        case Zone::slotWet:    return u8 ("Mélange wet / dry (glisser ; double-clic : 100 %)");
        case Zone::slotName:
            if (auto* x = session.findInsert (selected))
            {
                const int slot = x->chain[(size_t) h.pos];
                if (! x->fx[(size_t) slot].used) return u8 ("Clic : choisir un effet (ou glisse-en un depuis le Browser)");
                if (mixer.status (selected, slot) == lh::MixerEngine::FxStatus::missing)
                    return u8 ("Tu n'as pas cet effet : il est contourné chez toi. Clic droit : remplacer");
                return u8 ("Clic : ouvrir l'effet. Glisser : changer l'ordre. Clic droit : remplacer, presets, retirer");
            }
            return {};
        case Zone::sendSc:  return u8 ("Envoyer dans l'entrée sidechain des effets (compresseur LH…)");
        case Zone::sendDel: return u8 ("Couper cet envoi");
        default: return {};
    }
}

//==============================================================================
void MixerView::renameInsert (int idx)
{
    auto* in = session.findInsert (idx);
    if (in == nullptr) return;
    auto* aw = new juce::AlertWindow ("Renommer l'insert", {}, juce::MessageBoxIconType::NoIcon, this);
    aw->addTextEditor ("name", in->name);
    aw->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    aw->addButton ("Annuler", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<MixerView> safe (this);
    aw->enterModalState (true, juce::ModalCallbackFunction::create ([safe, aw, idx] (int r)
    {
        const auto name = aw->getTextEditorContents ("name").trim().substring (0, 40);
        if (safe != nullptr && r == 1 && name.isNotEmpty())
            safe->edit (idx, [name] (lh::Insert& x) { x.name = name; });
    }), true);
}

void MixerView::showInsertMenu (int idx)
{
    auto* in = session.findInsert (idx);
    if (in == nullptr) return;
    juce::PopupMenu m, colours;
    if (idx != 0) m.addItem (1, "Renommer");
    m.addItem (98, u8 ("Couleur…"));
    if (idx != 0)
    {
        m.addItem (2, u8 ("Déplacer à gauche"));
        m.addItem (3, u8 ("Déplacer à droite"));
        m.addSeparator();
        m.addItem (4, u8 ("Envoyer seulement au Master"), true, in->sends.size() == 1 && in->sends.count (0) > 0);
        m.addItem (5, u8 ("Ne rien envoyer au Master"), in->sends.count (0) > 0);
    }
    m.addSeparator();
    m.addItem (6, u8 ("Ajouter un insert"));
    if (idx != 0) m.addItem (7, "Supprimer l'insert");
    juce::Component::SafePointer<MixerView> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [safe, idx] (int r)
    {
        if (safe == nullptr || r == 0) return;
        auto& self = *safe;
        auto order = self.session.insertOrder();
        const int cur = (int) (std::find (order.begin(), order.end(), idx) - order.begin()) - 1;
        if (r == 1) self.renameInsert (idx);
        if (r == 98)
        {
            const auto at = juce::Rectangle<int> (10, 10).withCentre (juce::Desktop::getMousePosition());
            ColourPalette::show (self.insertColour (idx), [safe, idx] (juce::Colour c)
            {
                if (safe != nullptr) safe->edit (idx, [c] (lh::Insert& x) { x.colour = c.isTransparent() ? 0u : c.getARGB(); });
            }, self, true, at, true);
        }
        if (r == 2 && cur > 0) self.proc.mixMoveInsert (idx, cur - 1);
        if (r == 3) self.proc.mixMoveInsert (idx, cur + 1);
        if (r == 4) self.edit (idx, [] (lh::Insert& x) { x.sends.clear(); x.sends[0] = {}; });
        if (r == 5) self.edit (idx, [] (lh::Insert& x) { x.sends.erase (0); });
        if (r == 6) { const int n = self.proc.mixAddInsert(); if (n > 0) { self.updateScroll(); self.select (n); } }
        if (r == 7) self.proc.mixDeleteInsert (idx);
    });
}

void MixerView::showSendMenu (int to)
{
    auto* src = session.findInsert (selected);
    if (src == nullptr || selected == 0) return;
    const bool on = src->sends.count (to) > 0;
    const bool sc = on && src->sends.at (to).sidechain;
    const float lvl = on ? src->sends.at (to).level : 0.8f;
    juce::PopupMenu m;
    m.addItem (1, u8 ("Envoi normal"), true, on && ! sc);
    m.addItem (2, u8 ("Envoi vers l'entrée sidechain"), to != 0, sc);
    if (on) m.addItem (3, u8 ("Couper l'envoi"));
    const int from = selected;
    juce::Component::SafePointer<MixerView> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [safe, from, to, lvl] (int r)
    {
        if (safe == nullptr || r == 0) return;
        if (r == 3) safe->proc.mixSetSend (from, to, false, lvl, false);
        else safe->proc.mixSetSend (from, to, true, lvl, r == 2);
    });
}

void MixerView::showAddSendMenu()
{
    auto* src = session.findInsert (selected);
    if (src == nullptr || selected == 0) return;
    juce::PopupMenu m;
    for (int i : session.insertOrder())
    {
        if (i == selected || src->sends.count (i) > 0) continue;
        m.addItem (1 + i, session.findInsert (i)->name, ! session.wouldLoop (selected, i));
    }
    if (m.getNumItems() == 0) m.addItem (-1, u8 ("Aucun autre insert : clique une tranche vide pour en créer un"), false);
    const int from = selected;
    juce::Component::SafePointer<MixerView> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [safe, from] (int r)
    {
        if (safe != nullptr && r > 0) safe->proc.mixSetSend (from, r - 1, true, 0.8f, false);
    });
}

void MixerView::showAddTrackMenu()
{
    juce::PopupMenu m;
    juce::StringArray names;
    for (auto& [id, t] : session.getTracks())
        if ((t.hasContent() || id == proc.getTrackId()) && t.insert != selected)
        {
            names.add (id);
            m.addItem (names.size(), id);
        }
    if (names.isEmpty()) m.addItem (-1, u8 ("Toutes les pistes vont déjà ici"), false);
    const int to = selected;
    juce::Component::SafePointer<MixerView> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [safe, names, to] (int r)
    {
        if (safe != nullptr && r > 0) safe->proc.setInsertOf (names[r - 1], to);
    });
}

void MixerView::showFxChoice (int idx, int slot, juce::Rectangle<int> screenArea)
{
    auto types = proc.getLibrary().getTypes();
    juce::PopupMenu m, mine;
    std::map<juce::String, juce::PopupMenu> byMaker;
    juce::Array<juce::PluginDescription> flat;
    for (auto& d : types)
    {
        if (d.isInstrument) continue;
        flat.add (d);
        if (lh::builtin::isBuiltin (d)) mine.addItem (flat.size(), d.name);
        else byMaker[d.manufacturerName.isNotEmpty() ? d.manufacturerName : juce::String ("Autres")].addItem (flat.size(), d.name + "   " + d.pluginFormatName);
    }
    m.addSectionHeader (u8 ("Effets localHeart (tout le monde les a)"));
    m.addSubMenu ("localHeart", mine);
    if (! byMaker.empty()) m.addSectionHeader ("Tes plugins");
    for (auto& [maker, sub] : byMaker) m.addSubMenu (maker, sub);
    juce::Component::SafePointer<MixerView> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (screenArea), [safe, flat, idx, slot] (int r)
    {
        if (safe == nullptr || r <= 0) return;
        juce::String err;
        if (! safe->proc.mixLoadFx (idx, slot, flat[r - 1], err))
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, u8 ("Effet non chargé"), err);
        safe->repaint();
    });
}

void MixerView::showSlotMenu (int pos)
{
    auto* in = session.findInsert (selected);
    if (in == nullptr || ! juce::isPositiveAndBelow (pos, lh::kFxSlots)) return;
    const int idx = selected, slot = in->chain[(size_t) pos];
    const auto& fx = in->fx[(size_t) slot];
    const auto screen = slotBounds (pos).translated (getScreenX(), getScreenY());
    if (! fx.used) { showFxChoice (idx, slot, screen); return; }
    auto* inst = mixer.instance (idx, slot);
    juce::PopupMenu m, programs;
    m.addItem (1, u8 ("Ouvrir la fenêtre de l'effet"), inst != nullptr);
    m.addItem (2, fx.on ? u8 ("Contourner (bypass)") : u8 ("Réactiver"));
    m.addItem (3, u8 ("Remplacer par…"));
    m.addSeparator();
    m.addItem (4, u8 ("Enregistrer un preset…"), inst != nullptr);
    m.addItem (5, u8 ("Charger un preset…"), inst != nullptr);
    if (inst != nullptr && inst->getNumPrograms() > 1)
    {
        for (int i = 0; i < juce::jmin (128, inst->getNumPrograms()); ++i)
            programs.addItem (1000 + i, inst->getProgramName (i).isNotEmpty() ? inst->getProgramName (i) : "Programme " + juce::String (i + 1),
                              true, i == inst->getCurrentProgram());
        m.addSubMenu ("Presets du plugin", programs);
    }
    m.addSeparator();
    m.addItem (6, u8 ("Monter dans la chaîne"), pos > 0);
    m.addItem (7, u8 ("Descendre dans la chaîne"), pos < lh::kFxSlots - 1);
    m.addItem (8, "Retirer l'effet");
    juce::Component::SafePointer<MixerView> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (screen), [safe, idx, slot, pos, screen] (int r)
    {
        if (safe == nullptr || r == 0) return;
        auto& self = *safe;
        auto* x = self.session.findInsert (idx);
        if (x == nullptr) return;
        if (r == 1) self.mixer.openFx (idx, slot);
        if (r == 2) self.proc.mixFxOpt (idx, slot, ! x->fx[(size_t) slot].on, x->fx[(size_t) slot].mix);
        if (r == 3) self.showFxChoice (idx, slot, screen);
        if (r == 4) self.savePreset (idx, slot);
        if (r == 5) self.loadPreset (idx, slot);
        if (r == 6) self.proc.mixMoveFx (idx, pos, pos - 1);
        if (r == 7) self.proc.mixMoveFx (idx, pos, pos + 1);
        if (r == 8) self.proc.mixRemoveFx (idx, slot);
        if (r >= 1000)
            if (auto* pi = self.mixer.instance (idx, slot))
            {
                pi->setCurrentProgram (r - 1000);
                self.mixer.pushState (idx, slot);
            }
        self.repaint();
    });
}

void MixerView::savePreset (int idx, int slot)
{
    auto* inst = mixer.instance (idx, slot);
    if (inst == nullptr) return;
    const auto dir = presetDir (inst->getName());
    dir.createDirectory();
    chooser = std::make_unique<juce::FileChooser> (u8 ("Enregistrer le preset"), dir.getChildFile (inst->getName() + ".lhfx"), "*.lhfx");
    juce::Component::SafePointer<MixerView> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                          | juce::FileBrowserComponent::warnAboutOverwriting,
                          [safe, idx, slot] (const juce::FileChooser& fc)
    {
        if (safe == nullptr || fc.getResult() == juce::File()) return;
        auto* in = safe->session.findInsert (idx);
        auto* i2 = safe->mixer.instance (idx, slot);
        if (in == nullptr || i2 == nullptr) return;
        juce::MemoryBlock mb;
        i2->getStateInformation (mb);
        auto* o = new juce::DynamicObject();
        o->setProperty ("format", "localHeart-preset");
        o->setProperty ("plugin", in->fx[(size_t) slot].plugin);
        o->setProperty ("state", mb.toBase64Encoding());
        fc.getResult().withFileExtension ("lhfx").replaceWithText (juce::JSON::toString (juce::var (o)));
    });
}

void MixerView::loadPreset (int idx, int slot)
{
    auto* inst = mixer.instance (idx, slot);
    if (inst == nullptr) return;
    chooser = std::make_unique<juce::FileChooser> (u8 ("Charger un preset"), presetDir (inst->getName()), "*.lhfx;*.fxp;*.vstpreset");
    juce::Component::SafePointer<MixerView> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [safe, idx, slot] (const juce::FileChooser& fc)
    {
        const auto f = fc.getResult();
        if (safe == nullptr || ! f.existsAsFile()) return;
        auto* i2 = safe->mixer.instance (idx, slot);
        if (i2 == nullptr) return;
        juce::MemoryBlock mb;
        if (f.hasFileExtension ("lhfx"))
        {
            const auto v = juce::JSON::parse (f.loadFileAsString());
            if (v.getProperty ("plugin", juce::var()).getProperty ("name", "").toString() != i2->getName()
                && ! v.getProperty ("plugin", juce::var()).getProperty ("name", "").toString().equalsIgnoreCase (i2->getPluginDescription().name))
            {
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Preset", u8 ("Ce preset est pour un autre effet."));
                return;
            }
            if (! mb.fromBase64Encoding (v.getProperty ("state", "").toString())) return;
        }
        else f.loadFileAsData (mb);
        i2->setStateInformation (mb.getData(), (int) mb.getSize());
        safe->mixer.pushState (idx, slot);
    });
}

//==============================================================================
bool MixerView::isInterestedInDragSource (const SourceDetails& d)
{
    juce::PluginDescription desc;
    if (lh::dnd::fileOf (d.description).hasFileExtension ("lhfx;fxp;vstpreset;aupreset;fst")) return true;
    return lh::dnd::pluginOf (d.description, proc.getLibrary(), desc) && ! desc.isInstrument;
}

bool MixerView::addEffectToSelected (const juce::PluginDescription& desc)
{
    return dropEffect (desc, fxArea().getCentre().withY (getHeight() - 4));
}

bool MixerView::applyPresetFile (const juce::File& f, int pos)
{
    if (f.hasFileExtension ("fst")) return applyFst (f, pos) > 0;
    auto* in = session.findInsert (selected);
    if (in == nullptr || ! f.existsAsFile()) return false;
    juce::var plugin;
    juce::MemoryBlock mb;
    if (f.hasFileExtension ("lhfx"))
    {
        const auto v = juce::JSON::parse (f.loadFileAsString());
        plugin = v.getProperty ("plugin", juce::var());
        if (! mb.fromBase64Encoding (v.getProperty ("state", "").toString())) return false;
    }
    else f.loadFileAsData (mb);
    const auto wanted = plugin.getProperty ("name", "").toString();
    int slot = pos >= 0 ? in->chain[(size_t) pos] : -1;
    if (slot >= 0 && ! in->fx[(size_t) slot].used) slot = -1;
    if (slot < 0 && wanted.isNotEmpty())
        for (int p = 0; p < lh::kFxSlots; ++p)
            if (in->fx[(size_t) in->chain[(size_t) p]].pluginName() == wanted) { slot = in->chain[(size_t) p]; break; }
    if (slot < 0)
    {
        juce::PluginDescription d;
        if (! plugin.isObject() || ! proc.getLibrary().findMatch (plugin, d))
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Preset",
                                                    u8 ("Glisse ce preset sur l'effet qui va avec, dans le mixer."));
            return false;
        }
        for (int p = 0; p < lh::kFxSlots && slot < 0; ++p)
            if (! in->fx[(size_t) in->chain[(size_t) p]].used) slot = in->chain[(size_t) p];
        juce::String err;
        if (slot < 0 || ! proc.mixLoadFx (selected, slot, d, err)) return false;
    }
    auto* inst = mixer.instance (selected, slot);
    if (inst == nullptr) return false;
    inst->setStateInformation (mb.getData(), (int) mb.getSize());
    mixer.pushState (selected, slot);
    repaint();
    return true;
}

int MixerView::applyFst (const juce::File& f, int pos, bool quiet)
{
    if (session.findInsert (selected) == nullptr) return 0;
    const auto plugins = lh::fst::read (f);
    if (plugins.empty())
    {
        if (! quiet)
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Preset FL",
                                                    u8 ("Ce fichier .fst ne contient aucun effet (preset de mixer ou d'effet de FL attendu)."));
        return 0;
    }
    juce::StringArray approx, missing;
    int done = 0, next = pos;
    proc.beginEdit();
    for (auto& p : plugins)
    {
        lh::fst::Match m;
        if (! lh::fst::resolve (p, proc.getLibrary(), m))
        {
            missing.add (p.title() + (p.isWrapper() ? u8 (" (pas installé ici)")
                                                    : u8 (" (") + p.internalName + u8 (" : effet de FL sans équivalent dans localHeart)")));
            continue;
        }
        if (m.desc.isInstrument) { missing.add (p.title() + u8 (" (instrument : glisse-le dans le channel rack)")); continue; }
        auto* in = session.findInsert (selected);
        int slot = -1;
        if (next >= 0 && next < lh::kFxSlots) slot = in->chain[(size_t) next++];
        else
            for (int q = 0; q < lh::kFxSlots && slot < 0; ++q)
                if (! in->fx[(size_t) in->chain[(size_t) q]].used) slot = in->chain[(size_t) q];
        if (slot < 0) { missing.add (p.title() + u8 (" (plus d'emplacement libre)")); continue; }
        juce::String err;
        if (! proc.mixLoadFx (selected, slot, m.desc, err)) { missing.add (p.title() + (err.isNotEmpty() ? " (" + err + ")" : juce::String())); continue; }
        if (! m.state.isEmpty())
            if (auto* inst = mixer.instance (selected, slot))
            {
                inst->setStateInformation (m.state.getData(), (int) m.state.getSize());
                mixer.pushState (selected, slot);
            }
        if (! m.exact) approx.add (p.title() + u8 (" → ") + m.desc.name);
        ++done;
    }
    proc.endEdit();
    repaint();
    if (! quiet && (! approx.isEmpty() || ! missing.isEmpty()))
    {
        juce::String msg;
        if (! approx.isEmpty())
            msg << u8 ("Effets de FL remplacés par l'effet localHeart qui fait la même chose (réglages par défaut : ceux de FL ne se lisent que dans FL) :\n  ")
                << approx.joinIntoString ("\n  ") << "\n\n";
        if (! missing.isEmpty())
            msg << u8 ("Pas chargés :\n  ") << missing.joinIntoString ("\n  ");
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Preset FL", msg.trim());
    }
    return done;
}

bool MixerView::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
        if (juce::File (f).hasFileExtension ("fst;lhfx;fxp;vstpreset;aupreset")) return true;
    return false;
}

void MixerView::fileDragMove (const juce::StringArray&, int x, int y)
{
    dndPos = { x, y };
    hover = hitTest (dndPos);
    repaint();
}

void MixerView::fileDragExit (const juce::StringArray&)
{
    dndPos = { -1, -1 };
    hover = {};
    repaint();
}

void MixerView::filesDropped (const juce::StringArray& files, int x, int y)
{
    const auto h = hitTest ({ x, y });
    if (h.idx >= 0) select (h.idx);
    else if (h.zone == Zone::add || h.zone == Zone::addRoute) createUpTo (h.pos);
    int pos = h.zone == Zone::slotName || h.zone == Zone::slotLed || h.zone == Zone::slotWet ? h.pos : -1;
    for (auto& path : files)
    {
        const juce::File f (path);
        if (f.hasFileExtension ("fst")) { const int n = applyFst (f, pos); if (pos >= 0) pos += n; }
        else if (f.hasFileExtension ("lhfx;fxp;vstpreset;aupreset")) applyPresetFile (f, pos);
    }
    dndPos = { -1, -1 };
    hover = {};
    repaint();
}

void MixerView::itemDragMove (const SourceDetails& d)
{
    dndPos = d.localPosition;
    hover = hitTest (dndPos);
    repaint();
}

void MixerView::itemDragExit (const SourceDetails&)
{
    dndPos = { -1, -1 };
    hover = {};
    repaint();
}

void MixerView::itemDropped (const SourceDetails& d)
{
    juce::PluginDescription desc;
    if (const auto f = lh::dnd::fileOf (d.description); f.existsAsFile())
    {
        const auto h = hitTest (d.localPosition);
        if (h.idx >= 0) select (h.idx);
        applyPresetFile (f, h.zone == Zone::slotName || h.zone == Zone::slotLed || h.zone == Zone::slotWet ? h.pos : -1);
    }
    else if (lh::dnd::pluginOf (d.description, proc.getLibrary(), desc)) dropEffect (desc, d.localPosition);
    dndPos = { -1, -1 };
    hover = {};
    repaint();
}

bool MixerView::dropEffect (const juce::PluginDescription& desc, juce::Point<int> p)
{
    const auto h = hitTest (p);
    int idx = -1, slot = -1;
    if (h.zone == Zone::slotName || h.zone == Zone::slotLed || h.zone == Zone::slotWet)
    {
        idx = selected;
        slot = session.findInsert (idx)->chain[(size_t) h.pos];
    }
    else if (h.zone == Zone::add || h.zone == Zone::addRoute)
    {
        idx = createUpTo (h.pos);            // tranche vide : l'insert est créé
        if (auto* in = session.findInsert (idx)) slot = in->chain[0];
    }
    else if (h.idx >= 0 && ! fxArea().contains (p))
    {
        idx = h.idx;
        auto* in = session.findInsert (idx);
        for (int pos = 0; pos < lh::kFxSlots && in != nullptr; ++pos)
            if (! in->fx[(size_t) in->chain[(size_t) pos]].used) { slot = in->chain[(size_t) pos]; break; }
    }
    else if (fxArea().contains (p))
    {
        idx = selected;
        auto* in = session.findInsert (idx);
        for (int pos = 0; pos < lh::kFxSlots && in != nullptr; ++pos)
            if (! in->fx[(size_t) in->chain[(size_t) pos]].used) { slot = in->chain[(size_t) pos]; break; }
    }
    if (idx < 0 || slot < 0) return false;
    select (idx);
    juce::String err;
    if (! proc.mixLoadFx (idx, slot, desc, err))
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, u8 ("Effet non chargé"), err);
        return false;
    }
    repaint();
    return true;
}
