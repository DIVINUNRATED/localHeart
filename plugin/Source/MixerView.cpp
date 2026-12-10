#include "MixerView.h"
#include "ColourPalette.h"
#include "Icons.h"
#include "DragTypes.h"
#include "BuiltinFx.h"

using namespace theme;
using icons::u8;

namespace
{
struct StripLayout { juce::Rectangle<int> head, pan, mute, solo, fader, meter, route, num; };

StripLayout layoutOf (juce::Rectangle<int> r)
{
    StripLayout l;
    l.head = r.removeFromTop (MixerView::headH);
    l.pan = r.removeFromTop (34);
    auto btn = r.removeFromTop (22).reduced (6, 1);
    l.mute = btn.removeFromLeft (btn.getWidth() / 2).reduced (2, 0);
    l.solo = btn.reduced (2, 0);
    l.num = r.removeFromBottom (18);
    l.route = r.removeFromBottom (32).reduced (6, 3);
    auto area = r.reduced (6, 8);
    l.meter = area.removeFromRight (20);
    area.removeFromRight (4);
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

float meterNorm (float level)
{
    if (level <= 1.0e-5f) return 0.0f;
    return juce::jlimit (0.0f, 1.0f, (20.0f * std::log10 (level) + 60.0f) / 66.0f);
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
    const int n = (int) session.insertOrder().size() - 1;
    const int content = (n + 1) * stripW;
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
juce::Rectangle<int> MixerView::stripBounds (int idx) const
{
    const int h = stripsArea().getHeight();
    if (idx == 0) return { 0, 0, masterW, h };
    const auto order = session.insertOrder();
    for (size_t k = 1; k < order.size(); ++k)
        if (order[k] == idx) return { masterW + 4 + (int) (k - 1) * stripW - scrollX, 0, stripW, h };
    return {};
}

juce::Rectangle<int> MixerView::addBounds() const
{
    const int n = (int) session.insertOrder().size() - 1;
    return { masterW + 4 + n * stripW - scrollX, 0, stripW, stripsArea().getHeight() };
}

juce::Rectangle<int> MixerView::faderBounds (int idx) const { return layoutOf (stripBounds (idx)).fader; }
juce::Rectangle<int> MixerView::meterBounds (int idx) const { return layoutOf (stripBounds (idx)).meter; }
juce::Rectangle<int> MixerView::panBounds (int idx) const   { return layoutOf (stripBounds (idx)).pan; }
juce::Rectangle<int> MixerView::muteBounds (int idx) const  { return layoutOf (stripBounds (idx)).mute; }
juce::Rectangle<int> MixerView::soloBounds (int idx) const  { return layoutOf (stripBounds (idx)).solo; }
juce::Rectangle<int> MixerView::routeBounds (int idx) const { return layoutOf (stripBounds (idx)).route; }

float MixerView::faderValueAt (int idx, int y) const
{
    const auto f = faderBounds (idx);
    return juce::jlimit (0.0f, 1.0f, (float) (f.getBottom() - 6 - y) / (float) juce::jmax (1, f.getHeight() - 12));
}

int MixerView::faderY (int idx, float v) const
{
    const auto f = faderBounds (idx);
    return f.getBottom() - 6 - juce::roundToInt (v * (float) (f.getHeight() - 12));
}

int MixerView::shownSlots() const
{
    if (showAll) return lh::kFxSlots;
    if (auto* in = session.findInsert (selected))
        for (int p = lh::kFxShown; p < lh::kFxSlots; ++p)
            if (in->fx[(size_t) in->chain[(size_t) p]].used) return lh::kFxSlots;
    return lh::kFxShown;
}

juce::Rectangle<int> MixerView::slotBounds (int pos) const
{
    const auto a = fxArea();
    return { a.getX() + 8, headH + 10 + pos * slotH - fxScroll, a.getWidth() - 16, slotH - 2 };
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
    int y = slotBounds (shownSlots()).getY() + (shownSlots() < lh::kFxSlots ? 20 : 0) + 10;
    if (which == 0) return y;
    return y + 20 + ((int) sendTargets().size() + 1) * 22 + 10;
}

juce::Colour MixerView::insertColour (int idx) const
{
    if (auto* in = session.findInsert (idx); in != nullptr && in->colour != 0) return juce::Colour (in->colour);
    return idx == 0 ? text : padColour (idx - 1);
}

//==============================================================================
MixerView::Hit MixerView::hitTest (juce::Point<int> p) const
{
    Hit h;
    // Colonne des effets
    if (fxArea().contains (p))
    {
        h.idx = selected;
        if (p.y < headH + 6) { h.zone = Zone::fxHead; return h; }
        auto* in = session.findInsert (selected);
        if (in == nullptr) return h;
        const int n = shownSlots();
        for (int pos = 0; pos < n; ++pos)
            if (slotBounds (pos).contains (p))
            {
                h.pos = pos;
                h.zone = slotLedBounds (pos).contains (p) ? Zone::slotLed : slotWetBounds (pos).contains (p) ? Zone::slotWet : Zone::slotName;
                return h;
            }
        if (n < lh::kFxSlots && slotBounds (n).withHeight (18).contains (p)) { h.zone = Zone::moreSlots; return h; }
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
    if (! stripsArea().contains (p)) return h;
    if (addBounds().contains (p) && p.x >= masterW + 4) { h.zone = Zone::add; return h; }
    for (int idx : session.insertOrder())
    {
        auto r = stripBounds (idx);
        if (! r.contains (p) || (idx != 0 && p.x < masterW + 4)) continue;
        h.idx = idx;
        const auto l = layoutOf (r);
        if (l.head.contains (p)) h.zone = Zone::head;
        else if (l.pan.contains (p)) h.zone = Zone::pan;
        else if (idx != 0 && l.mute.contains (p)) h.zone = Zone::mute;
        else if (idx != 0 && l.solo.contains (p)) h.zone = Zone::solo;
        else if (l.meter.contains (p)) h.zone = Zone::meter;
        else if (l.fader.expanded (0, 6).contains (p)) h.zone = Zone::fader;
        else if (l.route.contains (p) && selected != 0 && idx != selected)
            h.zone = p.x < l.route.getX() + 26 ? Zone::route : Zone::routeLevel;
        else h.zone = Zone::head;          // reste de la tranche : la choisir
        return h;
    }
    return h;
}

//==============================================================================
void MixerView::paintKnob (juce::Graphics& g, juce::Rectangle<int> r, float norm, bool centred, juce::Colour c)
{
    auto rf = r.toFloat().withSizeKeepingCentre (20.0f, 20.0f);
    const float a0 = juce::MathConstants<float>::pi * 1.25f, a1 = juce::MathConstants<float>::pi * 2.75f;
    juce::Path track;
    track.addCentredArc (rf.getCentreX(), rf.getCentreY(), 8.0f, 8.0f, 0.0f, a0, a1, true);
    g.setColour (faint);
    g.strokePath (track, juce::PathStrokeType (2.0f));
    juce::Path val;
    const float mid = (a0 + a1) * 0.5f, a = a0 + norm * (a1 - a0);
    val.addCentredArc (rf.getCentreX(), rf.getCentreY(), 8.0f, 8.0f, 0.0f, centred ? juce::jmin (mid, a) : a0, centred ? juce::jmax (mid, a) : a, true);
    g.setColour (c);
    g.strokePath (val, juce::PathStrokeType (2.4f));
    g.drawLine (rf.getCentreX(), rf.getCentreY(), rf.getCentreX() + std::sin (a) * 7.0f, rf.getCentreY() - std::cos (a) * 7.0f, 1.6f);
}

void MixerView::paint (juce::Graphics& g)
{
    g.fillAll (panel);
    {
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (stripsArea().withTrimmedLeft (masterW + 4));
        for (int idx : session.insertOrder())
            if (idx != 0)
            {
                auto r = stripBounds (idx);
                if (r.getRight() >= masterW && r.getX() <= stripsArea().getRight()) paintStrip (g, idx);
            }
        // Bouton + : nouvel insert
        auto a = addBounds().reduced (8, 0).withHeight (90).withY (40);
        g.setColour (hover.zone == Zone::add ? text : dim);
        g.drawRect (a, 1);
        g.setFont (title (26.0f));
        g.drawText ("+", a.withTrimmedBottom (22), juce::Justification::centred);
        g.setFont (caps (10.5f));
        g.drawText ("INSERT", a.removeFromBottom (24), juce::Justification::centred);
        // Insert glissé : où il va arriver
        if (dragging && drag.zone == Zone::head && dropPos >= 0)
        {
            g.setColour (warn);
            g.fillRect (masterW + 4 + dropPos * stripW - scrollX - 2, 0, 3, stripsArea().getHeight());
        }
    }
    g.setColour (panel2);
    g.fillRect (masterW, 0, 4, getHeight());
    paintStrip (g, 0);
    paintFxColumn (g);
}

void MixerView::paintStrip (juce::Graphics& g, int idx)
{
    auto* in = session.findInsert (idx);
    if (in == nullptr) return;
    const auto r = stripBounds (idx);
    const auto l = layoutOf (r);
    const auto col = insertColour (idx);
    const bool sel = idx == selected;
    const bool soloed = session.getSoloInserts().count (idx) > 0;

    g.setColour (sel ? text.withAlpha (0.08f) : (idx == 0 ? moduleCol : panel));
    g.fillRect (r.reduced (1, 0));
    g.setColour (lineSoft);
    g.drawVerticalLine (r.getRight() - 1, 0.0f, (float) r.getBottom());

    // Nom
    auto head = l.head.reduced (2, 2);
    g.setColour (sel ? col : col.withAlpha (0.28f));
    g.fillRect (head);
    g.setColour (col);
    g.fillRect (head.removeFromTop (3));
    g.setColour (sel ? (col.getPerceivedBrightness() > 0.5f ? juce::Colours::black : juce::Colours::white) : text);
    g.setFont (caps (12.0f));
    g.drawFittedText (in->name, head.reduced (3, 0), juce::Justification::centred, 1, 0.7f);

    // Pan
    paintKnob (g, l.pan.withSizeKeepingCentre (28, 28).translated (0, -2), (in->pan + 1.0f) * 0.5f, true, text);
    g.setColour (dim);
    g.setFont (font (9.5f));
    g.drawText (panText (in->pan), l.pan.withTrimmedTop (l.pan.getHeight() - 11), juce::Justification::centred);

    // Mute (voyant allumé = l'insert joue) et solo
    if (idx != 0)
    {
        g.setColour (panel2);
        g.fillRect (l.mute);
        g.fillRect (l.solo);
        led (g, l.mute.getCentre().toFloat(), 4.5f, text, ! in->muted);
        g.setColour (soloed ? warn : faint);
        if (soloed) g.fillRect (l.solo.reduced (2));
        g.setColour (soloed ? ink : dim);
        g.setFont (caps (11.0f));
        g.drawText ("S", l.solo, juce::Justification::centred);
    }

    // Fader
    const auto f = l.fader;
    const int cx = f.getX() + f.getWidth() / 2;
    recess (g, juce::Rectangle<int> (cx - 2, f.getY() + 4, 4, f.getHeight() - 8).toFloat(), 2.0f);
    g.setColour (faint);
    const int y0 = faderY (idx, 0.8f);
    g.drawHorizontalLine (y0, (float) f.getX() + 2.0f, (float) f.getRight() - 2.0f);
    const int fy = faderY (idx, in->vol);
    juce::Rectangle<float> cap ((float) cx - 12.0f, (float) fy - 6.0f, 24.0f, 12.0f);
    plate (g, cap, panel2);
    g.setColour (sel || (drag.zone == Zone::fader && drag.idx == idx) ? text : dim);
    g.drawRect (cap, 1.0f);
    g.setColour (col);
    g.fillRect (cap.reduced (3.0f, 5.0f));
    if ((drag.zone == Zone::fader && drag.idx == idx) || (hover.zone == Zone::fader && hover.idx == idx))
    {
        g.setColour (text);
        g.setFont (font (9.5f));
        g.drawText (dbText (in->vol), juce::Rectangle<int> (f.getX() - 4, fy - 20, f.getWidth() + 8, 12), juce::Justification::centred);
    }

    // VU-mètre stéréo (crêtes) + voyant de saturation
    {
        auto m = l.meter;
        const auto clipBox = m.removeFromTop (6);
        g.setColour (mixer.hasClipped (idx) ? ledRed : panel2);
        g.fillRect (clipBox.reduced (1, 0));
        m.removeFromTop (2);
        recess (g, m.toFloat(), 2.0f);
        const auto& mt = meters[(size_t) idx];
        for (int c = 0; c < 2; ++c)
        {
            auto bar = m.reduced (2, 2);
            bar = c == 0 ? bar.removeFromLeft (bar.getWidth() / 2 - 1) : bar.removeFromRight (bar.getWidth() / 2 - 1);
            const float n = meterNorm (mt.level[c]);
            const int hgt = juce::roundToInt (n * (float) bar.getHeight());
            const auto filled = bar.withTop (bar.getBottom() - hgt);
            const int yWarn = bar.getBottom() - juce::roundToInt (meterNorm (0.5f) * (float) bar.getHeight());
            const int yRed = bar.getBottom() - juce::roundToInt (meterNorm (1.0f) * (float) bar.getHeight());
            g.setColour (text);
            g.fillRect (filled.withTop (juce::jmax (filled.getY(), yWarn)));
            g.setColour (warn);
            if (filled.getY() < yWarn) g.fillRect (filled.withBottom (yWarn).withTop (juce::jmax (filled.getY(), yRed)));
            g.setColour (ledRed);
            if (filled.getY() < yRed) g.fillRect (filled.withBottom (yRed));
            if (mt.hold[c] > 1.0e-4f)
            {
                const int hy = bar.getBottom() - juce::roundToInt (meterNorm (mt.hold[c]) * (float) bar.getHeight());
                g.setColour (mt.hold[c] > 1.0f ? ledRed : ivory);
                g.drawHorizontalLine (hy, (float) bar.getX(), (float) bar.getRight());
            }
        }
        g.setColour (faint);
        g.drawHorizontalLine (m.getBottom() - 2 - juce::roundToInt (meterNorm (1.0f) * (float) (m.getHeight() - 4)), (float) m.getX(), (float) m.getRight());
    }

    // Routage : l'insert choisi envoie-t-il ici ?
    if (selected != 0 && idx != selected)
    {
        auto* src = session.findInsert (selected);
        const auto it = src != nullptr ? src->sends.find (idx) : std::map<int, lh::Send>::const_iterator();
        const bool on = src != nullptr && it != src->sends.end();
        const bool loop = ! on && session.wouldLoop (selected, idx);
        auto rr = l.route;
        auto arrowBox = rr.removeFromLeft (24).toFloat();
        juce::Path arrow;
        arrow.addTriangle (arrowBox.getCentreX() - 8.0f, arrowBox.getBottom() - 4.0f, arrowBox.getCentreX() + 8.0f, arrowBox.getBottom() - 4.0f,
                           arrowBox.getCentreX(), arrowBox.getY() + 4.0f);
        if (on) { g.setColour (it->second.sidechain ? warn : text); g.fillPath (arrow); }
        else { g.setColour (loop ? lineSoft : (hover.zone == Zone::route && hover.idx == idx ? dim : faint)); g.strokePath (arrow, juce::PathStrokeType (1.4f)); }
        if (on)
        {
            auto lv = rr.reduced (4, 0);
            const auto label = lv.removeFromTop (lv.getHeight() / 2);
            const auto bar = lv.withSizeKeepingCentre (lv.getWidth(), 6);
            const auto c = it->second.sidechain ? warn : text;
            g.setColour (panel2);
            g.fillRect (bar);
            g.setColour (c);
            g.fillRect (bar.withWidth (juce::roundToInt (it->second.level * (float) bar.getWidth())));
            g.setFont (font (9.5f));
            g.drawText (it->second.sidechain ? juce::String ("SIDECHAIN") : dbText (it->second.level), label, juce::Justification::centred);
        }
    }

    // Numéro et pistes reçues
    auto num = l.num;
    g.setColour (sel ? text : dim);
    g.setFont (caps (11.0f));
    g.drawText (idx == 0 ? juce::String ("M") : juce::String (idx), num.removeFromLeft (num.getWidth() / 2).withTrimmedLeft (6), juce::Justification::centredLeft);
    const int nt = tracksOf (idx).size();
    if (nt > 0)
    {
        g.setColour (dim);
        g.setFont (font (9.5f));
        g.drawText (juce::String (nt) + (nt > 1 ? " pistes" : " piste"), num.withTrimmedRight (5), juce::Justification::centredRight);
    }
    if (sel)
    {
        g.setColour (text);
        g.drawRect (r.reduced (1, 0), 1);
    }
}

void MixerView::paintFxColumn (juce::Graphics& g)
{
    const auto a = fxArea();
    g.setColour (moduleCol);
    g.fillRect (a);
    g.setColour (line);
    g.drawVerticalLine (a.getX(), 0.0f, (float) getHeight());
    auto* in = session.findInsert (selected);
    if (in == nullptr) return;

    {
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (a.withTrimmedTop (headH + 6));
        const int n = shownSlots();
        for (int pos = 0; pos < n; ++pos)
        {
            const int slot = in->chain[(size_t) pos];
            const auto& fx = in->fx[(size_t) slot];
            auto r = slotBounds (pos);
            const auto st = mixer.status (selected, slot);
            const bool hov = hover.zone == Zone::slotName && hover.pos == pos;
            g.setColour (fx.used ? panel2 : panel);
            g.fillRect (r);
            g.setColour (hov ? dim : lineSoft);
            g.drawRect (r, 1);
            led (g, slotLedBounds (pos).getCentre().toFloat(), 4.0f, st == lh::MixerEngine::FxStatus::missing ? warn : text, fx.used && fx.on);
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
                paintKnob (g, slotWetBounds (pos), fx.mix, false, fx.on ? text : dim);
            }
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

        const int x0 = a.getX() + 8, w = fxW - 16;
        auto sectionTitle = [&] (int y, const juce::String& t)
        {
            g.setColour (dim);
            g.setFont (caps (11.5f));
            g.drawText (t, x0, y, w, 16, juce::Justification::centredLeft);
            g.setColour (lineSoft);
            g.drawHorizontalLine (y + 17, (float) x0, (float) (x0 + w));
        };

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
                g.drawFittedText (u8 ("→ ") + (dst != nullptr ? dst->name : juce::String (to)), row.withWidth (110), juce::Justification::centredLeft, 1, 0.7f);
                auto bar = juce::Rectangle<int> (row.getX() + 112, row.getY() + 6, row.getWidth() - 112 - 52, 8);
                g.setColour (panel2);
                g.fillRect (bar);
                g.setColour (s.sidechain ? warn : text);
                g.fillRect (bar.withWidth (juce::roundToInt (s.level * (float) bar.getWidth())));
                auto sc = juce::Rectangle<int> (row.getRight() - 46, row.getY() + 2, 24, 16);
                g.setColour (s.sidechain ? warn : faint);
                if (s.sidechain) g.fillRect (sc); else g.drawRect (sc, 1);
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
    g.setColour (panel2);
    g.fillRect (head);
    g.setColour (insertColour (selected));
    g.fillRect (head.removeFromLeft (5));
    g.setColour (text);
    g.setFont (caps (13.0f));
    g.drawFittedText ((selected == 0 ? juce::String ("MASTER") : in->name.toUpperCase()) + u8 ("  ·  EFFETS ") + juce::String (in->usedFx()),
                      head.reduced (8, 0), juce::Justification::centredLeft, 1, 0.7f);
}

//==============================================================================
void MixerView::timerCallback()
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    for (auto& [idx, in] : session.getInserts())
    {
        auto& m = meters[(size_t) idx];
        bool changed = false;
        for (int c = 0; c < 2; ++c)
        {
            const float p = mixer.takePeak (idx, c);
            const float next = juce::jmax (p, m.level[c] * 0.8f);
            if (std::abs (next - m.level[c]) > 1.0e-5f) changed = true;
            m.level[c] = next < 1.0e-5f ? 0.0f : next;
            if (p >= m.hold[c]) { m.hold[c] = p; m.holdAt[c] = now; }
            else if (now - m.holdAt[c] > 1500.0 && m.hold[c] > 0.0f) { m.hold[c] = m.hold[c] * 0.85f < 1.0e-4f ? 0.0f : m.hold[c] * 0.85f; changed = true; }
        }
        if (changed && isShowing()) repaint (meterBounds (idx).expanded (1));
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
        {
            const int idx = proc.mixAddInsert();
            if (idx > 0) { updateScroll(); select (idx); }
            break;
        }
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
    if (fxArea().contains (e.getPosition()))
    {
        fxScroll = juce::jlimit (0, 600, fxScroll - juce::roundToInt (w.deltaY * 120.0f));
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
        case Zone::add:        return u8 ("Ajouter un insert");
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
    if (m.getNumItems() == 0) m.addItem (-1, u8 ("Aucun autre insert : ajoute-en un avec +"), false);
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
    if (lh::dnd::fileOf (d.description).hasFileExtension ("lhfx;fxp;vstpreset;aupreset")) return true;
    return lh::dnd::pluginOf (d.description, proc.getLibrary(), desc) && ! desc.isInstrument;
}

bool MixerView::addEffectToSelected (const juce::PluginDescription& desc)
{
    return dropEffect (desc, fxArea().getCentre().withY (getHeight() - 4));
}

bool MixerView::applyPresetFile (const juce::File& f, int pos)
{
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
