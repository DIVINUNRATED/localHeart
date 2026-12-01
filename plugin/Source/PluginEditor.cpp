#include "PluginEditor.h"

namespace
{
    const juce::Colour bg       (0xff15171b);
    const juce::Colour panel    (0xff1d2026);
    const juce::Colour panel2   (0xff252930);
    const juce::Colour textCol  (0xffe6e8ec);
    const juce::Colour dimText  (0xff8b919b);
    const juce::Colour accent   (0xffff4d6d);
    const juce::Colour warn     (0xffffb347);
    const juce::Colour okCol    (0xff5be37d);

    bool isBlackKey (int p) { auto k = p % 12; return k == 1 || k == 3 || k == 6 || k == 8 || k == 10; }

    juce::String noteName (int p)
    {
        static const char* n[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        return juce::String (n[p % 12]) + juce::String (p / 12 - 1);
    }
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
    auto& t = proc.getTrack();
    const int pitch = yToPitch (pt.y);
    const double b = xToBeat (pt.x);
    const lh::Note* found = nullptr;
    for (auto& [id, n] : t.notes)
        if (n.pitch == pitch && b >= n.start && b < n.start + n.len)
            found = &n;
    return found;
}

void SharedPianoRoll::paint (juce::Graphics& g)
{
    auto& t = proc.getTrack();
    auto& session = proc.getSession();
    const double L = t.loopBeats;
    const int w = getWidth();
    auto clip = g.getClipBounds();

    // Lignes de hauteur
    for (int p = 0; p < 128; ++p)
    {
        const int y = pitchToY (p);
        if (y + rowH < clip.getY() || y > clip.getBottom()) continue;
        g.setColour (isBlackKey (p) ? juce::Colour (0xff181a1f) : juce::Colour (0xff1e2127));
        g.fillRect (keysW, y, w - keysW, rowH);
        if (p % 12 == 0)
        {
            g.setColour (juce::Colour (0xff2c3038));
            g.drawHorizontalLine (y + rowH - 1, (float) keysW, (float) w);
        }
        // Clavier
        g.setColour (isBlackKey (p) ? juce::Colour (0xff2a2d33) : juce::Colour (0xffd8dbe0));
        g.fillRect (0, y, keysW - 2, rowH - 1);
        if (p % 12 == 0)
        {
            g.setColour (juce::Colour (0xff30333a));
            g.setFont (9.0f);
            g.drawText (noteName (p), 2, y, keysW - 6, rowH, juce::Justification::centredRight);
        }
    }

    // Grille temporelle
    for (double b = 0.0; b <= L + 1.0e-6; b += gridBeats)
    {
        const float x = (float) beatToX (b);
        const bool bar = std::fmod (b, 4.0) < 1.0e-6;
        const bool beat = std::fmod (b, 1.0) < 1.0e-6;
        g.setColour (bar ? juce::Colour (0xff474c57) : beat ? juce::Colour (0xff30343c) : juce::Colour (0xff23262c));
        g.drawVerticalLine ((int) x, (float) clip.getY(), (float) clip.getBottom());
    }

    // Notes (couleur = auteur)
    for (auto& [id, n] : t.notes)
    {
        juce::Rectangle<float> r ((float) beatToX (n.start), (float) pitchToY (n.pitch) + 1.0f,
                                  (float) (beatToX (n.start + n.len) - beatToX (n.start)), (float) rowH - 2.0f);
        if (! r.toNearestInt().intersects (clip)) continue;
        auto c = n.by.isEmpty() || session.getUsers().count (n.by) == 0 ? (n.by == session.getMyId() ? accent : juce::Colour (0xff8a8f98))
                                                                     : session.colourFor (n.by);
        g.setColour (c.withAlpha (0.85f));
        g.fillRoundedRectangle (r, 2.0f);
        g.setColour (c.brighter (0.6f));
        g.drawRoundedRectangle (r, 2.0f, 1.0f);
    }

    // Tête de lecture
    if (proc.isPlaying())
    {
        const double pos = std::fmod (std::fmod (proc.getPpq(), L) + L, L);
        const float x = (float) beatToX (pos);
        g.setColour (juce::Colours::white.withAlpha (0.7f));
        g.drawVerticalLine ((int) x, (float) clip.getY(), (float) clip.getBottom());
    }

    // Souris des autres sur cette piste
    for (auto& [id, u] : session.getUsers())
    {
        if (id == session.getMyId() || ! u.hasCursor || u.track != proc.getTrackId()) continue;
        const float x = (float) beatToX (u.cursorBeat);
        const float y = (float) ((127.0 - u.cursorPitch) * rowH);
        juce::Path arrow;
        arrow.startNewSubPath (x, y);
        arrow.lineTo (x, y + 16.0f);
        arrow.lineTo (x + 4.5f, y + 12.0f);
        arrow.lineTo (x + 11.0f, y + 12.0f);
        arrow.closeSubPath();
        g.setColour (u.colour);
        g.fillPath (arrow);
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.strokePath (arrow, juce::PathStrokeType (1.0f));

        g.setFont (11.0f);
        const int tw = juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), u.name) + 10;
        juce::Rectangle<float> tag (x + 10.0f, y + 14.0f, (float) tw, 16.0f);
        g.setColour (u.colour);
        g.fillRoundedRectangle (tag, 4.0f);
        g.setColour (juce::Colours::black);
        g.drawText (u.name, tag, juce::Justification::centred);
    }
}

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
    s.setPresence (juce::String::fromUTF8 ("Piano roll · ") + proc.getTrackId(), proc.getTrackId(), true, b, p);
}

