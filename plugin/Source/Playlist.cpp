#include "Playlist.h"
#include "DragTypes.h"
#include "ColourPalette.h"
#include "BuiltinFx.h"
#include "SampleStore.h"
#include "BrowserIndex.h"
#include "Icons.h"
#include "MidiImport.h"

using namespace theme;
using namespace icons;

namespace
{
    const char* toolTips[] = { "Crayon : poser le pattern en cours, déplacer, allonger par le bord droit",
                               "Pinceau : glisser pour poser le pattern à la suite",
                               "Ciseaux : couper un clip",
                               "Gomme : effacer des clips (ou clic droit)",
                               "Sélection : rectangle (ou Ctrl + glisser)" };

    juce::Path toolIcon (int i)
    {
        switch (i)
        {
            case 0: return pencilIcon();
            case 1: return brushIcon();
            case 2: return scissorsIcon();
            case 3: return eraserIcon();
            default: return selectIcon();
        }
    }

    const juce::uint32 swatches[] = { 0xff5fbf7f, 0xff52ff8f, 0xff6affe2, 0xff5f9fcf, 0xff7dc8ff, 0xff8f7fdf,
                                      0xffc8a6ff, 0xffbf6f9f, 0xffff6a55, 0xffcf9f5f, 0xffffb641, 0xffffd24a,
                                      0xffcfbf5f, 0xffd8ff6a, 0xffe4e8ee, 0xff8e959f };
    const char* swatchNames[] = { "Vert sauge", "Vert phosphore", "Cyan", "Bleu", "Bleu ciel", "Indigo",
                                  "Lavande", "Rose", "Rouge", "Ocre", "Ambre", "Jaune",
                                  "Olive", "Citron", "Blanc", "Gris" };
}

std::vector<lh::Clip>& PlaylistView::clipboard()
{
    static std::vector<lh::Clip> c;
    return c;
}

PlaylistView::PlaylistView (LocalHeartProcessor& p) : proc (p)
{
    setWantsKeyboardFocus (true);
    setMouseClickGrabsKeyboardFocus (true);
    for (auto* b : { &hbar, &vbar })
    {
        b->addListener (this);
        b->setAutoHide (false);
        addAndMakeVisible (b);
    }
}

PlaylistView::~PlaylistView()
{
    hbar.removeListener (this);
    vbar.removeListener (this);
}

juce::String PlaylistView::getTooltip()
{
    if (const int t = toolAt (hover); t >= 0) return juce::String::fromUTF8 (toolTips[t]);
    if (addPatternBox().contains (hover)) return u8 ("Nouveau pattern (vide)");
    if (hover.y >= toolbarH && hover.y < toolbarH + rulerH && hover.x >= pickerW + headerW)
        return u8 ("Clic : placer la tête de lecture · glisser : boucle · double-clic : enlever la boucle · clic droit glissé : déplacer la vue");
    if (hover.y >= toolbarH && hover.y < toolbarH + rulerH && hover.x >= pickerW) return u8 ("Clic : passer en mode song / pattern");
    if (hover.y < toolbarH && hover.x > toolButton (4).getRight()) return u8 ("Grille de la playlist (Alt + N : sans grille)");
    return {};
}

void PlaylistView::setTool (Tool t)
{
    tool = t;
    repaint (0, 0, getWidth(), toolbarH);
}

juce::Rectangle<int> PlaylistView::gridArea() const
{
    return getLocalBounds().withTrimmedLeft (pickerW + headerW).withTrimmedTop (toolbarH + rulerH).withTrimmedRight (10).withTrimmedBottom (10);
}

int PlaylistView::numLanes() const
{
    int n = 16;
    for (auto& [id, c] : proc.getSession().getClips()) n = juce::jmax (n, c.lane + 5);
    for (auto& [i, l] : proc.getSession().getLanes()) n = juce::jmax (n, i + 2);
    return juce::jmin (500, n);
}

double PlaylistView::snap (double b) const
{
    if (! snapOn || snapBeats <= 0.0) return juce::jmax (0.0, b);
    return juce::jmax (0.0, std::round (b / snapBeats) * snapBeats);
}

double PlaylistView::snapFloor (double b) const
{
    if (! snapOn || snapBeats <= 0.0) return juce::jmax (0.0, b);
    return juce::jmax (0.0, std::floor (b / snapBeats + 1.0e-9) * snapBeats);
}

juce::Rectangle<int> PlaylistView::clipBounds (const lh::Clip& c) const
{
    const int x0 = beatToX (c.start), x1 = beatToX (c.start + c.len);
    return { x0, laneY (c.lane) + 1, juce::jmax (3, x1 - x0), laneH - 2 };
}

const lh::Clip* PlaylistView::clipAt (juce::Point<int> pt) const
{
    if (! gridArea().contains (pt)) return nullptr;
    const lh::Clip* found = nullptr;
    for (auto& [id, c] : proc.getSession().getClips())
        if (clipBounds (c).contains (pt)) found = &c;
    return found;
}

juce::Rectangle<int> PlaylistView::toolButton (int i) const
{
    return { pickerW + headerW + 6 + i * 32, 4, 28, toolbarH - 8 };
}

int PlaylistView::toolAt (juce::Point<int> p) const
{
    for (int i = 0; i < 5; ++i) if (toolButton (i).contains (p)) return i;
    return -1;
}

juce::Rectangle<int> PlaylistView::addPatternBox() const
{
    return { 6, toolbarH + 2, pickerW - 12, rulerH - 2 };
}

juce::Rectangle<int> PlaylistView::pickerRow (int i) const
{
    return { 4, toolbarH + rulerH + 6 + i * 26, pickerW - 8, 24 };
}

int PlaylistView::patternRowAt (juce::Point<int> p) const
{
    const auto list = proc.getSession().patternList();
    for (int i = 0; i < (int) list.size(); ++i) if (pickerRow (i).contains (p)) return i;
    return -1;
}

void PlaylistView::resized()
{
    auto g = gridArea();
    hbar.setBounds (g.getX(), g.getBottom(), g.getWidth(), 10);
    vbar.setBounds (g.getRight(), g.getY(), 10, g.getHeight());
    updateScrollBars();
}

void PlaylistView::updateScrollBars()
{
    const auto g = gridArea();
    const double visBeats = g.getWidth() / pxPerBeat;
    const double total = juce::jmax (proc.getSession().songLength() + 64.0, scrollBeats + visBeats, 256.0);
    hbar.setRangeLimits (0.0, total, juce::dontSendNotification);
    hbar.setCurrentRange (scrollBeats, visBeats, juce::dontSendNotification);
    const int totalH = numLanes() * laneH;
    vbar.setRangeLimits (0.0, juce::jmax (totalH, g.getHeight()), juce::dontSendNotification);
    vbar.setCurrentRange (scrollY, g.getHeight(), juce::dontSendNotification);
}

