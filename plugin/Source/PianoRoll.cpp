#include "PianoRoll.h"
#include "MidiImport.h"
#include <map>

using namespace theme;

namespace
{
    juce::String u8 (const char* s) { return juce::String::fromUTF8 (s); }
    bool isBlackKey (int p) { auto k = p % 12; return k == 1 || k == 3 || k == 6 || k == 8 || k == 10; }
    juce::String noteName (int p)
    {
        static const char* n[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        return juce::String (n[p % 12]) + juce::String (p / 12 - 1);
    }
    bool cmd (const juce::ModifierKeys& m) { return m.isCommandDown() || m.isCtrlDown(); }
}

std::vector<lh::Note>& SharedPianoRoll::clipboard()
{
    static std::vector<lh::Note> c;   // partagé entre toutes les pistes de ce FL
    return c;
}

SharedPianoRoll::SharedPianoRoll (LocalHeartProcessor& p) : proc (p)
{
    setWantsKeyboardFocus (true);
    setMouseClickGrabsKeyboardFocus (true);
    updateSize();
}

//==============================================================================
double SharedPianoRoll::pxPerBeat() const
{
    const double L = proc.getTrack().loopBeats;
    return juce::jmax (4.0, (fitWidth - keysW) * zoomX / L);
}

int SharedPianoRoll::viewX() const
{
    if (auto* vp = viewport()) return vp->getViewPositionX();
    return 0;
}

void SharedPianoRoll::updateSize()
{
    const double L = proc.getTrack().loopBeats;
    const int w = juce::jmax (fitWidth, (int) std::ceil (keysW + L * pxPerBeat()) + 1);
    setSize (w, 128 * rowH);
}

void SharedPianoRoll::zoomBy (double factor, double anchorX)
{
    auto* vp = viewport();
    const double beat = xToBeat (anchorX);
    const double screenOffset = anchorX - viewX();
    zoomX = juce::jlimit (1.0, 24.0, zoomX * factor);
    updateSize();
    if (vp != nullptr)
        vp->setViewPosition (juce::roundToInt (beatToX (beat) - screenOffset), vp->getViewPositionY());
    repaint();
    if (onViewChanged) onViewChanged();
}

void SharedPianoRoll::zoomRows (int delta, double anchorY)
{
    auto* vp = viewport();
    const double pitchF = 127.0 - anchorY / rowH;
    const double screenOffset = anchorY - (vp != nullptr ? vp->getViewPositionY() : 0);
    rowH = juce::jlimit (7, 30, rowH + delta);
    updateSize();
    if (vp != nullptr)
        vp->setViewPosition (vp->getViewPositionX(), juce::roundToInt ((127.0 - pitchF) * rowH - screenOffset));
    repaint();
    if (onViewChanged) onViewChanged();
}

void SharedPianoRoll::animate()
{
    // Tête de lecture : deux fines bandes (ancienne et nouvelle position)
    const int x = proc.isPlaying() ? (int) beatToX (proc.getDisplayBeat()) : -1000;
    if (x != lastPlayX)
    {
        auto* vp = viewport();
        const int y0 = vp != nullptr ? vp->getViewPositionY() : 0;
        const int h = vp != nullptr ? vp->getViewHeight() : getHeight();
        if (lastPlayX > -1000) repaint (lastPlayX - 2, y0, 6, h);
        if (x > -1000) repaint (x - 2, y0, 6, h);
        lastPlayX = x;
    }

    // Souris des autres
    auto& s = proc.getSession();
    std::map<juce::String, juce::Rectangle<int>> now;
    for (auto& [id, u] : s.getUsers())
    {
        if (id == s.getMyId() || ! u.hasCursor || u.track != proc.getTrackId()) continue;
        const int cx = (int) beatToX (u.cursorBeat), cy = (int) ((127.0 - u.cursorPitch) * rowH);
        now[id] = { cx - 4, cy - 4, 170, 44 };
    }
    for (auto& [id, r] : lastCursorRects)
        if (now.find (id) == now.end() || now[id] != r) repaint (r);
    for (auto& [id, r] : now)
        if (lastCursorRects.find (id) == lastCursorRects.end() || lastCursorRects[id] != r) repaint (r);
    lastCursorRects = now;

    // Touche du clavier allumée
    const int lit = proc.getAuditionPitch();
    if (lit != lastKeyLit)
    {
        repaint (viewX(), 0, keysW, getHeight());
        lastKeyLit = lit;
    }
}

void SharedPianoRoll::fit()
{
    zoomX = 1.0;
    updateSize();
    if (auto* vp = viewport()) vp->setViewPosition (0, vp->getViewPositionY());
    repaint();
    if (onViewChanged) onViewChanged();
}

const lh::Note* SharedPianoRoll::noteAt (juce::Point<int> pt) const
{
    if (inKeyboard (pt.x)) return nullptr;
    auto& t = proc.getTrack();
    const int pitch = yToPitch (pt.y);
    const double b = xToBeat (pt.x);
    const lh::Note* found = nullptr;
    for (auto& [id, n] : t.notes)
        if (n.pitch == pitch && b >= n.start && b < n.start + n.len)
            found = &n;
    return found;
}

//==============================================================================
void SharedPianoRoll::selectAll()
{
    selection.clear();
    for (auto& [id, n] : proc.getTrack().notes) selection.insert (id);
    repaint();
}

void SharedPianoRoll::copySelection()
{
    auto& notes = proc.getTrack().notes;
    std::vector<lh::Note> c;
    double minStart = 1.0e9;
    for (auto& id : selection)
        if (auto it = notes.find (id); it != notes.end())
        {
            c.push_back (it->second);
            minStart = juce::jmin (minStart, it->second.start);
        }
    if (c.empty()) return;
    for (auto& n : c) n.start -= minStart;
    clipboard() = c;
}

void SharedPianoRoll::cutSelection()
{
    copySelection();
    deleteSelection();
}

void SharedPianoRoll::deleteSelection()
{
    for (auto& id : selection) proc.deleteNote (id);
    selection.clear();
    repaint();
}

void SharedPianoRoll::paste (double atBeat)
{
    auto& c = clipboard();
    if (c.empty()) return;
    const double L = proc.getTrack().loopBeats;
    selection.clear();
    for (auto n : c)
    {
        n.start += atBeat;
        if (n.start >= L - 1.0e-6) continue;
        n.len = juce::jmin (n.len, L - n.start);
        n.id = proc.getSession().newId();
        n.by = proc.getSession().getMyId();
        proc.setNote (n);
        selection.insert (n.id);
    }
    repaint();
}

void SharedPianoRoll::pasteAtCursor()
{
    if (hover.x >= 0 && ! inKeyboard (hover.x))
        paste (juce::jmax (0.0, snap (xToBeat (hover.x))));
    else
    {
        // Pas de souris dans le piano roll : juste après la sélection, sinon au début
        double end = 0.0;
        for (auto& id : selection)
            if (auto it = proc.getTrack().notes.find (id); it != proc.getTrack().notes.end())
                end = juce::jmax (end, it->second.start + it->second.len);
        paste (snapNear (end));
    }
}

void SharedPianoRoll::duplicateSelection()
{
    // Comme Ctrl+B dans FL : rien de sélectionné = tout le motif ; on colle juste à la suite
    if (selection.empty()) selectAll();
    auto& notes = proc.getTrack().notes;
    double s = 1.0e9, e = 0.0;
    for (auto& id : selection)
        if (auto it = notes.find (id); it != notes.end())
        {
            s = juce::jmin (s, it->second.start);
            e = juce::jmax (e, it->second.start + it->second.len);
        }
    if (e <= s) return;
    const double unit = (e - s) >= 4.0 - 1.0e-6 ? 4.0 : 1.0;     // une mesure, sinon un temps
    const double startAligned = std::floor (s / unit + 1.0e-6) * unit;
    const double len = std::ceil ((e - startAligned) / unit - 1.0e-6) * unit;

    // La boucle s'agrandit si la copie dépasse (jusqu'à 8 mesures)
    const double needed = startAligned + 2.0 * len;
    double L = proc.getTrack().loopBeats;
    if (needed > L + 1.0e-6 && L < 32.0)
    {
        while (L < needed && L < 32.0) L *= 2.0;
        proc.setLoopBeats (L);
        updateSize();
    }
    copySelection();
    paste (startAligned + len + (s - startAligned));
}

void SharedPianoRoll::moveSelection (double dB, int dP)
{
    const double L = proc.getTrack().loopBeats;
    auto& notes = proc.getTrack().notes;
    std::vector<lh::Note> moved;
    for (auto& id : selection)
        if (auto it = notes.find (id); it != notes.end())
        {
            auto n = it->second;
            n.start = juce::jlimit (0.0, L - gridBeats, n.start + dB);
            n.pitch = juce::jlimit (0, 127, n.pitch + dP);
            moved.push_back (n);
        }
    for (auto& n : moved) proc.setNote (n);
    if (moved.size() == 1) proc.auditionNote (moved[0].pitch);
    repaint();
}

void SharedPianoRoll::scaleAll (double f)
{
    const double L = proc.getTrack().loopBeats;
    auto notes = proc.getTrack().notes; // copie : on modifie pendant le parcours
    const bool onlySel = ! selection.empty();
    double origin = 1.0e9;
    for (auto& [id, n] : notes) if (! onlySel || selection.count (id)) origin = juce::jmin (origin, n.start);
    if (origin > 1.0e8) return;
    if (! onlySel) origin = 0.0;

    for (auto& [id, n] : notes)
    {
        if (onlySel && selection.count (id) == 0) continue;
        const double s = origin + (n.start - origin) * f;
        if (s >= L - 1.0e-6) { proc.deleteNote (id); selection.erase (id); continue; }
        lh::Note m = n;
        m.start = s;
        m.len = juce::jlimit (1.0 / 64.0, L - s, n.len * f);
        proc.setNote (m);
    }
    repaint();
}

void SharedPianoRoll::insertMidi (const juce::String& midiId, double atBeat)
{
    for (auto& m : proc.getSession().getMidiLibrary())
        if (m.id == midiId)
        {
            proc.insertNotes (m.notes, atBeat, m.beats);
            updateSize();
            repaint();
            return;
        }
}

void SharedPianoRoll::importMidiFiles (const juce::StringArray& files, double atBeat, bool insert)
{
    for (auto& f : files)
    {
        lh::MidiItem item;
        juce::String err;
        if (! lh::importMidiFile (juce::File (f), item, err))
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "localHeart",
                                                    juce::File (f).getFileName() + " : " + err);
            continue;
        }
        proc.getSession().addMidi (item);   // dans la bibliothèque de la room (les autres le voient)
        if (insert)
        {
            proc.insertNotes (item.notes, atBeat, item.beats);
            updateSize();
        }
    }
    repaint();
}