void SharedPianoRoll::mouseMove (const juce::MouseEvent& e)
{
    sendPresence (&e);
    auto* n = noteAt (e.getPosition());
    const bool edge = n != nullptr && std::abs (e.position.x - beatToX (n->start + n->len)) < 6.0;
    setMouseCursor (edge ? juce::MouseCursor::LeftRightResizeCursor
                         : n != nullptr ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
}

void SharedPianoRoll::mouseExit (const juce::MouseEvent&)
{
    sendPresence (nullptr);
}

void SharedPianoRoll::mouseDown (const juce::MouseEvent& e)
{
    if (e.x < keysW) return;
    auto* n = noteAt (e.getPosition());

    if (e.mods.isPopupMenu())
    {
        if (n != nullptr) proc.deleteNote (n->id);
        repaint();
        return;
    }

    const double b = xToBeat (e.position.x);
    if (n != nullptr)
    {
        dragNote = *n;
        if (std::abs (e.position.x - beatToX (n->start + n->len)) < 6.0)
            drag = Drag::resize;
        else
        {
            drag = Drag::move;
            dragOffset = b - n->start;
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
    repaint();
}

void SharedPianoRoll::mouseDrag (const juce::MouseEvent& e)
{
    sendPresence (&e);
    if (drag == Drag::none) return;

    const double L = proc.getTrack().loopBeats;
    auto n = dragNote;
    const double b = xToBeat (e.position.x);

    if (drag == Drag::move)
    {
        n.start = juce::jlimit (0.0, L - gridBeats, snap (b - dragOffset + gridBeats * 0.5));
        n.pitch = yToPitch (e.y);
    }
    else
    {
        n.len = juce::jmax (gridBeats, snap (b - n.start + gridBeats * 0.5));
    }

    if (n.start != dragNote.start || n.pitch != dragNote.pitch || n.len != dragNote.len)
    {
        dragNote = n;
        proc.setNote (n);
        repaint();
    }
}

void SharedPianoRoll::mouseUp (const juce::MouseEvent&)
{
    if (drag != Drag::none)
        lastLen = dragNote.len;
    drag = Drag::none;
}

void SharedPianoRoll::mouseDoubleClick (const juce::MouseEvent& e)
{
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
    laf.setColourScheme (juce::LookAndFeel_V4::getMidnightColourScheme());
    laf.setColour (juce::TextEditor::backgroundColourId, panel2);
    laf.setColour (juce::TextEditor::outlineColourId, juce::Colour (0xff353a44));
    laf.setColour (juce::TextButton::buttonColourId, panel2);
    laf.setColour (juce::ComboBox::backgroundColourId, panel2);
    laf.setColour (juce::Label::textColourId, textCol);
    setLookAndFeel (&laf);

    auto& s = proc.getSession();

    title.setText (juce::CharPointer_UTF8 ("localHeart \xe2\x99\xa5"), juce::dontSendNotification);
    title.setFont (juce::FontOptions (20.0f, juce::Font::bold));
    title.setColour (juce::Label::textColourId, accent);
    addAndMakeVisible (title);

    auto setupEdit = [this] (juce::Label& l, const juce::String& text, juce::TextEditor& ed, const juce::String& value)
    {
        l.setText (text, juce::dontSendNotification);
        l.setColour (juce::Label::textColourId, dimText);
        l.setJustificationType (juce::Justification::centredRight);
        addAndMakeVisible (l);
        ed.setText (value, false);
        ed.setFont (juce::FontOptions (14.0f));
        addAndMakeVisible (ed);
    };
    setupEdit (serverLbl, "Serveur", serverEdit, s.getServer());
    setupEdit (roomLbl, "Salon", roomEdit, s.getRoom());
    setupEdit (nameLbl, "Pseudo", nameEdit, s.getName());
    setupEdit (trackLbl, "Piste", trackEdit, proc.getTrackId());

    trackEdit.onReturnKey = [this] { proc.setTrackId (trackEdit.getText()); trackEdit.unfocusAllComponents(); };
    trackEdit.onFocusLost = [this] { proc.setTrackId (trackEdit.getText()); };

    connectBtn.onClick = [this]
    {
        auto& se = proc.getSession();
        if (se.getStatus() == lh::Session::Status::offline)
            se.connect (serverEdit.getText(), roomEdit.getText(), nameEdit.getText());
        else
            se.disconnect();
    };
    addAndMakeVisible (connectBtn);

    statusLbl.setColour (juce::Label::textColourId, dimText);
    addAndMakeVisible (statusLbl);

    loopLbl.setText ("Boucle", juce::dontSendNotification);
    loopLbl.setColour (juce::Label::textColourId, dimText);
    loopLbl.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (loopLbl);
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

    gridLbl.setText ("Grille", juce::dontSendNotification);
    gridLbl.setColour (juce::Label::textColourId, dimText);
    gridLbl.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (gridLbl);
    gridBox.addItem ("1/4", 1);
    gridBox.addItem ("1/8", 2);
    gridBox.addItem ("1/16", 4);
    gridBox.addItem ("1/32", 8);
    gridBox.setSelectedId (4, juce::dontSendNotification);
    gridBox.onChange = [this] { pianoRoll.gridBeats = 1.0 / juce::jmax (1, gridBox.getSelectedId()); pianoRoll.repaint(); };
    addAndMakeVisible (gridBox);

    trackStatusLbl.setColour (juce::Label::textColourId, dimText);
    addAndMakeVisible (trackStatusLbl);

    rackTitle.setText ("RACK DE LA PISTE", juce::dontSendNotification);
    rackTitle.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    rackTitle.setColour (juce::Label::textColourId, dimText);
    addAndMakeVisible (rackTitle);

    for (int i = 0; i < lh::kNumSlots; ++i)
    {
        auto& r = rows[(size_t) i];
        r.label.setText (i == 0 ? "Instrument" : "Effet " + juce::String (i), juce::dontSendNotification);
        r.label.setColour (juce::Label::textColourId, dimText);
        r.label.setFont (juce::FontOptions (12.0f));
        addAndMakeVisible (r.label);
        r.pluginBtn.onClick = [this, i] { showPluginMenu (i); };
        r.editBtn.onClick = [this, i] { proc.openPluginWindow (i); };
        r.removeBtn.onClick = [this, i] { proc.removePlugin (i); };
        addAndMakeVisible (r.pluginBtn);
        addAndMakeVisible (r.editBtn);
        addAndMakeVisible (r.removeBtn);
    }

    scanBtn.setButtonText ("Scanner mes plugins");
    scanBtn.onClick = [this] { proc.getLibrary().startScan(); };
    addAndMakeVisible (scanBtn);
    scanLbl.setColour (juce::Label::textColourId, dimText);
    scanLbl.setFont (juce::FontOptions (11.0f));
    scanLbl.setMinimumHorizontalScale (0.6f);
    addAndMakeVisible (scanLbl);

    viewport.setViewedComponent (&pianoRoll, false);
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);

    proc.addChangeListener (this);
    proc.getSession().addChangeListener (this);
    proc.getLibrary().addChangeListener (this);

    setResizable (true, true);
    setResizeLimits (900, 560, 2400, 1600);
    setSize (1160, 700);

    viewport.setViewPosition (0, pianoRoll.pitchToY (84));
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

void LocalHeartEditor::paint (juce::Graphics& g)
{
    g.fillAll (bg);
    g.setColour (panel);
    g.fillRect (0, 0, getWidth(), 92);
    g.fillRect (0, 92, 280, getHeight() - 92);
    g.setColour (juce::Colour (0xff2c3038));
    g.drawHorizontalLine (92, 0.0f, (float) getWidth());
    g.drawVerticalLine (280, 92.0f, (float) getHeight());

    paintUsers (g, usersArea);

    // Règle (numéros de mesures)
    const double L = proc.getTrack().loopBeats;
    g.setColour (panel2);
    g.fillRect (rulerArea);
    g.setFont (11.0f);
    for (int bar = 0; bar < (int) std::ceil (L / 4.0); ++bar)
    {
        const int x = rulerArea.getX() + (int) pianoRoll.beatToX (bar * 4.0);
        g.setColour (dimText);
        g.drawText (juce::String (bar + 1), x + 4, rulerArea.getY(), 40, rulerArea.getHeight(), juce::Justification::centredLeft);
        g.setColour (juce::Colour (0xff474c57));
        g.drawVerticalLine (x, (float) rulerArea.getY(), (float) rulerArea.getBottom());
    }
    if (proc.isPlaying())
    {
        const double pos = std::fmod (std::fmod (proc.getPpq(), L) + L, L);
        g.setColour (accent);
        const float x = (float) (rulerArea.getX() + pianoRoll.beatToX (pos));
        g.fillRect (x - 1.0f, (float) rulerArea.getY(), 3.0f, (float) rulerArea.getHeight());
    }
}

void LocalHeartEditor::paintUsers (juce::Graphics& g, juce::Rectangle<int> area)
{
    auto& s = proc.getSession();
    g.setFont (12.0f);
    int x = area.getX();

    if (s.getUsers().empty())
    {
        g.setColour (dimText);
        g.drawText (juce::CharPointer_UTF8 ("Personne connect\xc3\xa9 \xe2\x80\x94 entre un serveur et un salon, puis Connecter."),
                    area, juce::Justification::centredLeft);
        return;
    }

    for (auto& [id, u] : s.getUsers())
    {
        const bool me = id == s.getMyId();
        auto label = u.name + (me ? " (toi)" : "");
        auto focus = u.focus.isNotEmpty() ? u.focus : juce::String (juce::String::fromUTF8 ("…"));
        const int w = juce::jmax (GlyphW (label), GlyphW (focus)) + 30;
        juce::Rectangle<int> chip (x, area.getY() + 2, w, area.getHeight() - 4);
        if (chip.getRight() > area.getRight()) break;
        g.setColour (panel2);
        g.fillRoundedRectangle (chip.toFloat(), 6.0f);
        g.setColour (u.colour);
        g.fillEllipse ((float) chip.getX() + 8.0f, (float) chip.getCentreY() - 5.0f, 10.0f, 10.0f);
        g.setColour (textCol);
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.drawText (label, chip.getX() + 24, chip.getY() + 2, w - 26, chip.getHeight() / 2, juce::Justification::centredLeft);
        g.setColour (dimText);
        g.setFont (juce::FontOptions (11.0f));
        g.drawText (focus, chip.getX() + 24, chip.getCentreY(), w - 26, chip.getHeight() / 2 - 2, juce::Justification::centredLeft);
        x += w + 8;
    }
}

int LocalHeartEditor::GlyphW (const juce::String& s)
{
    return juce::GlyphArrangement::getStringWidthInt (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)), s);
}

void LocalHeartEditor::resized()
{
    auto r = getLocalBounds();

    // Ligne 1 : connexion
    auto top = r.removeFromTop (48).reduced (10, 8);
    title.setBounds (top.removeFromLeft (130));
    connectBtn.setBounds (top.removeFromRight (110));
    top.removeFromRight (8);
    nameEdit.setBounds (top.removeFromRight (120));
    nameLbl.setBounds (top.removeFromRight (56));
    roomEdit.setBounds (top.removeFromRight (120));
    roomLbl.setBounds (top.removeFromRight (50));
    serverLbl.setBounds (top.removeFromLeft (60));
    serverEdit.setBounds (top.removeFromLeft (juce::jmax (160, top.getWidth() - 10)));

    // Ligne 2 : participants + statut
    auto line2 = r.removeFromTop (44).reduced (10, 4);
    statusLbl.setBounds (line2.removeFromRight (330));
    usersArea = line2;

    // Colonne gauche : rack
    auto left = r.removeFromLeft (280).reduced (10, 10);
    rackTitle.setBounds (left.removeFromTop (20));
    left.removeFromTop (4);
    for (auto& row : rows)
    {
        row.label.setBounds (left.removeFromTop (16));
        auto line = left.removeFromTop (30);
        row.removeBtn.setBounds (line.removeFromRight (30));
        line.removeFromRight (4);
        row.editBtn.setBounds (line.removeFromRight (60));
        line.removeFromRight (4);
        row.pluginBtn.setBounds (line);
        left.removeFromTop (8);
    }
    left.removeFromTop (6);
    scanBtn.setBounds (left.removeFromTop (30));
    scanLbl.setBounds (left.removeFromTop (34));

    // Barre de piste
    auto bar = r.removeFromTop (40).reduced (10, 6);
    trackLbl.setBounds (bar.removeFromLeft (44));
    trackEdit.setBounds (bar.removeFromLeft (150));
    loopLbl.setBounds (bar.removeFromLeft (64));
    loopBox.setBounds (bar.removeFromLeft (110));
    gridLbl.setBounds (bar.removeFromLeft (56));
    gridBox.setBounds (bar.removeFromLeft (80));
    bar.removeFromLeft (12);
    trackStatusLbl.setBounds (bar);

    // Règle + piano roll
    auto roll = r.reduced (6, 0).withTrimmedBottom (6);
    rulerArea = roll.removeFromTop (20);
    viewport.setBounds (roll);
    const int innerW = roll.getWidth() - viewport.getScrollBarThickness();
    pianoRoll.setSize (innerW, 128 * SharedPianoRoll::rowH);
    rulerArea.setWidth (innerW);
}

void LocalHeartEditor::refresh()
{
    auto& s = proc.getSession();
    connectBtn.setButtonText (s.getStatus() == lh::Session::Status::offline ? "Connecter" : juce::String (juce::CharPointer_UTF8 ("D\xc3\xa9" "connecter")));
    connectBtn.setColour (juce::TextButton::buttonColourId, s.getStatus() == lh::Session::Status::online ? okCol.darker (0.6f) : panel2);
    statusLbl.setText (s.getStatusText(), juce::dontSendNotification);
    statusLbl.setColour (juce::Label::textColourId, s.getStatus() == lh::Session::Status::online ? okCol : dimText);

    if (! trackEdit.hasKeyboardFocus (true))
        trackEdit.setText (proc.getTrackId(), false);

    loopBox.setSelectedId ((int) proc.getTrack().loopBeats, juce::dontSendNotification);

    auto& t = proc.getTrack();
    bool anyMissing = false;
    for (int i = 0; i < lh::kNumSlots; ++i)
    {
        auto& row = rows[(size_t) i];
        auto& slot = t.slots[(size_t) i];
        auto st = proc.getSlotStatus (i);
        juce::String text = slot.used ? slot.pluginName() : juce::String (juce::String::fromUTF8 ("+ Choisir…"));
        if (st == LocalHeartProcessor::SlotStatus::missing)
        {
            text = juce::String (juce::CharPointer_UTF8 ("\xe2\x9a\xa0 ")) + text + " (pas chez toi)";
            anyMissing = true;
        }
        row.pluginBtn.setButtonText (text);
        row.pluginBtn.setColour (juce::TextButton::textColourOffId,
                                 st == LocalHeartProcessor::SlotStatus::missing ? warn
                                 : slot.used ? textCol : dimText);
        auto who = s.nameFor (slot.by);
        row.pluginBtn.setTooltip (slot.used ? slot.pluginName() + (who.isNotEmpty() ? juce::String::fromUTF8 (" · ajouté par ") + who : juce::String()) : juce::String());
        row.editBtn.setEnabled (st == LocalHeartProcessor::SlotStatus::local);
        row.removeBtn.setEnabled (slot.used);
    }

    juce::String status;
    if (anyMissing)
        status = proc.getRenderStatus().isNotEmpty() ? proc.getRenderStatus()
                                                     : juce::String ("Plugins manquants : le son viendra d'un autre participant");
    else if (! t.slots[0].used)
        status = "Choisis un instrument dans le rack, puis dessine des notes.";
    else
        status = juce::String (juce::CharPointer_UTF8 ("Tout est jou\xc3\xa9 en local"))
               + (proc.getRenderStatus().isNotEmpty() ? juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + proc.getRenderStatus() : juce::String());
    trackStatusLbl.setText (status, juce::dontSendNotification);
    trackStatusLbl.setColour (juce::Label::textColourId, anyMissing ? warn : dimText);

    auto& lib = proc.getLibrary();
    scanBtn.setEnabled (! lib.isScanning());
    scanLbl.setText (lib.isScanning() ? lib.getScanText() + " (" + juce::String ((int) (lib.getProgress() * 100)) + " %)"
                                      : lib.getScanText().isNotEmpty() ? lib.getScanText()
                                      : juce::String (lib.getTypes().size()) + " plugins connus",
                     juce::dontSendNotification);

    pianoRoll.repaint();
    repaint (usersArea);
}

void LocalHeartEditor::changeListenerCallback (juce::ChangeBroadcaster*)
{
    refresh();
}

void LocalHeartEditor::timerCallback()
{
    if (proc.isPlaying() || ! proc.getSession().getUsers().empty())
    {
        pianoRoll.repaint();
        repaint (rulerArea);
    }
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
        byMaker[d.manufacturerName.isNotEmpty() ? d.manufacturerName : juce::String ("?")]
            .addItem (flat.size(), d.name + "  (" + d.pluginFormatName + ")");
    }

    if (flat.isEmpty())
    {
        menu.addItem (-1, juce::CharPointer_UTF8 ("Aucun plugin trouv\xc3\xa9 : clique sur \xc2\xab Scanner mes plugins \xc2\xbb"), false);
    }
    else
    {
        for (auto& [maker, sub] : byMaker)
            menu.addSubMenu (maker, sub);
    }

    proc.getSession().setPresence (juce::String::fromUTF8 ("Choisit un plugin · ") + proc.getTrackId(), proc.getTrackId(), false, 0, 0);

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&rows[(size_t) slot].pluginBtn),
                        [this, slot, flat] (int result)
    {
        if (result > 0 && result <= flat.size())
            proc.loadPlugin (slot, flat[result - 1]);
    });
}