void PlaylistView::scrollBarMoved (juce::ScrollBar* b, double v)
{
    if (b == &hbar) scrollBeats = juce::jmax (0.0, v);
    else scrollY = juce::jmax (0, (int) v);
    repaint();
}

void PlaylistView::zoomBy (double f)
{
    const auto g = gridArea();
    const double anchor = hover.x >= g.getX() && hover.x < g.getRight() ? xToBeat (hover.x) : scrollBeats + g.getWidth() / pxPerBeat * 0.5;
    const int ax = beatToX (anchor);
    pxPerBeat = juce::jlimit (2.0, 160.0, pxPerBeat * f);
    scrollBeats = juce::jmax (0.0, anchor - (ax - g.getX()) / pxPerBeat);
    updateScrollBars();
    repaint();
}

//==============================================================================
const PlaylistView::Preview& PlaylistView::previewFor (const juce::String& pat)
{
    auto& s = proc.getSession();
    const auto rev = s.notesRevSum();
    auto& p = previews[pat];
    if (p.rev == rev) return p;
    p = {};
    p.rev = rev;
    p.len = s.patternLength (pat);
    for (auto& [tid, t] : s.getTracks())
        for (auto& [nid, n] : t.notes)
            if (n.pat == pat)
            {
                p.notes.push_back ({ n.start, n.len, (double) n.pitch });
                p.lo = juce::jmin (p.lo, n.pitch);
                p.hi = juce::jmax (p.hi, n.pitch);
                p.soloTrack = p.notes.size() == 1 ? tid : juce::String();
            }
    return p;
}

const std::vector<float>* PlaylistView::peaksOf (const juce::String& id, double& rate)
{
    if (auto it = peaks.find (id); it != peaks.end()) { rate = it->second.first; return &it->second.second; }
    auto smp = proc.getSession().getSamples().get (id);       // décodé en arrière-plan si besoin
    if (smp == nullptr) { waitingPeaks = 20; return nullptr; }
    auto& e = peaks[id];
    e.first = smp->sampleRate;
    const auto& a = smp->audio;
    const int n = a.getNumSamples();
    e.second.reserve ((size_t) (n / 256 + 1));
    for (int i = 0; i < n; i += 256)
    {
        const int len = juce::jmin (256, n - i);
        float m = 0.0f;
        for (int c = 0; c < a.getNumChannels(); ++c) m = juce::jmax (m, a.getMagnitude (c, i, len));
        e.second.push_back (m);
    }
    rate = e.first;
    return &e.second;
}

bool PlaylistView::paintWaveform (juce::Graphics& g, const lh::Clip& c, const Preview& pv, juce::Rectangle<int> area, juce::Colour col)
{
    // Clip audio : une note qui joue un sample du sampler localHeart en entier
    auto* t = proc.getSession().getTrack (pv.soloTrack);
    if (t == nullptr || pv.notes.size() != 1) return false;
    juce::String id;
    for (auto& sl : t->slots)
        if (sl.used && sl.plugin.getProperty ("file", "").toString() == "lh:sampler") { id = lh::builtin::sampleOfState (sl.state); break; }
    if (id.isEmpty()) return false;
    double rate = 44100.0;
    auto* pk = peaksOf (id, rate);
    if (pk == nullptr || pk->empty()) return true;            // pas encore là : rien plutôt qu'une note
    const double secPerBeat = 60.0 / juce::jmax (20.0, proc.getTempo());
    const double ppb = (double) area.getWidth() / c.len;
    const double noteStart = pv.notes[0][0];
    const float mid = (float) area.getCentreY(), half = (float) area.getHeight() * 0.5f - 1.0f;
    juce::Path wave;
    bool started = false;
    std::vector<float> tops;
    for (int x = 0; x < area.getWidth(); ++x)
    {
        const double b0 = c.offset + x / ppb - noteStart, b1 = c.offset + (x + 1) / ppb - noteStart;
        const int i0 = (int) (b0 * secPerBeat * rate / 256.0), i1 = juce::jmax (i0 + 1, (int) (b1 * secPerBeat * rate / 256.0));
        float m = 0.0f;
        for (int i = juce::jmax (0, i0); i < i1 && i < (int) pk->size(); ++i) m = juce::jmax (m, (*pk)[(size_t) i]);
        tops.push_back (juce::jmin (1.0f, m));
    }
    for (size_t x = 0; x < tops.size(); ++x)
    {
        const float px = (float) area.getX() + (float) x, py = mid - tops[x] * half;
        if (! started) { wave.startNewSubPath (px, mid); started = true; }
        wave.lineTo (px, py);
    }
    for (size_t x = tops.size(); x-- > 0;) wave.lineTo ((float) area.getX() + (float) x, mid + tops[x] * half);
    wave.closeSubPath();
    g.setColour (col);
    g.fillPath (wave);
    return true;
}

void PlaylistView::paint (juce::Graphics& g)
{
    g.fillAll (panel);
    // Pendant la lecture, seule la tête bouge : on ne refait que les parties touchées
    auto touched = [&g] (juce::Rectangle<int> z) { return g.clipRegionIntersects (z); };
    if (touched ({ 0, 0, getWidth(), toolbarH })) paintToolbar (g, { 0, 0, getWidth(), toolbarH });
    if (touched ({ 0, toolbarH, pickerW, getHeight() - toolbarH })) paintPicker (g, { 0, toolbarH, pickerW, getHeight() - toolbarH });
    if (touched (gridArea().withX (pickerW).withWidth (headerW)))
    {
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (gridArea().withX (pickerW).withWidth (headerW));
        paintHeaders (g, gridArea().withX (pickerW).withWidth (headerW));
    }
    {
        juce::Graphics::ScopedSaveState ss (g);
        auto rr = gridArea().withY (toolbarH).withHeight (rulerH);
        g.reduceClipRegion (rr);
        paintRuler (g, rr);
    }
    {
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (gridArea());
        paintGrid (g, gridArea());
    }
    // Coin : mode de lecture
    auto corner = juce::Rectangle<int> (pickerW, toolbarH, headerW, rulerH);
    g.setColour (recessCol);
    g.fillRect (corner);
    g.setColour (proc.getSession().isSongMode() ? text : dim);
    g.setFont (caps (12.0f));
    g.drawText (proc.getSession().isSongMode() ? "MODE SONG" : "MODE PATTERN", corner.reduced (8, 0), juce::Justification::centredLeft);
    g.setColour (faint);
    g.drawVerticalLine (pickerW, (float) toolbarH, (float) getHeight());
}

