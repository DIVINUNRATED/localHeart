#include "PluginEditor.h"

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

    // Couleurs des participants : dans la DA (verts, sable, gris bleuté…). Toi = blanc.
    const juce::Colour userPalette[] = { juce::Colour (0xff9fe0bd), juce::Colour (0xffe6d3a3), juce::Colour (0xff5fb88f),
                                         juce::Colour (0xffc9d8e8), juce::Colour (0xffe0a9a0), juce::Colour (0xffb7c99a) };

    // --- Icônes des outils -----------------------------------------------------
    juce::Path pencilIcon()
    {
        juce::Path p;
        p.startNewSubPath (4, 20); p.lineTo (5, 15); p.lineTo (16, 4); p.lineTo (20, 8); p.lineTo (9, 19); p.closeSubPath();
        p.startNewSubPath (13.5f, 6.5f); p.lineTo (17.5f, 10.5f);
        return p;
    }
    juce::Path scissorsIcon()
    {
        juce::Path p;
        p.addEllipse (3, 14, 6, 6);
        p.addEllipse (3, 4, 6, 6);
        p.startNewSubPath (8.2f, 8.5f); p.lineTo (21, 17);
        p.startNewSubPath (8.2f, 15.5f); p.lineTo (21, 7);
        return p;
    }
    juce::Path chopIcon()
    {
        juce::Path p;
        p.addRoundedRectangle (3.0f, 8.0f, 18.0f, 8.0f, 1.5f);
        p.startNewSubPath (9, 5); p.lineTo (9, 19);
        p.startNewSubPath (15, 5); p.lineTo (15, 19);
        return p;
    }
    juce::Path stretchIcon()
    {
        juce::Path p;
        p.startNewSubPath (3, 12); p.lineTo (21, 12);
        p.startNewSubPath (7, 8); p.lineTo (3, 12); p.lineTo (7, 16);
        p.startNewSubPath (17, 8); p.lineTo (21, 12); p.lineTo (17, 16);
        p.startNewSubPath (12, 5); p.lineTo (12, 9);
        p.startNewSubPath (12, 15); p.lineTo (12, 19);
        return p;
    }
}

//==============================================================================
ToolButton::ToolButton (const juce::String& name, juce::Path i) : juce::Button (name), icon (std::move (i))
{
    setTooltip (name);
}

void ToolButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    const bool on = getToggleState();
    g.setColour (on ? green : (over ? panel2.brighter (0.05f) : panel2));
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (on ? greenHi : line);
    g.drawRoundedRectangle (r, 6.0f, 1.0f);

    auto area = r.reduced (r.getWidth() * 0.24f);
    auto p = icon;
    p.applyTransform (p.getTransformToScaleToFit (area, true));
    g.setColour (on ? theme::text : (down ? mint : dim.brighter (over ? 0.4f : 0.0f)));
    g.strokePath (p, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

//==============================================================================
SharedPianoRoll::SharedPianoRoll (LocalHeartProcessor& p) : proc (p)
{
    setSize (800, 128 * rowH);
}

double SharedPianoRoll::beatToX (double b) const
{
    const double L = proc.getTrack().loopBeats;
    return keysW + b * (getWidth() - keysW) / L;
}

double SharedPianoRoll::xToBeat (double x) const
{
    const double L = proc.getTrack().loopBeats;
    return (x - keysW) * L / juce::jmax (1, getWidth() - keysW);
}

const lh::Note* SharedPianoRoll::noteAt (juce::Point<int> pt) const
{
    if (pt.x < keysW) return nullptr;
    auto& t = proc.getTrack();
    const int pitch = yToPitch (pt.y);
    const double b = xToBeat (pt.x);
    const lh::Note* found = nullptr;
    for (auto& [id, n] : t.notes)
        if (n.pitch == pitch && b >= n.start && b < n.start + n.len)
            found = &n;
    return found;
}

void SharedPianoRoll::paintKeyboard (juce::Graphics& g, juce::Rectangle<int> clip)
{
    const int active = proc.getAuditionPitch();
    const int hoverPitch = hover.x >= 0 && hover.x < keysW ? yToPitch (hover.y) : -1;

    g.setColour (juce::Colour (0xff2a2d2b));
    g.fillRect (0, clip.getY(), keysW, clip.getHeight());

    // Touches blanches : 7 par octave, réparties sur la hauteur des 12 demi-tons (comme un vrai clavier)
    static const int whitePitch[] = { 0, 2, 4, 5, 7, 9, 11 };
    for (int oct = 0; oct <= 10; ++oct)
    {
        const int base = oct * 12;
        const float yBottom = (float) (pitchToY (base) + rowH);
        const float h = 12.0f * rowH / 7.0f;
        for (int k = 0; k < 7; ++k)
        {
            const int p = base + whitePitch[k];
            if (p > 127) break;
            juce::Rectangle<float> r (0.0f, yBottom - (k + 1) * h, (float) keysW - 1.0f, h);
            if (r.getBottom() < clip.getY() || r.getY() > clip.getBottom()) continue;

            const bool lit = p == active || p == hoverPitch;
            juce::ColourGradient grad (lit ? mint.darker (0.15f) : juce::Colour (0xffcfd2cc), 0.0f, 0.0f,
                                       lit ? mint.brighter (0.25f) : juce::Colour (0xfffcfcf9), (float) keysW * 0.8f, 0.0f, false);
            g.setGradientFill (grad);
            g.fillRoundedRectangle (r.reduced (0.0f, 0.5f).withLeft (-4.0f), 3.0f);

            g.setColour (juce::Colour (0xff7d817c));                        // jointure entre touches
            g.drawHorizontalLine ((int) r.getBottom(), 0.0f, (float) keysW - 1.0f);
            g.setColour (juce::Colours::black.withAlpha (0.07f));          // ombre douce en bas
            g.fillRect (r.withTop (r.getBottom() - 2.5f).withRight ((float) keysW - 1.0f));

            if (whitePitch[k] == 0)
            {
                g.setColour (lit ? juce::Colours::black : juce::Colour (0xff6a6f6b));
                g.setFont (font (9.0f, 600));
                g.drawText (noteName (p), r.withTrimmedRight (6.0f), juce::Justification::centredRight);
            }
        }
    }

    // Touches noires par-dessus (plus courtes, avec ombre et reflet)
    for (int p = 0; p < 128; ++p)
    {
        if (! isBlackKey (p)) continue;
        const int y = pitchToY (p);
        if (y + rowH < clip.getY() || y > clip.getBottom()) continue;
        juce::Rectangle<float> r (-3.0f, (float) y + 1.0f, keysW * 0.6f + 3.0f, (float) rowH - 2.0f);
        const bool lit = p == active || p == hoverPitch;

        g.setColour (juce::Colours::black.withAlpha (0.4f));
        g.fillRoundedRectangle (r.translated (1.5f, 1.5f), 2.5f);
        juce::ColourGradient grad (lit ? green : juce::Colour (0xff030303), 0.0f, 0.0f,
                                   lit ? greenHi : juce::Colour (0xff303231), r.getRight(), 0.0f, false);
        g.setGradientFill (grad);
        g.fillRoundedRectangle (r, 2.5f);
        g.setColour (juce::Colours::white.withAlpha (lit ? 0.3f : 0.13f));
        g.fillRoundedRectangle (r.getRight() - 9.0f, r.getY() + 2.0f, 5.0f, r.getHeight() - 4.0f, 1.5f);
    }

    g.setColour (juce::Colours::black);
    g.drawVerticalLine (keysW - 1, (float) clip.getY(), (float) clip.getBottom());
}

void SharedPianoRoll::paint (juce::Graphics& g)
{
    auto& t = proc.getTrack();
    auto& session = proc.getSession();
    const double L = t.loopBeats;
    const int w = getWidth();
    auto clip = g.getClipBounds();

    // Rangées
    for (int p = 0; p < 128; ++p)
    {
        const int y = pitchToY (p);
        if (y + rowH < clip.getY() || y > clip.getBottom()) continue;
        g.setColour (isBlackKey (p) ? juce::Colour (0xff080b09) : juce::Colour (0xff0d1210));
        g.fillRect (keysW, y, w - keysW, rowH);
        g.setColour (p % 12 == 0 ? line : juce::Colour (0xff0a0e0c));
        g.drawHorizontalLine (y + rowH - 1, (float) keysW, (float) w);
    }

    // Grille
    for (double b = 0.0; b <= L + 1.0e-6; b += gridBeats)
    {
        const int x = (int) beatToX (b);
        const bool bar = std::fmod (b, 4.0) < 1.0e-6;
        const bool beat = std::fmod (b, 1.0) < 1.0e-6;
        g.setColour (bar ? juce::Colour (0xff24402f) : beat ? juce::Colour (0xff17241d) : juce::Colour (0xff101814));
        g.fillRect (x, clip.getY(), bar ? 2 : 1, clip.getHeight());
    }

    // Notes (couleur = auteur)
    for (auto& [id, n] : t.notes)
    {
        juce::Rectangle<float> r ((float) beatToX (n.start) + 1.0f, (float) pitchToY (n.pitch) + 1.0f,
                                  (float) (beatToX (n.start + n.len) - beatToX (n.start)) - 1.0f, (float) rowH - 2.0f);
        if (! r.toNearestInt().intersects (clip)) continue;
        auto c = colourForUser ? colourForUser (n.by) : text;

        g.setColour (c);
        g.fillRoundedRectangle (r, 3.0f);
        g.setColour (c.darker (0.6f));
        g.fillRoundedRectangle (r.withWidth (juce::jmin (3.0f, r.getWidth())), 1.5f);
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.drawRoundedRectangle (r, 3.0f, 1.0f);
        if (r.getWidth() > 30.0f)
        {
            g.setColour (juce::Colours::black.withAlpha (0.6f));
            g.setFont (font (9.0f, 600));
            g.drawText (noteName (n.pitch), r.withTrimmedLeft (6.0f), juce::Justification::centredLeft, false);
        }
    }

    // Aperçus des outils
    if (hover.x >= keysW && drag == Drag::none)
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

    if (drag == Drag::stretchAll)
    {
        g.setColour (mint.withAlpha (0.5f));
        for (auto& [id, n] : t.notes)
        {
            const double s = n.start * stretchFactor, l = n.len * stretchFactor;
            if (s >= L) continue;
            g.drawRoundedRectangle ((float) beatToX (s) + 1.0f, (float) pitchToY (n.pitch) + 1.0f,
                                    (float) (beatToX (juce::jmin (L, s + l)) - beatToX (s)), (float) rowH - 2.0f, 3.0f, 1.5f);
        }
        g.setColour (mint);
        g.setFont (font (12.0f, 600));
        g.drawText (u8 ("\xc3\x97") + juce::String (stretchFactor, 2), hover.x + 12, hover.y - 22, 80, 18,
                    juce::Justification::centredLeft);
    }

    // Tête de lecture
    if (proc.isPlaying())
    {
        const double pos = std::fmod (std::fmod (proc.getPpq(), L) + L, L);
        g.setColour (text.withAlpha (0.85f));
        g.fillRect ((float) beatToX (pos), (float) clip.getY(), 1.5f, (float) clip.getHeight());
    }

    // Souris des autres sur cette piste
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

        auto f = font (11.0f, 600);
        const float tw = (float) juce::GlyphArrangement::getStringWidthInt (f, u.name) + 14.0f;
        juce::Rectangle<float> tag (x + 10.0f, y + 15.0f, tw, 17.0f);
        g.setColour (c);
        g.fillRoundedRectangle (tag, 8.5f);
        g.setColour (juce::Colours::black);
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
    static const char* toolNames[] = { "Piano roll", "Coupe", "Chop", "\xc3\x89tire" };
    s.setPresence (u8 (toolNames[(int) tool]) + u8 (" \xc2\xb7 ") + proc.getTrackId(), proc.getTrackId(), true, b, p);
}

void SharedPianoRoll::mouseMove (const juce::MouseEvent& e)
{
    hover = e.getPosition();
    sendPresence (&e);
    auto* n = noteAt (e.getPosition());
    const bool edge = n != nullptr && std::abs (e.position.x - beatToX (n->start + n->len)) < 6.0;

    if (e.x < keysW)
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    else if (tool == Tool::cut || tool == Tool::chop)
        setMouseCursor (n != nullptr ? juce::MouseCursor::CrosshairCursor : juce::MouseCursor::NormalCursor);
    else if (tool == Tool::stretch)
        setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
    else
        setMouseCursor (edge ? juce::MouseCursor::LeftRightResizeCursor
                             : n != nullptr ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
    repaint();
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

void SharedPianoRoll::scaleAll (double f)
{
    const double L = proc.getTrack().loopBeats;
    auto notes = proc.getTrack().notes; // copie : on modifie pendant le parcours
    for (auto& [id, n] : notes)
    {
        const double s = n.start * f;
        if (s >= L - 1.0e-6) { proc.deleteNote (id); continue; }
        lh::Note m = n;
        m.start = s;
        m.len = juce::jlimit (1.0 / 64.0, L - s, n.len * f);
        proc.setNote (m);
    }
    repaint();
}

void SharedPianoRoll::mouseDown (const juce::MouseEvent& e)
{
    hover = e.getPosition();

    if (e.x < keysW)   // clic sur le clavier : on écoute la note
    {
        drag = Drag::keyboard;
        lastAuditionPitch = yToPitch (e.y);
        proc.auditionNote (lastAuditionPitch);
        return;
    }

    const lh::Note* hit = noteAt (e.getPosition());
    const bool hasNote = hit != nullptr;
    const lh::Note n = hasNote ? *hit : lh::Note();   // copie : la note peut changer pendant l'action
    const double b = xToBeat (e.position.x);

    if (e.mods.isPopupMenu())
    {
        if (hasNote) proc.deleteNote (n.id);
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
            if (hasNote)
            {
                dragNote = n;
                drag = Drag::resize;      // allonger / raccourcir la note depuis n'importe où
                proc.auditionNote (n.pitch);
            }
            else
            {
                drag = Drag::stretchAll;  // étirer tout le motif
                stretchFrom = juce::jmax (gridBeats, b);
                stretchFactor = 1.0;
            }
            return;

        case Tool::draw:
            break;
    }

    if (hasNote)
    {
        dragNote = n;
        if (std::abs (e.position.x - beatToX (n.start + n.len)) < 6.0)
            drag = Drag::resize;
        else
        {
            drag = Drag::move;
            dragOffset = b - n.start;
        }
    }
    else
    {
        dragNote = lh::Note();
        dragNote.id = proc.getSession().newId();
        dragNote.pitch = yToPitch (e.y);
        dragNote.start = juce::jlimit (0.0, proc.getTrack().loopBeats - gridBeats, snap (b));
        dragNote.len = lastLen;
        dragNote.vel = 100;
        dragNote.by = proc.getSession().getMyId();
        proc.setNote (dragNote);
        drag = Drag::move;
        dragOffset = b - dragNote.start;
    }
    lastAuditionPitch = dragNote.pitch;
    proc.auditionNote (dragNote.pitch);
    repaint();
}

void SharedPianoRoll::mouseDrag (const juce::MouseEvent& e)
{
    hover = e.getPosition();
    sendPresence (&e);

    if (drag == Drag::keyboard)
    {
        const int p = yToPitch (e.y);
        if (p != lastAuditionPitch) { lastAuditionPitch = p; proc.auditionNote (p); }
        return;
    }
    if (drag == Drag::none) return;

    const double L = proc.getTrack().loopBeats;
    const double b = xToBeat (e.position.x);

    if (drag == Drag::stretchAll)
    {
        stretchFactor = juce::jlimit (0.125, 8.0, juce::jmax (gridBeats, b) / stretchFrom);
        stretchFactor = std::round (stretchFactor * 8.0) / 8.0;   // pas de 1/8 : x0.5, x1.25, x2…
        repaint();
        return;
    }

    auto n = dragNote;
    if (drag == Drag::move)
    {
        n.start = juce::jlimit (0.0, L - gridBeats, snap (b - dragOffset + gridBeats * 0.5));
        n.pitch = yToPitch (e.y);
    }
    else
    {
        n.len = juce::jlimit (gridBeats, L - n.start, snap (b - n.start + gridBeats * 0.5));
    }

    if (n.start != dragNote.start || n.pitch != dragNote.pitch || n.len != dragNote.len)
    {
        if (n.pitch != dragNote.pitch) proc.auditionNote (n.pitch);
        dragNote = n;
        proc.setNote (n);
        repaint();
    }
}

void SharedPianoRoll::mouseUp (const juce::MouseEvent&)
{
    if (drag == Drag::stretchAll && std::abs (stretchFactor - 1.0) > 1.0e-6)
        scaleAll (stretchFactor);
    if (drag == Drag::move || drag == Drag::resize)
        lastLen = dragNote.len;
    drag = Drag::none;
    repaint();
}

void SharedPianoRoll::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (tool != Tool::draw) return;
    if (auto* n = noteAt (e.getPosition()))
    {
        proc.deleteNote (n->id);
        drag = Drag::none;
        repaint();
    }
}

//==============================================================================
LocalHeartEditor::LocalHeartEditor (LocalHeartProcessor& p)
    : AudioProcessorEditor (p), proc (p), pianoRoll (p)
{
    setLookAndFeel (&laf);
    auto& s = proc.getSession();

    logo = juce::ImageCache::getFromMemory (BinaryData::logohand_png, BinaryData::logohand_pngSize);
    if (logo.isValid()) { logo = logo.createCopy(); logo.desaturate(); }

    auto setupCapsLabel = [this] (juce::Label& l, const juce::String& t)
    {
        l.setText (t, juce::dontSendNotification);
        l.setFont (caps (9.5f));
        l.setColour (juce::Label::textColourId, dim);
        l.setBorderSize ({ 0, 2, 0, 0 });
        addAndMakeVisible (l);
    };
    auto setupEdit = [this] (juce::TextEditor& ed, const juce::String& value)
    {
        ed.setFont (font (13.5f, 500));
        ed.setIndents (10, 0);
        ed.setJustification (juce::Justification::centredLeft);
        ed.setText (value, false);
        addAndMakeVisible (ed);
    };

    setupCapsLabel (nameLbl, "PSEUDO");
    setupCapsLabel (codeLbl, "CODE DE LA ROOM");
    setupCapsLabel (bpmLbl, "BPM");
    setupEdit (nameEdit, s.getName());
    setupEdit (codeEdit, "");
    codeEdit.setFont (font (15.0f, 600, 0.08f));
    codeEdit.setInputRestrictions (7, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-");
    codeEdit.setTextToShowWhenEmpty ("ex : K7M-2QX", faint);
    codeEdit.onReturnKey = [this] { joinBtn.triggerClick(); };

    orLbl.setText ("ou", juce::dontSendNotification);
    orLbl.setFont (font (12.0f, 500));
    orLbl.setColour (juce::Label::textColourId, faint);
    orLbl.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (orLbl);

    setupEdit (bpmEdit, "");
    bpmEdit.setInputRestrictions (6, "0123456789.");
    bpmEdit.setJustification (juce::Justification::centred);
    bpmEdit.setIndents (0, 0);
    bpmEdit.setFont (font (14.0f, 600));
    bpmEdit.setTooltip (u8 ("Tempo commun de la session. Entr\xc3\xa9" "e pour l'envoyer \xc3\xa0 tout le monde."));
    auto applyBpm = [this]
    {
        const double v = bpmEdit.getText().getDoubleValue();
        if (v >= 20.0 && v <= 999.0 && proc.getSession().getStatus() == lh::Session::Status::online
            && std::abs (v - proc.getSession().getSharedBpm()) > 1.0e-3)
            proc.getSession().setSharedBpm (v);
        refresh();
    };
    bpmEdit.onReturnKey = [this, applyBpm] { applyBpm(); bpmEdit.unfocusAllComponents(); };
    bpmEdit.onFocusLost = applyBpm;

    createBtn.setButtonText (u8 ("Cr\xc3\xa9" "er une room"));
    createBtn.setColour (juce::TextButton::buttonColourId, green);
    createBtn.setTooltip (u8 ("Lance une nouvelle room et donne un code \xc3\xa0 partager"));
    createBtn.onClick = [this] { proc.getSession().createRoom (nameEdit.getText()); };
    joinBtn.setTooltip ("Rejoindre la room de ton pote avec son code");
    joinBtn.onClick = [this]
    {
        auto code = codeEdit.getText().trim();
        if (code.isEmpty()) { codeEdit.grabKeyboardFocus(); return; }
        proc.getSession().joinRoom (code, nameEdit.getText());
    };
    leaveBtn.onClick = [this] { proc.getSession().disconnect(); };
    copyBtn.setTooltip ("Copier le code pour l'envoyer");
    copyBtn.onClick = [this]
    {
        juce::SystemClipboard::copyTextToClipboard (lh::Session::formatCode (proc.getSession().getRoom()));
        copyBtn.setButtonText (u8 ("Copi\xc3\xa9 \xe2\x9c\x93"));
        juce::Timer::callAfterDelay (1500, [safe = juce::Component::SafePointer<juce::TextButton> (&copyBtn)]
        {
            if (safe != nullptr) safe->setButtonText ("Copier");
        });
    };
    settingsBtn.setTooltip ("Adresse du serveur localHeart");
    settingsBtn.onClick = [this] { showServerSettings(); };
    for (auto* b : { &createBtn, &joinBtn, &leaveBtn, &copyBtn, &settingsBtn })
        addAndMakeVisible (b);

    statusLbl.setFont (font (12.0f, 500));
    statusLbl.setJustificationType (juce::Justification::centredRight);
    statusLbl.setMinimumHorizontalScale (0.7f);
    addAndMakeVisible (statusLbl);

    // Barre de piste
    setupCapsLabel (trackLbl, "PISTE");
    setupCapsLabel (loopLbl, "BOUCLE");
    setupCapsLabel (gridLbl, "GRILLE");
    setupEdit (trackEdit, proc.getTrackId());
    trackEdit.setFont (font (13.5f, 600));
    trackEdit.onReturnKey = [this] { proc.setTrackId (trackEdit.getText()); trackEdit.unfocusAllComponents(); };
    trackEdit.onFocusLost = [this] { proc.setTrackId (trackEdit.getText()); };

    loopBox.addItem ("1 mesure", 4);
    loopBox.addItem ("2 mesures", 8);
    loopBox.addItem ("4 mesures", 16);
    loopBox.addItem ("8 mesures", 32);
    loopBox.onChange = [this]
    {
        const double beats = loopBox.getSelectedId();
        if (beats > 0 && std::abs (beats - proc.getTrack().loopBeats) > 1.0e-6)
            proc.setLoopBeats (beats);
    };
    addAndMakeVisible (loopBox);

    gridBox.addItem ("1/4", 1);
    gridBox.addItem ("1/8", 2);
    gridBox.addItem ("1/16", 4);
    gridBox.addItem ("1/32", 8);
    gridBox.setSelectedId (4, juce::dontSendNotification);
    gridBox.onChange = [this] { pianoRoll.gridBeats = 1.0 / juce::jmax (1, gridBox.getSelectedId()); pianoRoll.repaint(); };
    addAndMakeVisible (gridBox);

    toolDraw    = std::make_unique<ToolButton> (u8 ("Crayon : poser, d\xc3\xa9placer, allonger (bord droit)"), pencilIcon());
    toolCut     = std::make_unique<ToolButton> (u8 ("Couper : clic sur une note pour la couper en deux"), scissorsIcon());
    toolChop    = std::make_unique<ToolButton> (u8 ("Chop : clic sur une note pour la hacher selon la grille"), chopIcon());
    toolStretch = std::make_unique<ToolButton> (u8 ("\xc3\x89tirer : glisser une note pour l'allonger, ou glisser dans le vide pour \xc3\xa9tirer tout le motif"), stretchIcon());
    toolDraw->onClick    = [this] { setTool (SharedPianoRoll::Tool::draw); };
    toolCut->onClick     = [this] { setTool (SharedPianoRoll::Tool::cut); };
    toolChop->onClick    = [this] { setTool (SharedPianoRoll::Tool::chop); };
    toolStretch->onClick = [this] { setTool (SharedPianoRoll::Tool::stretch); };
    for (auto* b : { toolDraw.get(), toolCut.get(), toolChop.get(), toolStretch.get() })
        addAndMakeVisible (b);

    x2Btn.setTooltip (u8 ("\xc3\x89tirer tout le motif (2 fois plus long)"));
    half2Btn.setTooltip (u8 ("Compresser tout le motif (2 fois plus court)"));
    x2Btn.onClick = [this] { pianoRoll.scaleAll (2.0); };
    half2Btn.onClick = [this] { pianoRoll.scaleAll (0.5); };
    addAndMakeVisible (x2Btn);
    addAndMakeVisible (half2Btn);

    trackStatusLbl.setFont (font (12.5f, 500));
    trackStatusLbl.setJustificationType (juce::Justification::centredRight);
    trackStatusLbl.setMinimumHorizontalScale (0.7f);
    addAndMakeVisible (trackStatusLbl);

    // Rack
    rackTitle.setText ("RACK", juce::dontSendNotification);
    rackTitle.setFont (caps (10.5f));
    rackTitle.setColour (juce::Label::textColourId, mint);
    rackTitle.setBorderSize ({ 0, 2, 0, 0 });
    addAndMakeVisible (rackTitle);

    for (int i = 0; i < lh::kNumSlots; ++i)
    {
        auto& r = rows[(size_t) i];
        r.label.setText (i == 0 ? "INSTRUMENT" : "EFFET " + juce::String (i), juce::dontSendNotification);
        r.label.setFont (caps (9.5f));
        r.label.setColour (juce::Label::textColourId, dim);
        r.label.setBorderSize ({ 0, 2, 0, 0 });
        addAndMakeVisible (r.label);
        r.hint.setFont (font (10.5f, 500));
        r.hint.setJustificationType (juce::Justification::centredRight);
        r.hint.setBorderSize ({ 0, 0, 0, 2 });
        addAndMakeVisible (r.hint);
        r.pluginBtn.onClick = [this, i] { showPluginMenu (i); };
        r.editBtn.onClick = [this, i] { proc.openPluginWindow (i); };
        r.removeBtn.onClick = [this, i] { proc.removePlugin (i); };
        r.editBtn.setTooltip ("Ouvrir l'interface du plugin");
        r.removeBtn.setTooltip ("Retirer");
        addAndMakeVisible (r.pluginBtn);
        addAndMakeVisible (r.editBtn);
        addAndMakeVisible (r.removeBtn);
    }

    scanBtn.onClick = [this] { proc.getLibrary().startScan(); };
    addAndMakeVisible (scanBtn);
    scanLbl.setFont (font (11.0f, 500));
    scanLbl.setColour (juce::Label::textColourId, dim);
    scanLbl.setMinimumHorizontalScale (0.6f);
    scanLbl.setBorderSize ({ 0, 2, 0, 0 });
    addAndMakeVisible (scanLbl);

    pianoRoll.colourForUser = [this] (const juce::String& id) { return colourForUser (id); };
    viewport.setViewedComponent (&pianoRoll, false);
    viewport.setScrollBarsShown (true, false);
    viewport.setScrollBarThickness (8);
    addAndMakeVisible (viewport);

    proc.addChangeListener (this);
    proc.getSession().addChangeListener (this);
    proc.getLibrary().addChangeListener (this);

    setTool (SharedPianoRoll::Tool::draw);
    setResizable (true, true);
    setResizeLimits (1000, 620, 2600, 1700);
    setSize (1240, 780);

    viewport.setViewPosition (0, pianoRoll.pitchToY (86));
    refresh();
    startTimerHz (30);
}

LocalHeartEditor::~LocalHeartEditor()
{
    stopTimer();
    proc.removeChangeListener (this);
    proc.getSession().removeChangeListener (this);
    proc.getLibrary().removeChangeListener (this);
    setLookAndFeel (nullptr);
}

juce::Colour LocalHeartEditor::colourForUser (const juce::String& id) const
{
    auto& s = proc.getSession();
    if (id.isEmpty() || id == s.getMyId()) return text;     // tes notes : blanc
    int i = 0;
    for (auto& [uid, u] : s.getUsers())
    {
        if (uid == s.getMyId()) continue;
        if (uid == id) return userPalette[i % 6];
        ++i;
    }
    return juce::Colour (0xff6f8a7c);                       // auteur parti
}

void LocalHeartEditor::setTool (SharedPianoRoll::Tool t)
{
    pianoRoll.tool = t;
    toolDraw->setToggleState (t == SharedPianoRoll::Tool::draw, juce::dontSendNotification);
    toolCut->setToggleState (t == SharedPianoRoll::Tool::cut, juce::dontSendNotification);
    toolChop->setToggleState (t == SharedPianoRoll::Tool::chop, juce::dontSendNotification);
    toolStretch->setToggleState (t == SharedPianoRoll::Tool::stretch, juce::dontSendNotification);
    pianoRoll.repaint();
}

//==============================================================================
void LocalHeartEditor::paint (juce::Graphics& g)
{
    g.fillAll (bg);

    // En-tête
    g.setColour (panel);
    g.fillRect (headerArea);
    g.setColour (lineSoft);
    g.drawHorizontalLine (headerArea.getBottom() - 1, 0.0f, (float) getWidth());
    paintBrand (g, brandArea);
    g.drawVerticalLine (brandArea.getRight() + 12, (float) headerArea.getY() + 16.0f, (float) headerArea.getBottom() - 16.0f);
    paintUsers (g, usersArea);

    // Code de la room (quand on est dedans)
    if (! roomCodeArea.isEmpty())
    {
        auto& se = proc.getSession();
        auto r = roomCodeArea.toFloat().reduced (0.5f);
        g.setColour (juce::Colour (0xff0b1f16));
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (greenHi);
        g.drawRoundedRectangle (r, 6.0f, 1.0f);
        const auto code = se.getRoom().isNotEmpty() ? lh::Session::formatCode (se.getRoom()) : u8 ("\xe2\x80\xa6");
        g.setColour (mint);
        g.setFont (font (18.0f, 700, 0.12f));
        g.drawText (code, roomCodeArea, juce::Justification::centred);
    }

    // Rack
    g.setColour (panel);
    g.fillRect (rackArea);
    g.setColour (lineSoft);
    g.drawVerticalLine (rackArea.getRight() - 1, (float) rackArea.getY(), (float) rackArea.getBottom());

    // Barre de scan
    auto& lib = proc.getLibrary();
    if (lib.isScanning())
    {
        g.setColour (lineSoft);
        g.fillRoundedRectangle (scanBarArea.toFloat(), 1.5f);
        g.setColour (greenHi);
        g.fillRoundedRectangle (scanBarArea.toFloat().withWidth (scanBarArea.getWidth() * lib.getProgress()), 1.5f);
    }

    // Règle
    const double L = proc.getTrack().loopBeats;
    g.setColour (panel);
    g.fillRect (rulerArea);
    for (double b = 0.0; b < L - 1.0e-6; b += 1.0)
    {
        const int x = rulerArea.getX() + (int) pianoRoll.beatToX (b);
        const bool bar = std::fmod (b, 4.0) < 1.0e-6;
        g.setColour (bar ? greenHi.withAlpha (0.8f) : line);
        if (bar) g.fillRect (x, rulerArea.getY() + 5, 2, rulerArea.getHeight() - 5);
        else     g.fillRect (x, rulerArea.getBottom() - 6, 1, 6);
        if (bar)
        {
            g.setColour (text.withAlpha (0.85f));
            g.setFont (font (11.0f, 600));
            g.drawText (juce::String ((int) (b / 4.0) + 1), x + 7, rulerArea.getY(), 40, rulerArea.getHeight(), juce::Justification::centredLeft);
        }
    }
    g.setColour (juce::Colours::black);
    g.fillRect (rulerArea.getX(), rulerArea.getY(), SharedPianoRoll::keysW, rulerArea.getHeight());
    if (proc.isPlaying())
    {
        const double pos = std::fmod (std::fmod (proc.getPpq(), L) + L, L);
        const float x = (float) (rulerArea.getX() + pianoRoll.beatToX (pos));
        juce::Path tri;
        tri.addTriangle (x - 6.0f, (float) rulerArea.getY() + 4.0f, x + 6.0f, (float) rulerArea.getY() + 4.0f,
                         x, (float) rulerArea.getBottom() - 4.0f);
        g.setColour (mint);
        g.fillPath (tri);
    }
}

void LocalHeartEditor::paintBrand (juce::Graphics& g, juce::Rectangle<int> area)
{
    // Logo (la main) au-dessus du nom
    const float d = 54.0f;
    juce::Rectangle<float> badge (area.getCentreX() - d * 0.5f, (float) area.getY() + 12.0f, d, d);
    g.setColour (juce::Colours::white);
    g.fillEllipse (badge);
    if (logo.isValid())
    {
        juce::Graphics::ScopedSaveState ss (g);
        juce::Path clipPath;
        clipPath.addEllipse (badge);
        g.reduceClipRegion (clipPath);
        g.drawImage (logo, badge.reduced (3.0f), juce::RectanglePlacement::centred);
    }
    g.setColour (greenHi);
    g.drawEllipse (badge.expanded (2.0f), 1.6f);

    // Nom : « local » blanc + « Heart » vert clair
    auto f = font (18.0f, 700, -0.03f);
    const juce::String a ("local"), b ("Heart");
    const int wa = juce::GlyphArrangement::getStringWidthInt (f, a);
    const int wb = juce::GlyphArrangement::getStringWidthInt (f, b);
    const int x0 = area.getCentreX() - (wa + wb) / 2;
    const int y0 = (int) badge.getBottom() + 8;
    g.setFont (f);
    g.setColour (text);
    g.drawText (a, x0, y0, wa + 4, 22, juce::Justification::centredLeft);
    g.setColour (mint);
    g.drawText (b, x0 + wa, y0, wb + 4, 22, juce::Justification::centredLeft);

    g.setFont (caps (8.0f));
    g.setColour (faint);
    g.drawText ("SESSION LIVE", area.withY (y0 + 22).withHeight (12), juce::Justification::centredTop);
}

void LocalHeartEditor::paintUsers (juce::Graphics& g, juce::Rectangle<int> area)
{
    auto& s = proc.getSession();
    int x = area.getX();

    if (s.getUsers().empty())
    {
        g.setFont (font (12.0f, 400));
        g.setColour (dim);
        g.drawText (u8 ("Personne connect\xc3\xa9 \xe2\x80\x94 cr\xc3\xa9" "e une room, ou entre le code de ton pote puis Rejoindre."),
                    area, juce::Justification::centredLeft);
        return;
    }

    for (auto& [id, u] : s.getUsers())
    {
        const bool me = id == s.getMyId();
        auto label = u.name + (me ? " (toi)" : "");
        auto focus = u.focus.isNotEmpty() ? u.focus : u8 ("\xe2\x80\xa6");
        auto fName = font (12.0f, 600), fFocus = font (10.5f, 400);
        const int w = juce::jmax (juce::GlyphArrangement::getStringWidthInt (fName, label),
                                  juce::GlyphArrangement::getStringWidthInt (fFocus, focus)) + 38;
        juce::Rectangle<int> chip (x, area.getY() + 1, w, area.getHeight() - 2);
        if (chip.getRight() > area.getRight()) break;
        g.setColour (panel2);
        g.fillRoundedRectangle (chip.toFloat(), 8.0f);
        g.setColour (line);
        g.drawRoundedRectangle (chip.toFloat().reduced (0.5f), 8.0f, 1.0f);
        g.setColour (colourForUser (id));
        g.fillEllipse ((float) chip.getX() + 11.0f, (float) chip.getCentreY() - 4.5f, 9.0f, 9.0f);
        g.setColour (text);
        g.setFont (fName);
        g.drawText (label, chip.getX() + 28, chip.getY() + 3, w - 32, chip.getHeight() / 2 - 1, juce::Justification::bottomLeft);
        g.setColour (dim);
        g.setFont (fFocus);
        g.drawText (focus, chip.getX() + 28, chip.getCentreY() + 1, w - 32, chip.getHeight() / 2 - 4, juce::Justification::topLeft);
        x += w + 8;
    }
}

void LocalHeartEditor::resized()
{
    auto r = getLocalBounds();

    // --- En-tête --------------------------------------------------------------
    headerArea = r.removeFromTop (124);
    auto head = headerArea.reduced (18, 0);
    brandArea = head.removeFromLeft (118);
    head.removeFromLeft (30);

    auto labels = head.withY (headerArea.getY() + 16).withHeight (16);
    auto fields = head.withY (headerArea.getY() + 34).withHeight (34);
    const bool online = proc.getSession().getStatus() != lh::Session::Status::offline;

    auto take = [&] (int w, juce::Label* l, juce::Component* c, int gap = 10)
    {
        auto lr = labels.removeFromLeft (w); auto fr = fields.removeFromLeft (w);
        if (l != nullptr) l->setBounds (lr);
        if (c != nullptr) c->setBounds (fr);
        labels.removeFromLeft (gap); fields.removeFromLeft (gap);
        return fr;
    };

    settingsBtn.setBounds (fields.removeFromRight (78));
    labels.removeFromRight (88); fields.removeFromRight (10);

    take (150, &nameLbl, &nameEdit, 16);
    if (! online)
    {
        take (150, nullptr, &createBtn, 4);
        take (34, nullptr, &orLbl, 4);
        take (140, &codeLbl, &codeEdit, 6);
        take (110, nullptr, &joinBtn, 16);
        roomCodeArea = {};
    }
    else
    {
        roomCodeArea = take (170, &codeLbl, nullptr, 6);
        take (84, nullptr, &copyBtn, 16);
        take (110, nullptr, &leaveBtn, 16);
    }
    take (72, &bpmLbl, &bpmEdit, 0);

    auto rowB = head.withY (headerArea.getY() + 78).withHeight (34);
    statusLbl.setBounds (rowB.removeFromRight (300));
    usersArea = rowB;

    // --- Rack -----------------------------------------------------------------
    rackArea = r.removeFromLeft (280);
    auto left = rackArea.reduced (18, 18);
    rackTitle.setBounds (left.removeFromTop (16));
    left.removeFromTop (10);
    for (auto& row : rows)
    {
        auto top = left.removeFromTop (16);
        row.hint.setBounds (top.removeFromRight (140));
        row.label.setBounds (top);
        left.removeFromTop (4);
        auto ln = left.removeFromTop (34);
        row.removeBtn.setBounds (ln.removeFromRight (34));
        ln.removeFromRight (6);
        row.editBtn.setBounds (ln.removeFromRight (64));
        ln.removeFromRight (6);
        row.pluginBtn.setBounds (ln);
        left.removeFromTop (14);
    }
    left.removeFromTop (4);
    scanBtn.setBounds (left.removeFromTop (34));
    left.removeFromTop (8);
    scanBarArea = left.removeFromTop (3);
    left.removeFromTop (4);
    scanLbl.setBounds (left.removeFromTop (30));

    // --- Barre de piste -------------------------------------------------------
    trackBarArea = r.removeFromTop (70);
    auto bar = trackBarArea.reduced (16, 0);
    auto barLabels = bar.withY (trackBarArea.getY() + 10).withHeight (16);
    auto barFields = bar.withY (trackBarArea.getY() + 28).withHeight (32);

    auto col = [&] (int w, juce::Label* l, juce::Component* c)
    {
        if (l != nullptr) l->setBounds (barLabels.removeFromLeft (w)); else barLabels.removeFromLeft (w);
        if (c != nullptr) c->setBounds (barFields.removeFromLeft (w)); else barFields.removeFromLeft (w);
        barLabels.removeFromLeft (10);
        barFields.removeFromLeft (10);
    };
    col (160, &trackLbl, &trackEdit);
    col (120, &loopLbl, &loopBox);
    col (80, &gridLbl, &gridBox);
    barFields.removeFromLeft (10);
    for (auto* b : { toolDraw.get(), toolCut.get(), toolChop.get(), toolStretch.get() })
    {
        b->setBounds (barFields.removeFromLeft (34));
        barFields.removeFromLeft (4);
    }
    barFields.removeFromLeft (10);
    x2Btn.setBounds (barFields.removeFromLeft (42));
    barFields.removeFromLeft (4);
    half2Btn.setBounds (barFields.removeFromLeft (42));
    barFields.removeFromLeft (16);
    trackStatusLbl.setBounds (barFields);

    // --- Règle + piano roll ---------------------------------------------------
    rulerArea = r.removeFromTop (24);
    viewport.setBounds (r);
    const int innerW = r.getWidth() - viewport.getScrollBarThickness();
    pianoRoll.setSize (innerW, 128 * SharedPianoRoll::rowH);
    rulerArea.setWidth (innerW);
}

void LocalHeartEditor::refresh()
{
    auto& s = proc.getSession();
    const bool online = s.getStatus() == lh::Session::Status::online;
    const bool inRoom = s.getStatus() != lh::Session::Status::offline;
    createBtn.setVisible (! inRoom);
    orLbl.setVisible (! inRoom);
    codeEdit.setVisible (! inRoom);
    joinBtn.setVisible (! inRoom);
    copyBtn.setVisible (inRoom && s.getRoom().isNotEmpty());
    leaveBtn.setVisible (inRoom);
    leaveBtn.setButtonText (online ? "Quitter" : "Annuler");
    nameEdit.setEnabled (! inRoom);
    codeLbl.setText (inRoom ? "ROOM" : "CODE DE LA ROOM", juce::dontSendNotification);
    if (inRoom != (roomCodeArea.getWidth() > 0)) resized();
    statusLbl.setText (s.getStatusText(), juce::dontSendNotification);
    statusLbl.setColour (juce::Label::textColourId, online ? mint : (s.getLastError().isNotEmpty() ? warn : dim));

    if (! trackEdit.hasKeyboardFocus (true))
        trackEdit.setText (proc.getTrackId(), false);

    // BPM : celui de la session, sinon celui de FL
    if (! bpmEdit.hasKeyboardFocus (true))
    {
        const double b = s.getSharedBpm() > 0.0 ? s.getSharedBpm() : proc.getBpm();
        bpmEdit.setText (juce::String (b, std::abs (b - std::round (b)) < 1.0e-3 ? 0 : 2), false);
    }

    loopBox.setSelectedId ((int) proc.getTrack().loopBeats, juce::dontSendNotification);

    auto& t = proc.getTrack();
    bool anyMissing = false;
    for (int i = 0; i < lh::kNumSlots; ++i)
    {
        auto& row = rows[(size_t) i];
        auto& slot = t.slots[(size_t) i];
        auto st = proc.getSlotStatus (i);
        juce::String txt = slot.used ? slot.pluginName() : (i == 0 ? u8 ("+ Choisir un instrument") : u8 ("+ Ajouter un effet"));
        juce::String hint;
        if (st == LocalHeartProcessor::SlotStatus::missing)
        {
            hint = "pas chez toi";
            anyMissing = true;
        }
        else if (i == 0 && ! slot.used)
            hint = u8 ("piano int\xc3\xa9gr\xc3\xa9 actif");
        else if (slot.used && slot.by.isNotEmpty() && slot.by != s.getMyId() && s.nameFor (slot.by).isNotEmpty())
            hint = "par " + s.nameFor (slot.by);

        row.pluginBtn.setButtonText (txt);
        row.pluginBtn.setColour (juce::TextButton::textColourOffId,
                                 st == LocalHeartProcessor::SlotStatus::missing ? warn : slot.used ? text : dim);
        row.hint.setText (hint, juce::dontSendNotification);
        row.hint.setColour (juce::Label::textColourId, st == LocalHeartProcessor::SlotStatus::missing ? warn : mint.withAlpha (0.75f));
        row.editBtn.setEnabled (st == LocalHeartProcessor::SlotStatus::local);
        row.removeBtn.setEnabled (slot.used);
    }

    // Ligne d'état de la piste
    juce::String status;
    juce::Colour statusCol = dim;
    const double sb = s.getSharedBpm(), fb = proc.getBpm();
    if (anyMissing)
    {
        status = proc.getRenderStatus().isNotEmpty() ? proc.getRenderStatus()
                                                     : u8 ("Plugin manquant : le son vient d'un autre participant");
        statusCol = warn;
    }
    else if (online && sb > 0.0 && std::abs (sb - fb) > 0.05)
    {
        status = u8 ("FL est \xc3\xa0 ") + juce::String (fb, 1) + u8 (" BPM \xe2\x80\x94 mets FL \xc3\xa0 ")
               + juce::String (sb, 1) + " (tempo de la session)";
        statusCol = warn;
    }
    else if (proc.getRenderStatus().isNotEmpty())
        status = proc.getRenderStatus();
    else if (online && sb > 0.0)
    {
        status = u8 ("Cal\xc3\xa9 sur ") + juce::String (sb, 1) + " BPM";
        statusCol = mint.withAlpha (0.85f);
    }
    trackStatusLbl.setText (status, juce::dontSendNotification);
    trackStatusLbl.setColour (juce::Label::textColourId, statusCol);

    auto& lib = proc.getLibrary();
    scanBtn.setEnabled (! lib.isScanning());
    scanBtn.setButtonText (lib.isScanning() ? u8 ("Scan en cours\xe2\x80\xa6") : juce::String ("Scanner les nouveaux plugins"));
    scanLbl.setText (lib.isScanning() ? lib.getScanText() + "   " + juce::String ((int) (lib.getProgress() * 100)) + " %"
                                      : lib.getScanText().isNotEmpty() ? lib.getScanText()
                                      : juce::String (lib.getNumKnown()) + " plugins",
                     juce::dontSendNotification);

    pianoRoll.repaint();
    repaint();
}

void LocalHeartEditor::changeListenerCallback (juce::ChangeBroadcaster*)
{
    refresh();
}

void LocalHeartEditor::timerCallback()
{
    if (proc.isPlaying() || ! proc.getSession().getUsers().empty() || proc.getAuditionPitch() >= 0)
    {
        pianoRoll.repaint();
        repaint (rulerArea);
    }
    if (++ticks % 15 == 0) refresh();   // tempo de FL, etc.
}

void LocalHeartEditor::showPluginMenu (int slot)
{
    auto types = proc.getLibrary().getTypes();
    juce::PopupMenu menu;
    std::map<juce::String, juce::PopupMenu> byMaker;
    juce::Array<juce::PluginDescription> flat;

    for (auto& d : types)
    {
        if ((slot == 0) != d.isInstrument) continue;
        flat.add (d);
        byMaker[d.manufacturerName.isNotEmpty() ? d.manufacturerName : juce::String ("Autres")]
            .addItem (flat.size(), d.name + "   " + d.pluginFormatName);
    }

    if (flat.isEmpty())
        menu.addItem (-1, u8 ("Aucun plugin : clique sur \xc2\xab Scanner les nouveaux plugins \xc2\xbb"), false);
    else
        for (auto& [maker, sub] : byMaker)
            menu.addSubMenu (maker, sub);

    proc.getSession().setPresence (u8 ("Choisit un plugin \xc2\xb7 ") + proc.getTrackId(), proc.getTrackId(), false, 0, 0);

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&rows[(size_t) slot].pluginBtn),
                        [this, slot, flat] (int result)
    {
        if (result > 0 && result <= flat.size())
            proc.loadPlugin (slot, flat[result - 1]);
    });
}

//==============================================================================
namespace
{
    // Petite fenêtre pour changer l'adresse du serveur
    struct ServerSettings final : public juce::Component
    {
        ServerSettings (lh::Session& se) : session (se)
        {
            title.setText ("ADRESSE DU SERVEUR", juce::dontSendNotification);
            title.setFont (caps (9.5f));
            title.setColour (juce::Label::textColourId, dim);
            addAndMakeVisible (title);
            edit.setFont (font (13.0f, 500));
            edit.setText (se.getServer(), false);
            edit.setIndents (8, 0);
            edit.setJustification (juce::Justification::centredLeft);
            addAndMakeVisible (edit);
            ok.setColour (juce::TextButton::buttonColourId, green);
            ok.onClick = [this] { session.setServer (edit.getText()); if (auto* cb = findParentComponentOfClass<juce::CallOutBox>()) cb->dismiss(); };
            reset.onClick = [this] { edit.setText (lh::Session::defaultServer, false); };
            addAndMakeVisible (ok);
            addAndMakeVisible (reset);
            setSize (420, 104);
        }
        void resized() override
        {
            auto r = getLocalBounds().reduced (12);
            title.setBounds (r.removeFromTop (16));
            r.removeFromTop (4);
            edit.setBounds (r.removeFromTop (30));
            r.removeFromTop (8);
            ok.setBounds (r.removeFromRight (80));
            r.removeFromRight (8);
            reset.setBounds (r.removeFromRight (110));
        }
        lh::Session& session;
        juce::Label title;
        juce::TextEditor edit;
        juce::TextButton ok { "OK" }, reset { u8 ("Par d\xc3\xa9" "faut") };
    };
}

void LocalHeartEditor::showServerSettings()
{
    auto content = std::make_unique<ServerSettings> (proc.getSession());
    content->setLookAndFeel (&laf);
    juce::CallOutBox::launchAsynchronously (std::move (content), settingsBtn.getScreenBounds(), nullptr);
}