//==============================================================================
void SharedPianoRoll::paintKeyboard (juce::Graphics& g, juce::Rectangle<int> clip)
{
    const int x0 = viewX();
    if (clip.getRight() < x0 || clip.getX() > x0 + keysW) return;   // rien à redessiner
    const int active = proc.getAuditionPitch();
    const int hoverPitch = hover.x >= 0 && inKeyboard (hover.x) ? yToPitch (hover.y) : -1;

    g.setColour (juce::Colour (0xff0d0e10));
    g.fillRect (x0, clip.getY(), keysW, clip.getHeight());

    // Touches blanches en ivoire vieilli : 7 par octave sur la hauteur de 12 demi-tons
    static const int whitePitch[] = { 0, 2, 4, 5, 7, 9, 11 };
    juce::Random grain (7);
    for (int oct = 0; oct <= 10; ++oct)
    {
        const int base = oct * 12;
        const float yBottom = (float) (pitchToY (base) + rowH);
        const float h = 12.0f * rowH / 7.0f;
        for (int k = 0; k < 7; ++k)
        {
            const int p = base + whitePitch[k];
            if (p > 127) break;
            juce::Rectangle<float> r ((float) x0, yBottom - (k + 1) * h, (float) keysW - 1.0f, h);
            if (r.getBottom() < clip.getY() || r.getY() > clip.getBottom()) continue;

            const bool lit = p == active || p == hoverPitch;
            // ivoire légèrement différent d'une touche à l'autre, comme un vieux piano
            juce::ignoreUnused (grain);
            juce::ColourGradient grad (lit ? accent().darker (0.25f) : juce::Colour (0xffc9ccd1), r.getX(), 0.0f,
                                       lit ? accent().brighter (0.3f) : juce::Colour (0xfffafbfc), r.getX() + keysW * 0.8f, 0.0f, false);
            g.setGradientFill (grad);
            g.fillRoundedRectangle (r.reduced (0.0f, 0.5f).withLeft (r.getX() - 4.0f), 3.0f);

            g.setColour (juce::Colour (0xff7d838c));
            g.drawHorizontalLine ((int) r.getBottom(), r.getX(), r.getRight());
            g.setColour (juce::Colours::black.withAlpha (0.10f));
            g.fillRect (r.withTop (r.getBottom() - 3.0f));

            if (whitePitch[k] == 0)
            {
                g.setColour (lit ? juce::Colours::black : juce::Colour (0xff6a717b));
                g.setFont (font (9.5f, 600));
                g.drawText (noteName (p), r.withTrimmedRight (6.0f), juce::Justification::centredRight);
            }
        }
    }

    // Touches noires (ébène), plus courtes, ombre + reflet
    for (int p = 0; p < 128; ++p)
    {
        if (! isBlackKey (p)) continue;
        const int y = pitchToY (p);
        if (y + rowH < clip.getY() || y > clip.getBottom()) continue;
        juce::Rectangle<float> r ((float) x0, (float) y + 1.0f, keysW * 0.6f, (float) rowH - 2.0f);
        const bool lit = p == active || p == hoverPitch;

        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillRect (r.translated (1.5f, 1.5f));
        juce::ColourGradient grad (lit ? accent().darker (0.4f) : juce::Colour (0xff060708), r.getX(), 0.0f,
                                   lit ? accent() : juce::Colour (0xff353a42), r.getRight(), 0.0f, false);
        g.setGradientFill (grad);
        g.fillRoundedRectangle (r.withLeft (r.getX() - 3.0f), 2.5f);
        g.setColour (juce::Colours::white.withAlpha (lit ? 0.35f : 0.16f));
        g.fillRoundedRectangle (r.getRight() - 9.0f, r.getY() + 2.0f, 5.0f, r.getHeight() - 4.0f, 2.0f);
    }

    g.setColour (juce::Colours::black);
    g.fillRect (x0 + keysW - 2, clip.getY(), 2, clip.getHeight());
}