void PlaylistView::paintToolbar (juce::Graphics& g, juce::Rectangle<int> r)
{
    g.setColour (panel2);
    g.fillRect (r);
    g.setColour (faint);
    g.drawHorizontalLine (r.getBottom() - 1, 0.0f, (float) getWidth());
    g.setColour (dim);
    g.setFont (caps (12.0f));
    g.drawText ("PATTERNS", juce::Rectangle<int> (10, 0, pickerW - 10, toolbarH), juce::Justification::centredLeft);
    g.drawText ("PISTES", juce::Rectangle<int> (pickerW + 10, 0, headerW - 10, toolbarH), juce::Justification::centredLeft);
    for (int i = 0; i < 5; ++i)
    {
        auto b = toolButton (i).toFloat();
        const bool on = (int) tool == i;
        if (on) { g.setColour (text); g.fillRect (b); }
        else if (toolButton (i).contains (hover)) { g.setColour (text.withAlpha (0.15f)); g.fillRect (b); }
        draw (g, toolIcon (i), b.reduced (4.0f), on ? ink : text);
    }
    // Grille (aimant)
    auto snapR = juce::Rectangle<int> (toolButton (4).getRight() + 16, 4, 150, toolbarH - 8);
    draw (g, magnetIcon(), snapR.removeFromLeft (24).toFloat(), snapOn ? text : faint);
    g.setColour (snapOn ? text : faint);
    g.setFont (caps (13.0f));
    const juce::String sn = ! snapOn ? juce::String ("SANS GRILLE") : snapBeats >= 4.0 ? juce::String ("MESURE") : snapBeats >= 1.0 ? juce::String ("TEMPS")
                          : snapBeats >= 0.5 ? juce::String ("1/2 TEMPS") : juce::String ("1/4 TEMPS");
    g.drawText (sn, snapR.withTrimmedLeft (4), juce::Justification::centredLeft);
}

void PlaylistView::paintPicker (juce::Graphics& g, juce::Rectangle<int> r)
{
    auto& s = proc.getSession();
    g.setColour (recessCol);
    g.fillRect (r);
    auto add = addPatternBox();
    g.setColour (add.contains (hover) ? text : dim);
    g.drawRect (add, 1);
    g.setFont (caps (13.0f));
    g.drawText ("+ NOUVEAU PATTERN", add, juce::Justification::centred);

    const auto list = s.patternList();
    for (int i = 0; i < (int) list.size(); ++i)
    {
        auto row = pickerRow (i);
        if (row.getY() > r.getBottom()) break;
        auto* p = list[(size_t) i];
        const bool cur = p->id == s.getCurrentPattern();
        const auto col = s.patternColour (p->id);
        if (cur) { g.setColour (col.withAlpha (0.28f)); g.fillRect (row); }
        else if (row.contains (hover)) { g.setColour (text.withAlpha (0.08f)); g.fillRect (row); }
        g.setColour (col);
        g.fillRect (row.withWidth (5));
        g.setColour (cur ? text : dim);
        g.setFont (caps (13.5f));
        g.drawFittedText (s.patternName (p->id), row.withTrimmedLeft (12).withTrimmedRight (4), juce::Justification::centredLeft, 1, 0.8f);
    }
    g.setColour (faint);
    g.setFont (font (11.0f));
    g.drawFittedText (u8 ("Glisse un pattern dans la playlist. Clic droit : renommer, couleur, cloner."),
                      r.removeFromBottom (44).reduced (8, 4), juce::Justification::centredLeft, 3, 0.9f);
}

void PlaylistView::paintHeaders (juce::Graphics& g, juce::Rectangle<int> r)
{
    auto& s = proc.getSession();
    const int n = numLanes();
    for (int i = 0; i < n; ++i)
    {
        juce::Rectangle<int> row (r.getX(), laneY (i), r.getWidth(), laneH);
        if (row.getBottom() < r.getY() || row.getY() > r.getBottom()) continue;
        lh::Lane lane;
        if (auto it = s.getLanes().find (i); it != s.getLanes().end()) lane = it->second;
        const auto col = lane.colour != 0 ? juce::Colour (lane.colour) : faint;
        g.setColour (i % 2 == 0 ? panel2 : panel);
        g.fillRect (row);
        g.setColour (col);
        g.fillRect (row.withWidth (4).reduced (0, 1));
        g.setColour (lane.muted ? faint : text);
        g.setFont (caps (13.0f));
        g.drawFittedText (lane.name.isNotEmpty() ? lane.name : "Piste " + juce::String (i + 1), row.withTrimmedLeft (12).withTrimmedRight (26),
                          juce::Justification::centredLeft, 1, 0.8f);
        led (g, { (float) row.getRight() - 14.0f, (float) row.getCentreY() }, 4.0f, text, ! lane.muted);
        g.setColour (lineSoft);
        g.drawHorizontalLine (row.getBottom() - 1, (float) row.getX(), (float) row.getRight());
    }
}

void PlaylistView::paintRuler (juce::Graphics& g, juce::Rectangle<int> r)
{
    g.setColour (recessCol);
    g.fillRect (r);
    const double vis = r.getWidth() / pxPerBeat;
    const int barStep = pxPerBeat * 4.0 < 30.0 ? (pxPerBeat * 4.0 < 12.0 ? 8 : 4) : 1;
    for (double b = std::floor (scrollBeats); b < scrollBeats + vis + 1.0; b += 1.0)
    {
        const int x = beatToX (b);
        const bool bar = std::fmod (b, 4.0) < 1.0e-6;
        const int barNo = (int) (b / 4.0);
        if (bar && barNo % barStep == 0)
        {
            g.setColour (text.withAlpha (0.7f));
            g.fillRect (x, r.getY() + 6, 1, r.getHeight() - 6);
            g.setColour (text);
            g.setFont (caps (12.0f));
            g.drawText (juce::String (barNo + 1), x + 4, r.getY(), 40, r.getHeight(), juce::Justification::centredLeft);
        }
        else if (pxPerBeat >= 8.0)
        {
            g.setColour (faint);
            g.fillRect (x, r.getBottom() - 5, 1, 4);
        }
    }
    // Zone de boucle
    if (proc.isRegionOn() && proc.getSession().isSongMode())
    {
        const int x0 = beatToX (proc.getRegionStart()), x1 = beatToX (proc.getRegionStart() + proc.getRegionLength());
        g.setColour (text.withAlpha (0.25f));
        g.fillRect (x0, r.getY() + 3, x1 - x0, r.getHeight() - 6);
        g.setColour (text);
        g.drawRect (x0, r.getY() + 3, x1 - x0, r.getHeight() - 6, 1);
    }
    if (drag == Drag::rulerLoop)
    {
        const int x0 = beatToX (juce::jmin (rulerA, rulerB)), x1 = beatToX (juce::jmax (rulerA, rulerB));
        g.setColour (text.withAlpha (0.2f));
        g.fillRect (x0, r.getY() + 3, x1 - x0, r.getHeight() - 6);
    }
    // Fin du morceau
    const int endX = beatToX (proc.getSession().songLength());
    g.setColour (warn.withAlpha (0.7f));
    g.fillRect (endX - 1, r.getY(), 2, r.getHeight());
    // Tête de lecture / marqueur
    if (proc.getSession().isSongMode())
    {
        const float x = (float) beatToX (proc.getDisplayBeat());
        juce::Path tri;
        tri.addTriangle (x - 6.0f, (float) r.getY() + 3.0f, x + 6.0f, (float) r.getY() + 3.0f, x, (float) r.getBottom() - 3.0f);
        g.setColour (proc.isPlaying() ? text : dim);
        g.fillPath (tri);
    }
}

void PlaylistView::paintGrid (juce::Graphics& g, juce::Rectangle<int> r)
{
    auto& s = proc.getSession();
    g.setColour (rollBgAlt);
    g.fillRect (r);
    const int n = numLanes();
    for (int i = 0; i < n; ++i)
    {
        const int y = laneY (i);
        if (y + laneH < r.getY() || y > r.getBottom()) continue;
        g.setColour (i % 2 == 0 ? rollBg : rollBg.interpolatedWith (rollBgAlt, 0.5f));
        g.fillRect (r.getX(), y, r.getWidth(), laneH);
        g.setColour (lineSoft);
        g.drawHorizontalLine (y + laneH - 1, (float) r.getX(), (float) r.getRight());
    }
    const double vis = r.getWidth() / pxPerBeat;
    for (double b = std::floor (scrollBeats); b < scrollBeats + vis + 1.0; b += 1.0)
    {
        const bool bar = std::fmod (b, 4.0) < 1.0e-6;
        if (! bar && pxPerBeat < 6.0) continue;
        g.setColour (bar ? gridBeat : gridStep);
        g.fillRect (beatToX (b), r.getY(), 1, r.getHeight());
    }
    // Clips
    for (auto& [id, c] : s.getClips())
    {
        auto cb = clipBounds (c);
        if (! cb.intersects (r) || ! g.clipRegionIntersects (cb.expanded (1))) continue;
        paintClip (g, c, cb, selection.count (id) > 0);
    }
    // Aperçu du pattern déplacé depuis la liste
    if ((drag == Drag::pickerDrag || dndPattern.isNotEmpty()) && r.contains (hover))
    {
        lh::Clip ghost;
        ghost.pat = dndPattern.isNotEmpty() ? dndPattern : dragPattern;
        ghost.lane = laneAt (hover.y);
        ghost.start = snapFloor (xToBeat (hover.x));
        ghost.len = s.patternLength (ghost.pat);
        g.setOpacity (0.6f);
        paintClip (g, ghost, clipBounds (ghost), false);
        g.setOpacity (1.0f);
    }
    if (drag == Drag::marquee)
    {
        g.setColour (text.withAlpha (0.12f));
        g.fillRect (marquee);
        g.setColour (text);
        g.drawRect (marquee, 1);
    }
    // Tête de lecture
    if (s.isSongMode())
    {
        const int x = beatToX (proc.getDisplayBeat());
        g.setColour (proc.isPlaying() ? text : dim.withAlpha (0.7f));
        g.fillRect (x, r.getY(), proc.isPlaying() ? 2 : 1, r.getHeight());
    }
}

void PlaylistView::paintClip (juce::Graphics& g, const lh::Clip& c, juce::Rectangle<int> cb, bool selected)
{
    auto& s = proc.getSession();
    const auto col = s.patternColour (c.pat);
    bool muted = false;
    if (auto it = s.getLanes().find (c.lane); it != s.getLanes().end()) muted = it->second.muted;
    const auto body = muted ? col.withMultipliedSaturation (0.2f).withMultipliedBrightness (0.5f) : col;

    g.setColour (body.withAlpha (0.30f));
    g.fillRect (cb);
    auto head = cb.withHeight (juce::jmin (15, cb.getHeight() / 2));
    g.setColour (body.withAlpha (0.85f));
    g.fillRect (head);
    g.setColour (selected ? juce::Colours::white : body.brighter (0.3f));
    g.drawRect (cb, selected ? 2 : 1);
    if (cb.getWidth() > 24)
    {
        g.setColour (body.getPerceivedBrightness() > 0.5f ? juce::Colours::black : juce::Colours::white);
        g.setFont (caps (12.0f));
        g.drawFittedText (s.patternName (c.pat), head.reduced (4, 0), juce::Justification::centredLeft, 1, 0.7f);
    }

    // Notes du pattern dans le clip
    auto& pv = previewFor (c.pat);
    if (pv.notes.empty()) return;
    auto area = cb.withTrimmedTop (head.getHeight() + 1).reduced (2, 2);
    if (area.getHeight() < 3) return;
    if (pv.soloTrack.isNotEmpty())
    {
        juce::Graphics::ScopedSaveState ws (g);
        g.reduceClipRegion (area);
        if (paintWaveform (g, c, pv, cb.withTrimmedTop (head.getHeight() + 1).reduced (0, 2), body.brighter (0.6f))) return;
    }
    const int range = juce::jmax (1, pv.hi - pv.lo);
    juce::Graphics::ScopedSaveState ss (g);
    g.reduceClipRegion (area);
    g.setColour (body.brighter (0.6f));
    const double ppb = (double) cb.getWidth() / c.len;
    const auto seen = g.getClipBounds().toFloat().expanded (1.0f);
    for (auto& n : pv.notes)
    {
        const double a = n[0] - c.offset;
        if (a + n[1] <= 0.0 || a >= c.len) continue;
        const float x = (float) cb.getX() + (float) (a * ppb);
        const float w = juce::jmax (1.5f, (float) (n[1] * ppb) - 1.0f);
        if (x > seen.getRight() || x + w < seen.getX()) continue;
        const float y = pv.hi == pv.lo ? (float) area.getCentreY()
                                       : (float) area.getBottom() - 2.0f - (float) ((n[2] - pv.lo) / range) * (float) (area.getHeight() - 3);
        g.fillRect (x, y - 1.0f, w, juce::jmax (1.5f, juce::jmin (3.0f, area.getHeight() / (float) (range + 2))));
    }
}

void PlaylistView::animate()
{
    if (waitingPeaks > 0 && --waitingPeaks % 5 == 0) repaint();
    if (! proc.getSession().isSongMode()) { if (lastPlayX > -1000) { repaint(); lastPlayX = -1000; } return; }
    const int x = beatToX (proc.getDisplayBeat());
    if (x == lastPlayX) return;
    const auto g = gridArea();
    if (lastPlayX > -1000) repaint (lastPlayX - 8, toolbarH, 16, getHeight() - toolbarH);
    repaint (x - 8, toolbarH, 16, getHeight() - toolbarH);
    lastPlayX = x;
    // La vue suit la lecture
    if (proc.isPlaying() && (x > g.getRight() - 20 || x < g.getX()))
    {
        scrollBeats = juce::jmax (0.0, proc.getDisplayBeat() - 2.0);
        updateScrollBars();
        repaint();
    }
}