void SharedPianoRoll::paint (juce::Graphics& g)
{
    auto& t = proc.getTrack();
    auto& session = proc.getSession();
    const double L = t.loopBeats;
    const int w = getWidth();
    auto clip = g.getClipBounds();

    // Rangées (un peu transparentes : l'arrière-plan choisi peut se voir)
    for (int p = 0; p < 128; ++p)
    {
        const int y = pitchToY (p);
        if (y + rowH < clip.getY() || y > clip.getBottom()) continue;
        g.setColour (isBlackKey (p) ? juce::Colour (0xe0131519) : juce::Colour (0xe01b1e23));
        g.fillRect (keysW, y, w - keysW, rowH);
        g.setColour (p % 12 == 0 ? juce::Colour (0xff3a414b) : juce::Colour (0x50000000));
        g.drawHorizontalLine (y + rowH - 1, (float) keysW, (float) w);
    }

    // Grille
    const double endX = beatToX (L);
    for (double b = 0.0; b <= L + 1.0e-6; b += gridBeats)
    {
        const int x = (int) beatToX (b);
        if (x < clip.getX() - 2 || x > clip.getRight() + 2) continue;
        const bool bar = std::fmod (b, 4.0) < 1.0e-6;
        const bool beat = std::fmod (b, 1.0) < 1.0e-6;
        g.setColour (bar ? juce::Colour (0xff48505c) : beat ? juce::Colour (0xff2a2f37) : juce::Colour (0xff20242a));
        g.fillRect (x, clip.getY(), bar ? 2 : 1, clip.getHeight());
    }
    if (endX < w) { g.setColour (juce::Colour (0xc0000000)); g.fillRect ((int) endX + 2, clip.getY(), w - (int) endX, clip.getHeight()); }

    // Zone de boucle : on assombrit ce qui est en dehors
    if (proc.isRegionOn())
    {
        const float rx0 = (float) beatToX (proc.getRegionStart());
        const float rx1 = (float) beatToX (proc.getRegionStart() + proc.getRegionLength());
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillRect ((float) keysW, (float) clip.getY(), rx0 - keysW, (float) clip.getHeight());
        g.fillRect (rx1, (float) clip.getY(), (float) endX - rx1, (float) clip.getHeight());
        g.setColour (accent().withAlpha (0.6f));
        g.fillRect (rx0, (float) clip.getY(), 1.5f, (float) clip.getHeight());
        g.fillRect (rx1 - 1.5f, (float) clip.getY(), 1.5f, (float) clip.getHeight());
    }

    // Notes (couleur = auteur), sélection soulignée
    for (auto& [id, n] : t.notes)
    {
        juce::Rectangle<float> r ((float) beatToX (n.start) + 1.0f, (float) pitchToY (n.pitch) + 1.0f,
                                  (float) (beatToX (n.start + n.len) - beatToX (n.start)) - 1.0f, (float) rowH - 2.0f);
        if (! r.toNearestInt().intersects (clip)) continue;
        const bool sel = selection.count (id) > 0;
        auto c = colourForUser ? colourForUser (n.by) : text;
        if (sel) c = accent().brighter (0.35f);

        const float rad = juce::jmin (4.0f, r.getHeight() * 0.35f);
        juce::ColourGradient grad (c.brighter (0.25f), 0.0f, r.getY(), c.darker (0.3f), 0.0f, r.getBottom(), false);
        g.setGradientFill (grad);
        g.fillRoundedRectangle (r, rad);
        g.setColour (juce::Colours::white.withAlpha (0.35f));
        g.fillRoundedRectangle (r.reduced (2.0f, 0.0f).withHeight (juce::jmax (1.0f, r.getHeight() * 0.3f)).translated (0.0f, 1.0f), rad * 0.6f);
        g.setColour (sel ? juce::Colours::white : juce::Colours::black.withAlpha (0.75f));
        g.drawRoundedRectangle (r, rad, sel ? 1.6f : 1.0f);
        if (n.rep > 0)   // note répétée : on montre les coupures
        {
            g.setColour (juce::Colours::black.withAlpha (0.55f));
            for (int k = 1; k <= n.rep; ++k)
                g.fillRect (r.getX() + r.getWidth() * k / (n.rep + 1.0f) - 1.0f, r.getY() + 2.0f, 2.0f, r.getHeight() - 4.0f);
        }
        if (r.getWidth() > 30.0f && rowH >= 11)
        {
            g.setColour (juce::Colours::black.withAlpha (0.65f));
            g.setFont (font (juce::jmin (10.0f, rowH - 3.0f), 600));
            g.drawText (noteName (n.pitch), r.withTrimmedLeft (6.0f), juce::Justification::centredLeft, false);
        }
    }

    // Aperçus des outils
    if (hover.x >= 0 && ! inKeyboard (hover.x) && drag == Drag::none)
    {
        if (auto* n = noteAt (hover))
        {
            const float y = (float) pitchToY (n->pitch);
            if (tool == Tool::cut)
            {
                const double at = snapNear (xToBeat (hover.x));
                if (at > n->start + 1.0e-6 && at < n->start + n->len - 1.0e-6)
                {
                    g.setColour (warn);
                    g.fillRect ((float) beatToX (at) - 1.0f, y - 4.0f, 2.0f, (float) rowH + 8.0f);
                }
            }
            else if (tool == Tool::chop)
            {
                g.setColour (warn);
                for (double b = n->start + gridBeats; b < n->start + n->len - 1.0e-6; b += gridBeats)
                    g.fillRect ((float) beatToX (b) - 0.5f, y, 1.5f, (float) rowH);
            }
        }
    }

    if (drag == Drag::marquee)
    {
        g.setColour (accent().withAlpha (0.12f));
        g.fillRect (marquee);
        g.setColour (accent().withAlpha (0.8f));
        g.drawRect (marquee, 1);
    }

    if (drag == Drag::stretchAll)
    {
        g.setColour (accent().withAlpha (0.8f));
        g.setFont (lcdFont (20.0f));
        g.drawText (u8 ("\xc3\x97") + juce::String (stretchFactor, 2), hover.x + 12, hover.y - 22, 90, 18,
                    juce::Justification::centredLeft);
    }

    // Tête de lecture
    if (proc.isPlaying())
    {
        g.setColour (text.withAlpha (0.85f));
        g.fillRect ((float) beatToX (proc.getDisplayBeat()), (float) clip.getY(), 1.5f, (float) clip.getHeight());
    }

    // Souris des autres
    for (auto& [id, u] : session.getUsers())
    {
        if (id == session.getMyId() || ! u.hasCursor || u.track != proc.getTrackId()) continue;
        const auto c = colourForUser ? colourForUser (id) : u.colour;
        const float x = (float) beatToX (u.cursorBeat);
        const float y = (float) ((127.0 - u.cursorPitch) * rowH);
        juce::Path arrow;
        arrow.startNewSubPath (x, y);
        arrow.lineTo (x, y + 16.0f);
        arrow.lineTo (x + 4.5f, y + 12.0f);
        arrow.lineTo (x + 11.0f, y + 12.0f);
        arrow.closeSubPath();
        g.setColour (c);
        g.fillPath (arrow);
        g.setColour (juce::Colours::black);
        g.strokePath (arrow, juce::PathStrokeType (1.0f));

        auto f = caps (12.0f);
        const float tw = (float) juce::GlyphArrangement::getStringWidthInt (f, u.name) + 14.0f;
        juce::Rectangle<float> tag (x + 10.0f, y + 15.0f, tw, 17.0f);
        g.setColour (c);
        g.fillRoundedRectangle (tag, 8.5f);
        g.setColour (juce::Colours::black);
        g.drawRoundedRectangle (tag, 8.5f, 1.0f);
        g.setFont (f);
        g.drawText (u.name, tag, juce::Justification::centred);
    }

    paintKeyboard (g, clip);
}