//==============================================================================
juce::String PlaylistView::placeClip (const juce::String& pat, int lane, double start)
{
    lh::Clip c;
    c.id = proc.getSession().newId();
    c.pat = pat;
    c.lane = juce::jlimit (0, 499, lane);
    c.start = juce::jmax (0.0, start);
    c.len = proc.getSession().patternLength (pat);
    c.by = proc.getSession().getMyId();
    proc.setClip (c);
    return c.id;
}

void PlaylistView::cutClip (const lh::Clip& c, double at)
{
    if (at <= c.start + 1.0e-6 || at >= c.start + c.len - 1.0e-6) return;
    proc.beginEdit();
    auto a = c, b = c;
    a.len = at - c.start;
    b.id = proc.getSession().newId();
    b.start = at;
    b.len = c.start + c.len - at;
    b.offset = c.offset + a.len;
    proc.setClip (a);
    proc.setClip (b);
    proc.endEdit();
}

void PlaylistView::mouseMove (const juce::MouseEvent& e)
{
    const auto old = hover;
    hover = e.getPosition();
    if (old.y < toolbarH + rulerH + 4 || hover.y < toolbarH + rulerH + 4 || old.x < pickerW || hover.x < pickerW) repaint();
    if (auto* c = clipAt (hover))
        setMouseCursor (tool == Tool::draw && hover.x > clipBounds (*c).getRight() - 7 ? juce::MouseCursor::LeftRightResizeCursor
                                                                                       : juce::MouseCursor::DraggingHandCursor);
    else setMouseCursor (juce::MouseCursor::NormalCursor);
}

void PlaylistView::mouseExit (const juce::MouseEvent&)
{
    hover = { -1, -1 };
    repaint();
}

void PlaylistView::mouseDown (const juce::MouseEvent& e)
{
    auto& s = proc.getSession();
    const auto pos = e.getPosition();
    hover = pos;
    drag = Drag::none;
    grabKeyboardFocus();

    // Barre d'outils
    if (pos.y < toolbarH)
    {
        if (const int t = toolAt (pos); t >= 0) { setTool ((Tool) t); return; }
        auto snapR = juce::Rectangle<int> (toolButton (4).getRight() + 16, 4, 150, toolbarH - 8);
        if (snapR.contains (pos))
        {
            juce::PopupMenu m;
            m.addItem (1, "Mesure", true, snapOn && snapBeats == 4.0);
            m.addItem (2, "Temps", true, snapOn && snapBeats == 1.0);
            m.addItem (3, "1/2 temps", true, snapOn && snapBeats == 0.5);
            m.addItem (4, "1/4 temps (pas)", true, snapOn && snapBeats == 0.25);
            m.addItem (5, "Sans grille (Alt + N)", true, ! snapOn);
            m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (snapR)), [safe = juce::Component::SafePointer<PlaylistView> (this)] (int r)
            {
                if (safe == nullptr || r == 0) return;
                static const double v[] = { 0, 4.0, 1.0, 0.5, 0.25 };
                if (r == 5) safe->snapOn = false;
                else { safe->snapOn = true; safe->snapBeats = v[r]; }
                safe->repaint();
            });
        }
        return;
    }

    // Liste des patterns
    if (pos.x < pickerW)
    {
        if (addPatternBox().contains (pos)) { s.setCurrentPattern (s.addPattern()); repaint(); return; }
        const int row = patternRowAt (pos);
        if (row < 0) return;
        const auto id = s.patternList()[(size_t) row]->id;
        if (e.mods.isPopupMenu()) { patternMenu (id); return; }
        s.setCurrentPattern (id);
        dragPattern = id;
        drag = Drag::pickerDrag;
        repaint();
        return;
    }

    // Noms des pistes
    if (pos.x < pickerW + headerW)
    {
        if (pos.y < toolbarH + rulerH)
        {
            s.setSongMode (! s.isSongMode());
            repaint();
            return;
        }
        const int lane = laneAt (pos.y);
        if (e.mods.isPopupMenu()) { laneMenu (lane); return; }
        if (pos.x > pickerW + headerW - 28)
        {
            lh::Lane l;
            if (auto it = s.getLanes().find (lane); it != s.getLanes().end()) l = it->second;
            l.muted = ! l.muted;
            s.setLane (lane, l);
        }
        return;
    }

    // Règle
    if (pos.y < toolbarH + rulerH)
    {
        if (e.mods.isPopupMenu() || e.mods.isMiddleButtonDown()) { drag = Drag::pan; panStartMouse = pos; panStartBeats = scrollBeats; panStartY = scrollY; return; }
        if (! s.isSongMode()) s.setSongMode (true);    // cliquer dans la playlist = jouer le morceau
        rulerA = rulerB = snapFloor (xToBeat (pos.x));
        drag = Drag::ruler;
        return;
    }

    if (! gridArea().contains (pos)) return;
    const double beat = xToBeat (pos.x);
    const int lane = laneAt (pos.y);

    // Déplacer la vue : clic molette, ou Ctrl + clic droit
    if (e.mods.isMiddleButtonDown() || (e.mods.isPopupMenu() && cmd (e.mods)))
    {
        drag = Drag::pan; panStartMouse = pos; panStartBeats = scrollBeats; panStartY = scrollY;
        return;
    }

    auto* c = clipAt (pos);
    if (e.mods.isPopupMenu() || tool == Tool::erase)
    {
        if (c != nullptr && e.mods.isPopupMenu() && e.mods.isShiftDown()) { clipMenu (*c); return; }
        proc.beginEdit();
        drag = Drag::erase;
        if (c != nullptr) { selection.erase (c->id); proc.deleteClip (c->id); }
        return;
    }
    if (tool == Tool::select || cmd (e.mods))
    {
        drag = Drag::marquee;
        marquee = { pos, pos };
        if (! e.mods.isShiftDown()) selection.clear();
        repaint();
        return;
    }
    if (tool == Tool::cut)
    {
        if (c != nullptr) cutClip (*c, snap (beat));
        return;
    }

    proc.beginEdit();
    if (c != nullptr)
    {
        if (selection.count (c->id) == 0) { if (! e.mods.isShiftDown()) selection.clear(); selection.insert (c->id); }
        s.setCurrentPattern (c->pat);
        dragClip = c->id;
        dragOriginals.clear();
        for (auto& id : selection)
            if (auto it = s.getClips().find (id); it != s.getClips().end()) dragOriginals[id] = it->second;
        dragStartBeat = beat;
        dragStartLane = lane;
        copying = e.mods.isShiftDown() && ! e.mods.isAltDown();
        drag = tool == Tool::draw && pos.x > clipBounds (*c).getRight() - 7 ? Drag::resize : Drag::move;
        if (copying && drag == Drag::move)
        {
            // Maj + glisser : on laisse les originaux et on déplace des copies
            std::map<juce::String, lh::Clip> copies;
            selection.clear();
            for (auto& [id, o] : dragOriginals)
            {
                auto cp = o;
                cp.id = s.newId();
                proc.setClip (cp);
                copies[cp.id] = cp;
                selection.insert (cp.id);
                if (id == dragClip) dragClip = cp.id;
            }
            dragOriginals = copies;
        }
        repaint();
        return;
    }

    // Vide : on pose le pattern en cours
    selection.clear();
    const auto pat = s.getCurrentPattern();
    const double start = snapFloor (beat);
    const auto id = placeClip (pat, lane, start);
    if (tool == Tool::paint)
    {
        drag = Drag::paint;
        paintLane = lane;
        paintNext = start + s.patternLength (pat);
    }
    else
    {
        selection.insert (id);
        dragClip = id;
        dragOriginals.clear();
        if (auto it = s.getClips().find (id); it != s.getClips().end()) dragOriginals[id] = it->second;
        dragStartBeat = beat;
        dragStartLane = lane;
        drag = Drag::move;
    }
    repaint();
}

void PlaylistView::mouseDrag (const juce::MouseEvent& e)
{
    auto& s = proc.getSession();
    const auto pos = e.getPosition();
    hover = pos;
    const double beat = xToBeat (pos.x);
    switch (drag)
    {
        case Drag::pan:
            scrollBeats = juce::jmax (0.0, panStartBeats - (pos.x - panStartMouse.x) / pxPerBeat);
            scrollY = juce::jmax (0, panStartY - (pos.y - panStartMouse.y));
            updateScrollBars();
            repaint();
            break;
        case Drag::ruler:
        case Drag::rulerLoop:
            rulerB = snap (beat);
            if (std::abs (rulerB - rulerA) > 1.0e-6) drag = Drag::rulerLoop;
            repaint();
            break;
        case Drag::pickerDrag:
            repaint();
            break;
        case Drag::marquee:
        {
            marquee = juce::Rectangle<int> (e.getMouseDownPosition(), pos);
            for (auto& [id, c] : s.getClips())
                if (clipBounds (c).intersects (marquee)) selection.insert (id);
            repaint();
            break;
        }
        case Drag::erase:
            if (auto* c = clipAt (pos)) { selection.erase (c->id); proc.deleteClip (c->id); repaint(); }
            break;
        case Drag::paint:
        {
            const auto pat = s.getCurrentPattern();
            const double L = s.patternLength (pat);
            while (beat >= paintNext && L > 0.0)
            {
                placeClip (pat, paintLane, paintNext);
                paintNext += L;
            }
            repaint();
            break;
        }
        case Drag::move:
        {
            double dB = snap (beat - dragStartBeat + (dragOriginals.count (dragClip) ? dragOriginals[dragClip].start : 0.0))
                      - (dragOriginals.count (dragClip) ? dragOriginals[dragClip].start : 0.0);
            if (e.mods.isAltDown() || ! snapOn) dB = beat - dragStartBeat;
            int dL = laneAt (pos.y) - dragStartLane;
            for (auto& [id, o] : dragOriginals) { dB = juce::jmax (dB, -o.start); dL = juce::jmax (dL, -o.lane); }
            for (auto& [id, o] : dragOriginals)
            {
                auto c = o;
                c.start = o.start + dB;
                c.lane = o.lane + dL;
                auto it = s.getClips().find (id);
                if (it != s.getClips().end() && (std::abs (it->second.start - c.start) > 1.0e-9 || it->second.lane != c.lane))
                    proc.setClip (c);
            }
            repaint();
            break;
        }
        case Drag::resize:
        {
            const double dB = (e.mods.isAltDown() || ! snapOn) ? beat - dragStartBeat : snap (beat) - snap (dragStartBeat);
            for (auto& [id, o] : dragOriginals)
            {
                auto c = o;
                c.len = juce::jmax (snapOn && ! e.mods.isAltDown() ? snapBeats : 0.25, o.len + dB);
                auto it = s.getClips().find (id);
                if (it != s.getClips().end() && std::abs (it->second.len - c.len) > 1.0e-9) proc.setClip (c);
            }
            repaint();
            break;
        }
        case Drag::none:
            break;
    }
}

void PlaylistView::mouseUp (const juce::MouseEvent& e)
{
    auto& s = proc.getSession();
    const auto pos = e.getPosition();
    if (drag == Drag::pickerDrag && gridArea().contains (pos))
    {
        const auto id = placeClip (dragPattern, laneAt (pos.y), snapFloor (xToBeat (pos.x)));
        selection = { id };
        if (! s.isSongMode()) s.setSongMode (true);
    }
    else if (drag == Drag::ruler)
        proc.locate (rulerA);
    else if (drag == Drag::rulerLoop)
    {
        const double a = juce::jmin (rulerA, rulerB), len = std::abs (rulerB - rulerA);
        if (len > 0.2) { proc.setRegion (a, len, true); proc.locate (a); }
    }
    if (drag == Drag::move || drag == Drag::resize || drag == Drag::erase || drag == Drag::paint)
        proc.endEdit();
    drag = Drag::none;
    dragOriginals.clear();
    updateScrollBars();
    repaint();
}

void PlaylistView::mouseDoubleClick (const juce::MouseEvent& e)
{
    const auto pos = e.getPosition();
    if (pos.x < pickerW)
    {
        const int row = patternRowAt (pos);
        if (row >= 0) renamePattern (proc.getSession().patternList()[(size_t) row]->id);
        return;
    }
    if (pos.x < pickerW + headerW)
    {
        if (pos.y > toolbarH + rulerH && pos.x < pickerW + headerW - 28) renameLane (laneAt (pos.y));
        return;
    }
    if (pos.y < toolbarH + rulerH && pos.y > toolbarH)
    {
        proc.setRegion (proc.getRegionStart(), proc.getRegionLength(), false);
        repaint();
        return;
    }
    if (auto* c = clipAt (pos))
        if (onOpenPattern) onOpenPattern (c->pat);
}

void PlaylistView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    hover = e.getPosition();
    if (e.x < pickerW) return;
    if (cmd (e.mods)) { zoomBy (w.deltaY > 0 ? 1.15 : 1.0 / 1.15); return; }
    if (e.mods.isAltDown())
    {
        laneH = juce::jlimit (20, 120, laneH + (w.deltaY > 0 ? 3 : -3));
        updateScrollBars();
        repaint();
        return;
    }
    const float dx = e.mods.isShiftDown() ? w.deltaY : w.deltaX, dy = e.mods.isShiftDown() ? 0.0f : w.deltaY;
    scrollBeats = juce::jmax (0.0, scrollBeats - dx * 240.0 / pxPerBeat);
    scrollY = juce::jlimit (0, juce::jmax (0, numLanes() * laneH - gridArea().getHeight()), scrollY - (int) (dy * 240.0f));
    updateScrollBars();
    repaint();
}