//==============================================================================
void SharedPianoRoll::sendPresence (const juce::MouseEvent* e)
{
    auto& s = proc.getSession();
    if (e == nullptr)
    {
        s.setPresence ("Piste " + proc.getTrackId(), proc.getTrackId(), false, 0, 0);
        return;
    }
    const double b = juce::jmax (0.0, xToBeat (e->position.x));
    const double p = 127.0 - e->position.y / rowH;
    static const char* toolNames[] = { u8"Sélection", "Piano roll", "Coupe", "Chop", u8"Étire" };
    s.setPresence (u8 (toolNames[(int) tool]) + u8 (" \xc2\xb7 ") + proc.getTrackId(), proc.getTrackId(), true, b, p);
}

void SharedPianoRoll::mouseMove (const juce::MouseEvent& e)
{
    hover = e.getPosition();
    sendPresence (&e);
    auto* n = noteAt (e.getPosition());
    const bool edge = n != nullptr && std::abs (e.position.x - beatToX (n->start + n->len)) < 6.0;

    if (inKeyboard (e.x))                setMouseCursor (juce::MouseCursor::PointingHandCursor);
    else if (tool == Tool::select)       setMouseCursor (n != nullptr ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::CrosshairCursor);
    else if (tool == Tool::cut || tool == Tool::chop)
        setMouseCursor (n != nullptr ? juce::MouseCursor::CrosshairCursor : juce::MouseCursor::NormalCursor);
    else if (tool == Tool::stretch)      setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
    else setMouseCursor (edge ? juce::MouseCursor::LeftRightResizeCursor
                              : n != nullptr ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);

    // On ne redessine que ce qui change sous la souris (aperçu d'outil, touche survolée)
    if (tool == Tool::cut || tool == Tool::chop)
        repaint (juce::Rectangle<int> (0, e.y - rowH * 2, getWidth(), rowH * 4));
    const int keyPitch = inKeyboard (e.x) ? yToPitch (e.y) : -1;
    if (keyPitch != lastHoverKey)
    {
        repaint (viewX(), 0, keysW, getHeight());
        lastHoverKey = keyPitch;
    }
}

void SharedPianoRoll::mouseExit (const juce::MouseEvent&)
{
    hover = { -1, -1 };
    sendPresence (nullptr);
    repaint();
}

void SharedPianoRoll::splitNote (const lh::Note& n, double at)
{
    if (at <= n.start + 1.0e-6 || at >= n.start + n.len - 1.0e-6) return;
    lh::Note a = n, b = n;
    a.len = at - n.start;
    b.id = proc.getSession().newId();
    b.start = at;
    b.len = n.start + n.len - at;
    proc.setNote (a);
    proc.setNote (b);
}

void SharedPianoRoll::chopNote (const lh::Note& n)
{
    if (n.len <= gridBeats + 1.0e-6) return;
    lh::Note first = n;
    first.len = gridBeats;
    for (double s = n.start + gridBeats; s < n.start + n.len - 1.0e-6; s += gridBeats)
    {
        lh::Note piece = n;
        piece.id = proc.getSession().newId();
        piece.start = s;
        piece.len = juce::jmin (gridBeats, n.start + n.len - s);
        proc.setNote (piece);
    }
    proc.setNote (first);
}