void PlaylistView::mouseMagnify (const juce::MouseEvent& e, float scale)
{
    hover = e.getPosition();
    zoomBy (scale);
}

//==============================================================================
void PlaylistView::selectAll()
{
    selection.clear();
    for (auto& [id, c] : proc.getSession().getClips()) selection.insert (id);
    repaint();
}

void PlaylistView::deleteSelection()
{
    proc.beginEdit();
    for (auto& id : selection) proc.deleteClip (id);
    proc.endEdit();
    selection.clear();
    repaint();
}

void PlaylistView::duplicateSelection()
{
    auto& s = proc.getSession();
    if (selection.empty()) return;
    double a = 1.0e9, b = 0.0;
    std::vector<lh::Clip> sel;
    for (auto& id : selection)
        if (auto it = s.getClips().find (id); it != s.getClips().end())
        {
            sel.push_back (it->second);
            a = juce::jmin (a, it->second.start);
            b = juce::jmax (b, it->second.start + it->second.len);
        }
    const double span = std::ceil ((b - a) / 4.0 - 1.0e-6) * 4.0;
    proc.beginEdit();
    selection.clear();
    for (auto c : sel)
    {
        c.id = s.newId();
        c.start += span;
        proc.setClip (c);
        selection.insert (c.id);
    }
    proc.endEdit();
    repaint();
}

void PlaylistView::copySelection()
{
    auto& cb = clipboard();
    cb.clear();
    for (auto& id : selection)
        if (auto it = proc.getSession().getClips().find (id); it != proc.getSession().getClips().end()) cb.push_back (it->second);
}

void PlaylistView::paste()
{
    auto& cb = clipboard();
    if (cb.empty()) return;
    double a = 1.0e9;
    for (auto& c : cb) a = juce::jmin (a, c.start);
    const double at = gridArea().contains (hover) ? snapFloor (xToBeat (hover.x)) : snapFloor (proc.getDisplayBeat());
    proc.beginEdit();
    selection.clear();
    for (auto c : cb)
    {
        c.id = proc.getSession().newId();
        c.start = at + (c.start - a);
        proc.setClip (c);
        selection.insert (c.id);
    }
    proc.endEdit();
    repaint();
}

bool PlaylistView::keyPressed (const juce::KeyPress& k)
{
    const auto m = k.getModifiers();
    const int code = k.getKeyCode();
    const auto ch = juce::CharacterFunctions::toLowerCase (k.getTextCharacter());
    auto is = [&] (char letter) { return cmd (m) && (ch == (juce::juce_wchar) letter || code == juce::CharacterFunctions::toUpperCase ((juce::juce_wchar) letter) || code == letter); };
    if (is ('a')) { selectAll(); return true; }
    if (is ('c')) { copySelection(); return true; }
    if (is ('x')) { copySelection(); deleteSelection(); return true; }
    if (is ('v')) { paste(); return true; }
    if (is ('b') || is ('d')) { duplicateSelection(); return true; }
    if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey) { deleteSelection(); return true; }
    if (code == juce::KeyPress::escapeKey) { selection.clear(); repaint(); return true; }
    if (code == juce::KeyPress::pageUpKey)   { zoomBy (1.25); return true; }
    if (code == juce::KeyPress::pageDownKey) { zoomBy (0.8); return true; }
    if (m.isAltDown() && (code == 'N' || ch == 'n')) { snapOn = ! snapOn; repaint(); return true; }
    if (! cmd (m) && ! m.isAltDown())
    {
        if (ch == 'p') { setTool (Tool::draw); return true; }
        if (ch == 'b') { setTool (Tool::paint); return true; }
        if (ch == 'c') { setTool (Tool::cut); return true; }
        if (ch == 'd') { setTool (Tool::erase); return true; }
        if (ch == 'e') { setTool (Tool::select); return true; }
    }
    return false;
}

//==============================================================================
void PlaylistView::colourMenu (std::function<void (juce::uint32)> apply, juce::Component* target, juce::Colour current)
{
    // Palette : nuancier, récentes, sur mesure ; « automatique » remet la couleur par défaut
    const auto at = juce::Rectangle<int> (10, 10).withCentre (juce::Desktop::getMousePosition());
    ColourPalette::show (current, [apply] (juce::Colour c) { apply (c.isTransparent() ? 0u : c.getARGB()); },
                         target != nullptr ? *target : *this, true, at, true);
}

void PlaylistView::renamePattern (const juce::String& id)
{
    auto& s = proc.getSession();
    auto* aw = new juce::AlertWindow ("Renommer le pattern", {}, juce::MessageBoxIconType::NoIcon, this);
    aw->addTextEditor ("name", s.patternName (id));
    aw->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    aw->addButton ("Annuler", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    aw->setLookAndFeel (&getLookAndFeel());
    aw->enterModalState (true, juce::ModalCallbackFunction::create ([this, aw, id, safe = juce::Component::SafePointer<PlaylistView> (this)] (int r)
    {
        const auto name = aw->getTextEditorContents ("name").trim();
        if (safe != nullptr && r == 1 && name.isNotEmpty())
            if (auto* p = proc.getSession().findPattern (id)) { auto q = *p; q.name = name; proc.getSession().setPattern (q); }
    }), true);
}

void PlaylistView::renameLane (int lane)
{
    auto& s = proc.getSession();
    lh::Lane l;
    if (auto it = s.getLanes().find (lane); it != s.getLanes().end()) l = it->second;
    auto* aw = new juce::AlertWindow ("Renommer la piste", {}, juce::MessageBoxIconType::NoIcon, this);
    aw->addTextEditor ("name", l.name.isNotEmpty() ? l.name : "Piste " + juce::String (lane + 1));
    aw->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    aw->addButton ("Annuler", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    aw->setLookAndFeel (&getLookAndFeel());
    aw->enterModalState (true, juce::ModalCallbackFunction::create ([this, aw, lane, l, safe = juce::Component::SafePointer<PlaylistView> (this)] (int r) mutable
    {
        if (safe == nullptr || r != 1) return;
        l.name = aw->getTextEditorContents ("name").trim();
        proc.getSession().setLane (lane, l);
    }), true);
}

void PlaylistView::patternMenu (const juce::String& id)
{
    auto& s = proc.getSession();
    juce::PopupMenu m;
    m.addSectionHeader (s.patternName (id));
    m.addItem (1, "Ouvrir dans le piano roll");
    m.addItem (2, "Renommer");
    m.addItem (3, "Couleur...");
    m.addItem (4, u8 ("Cloner (copie indépendante)"));
    m.addItem (5, "Supprimer le pattern", s.getPatterns().size() > 1);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(),
                     [this, id, safe = juce::Component::SafePointer<PlaylistView> (this)] (int r)
    {
        if (safe == nullptr) return;
        auto& se = proc.getSession();
        if (r == 1 && onOpenPattern) onOpenPattern (id);
        if (r == 2) renamePattern (id);
        if (r == 3) colourMenu ([this, id] (juce::uint32 c)
        {
            if (auto* p = proc.getSession().findPattern (id)) { auto q = *p; q.colour = c; proc.getSession().setPattern (q); }
        }, this, se.patternColour (id));
        if (r == 4) se.setCurrentPattern (se.clonePattern (id));
        if (r == 5)
            juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "Supprimer le pattern ?",
                                                se.patternName (id) + u8 (" et toutes ses notes seront supprimés pour toute la room."),
                                                "Supprimer", "Annuler", this,
                                                juce::ModalCallbackFunction::create ([this, id, safe] (int ok)
                                                {
                                                    if (safe != nullptr && ok == 1) proc.getSession().deletePattern (id);
                                                }));
        repaint();
    });
}

void PlaylistView::clipMenu (const lh::Clip& clip)
{
    auto& s = proc.getSession();
    const auto c = clip;
    juce::PopupMenu m;
    m.addSectionHeader (s.patternName (c.pat));
    m.addItem (1, "Ouvrir dans le piano roll");
    m.addItem (2, "Rendre unique (Make unique)");
    m.addItem (3, "Renommer le pattern");
    m.addItem (4, "Couleur du pattern...");
    m.addItem (5, "Supprimer le clip");
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(),
                     [this, c, safe = juce::Component::SafePointer<PlaylistView> (this)] (int r)
    {
        if (safe == nullptr) return;
        auto& se = proc.getSession();
        if (r == 1 && onOpenPattern) onOpenPattern (c.pat);
        if (r == 2)
        {
            auto copy = c;
            copy.pat = se.clonePattern (c.pat);
            if (copy.pat.isNotEmpty()) { proc.setClip (copy); se.setCurrentPattern (copy.pat); }
        }
        if (r == 3) renamePattern (c.pat);
        if (r == 4) colourMenu ([this, pat = c.pat] (juce::uint32 col)
        {
            if (auto* p = proc.getSession().findPattern (pat)) { auto q = *p; q.colour = col; proc.getSession().setPattern (q); }
        }, this);
        if (r == 5) proc.deleteClip (c.id);
        repaint();
    });
}

void PlaylistView::laneMenu (int lane)
{
    auto& s = proc.getSession();
    lh::Lane l;
    if (auto it = s.getLanes().find (lane); it != s.getLanes().end()) l = it->second;
    juce::PopupMenu m;
    m.addItem (1, "Renommer");
    m.addItem (2, "Couleur...");
    m.addItem (3, l.muted ? u8 ("Réactiver la piste") : juce::String ("Couper la piste (mute)"));
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(),
                     [this, lane, l, safe = juce::Component::SafePointer<PlaylistView> (this)] (int r) mutable
    {
        if (safe == nullptr) return;
        if (r == 1) renameLane (lane);
        if (r == 2) colourMenu ([this, lane, l] (juce::uint32 c) mutable { l.colour = c; proc.getSession().setLane (lane, l); }, this);
        if (r == 3) { l.muted = ! l.muted; proc.getSession().setLane (lane, l); }
    });
}

//==============================================================================
namespace
{
    bool isSound (const juce::File& f)
    {
        const int k = lh::BrowserIndex::kindOf (f);
        return k == lh::BrowserIndex::samples || k == lh::BrowserIndex::audio;
    }
}

bool PlaylistView::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
        if (f.endsWithIgnoreCase (".mid") || f.endsWithIgnoreCase (".midi") || isSound (juce::File (f))) return true;
    return false;
}

juce::String PlaylistView::dropAudio (const juce::File& f, juce::Point<int> p)
{
    int lane = 0;
    double beat = 0.0;
    if (gridArea().contains (p)) { lane = laneAt (p.y); beat = snapFloor (xToBeat (p.x)); }
    else for (auto& [id, c] : proc.getSession().getClips()) lane = juce::jmax (lane, c.lane + 1);
    juce::String err;
    const auto pat = proc.addAudioClip (f, lane, beat, err);
    if (err.isNotEmpty()) juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "localHeart", err);
    repaint();
    return pat;
}

bool PlaylistView::isInterestedInDragSource (const SourceDetails& d)
{
    if (lh::dnd::patternOf (d.description).isNotEmpty()) return true;
    const auto f = lh::dnd::fileOf (d.description);
    return isSound (f) || f.hasFileExtension ("mid;midi");
}

void PlaylistView::itemDragMove (const SourceDetails& d)
{
    hover = d.localPosition;
    dndPattern = lh::dnd::patternOf (d.description);
    repaint();
}

void PlaylistView::itemDragExit (const SourceDetails&)
{
    dndPattern = {};
    hover = { -1, -1 };
    repaint();
}

void PlaylistView::itemDropped (const SourceDetails& d)
{
    dndPattern = {};
    const auto p = d.localPosition;
    if (const auto pat = lh::dnd::patternOf (d.description); pat.isNotEmpty())
    {
        if (gridArea().contains (p)) placeClip (pat, laneAt (p.y), snapFloor (xToBeat (p.x)));
    }
    else if (const auto f = lh::dnd::fileOf (d.description); isSound (f)) dropAudio (f, p);
    else if (f.hasFileExtension ("mid;midi")) filesDropped ({ f.getFullPathName() }, p.x, p.y);
    repaint();
}

void PlaylistView::filesDropped (const juce::StringArray& files, int x, int y)
{
    // Un MIDI lâché dans la playlist : nouveau pattern avec ses notes (piste ouverte), posé là
    auto& s = proc.getSession();
    for (auto& f : files)
    {
        if (isSound (juce::File (f))) { dropAudio (juce::File (f), { x, y }); continue; }
        lh::MidiItem item;
        juce::String err;
        if (! lh::importMidiFile (juce::File (f), item, err)) continue;
        const auto pat = s.addPattern();
        if (auto* p = s.findPattern (pat)) { auto q = *p; q.name = juce::File (f).getFileNameWithoutExtension(); s.setPattern (q); }
        s.setCurrentPattern (pat);
        proc.insertNotes (item.notes, 0.0, item.beats);
        if (gridArea().contains (x, y)) placeClip (pat, laneAt (y), snapFloor (xToBeat (x)));
    }
    repaint();
}