void SharedPianoRoll::showContextMenu (double beat)
{
    juce::PopupMenu m;
    m.addItem (1, "Coller ici", ! clipboard().empty());
    m.addSeparator();
    m.addItem (2, "Copier", ! selection.empty());
    m.addItem (3, "Couper", ! selection.empty());
    m.addItem (4, "Dupliquer", ! selection.empty());
    m.addItem (5, "Supprimer", ! selection.empty());
    m.addSeparator();
    m.addItem (6, u8 ("Tout s\xc3\xa9lectionner"));
    m.addItem (7, u8 ("D\xc3\xa9s\xc3\xa9lectionner"), ! selection.empty());
    juce::Component::SafePointer<SharedPianoRoll> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options(), [safe, beat] (int r)
    {
        if (safe == nullptr) return;
        switch (r)
        {
            case 1: safe->paste (beat); break;
            case 2: safe->copySelection(); break;
            case 3: safe->cutSelection(); break;
            case 4: safe->duplicateSelection(); break;
            case 5: safe->deleteSelection(); break;
            case 6: safe->selectAll(); break;
            case 7: safe->clearSelection(); break;
            default: break;
        }
    });
}

void SharedPianoRoll::mouseDown (const juce::MouseEvent& e)
{
    hover = e.getPosition();
    grabKeyboardFocus();

    // Déplacer la vue : clic molette, ou Ctrl + clic droit
    if (e.mods.isMiddleButtonDown() || (e.mods.isPopupMenu() && cmd (e.mods)))
    {
        drag = Drag::pan;
        panStartMouse = e.getScreenPosition();
        if (auto* vp = viewport()) panStartView = vp->getViewPosition();
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
        return;
    }

    if (inKeyboard (e.x))   // clavier : on écoute la note
    {
        drag = Drag::keyboard;
        lastAuditionPitch = yToPitch (e.y);
        proc.auditionNote (lastAuditionPitch);
        return;
    }

    const lh::Note* hit = noteAt (e.getPosition());
    const bool hasNote = hit != nullptr;
    const lh::Note n = hasNote ? *hit : lh::Note();
    const double b = xToBeat (e.position.x);

    if (e.mods.isPopupMenu())
    {
        // Clic droit maintenu : efface toutes les notes survolées (comme FL)
        drag = Drag::erase;
        erasedSomething = false;
        if (hasNote) { repaintNote (n); proc.deleteNote (n.id); selection.erase (n.id); erasedSomething = true; }
        return;
    }

    // Rectangle de sélection : outil Sélection dans le vide, ou Ctrl + glisser
    if ((tool == Tool::select && ! hasNote) || (cmd (e.mods) && tool == Tool::draw))
    {
        if (! e.mods.isShiftDown()) selection.clear();
        drag = Drag::marquee;
        marquee = { e.x, e.y, 0, 0 };
        repaint();
        return;
    }

    switch (tool)
    {
        case Tool::cut:
            if (hasNote) { splitNote (n, snapNear (b)); proc.auditionNote (n.pitch); }
            repaint();
            return;
        case Tool::chop:
            if (hasNote) { chopNote (n); proc.auditionNote (n.pitch); }
            repaint();
            return;
        case Tool::stretch:
            if (hasNote) { dragNote = n; drag = Drag::resize; proc.auditionNote (n.pitch); }
            else { drag = Drag::stretchAll; stretchFrom = juce::jmax (gridBeats, b); stretchFactor = 1.0; }
            return;
        case Tool::select:
        case Tool::draw:
            break;
    }

    if (hasNote)
    {
        // Sélection : Maj ajoute / retire ; sinon la note seule (sauf si elle est déjà dans la sélection)
        if (e.mods.isShiftDown())
        {
            if (selection.count (n.id)) selection.erase (n.id); else selection.insert (n.id);
        }
        else if (selection.count (n.id) == 0)
        {
            selection.clear();
            selection.insert (n.id);
        }

        dragNote = n;
        if (tool == Tool::draw && std::abs (e.position.x - beatToX (n.start + n.len)) < 6.0)
            drag = Drag::resize;
        else
        {
            drag = Drag::move;
            dragStartBeat = b;
            dragStartPitch = n.pitch;
            lastDB = 0.0; lastDP = 0;
            dragOriginals.clear();
            for (auto& id : selection)
                if (auto it = proc.getTrack().notes.find (id); it != proc.getTrack().notes.end())
                    dragOriginals[id] = it->second;
        }
    }
    else
    {
        selection.clear();
        dragNote = lh::Note();
        dragNote.id = proc.getSession().newId();
        dragNote.pitch = yToPitch (e.y);
        dragNote.start = juce::jlimit (0.0, proc.getTrack().loopBeats - gridBeats, snap (b));
        dragNote.len = lastLen;
        dragNote.vel = 100;
        dragNote.by = proc.getSession().getMyId();
        proc.setNote (dragNote);
        selection.insert (dragNote.id);
        drag = Drag::move;
        dragStartBeat = b;
        dragStartPitch = dragNote.pitch;
        lastDB = 0.0; lastDP = 0;
        dragOriginals.clear();
        dragOriginals[dragNote.id] = dragNote;
    }
    lastAuditionPitch = dragNote.pitch;
    proc.auditionNote (dragNote.pitch);
    repaint();
}

void SharedPianoRoll::mouseDrag (const juce::MouseEvent& e)
{
    hover = e.getPosition();
    sendPresence (&e);

    if (drag == Drag::pan)
    {
        if (auto* vp = viewport())
            vp->setViewPosition (panStartView - (e.getScreenPosition() - panStartMouse));
        return;
    }
    if (drag == Drag::keyboard)
    {
        const int p = yToPitch (e.y);
        if (p != lastAuditionPitch) { lastAuditionPitch = p; proc.auditionNote (p); }
        return;
    }
    if (drag == Drag::erase)
    {
        if (auto* hit = noteAt (e.getPosition()))
        {
            const auto victim = *hit;
            repaintNote (victim);
            proc.deleteNote (victim.id);
            selection.erase (victim.id);
            erasedSomething = true;
        }
        return;
    }
    if (drag == Drag::marquee)
    {
        marquee = juce::Rectangle<int> (e.getMouseDownPosition(), e.getPosition());
        const double b0 = xToBeat (marquee.getX()), b1 = xToBeat (marquee.getRight());
        const int pTop = yToPitch (marquee.getY()), pBot = yToPitch (marquee.getBottom());
        if (! e.mods.isShiftDown()) selection.clear();
        for (auto& [id, n] : proc.getTrack().notes)
            if (n.pitch <= pTop && n.pitch >= pBot && n.start < b1 && n.start + n.len > b0)
                selection.insert (id);
        if (auto* vp = viewport()) vp->autoScroll (e.getEventRelativeTo (vp).x, e.getEventRelativeTo (vp).y, 20, 10);
        repaint();
        return;
    }
    if (drag == Drag::none) return;

    const double L = proc.getTrack().loopBeats;
    const double b = xToBeat (e.position.x);

    if (drag == Drag::stretchAll)
    {
        stretchFactor = juce::jlimit (0.125, 8.0, juce::jmax (gridBeats, b) / stretchFrom);
        stretchFactor = std::round (stretchFactor * 8.0) / 8.0;
        repaint();
        return;
    }

    if (drag == Drag::resize)
    {
        auto n = dragNote;
        n.len = juce::jlimit (gridBeats, L - n.start, snap (b - n.start + gridBeats * 0.5));
        if (n.len != dragNote.len) { repaintNote (dragNote); dragNote = n; proc.setNote (n); repaintNote (n); }
        return;
    }

    // Déplacement de toute la sélection
    const double dB = std::round ((b - dragStartBeat) / gridBeats) * gridBeats;
    const int dP = yToPitch (e.y) - dragStartPitch;
    if (std::abs (dB - lastDB) < 1.0e-9 && dP == lastDP) return;
    lastDB = dB; lastDP = dP;

    double minStart = 1.0e9, maxEnd = 0.0;
    for (auto& [id, n] : dragOriginals) { minStart = juce::jmin (minStart, n.start); maxEnd = juce::jmax (maxEnd, n.start); }
    const double clampedDB = juce::jlimit (-minStart, L - gridBeats - maxEnd, dB);

    auto& live = proc.getTrack().notes;
    for (auto& [id, orig] : dragOriginals)
    {
        if (auto it = live.find (id); it != live.end()) repaintNote (it->second);   // ancienne place
        auto n = orig;
        n.start = orig.start + clampedDB;
        n.pitch = juce::jlimit (0, 127, orig.pitch + dP);
        proc.setNote (n);
        repaintNote (n);                                                           // nouvelle place
        if (id == dragNote.id) dragNote = n;
    }
    if (dP != 0 || dragOriginals.size() == 1) { proc.auditionNote (dragNote.pitch); }
}

void SharedPianoRoll::repaintNote (const lh::Note& n)
{
    repaint (juce::Rectangle<int> ((int) beatToX (n.start) - 2, pitchToY (n.pitch) - 2,
                                   (int) (beatToX (n.start + n.len) - beatToX (n.start)) + 6, rowH + 4));
}

void SharedPianoRoll::mouseUp (const juce::MouseEvent& e)
{
    if (drag == Drag::move && dragOriginals.size() > 1) repaint();
    if (drag == Drag::erase)
    {
        drag = Drag::none;
        if (! erasedSomething && e.getDistanceFromDragStart() < 4)
            showContextMenu (juce::jmax (0.0, snap (xToBeat (e.position.x))));
        return;
    }
    if (drag == Drag::stretchAll && std::abs (stretchFactor - 1.0) > 1.0e-6)
        scaleAll (stretchFactor);
    if (drag == Drag::move || drag == Drag::resize)
        lastLen = dragNote.len;
    if (drag == Drag::pan) setMouseCursor (juce::MouseCursor::NormalCursor);
    drag = Drag::none;
    repaint();
}

void SharedPianoRoll::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (tool != Tool::draw) return;
    if (auto* n = noteAt (e.getPosition()))
    {
        const auto id = n->id;
        proc.deleteNote (id);
        selection.erase (id);
        drag = Drag::none;
        repaint();
    }
}

void SharedPianoRoll::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const float dy = std::abs (w.deltaY) > std::abs (w.deltaX) ? w.deltaY : w.deltaX;
    if (cmd (e.mods))
    {
        zoomBy (dy > 0 ? 1.15 : 1.0 / 1.15, e.position.x);      // zoom horizontal autour de la souris
        return;
    }
    if (e.mods.isAltDown())
    {
        zoomRows (dy > 0 ? 1 : -1, e.position.y);                // hauteur des notes
        return;
    }
    if (e.mods.isShiftDown())
    {
        if (auto* vp = viewport())
            vp->setViewPosition (vp->getViewPositionX() - juce::roundToInt (dy * 240.0f), vp->getViewPositionY());
        return;
    }
    juce::Component::mouseWheelMove (e, w);   // défilement normal (le Viewport s'en charge)
}

void SharedPianoRoll::mouseMagnify (const juce::MouseEvent& e, float scale)
{
    zoomBy (scale, e.position.x);   // pincement trackpad
}

bool SharedPianoRoll::keyPressed (const juce::KeyPress& k)
{
    const auto m = k.getModifiers();
    const int code = k.getKeyCode();
    const bool c = cmd (m);
    const auto ch = juce::CharacterFunctions::toLowerCase (k.getTextCharacter());
    auto is = [&] (char letter) { return c && (ch == (juce::juce_wchar) letter || code == juce::CharacterFunctions::toUpperCase ((juce::juce_wchar) letter) || code == letter); };

    if (is ('a')) { selectAll(); return true; }
    if (is ('c')) { copySelection(); return true; }
    if (is ('x')) { cutSelection(); return true; }
    if (is ('v')) { pasteAtCursor(); return true; }
    if (is ('d') || is ('b')) { duplicateSelection(); return true; }   // Ctrl+B comme FL : à la suite
    if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey) { deleteSelection(); return true; }
    if (code == juce::KeyPress::escapeKey) { clearSelection(); return true; }
    if (code == juce::KeyPress::leftKey)  { moveSelection (-gridBeats, 0); return true; }
    if (code == juce::KeyPress::rightKey) { moveSelection (gridBeats, 0); return true; }
    if (code == juce::KeyPress::upKey)    { moveSelection (0.0, m.isShiftDown() ? 12 : 1); return true; }
    if (code == juce::KeyPress::downKey)  { moveSelection (0.0, m.isShiftDown() ? -12 : -1); return true; }
    return false;
}

//==============================================================================
bool SharedPianoRoll::isInterestedInDragSource (const SourceDetails& d)
{
    return d.description.toString().startsWith ("lhmidi:");
}

void SharedPianoRoll::itemDropped (const SourceDetails& d)
{
    insertMidi (d.description.toString().fromFirstOccurrenceOf ("lhmidi:", false, false),
                juce::jmax (0.0, snap (xToBeat (d.localPosition.x))));
}

bool SharedPianoRoll::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
        if (f.endsWithIgnoreCase (".mid") || f.endsWithIgnoreCase (".midi")) return true;
    return false;
}

void SharedPianoRoll::filesDropped (const juce::StringArray& files, int x, int)
{
    juce::StringArray mids;
    for (auto& f : files)
        if (f.endsWithIgnoreCase (".mid") || f.endsWithIgnoreCase (".midi")) mids.add (f);
    importMidiFiles (mids, juce::jmax (0.0, snap (xToBeat (x))), true);
}

//==============================================================================
// Piste de contrôle
EventLane::EventLane (LocalHeartProcessor& p, SharedPianoRoll& r) : proc (p), roll (r)
{
    setOpaque (true);
}

juce::String EventLane::propName() const
{
    switch (prop)
    {
        case Prop::vel:     return juce::String::fromUTF8 ("V\xc3\xa9locit\xc3\xa9");
        case Prop::pan:     return "Pan";
        case Prop::rel:     return "Release";
        case Prop::fine:    return "Pitch fin";
        case Prop::rep:     return juce::String::fromUTF8 ("R\xc3\xa9p\xc3\xa9tition");
        case Prop::chPan:   return "Pan piste";
        case Prop::chVol:   return "Volume piste";
        case Prop::chPitch: return "Pitch piste";
    }
    return {};
}

juce::Rectangle<int> EventLane::plotArea() const
{
    return getLocalBounds().withTrimmedLeft (SharedPianoRoll::keysW).reduced (0, 8);
}

float EventLane::yToNorm (int y) const
{
    auto a = plotArea();
    return juce::jlimit (0.0f, 1.0f, 1.0f - (float) (y - a.getY()) / (float) juce::jmax (1, a.getHeight()));
}

int EventLane::normToY (float n) const
{
    auto a = plotArea();
    return a.getY() + juce::roundToInt ((1.0f - n) * a.getHeight());
}

float EventLane::noteNorm (const lh::Note& n) const
{
    switch (prop)
    {
        case Prop::vel:  return (n.vel - 1) / 126.0f;
        case Prop::pan:  return n.pan * 0.5f + 0.5f;
        case Prop::rel:  return n.rel;
        case Prop::fine: return n.fine / 200.0f + 0.5f;
        case Prop::rep:  return n.rep / 8.0f;
        default:         return 0.0f;
    }
}

void EventLane::setNoteNorm (lh::Note& n, float v) const
{
    switch (prop)
    {
        case Prop::vel:  n.vel = juce::jlimit (1, 127, 1 + juce::roundToInt (v * 126.0f)); break;
        case Prop::pan:  n.pan = std::abs (v - 0.5f) < 0.02f ? 0.0f : v * 2.0f - 1.0f; break;
        case Prop::rel:  n.rel = v; break;
        case Prop::fine: n.fine = std::abs (v - 0.5f) < 0.02f ? 0.0f : (float) juce::roundToInt ((v - 0.5f) * 200.0f); break;
        case Prop::rep:  n.rep = juce::roundToInt (v * 8.0f); break;
        default: break;
    }
}

float EventLane::channelNorm() const
{
    auto& t = proc.getTrack();
    switch (prop)
    {
        case Prop::chPan:   return t.chPan * 0.5f + 0.5f;
        case Prop::chVol:   return t.chVol / 1.5f;
        case Prop::chPitch: return t.chPitch / 48.0f + 0.5f;
        default:            return 0.0f;
    }
}

juce::String EventLane::valueText (float v) const
{
    switch (prop)
    {
        case Prop::vel:     return juce::String (1 + juce::roundToInt (v * 126.0f));
        case Prop::pan:
        case Prop::chPan:
        {
            const int p = juce::roundToInt ((v * 2.0f - 1.0f) * 100.0f);
            return p == 0 ? juce::String ("Centre") : (p < 0 ? "G " + juce::String (-p) + "%" : "D " + juce::String (p) + "%");
        }
        case Prop::rel:     return juce::String (juce::roundToInt (v * 100.0f)) + "%";
        case Prop::fine:    return juce::String (juce::roundToInt ((v - 0.5f) * 200.0f)) + " ct";
        case Prop::rep:     { const int r = juce::roundToInt (v * 8.0f); return r == 0 ? juce::String ("Simple") : "x" + juce::String (r + 1); }
        case Prop::chVol:   return juce::String (juce::roundToInt (v * 150.0f)) + "%";
        case Prop::chPitch: { const int st = juce::roundToInt ((v - 0.5f) * 48.0f); return (st > 0 ? "+" : "") + juce::String (st) + " st"; }
    }
    return {};
}

void EventLane::paint (juce::Graphics& g)
{
    auto b = getLocalBounds();
    g.fillAll (juce::Colour (0xff15171b));
    auto a = plotArea();

    // Grille (mesures / temps) alignée sur le piano roll
    const double L = proc.getTrack().loopBeats;
    const int vx = roll.viewX();
    for (double beat = 0.0; beat <= L + 1.0e-6; beat += 1.0)
    {
        const int x = (int) roll.beatToX (beat) - vx;
        if (x < SharedPianoRoll::keysW || x > b.getRight()) continue;
        g.setColour (std::fmod (beat, 4.0) < 1.0e-6 ? juce::Colour (0xff3a414b) : juce::Colour (0xff23272d));
        g.fillRect (x, 0, 1, b.getHeight());
    }
    // repères 0 / 50 / 100 %
    g.setColour (juce::Colour (0xff2a2f36));
    for (float n : { 0.0f, 0.5f, 1.0f }) g.drawHorizontalLine (normToY (n), (float) a.getX(), (float) a.getRight());
    if (centered())
    {
        g.setColour (juce::Colour (0xff4a525e));
        g.drawHorizontalLine (normToY (0.5f), (float) a.getX(), (float) a.getRight());
    }

    if (isChannel())
    {
        // Valeur unique pour toute la piste
        const float v = channelNorm();
        const int y = normToY (v);
        const int y0 = centered() ? normToY (0.5f) : a.getBottom();
        g.setColour (theme::accent().withAlpha (0.22f));
        g.fillRect (juce::Rectangle<int> (a.getX(), juce::jmin (y, y0), a.getWidth(), std::abs (y0 - y)));
        g.setColour (theme::accent());
        g.fillRect (a.getX(), y - 1, a.getWidth(), 2);
        theme::lcdText (g, propName().toUpperCase() + " : " + valueText (v), a.withHeight (24).translated (10, 2), 20.0f, juce::Justification::centredLeft);
    }
    else
    {
        // Une tige par note (au début de la note), couleur = auteur
        const int base = centered() ? normToY (0.5f) : a.getBottom();
        for (auto& [id, n] : proc.getTrack().notes)
        {
            const int x = (int) roll.beatToX (n.start) - vx + 2;
            if (x < SharedPianoRoll::keysW - 4 || x > b.getRight() + 4) continue;
            const float v = noteNorm (n);
            const int y = normToY (v);
            const bool sel = roll.isSelected (id);
            auto c = roll.colourForUser ? roll.colourForUser (n.by) : theme::text;
            if (roll.hasSelection() && ! sel) c = c.withAlpha (0.35f);
            g.setColour (c.withAlpha (0.25f));
            g.fillRect (x - 2, juce::jmin (y, base), 5, std::abs (base - y));
            g.setColour (c);
            g.fillRect (x, juce::jmin (y, base), 1, std::abs (base - y));
            g.fillEllipse ((float) x - 4.0f, (float) y - 4.0f, 9.0f, 9.0f);
            g.setColour (juce::Colours::black);
            g.drawEllipse ((float) x - 4.0f, (float) y - 4.0f, 9.0f, 9.0f, 1.0f);
        }
        if (hover.x > SharedPianoRoll::keysW)
        {
            g.setColour (theme::text);
            g.setFont (theme::font (11.0f, 600));
            g.drawText (valueText (yToNorm (hover.y)), hover.x + 8, hover.y - 16, 90, 14, juce::Justification::centredLeft);
        }
    }

    // En-tête « Control » (comme FL)
    auto head = b.withWidth (SharedPianoRoll::keysW);
    g.setColour (juce::Colour (0xff1d2025));
    g.fillRect (head);
    g.setColour (juce::Colours::black);
    g.fillRect (head.getRight() - 2, 0, 2, b.getHeight());
    g.setColour (theme::warn);
    g.setFont (theme::caps (13.0f));
    g.drawText (juce::String::fromUTF8 ("Control \xe2\x96\xbe"), head.withHeight (26).translated (0, 6), juce::Justification::centred);
    g.setColour (theme::text);
    g.setFont (theme::caps (11.0f));
    g.drawFittedText (propName(), head.withTrimmedTop (32).reduced (4, 0).withHeight (30), juce::Justification::centredTop, 2);
    g.setColour (juce::Colours::black);
    g.drawHorizontalLine (0, 0.0f, (float) b.getWidth());
}

void EventLane::showMenu()
{
    juce::PopupMenu m;
    m.addSectionHeader (juce::String::fromUTF8 ("Propri\xc3\xa9t\xc3\xa9s des notes"));
    m.addItem (1, juce::String::fromUTF8 ("V\xc3\xa9locit\xc3\xa9"), true, prop == Prop::vel);
    m.addItem (2, "Pan", true, prop == Prop::pan);
    m.addItem (3, "Release", true, prop == Prop::rel);
    m.addItem (4, "Pitch fin", true, prop == Prop::fine);
    m.addItem (5, juce::String::fromUTF8 ("R\xc3\xa9p\xc3\xa9tition (note repeat)"), true, prop == Prop::rep);
    m.addColumnBreak();
    m.addSectionHeader (juce::String::fromUTF8 ("Contr\xc3\xb4les de la piste"));
    m.addItem (6, "Pan de la piste", true, prop == Prop::chPan);
    m.addItem (7, "Volume de la piste", true, prop == Prop::chVol);
    m.addItem (8, "Pitch de la piste", true, prop == Prop::chPitch);
    juce::Component::SafePointer<EventLane> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (getScreenBounds().withWidth (SharedPianoRoll::keysW)),
                     [safe] (int r)
    {
        if (safe == nullptr || r <= 0) return;
        static const Prop props[] = { Prop::vel, Prop::pan, Prop::rel, Prop::fine, Prop::rep, Prop::chPan, Prop::chVol, Prop::chPitch };
        safe->prop = props[r - 1];
        safe->repaint();
    });
}

void EventLane::applyAt (int x, int y, int fromX)
{
    const float v = yToNorm (y);
    if (isChannel())
    {
        auto& t = proc.getTrack();
        float vol = t.chVol, pan = t.chPan, pitch = t.chPitch;
        if (prop == Prop::chVol)   vol = v * 1.5f;
        if (prop == Prop::chPan)   pan = std::abs (v - 0.5f) < 0.02f ? 0.0f : v * 2.0f - 1.0f;
        if (prop == Prop::chPitch) pitch = (float) juce::roundToInt ((v - 0.5f) * 48.0f);
        if (vol != t.chVol || pan != t.chPan || pitch != t.chPitch) proc.setChannel (vol, pan, pitch);
        repaint();
        return;
    }

    // Toutes les notes dont le début est sous le trait de la souris
    const int x0 = juce::jmin (x, fromX) - 5, x1 = juce::jmax (x, fromX) + 5;
    const int vx = roll.viewX();
    std::vector<lh::Note> changed;
    for (auto& [id, n] : proc.getTrack().notes)
    {
        if (roll.hasSelection() && ! roll.isSelected (id)) continue;
        const int nx = (int) roll.beatToX (n.start) - vx + 2;
        if (nx < x0 || nx > x1) continue;
        auto m = n;
        setNoteNorm (m, v);
        if (m.vel != n.vel || m.pan != n.pan || m.rel != n.rel || m.fine != n.fine || m.rep != n.rep)
            changed.push_back (m);
    }
    for (auto& n : changed) proc.setNote (n);
    if (! changed.empty() && prop == Prop::vel) proc.auditionNote (changed.front().pitch, changed.front().vel);
    repaint();
}

void EventLane::mouseDown (const juce::MouseEvent& e)
{
    if (e.x < SharedPianoRoll::keysW) { showMenu(); return; }
    lastX = e.x;
    applyAt (e.x, e.y, e.x);
}

void EventLane::mouseDrag (const juce::MouseEvent& e)
{
    if (e.getMouseDownX() < SharedPianoRoll::keysW) return;
    hover = e.getPosition();
    applyAt (e.x, e.y, lastX);
    lastX = e.x;
}

void EventLane::mouseUp (const juce::MouseEvent&) {}

void EventLane::mouseMove (const juce::MouseEvent& e)
{
    hover = e.getPosition();
    setMouseCursor (e.x < SharedPianoRoll::keysW ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::CrosshairCursor);
    repaint();
}

void EventLane::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (e.x < SharedPianoRoll::keysW) return;
    // Double-clic : valeur par défaut
    const float def = prop == Prop::vel ? 99.0f / 126.0f : prop == Prop::chVol ? 1.0f / 1.5f : prop == Prop::rep ? 0.0f : 0.5f;
    applyAt (e.x, normToY (def), e.x);
}
