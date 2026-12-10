#include "EditorParts.h"
#include "MidiImport.h"

using namespace theme;

namespace
{
    juce::String u8 (const char* s) { return juce::String::fromUTF8 (s); }

    void drawPanelTitle (juce::Graphics& g, const juce::String& t, juce::Rectangle<int> r, juce::Colour c)
    {
        g.setColour (c);
        g.setFont (caps (12.0f));
        g.drawText (t, r, juce::Justification::centredLeft);
    }
}

//==============================================================================
IconButton::IconButton (const juce::String& tip, juce::Path i, bool f) : juce::Button (tip), icon (std::move (i)), filled (f)
{
    setTooltip (tip);
}

void IconButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    const bool on = getToggleState();
    auto r = getLocalBounds().toFloat().reduced (2.0f);
    roundPad (g, r, colour, on, over, down);
    auto d = r.withSizeKeepingCentre (juce::jmin (r.getWidth(), r.getHeight()), juce::jmin (r.getWidth(), r.getHeight()));
    auto area = d.reduced (d.getWidth() * 0.32f);
    auto p = icon;
    p.applyTransform (p.getTransformToScaleToFit (area, true));
    g.setColour (on ? juce::Colours::black.withAlpha (0.8f) : (over ? theme::text : theme::dim));
    if (filled) g.fillPath (p);
    else g.strokePath (p, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

//==============================================================================
RulerBar::RulerBar (LocalHeartProcessor& p, SharedPianoRoll& r) : proc (p), roll (r)
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    setTooltip (u8 ("Clic : placer la t\xc3\xaa" "te de lecture \xc2\xb7 glisser : boucle \xc2\xb7 double-clic : enlever la boucle \xc2\xb7 "
                    "molette : d\xc3\xa9" "filer (Ctrl = zoom) \xc2\xb7 clic droit gliss\xc3\xa9 : d\xc3\xa9placer la vue"));
}

double RulerBar::beatAt (int x) const
{
    return juce::jmax (0.0, roll.xToBeat (x + roll.viewX()));     // pas de limite : on peut aller après la fin
}

void RulerBar::paint (juce::Graphics& g)
{
    const double L = roll.patternBeats();
    const int vx = roll.viewX();
    auto b = getLocalBounds();
    const bool patMode = ! proc.getSession().isSongMode();

    juce::ColourGradient bgGrad (panel2, 0.0f, 0.0f, recessCol, 0.0f, (float) b.getHeight(), false);
    g.setGradientFill (bgGrad);
    g.fillRect (b);
    g.setColour (juce::Colours::black);
    g.drawHorizontalLine (b.getBottom() - 1, 0.0f, (float) b.getWidth());

    const bool on = proc.isRegionOn() && patMode;
    double ra = proc.getRegionStart(), rb = ra + proc.getRegionLength();
    if (looping) { ra = juce::jmin (dragA, dragB); rb = juce::jmax (dragA, dragB); }
    if (on || looping)
    {
        const float x0 = (float) (roll.beatToX (ra) - vx), x1 = (float) (roll.beatToX (rb) - vx);
        juce::Rectangle<float> band (x0, 4.0f, x1 - x0, (float) b.getHeight() - 8.0f);
        g.setColour (accent().withAlpha (on && ! looping ? 0.35f : 0.2f));
        g.fillRect (band);
        g.setColour (accent());
        g.drawRect (band, 1.2f);
    }

    // Graduations sur la partie visible (numéros de mesure espacés selon le zoom)
    const double ppb = roll.pxPerBeat();
    int barEvery = 1;
    while (barEvery * 4.0 * ppb < 34.0) barEvery *= 2;
    const double first = juce::jmax (0.0, std::floor (roll.xToBeat (vx + SharedPianoRoll::keysW)));
    for (double beat = first; roll.beatToX (beat) - vx <= b.getRight(); beat += 1.0)
    {
        const int x = (int) roll.beatToX (beat) - vx;
        if (x < SharedPianoRoll::keysW - 2) continue;
        const bool bar = std::fmod (beat, 4.0) < 1.0e-6;
        const int barNo = (int) (beat / 4.0);
        if (bar && barNo % barEvery == 0)
        {
            g.setColour (text.withAlpha (beat >= L ? 0.35f : 0.7f));
            g.fillRect (x, 6, 1, b.getHeight() - 6);
            g.setColour (beat >= L ? dim : text);
            g.setFont (caps (13.0f));
            g.drawText (juce::String (barNo + 1), x + 6, 0, 40, b.getHeight(), juce::Justification::centredLeft);
        }
        else if (ppb >= 7.0)
        {
            g.setColour (dim);
            g.fillRect (x, b.getBottom() - 6, 1, 5);
        }
    }
    // Fin du pattern
    const int endX = (int) roll.beatToX (L) - vx;
    if (endX >= SharedPianoRoll::keysW && endX <= b.getRight())
    {
        g.setColour (warn);
        g.fillRect (endX - 1, 0, 2, b.getHeight());
    }

    // Tête de lecture (arrêté : là où la lecture partira)
    if (const double pb = proc.patternBeat(); pb >= 0.0)
    {
        const float x = (float) (roll.beatToX (pb) - vx);
        if (x >= SharedPianoRoll::keysW - 6)
        {
            juce::Path tri;
            tri.addTriangle (x - 6.0f, 3.0f, x + 6.0f, 3.0f, x, (float) b.getHeight() - 4.0f);
            g.setColour (proc.isPlaying() ? lcdGreen : dim);
            g.fillPath (tri);
        }
    }

    // Coin : bouton boucle
    auto corner = juce::Rectangle<int> (0, 0, SharedPianoRoll::keysW, b.getHeight());
    g.setColour (recessCol);
    g.fillRect (corner);
    led (g, { (float) corner.getX() + 12.0f, (float) corner.getCentreY() }, 4.0f, accent(), on);
    g.setColour (on ? text : dim);
    g.setFont (caps (11.0f));
    g.drawText ("LOOP", corner.withTrimmedLeft (22), juce::Justification::centredLeft);
}

void RulerBar::mouseDown (const juce::MouseEvent& e)
{
    looping = panning = dragging = false;
    if (e.x < SharedPianoRoll::keysW)
    {
        // Clic sur « LOOP » : active / désactive la boucle (mode pattern)
        if (proc.getSession().isSongMode()) proc.getSession().setSongMode (false);
        proc.setRegion (proc.getRegionStart(), proc.getRegionLength(), ! proc.isRegionOn());
        repaint();
        return;
    }
    if (e.mods.isPopupMenu() || e.mods.isMiddleButtonDown())
    {
        panning = true;                     // déplacer la vue
        panStartX = e.getScreenX();
        panStartView = roll.viewX();
        return;
    }
    dragA = dragB = std::floor (beatAt (e.x) / roll.gridBeats + 1.0e-6) * roll.gridBeats;
    dragging = true;
    repaint();
}

void RulerBar::mouseDrag (const juce::MouseEvent& e)
{
    if (panning)
    {
        if (auto* vp = roll.findParentComponentOfClass<juce::Viewport>())
            vp->setViewPosition (juce::jmax (0, panStartView - (e.getScreenX() - panStartX)), vp->getViewPositionY());
        repaint();
        return;
    }
    if (! dragging) return;
    dragB = juce::jmax (0.0, std::round (beatAt (e.x) / roll.gridBeats) * roll.gridBeats);
    if (std::abs (dragB - dragA) >= roll.gridBeats - 1.0e-6 && e.getDistanceFromDragStartX() != 0) looping = true;
    // en bord de vue : on fait défiler
    if (auto* vp = roll.findParentComponentOfClass<juce::Viewport>())
    {
        if (e.x > getWidth() - 20) vp->setViewPosition (vp->getViewPositionX() + 12, vp->getViewPositionY());
        else if (e.x < SharedPianoRoll::keysW + 20 && vp->getViewPositionX() > 0) vp->setViewPosition (juce::jmax (0, vp->getViewPositionX() - 12), vp->getViewPositionY());
    }
    repaint();
}

void RulerBar::mouseUp (const juce::MouseEvent&)
{
    if (panning) { panning = false; return; }
    if (! dragging) return;
    dragging = false;
    if (looping)
    {
        looping = false;
        const double a = juce::jmin (dragA, dragB), len = std::abs (dragB - dragA);
        if (proc.getSession().isSongMode()) proc.getSession().setSongMode (false);    // la boucle du piano roll = mode pattern
        proc.setRegion (a, len, true);
        proc.locate (a);
    }
    else
        proc.locatePattern (dragA);       // simple clic : la tête de lecture va là
    repaint();
    roll.repaint();
}

void RulerBar::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (e.x < SharedPianoRoll::keysW) return;
    dragging = looping = false;
    proc.setRegion (proc.getRegionStart(), proc.getRegionLength(), false);
    repaint();
    roll.repaint();
}

void RulerBar::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const float d = std::abs (w.deltaX) > std::abs (w.deltaY) ? w.deltaX : w.deltaY;
    if (e.mods.isCommandDown() || e.mods.isCtrlDown())
    {
        roll.zoomBy (d > 0 ? 1.15 : 1.0 / 1.15, e.x + roll.viewX());
        return;
    }
    if (auto* vp = roll.findParentComponentOfClass<juce::Viewport>())
        vp->setViewPosition (juce::jmax (0, vp->getViewPositionX() - juce::roundToInt (d * 240.0f)), vp->getViewPositionY());
    repaint();
}

void RulerBar::mouseMagnify (const juce::MouseEvent& e, float scale)
{
    roll.zoomBy (scale, e.x + roll.viewX());
}

//==============================================================================
void ToolbarStrip::setItems (std::map<juce::String, juce::Component*> it, const juce::StringArray& o)
{
    items = std::move (it);
    order.clear();
    for (auto& id : o)
        if (id == "|" || items.count (id)) order.add (id);
    for (auto& [id, c] : items)     // éléments ajoutés depuis : à la fin
        if (! order.contains (id)) order.add (id);
    for (auto& [id, c] : items) addAndMakeVisible (c);
    resized();
}

void ToolbarStrip::setEditMode (bool e)
{
    editMode = e;
    for (auto& [id, c] : items) c->setInterceptsMouseClicks (! e, ! e);
    setMouseCursor (e ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
    repaint();
}

int ToolbarStrip::widthOf (const juce::String& id) const
{
    if (id == "|") return 10;
    if (id == "x2" || id == "half") return 44;
    return 36;
}

int ToolbarStrip::requiredWidth() const
{
    int w = 0;
    for (auto& id : order) w += widthOf (id) + 4;
    return juce::jmax (0, w - 4);
}

void ToolbarStrip::resized()
{
    int x = 0;
    for (auto& id : order)
    {
        const int w = widthOf (id);
        if (auto it = items.find (id); it != items.end())
            it->second->setBounds (x, 0, w, getHeight());
        x += w + 4;
    }
}

int ToolbarStrip::indexAt (int px) const
{
    int x = 0;
    for (int i = 0; i < order.size(); ++i)
    {
        const int w = widthOf (order[i]);
        if (px < x + w + 2) return i;
        x += w + 4;
    }
    return order.size() - 1;
}

void ToolbarStrip::paint (juce::Graphics& g)
{
    int x = 0;
    for (auto& id : order)
    {
        if (id == "|")
        {
            g.setColour (line);
            g.fillRect (x + 4, 6, 1, getHeight() - 12);
        }
        x += widthOf (id) + 4;
    }
}

void ToolbarStrip::paintOverChildren (juce::Graphics& g)
{
    if (! editMode) return;
    g.setColour (accent().withAlpha (0.10f));
    g.fillRect (getLocalBounds());
    juce::Path border;
    border.addRectangle (getLocalBounds().toFloat().reduced (0.5f));
    juce::Path dashed;
    const float dashes[] = { 4.0f, 3.0f };
    juce::PathStrokeType (1.0f).createDashedStroke (dashed, border, dashes, 2);
    g.setColour (accent());
    g.fillPath (dashed);
    if (draggingIndex >= 0)
    {
        int x = 0;
        for (int i = 0; i < draggingIndex; ++i) x += widthOf (order[i]) + 4;
        g.setColour (accent().withAlpha (0.35f));
        g.fillRect (x, 0, widthOf (order[draggingIndex]), getHeight());
    }
}

void ToolbarStrip::mouseDown (const juce::MouseEvent& e)
{
    if (! editMode) return;
    draggingIndex = indexAt (e.x);
    repaint();
}

void ToolbarStrip::mouseDrag (const juce::MouseEvent& e)
{
    if (! editMode || draggingIndex < 0) return;
    const int target = juce::jlimit (0, order.size() - 1, indexAt (e.x));
    if (target != draggingIndex)
    {
        order.move (draggingIndex, target);
        draggingIndex = target;
        resized();
        repaint();
    }
}

void ToolbarStrip::mouseUp (const juce::MouseEvent&)
{
    if (! editMode) return;
    draggingIndex = -1;
    repaint();
    if (onOrderChanged) onOrderChanged (order);
}

//==============================================================================
TracksPanel::TracksPanel (LocalHeartProcessor& p) : proc (p)
{
    addBtn.setButtonText ("+ Nouvelle piste");
    addBtn.onClick = [this]
    {
        auto* w = new juce::AlertWindow ("Nouvelle piste", u8 ("Nom de la piste (ton pote la verra dans sa liste) :"),
                                         juce::MessageBoxIconType::NoIcon);
        w->addTextEditor ("name", "", "");
        w->addButton (u8 ("Créer"), 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton ("Annuler", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        juce::Component::SafePointer<TracksPanel> safe (this);
        w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, w] (int r)
        {
            if (safe != nullptr && r == 1)
                safe->proc.openTrack (w->getTextEditorContents ("name"));
        }), true);
    };
    addAndMakeVisible (addBtn);
    allBtn.setButtonText ("Tout jouer");
    allBtn.setTooltip (u8 ("Enlève les solos et les mutes : toutes les pistes jouent"));
    allBtn.onClick = [this] { proc.getSession().playAll(); };
    addChildComponent (allBtn);
    proc.getSession().addChangeListener (this);
    proc.addChangeListener (this);
    changeListenerCallback (nullptr);
}

TracksPanel::~TracksPanel()
{
    proc.getSession().removeChangeListener (this);
    proc.removeChangeListener (this);
}

void TracksPanel::changeListenerCallback (juce::ChangeBroadcaster*)
{
    // Ne redessine que si la liste des pistes, leur instrument, solo / mute ou qui est dessus a changé
    auto& s = proc.getSession();
    juce::String sig = proc.getTrackId();
    for (auto& n : names())
    {
        auto* t = s.getTrack (n);
        sig << "|" << n << (s.isSolo (n) ? "S" : "") << (s.isMuted (n) ? "M" : "")
            << (t != nullptr ? t->firstInstrumentName() + t->patch.substring (0, 20) : juce::String());
    }
    for (auto& [id, u] : s.getUsers()) sig << "#" << id << u.track;
    if (sig == lastSig) return;
    if (! lastSig.startsWith (proc.getTrackId() + "|"))      // piste ouverte changée : on la garde visible
    {
        const int y = names().indexOf (proc.getTrackId()) * 40, h = listArea().getHeight();
        if (h > 40) scroll = juce::jlimit (juce::jmax (0, y + 40 - h), juce::jmax (0, y), scroll);
    }
    lastSig = sig;
    allBtn.setVisible (s.anySolo() || ! s.getMuted().empty());
    repaint();
}

juce::StringArray TracksPanel::names() const
{
    juce::StringArray n;
    for (auto& [id, t] : proc.getSession().getTracks())
        if (t.hasContent() || id == proc.getTrackId()) n.add (id);
    n.sortNatural();
    return n;
}

juce::Rectangle<int> TracksPanel::listArea() const
{
    return getLocalBounds().withTrimmedTop (26).withTrimmedBottom (56);
}

void TracksPanel::resized()
{
    addBtn.setBounds (getLocalBounds().removeFromBottom (32));
    allBtn.setBounds (getLocalBounds().removeFromTop (22).removeFromRight (86));
}

juce::Rectangle<int> TracksPanel::cellBounds (int i) const
{
    return { 2, listArea().getY() + 2 + i * 40 - scroll, getWidth() - 4, 36 };
}

int TracksPanel::cellAt (juce::Point<int> pt) const
{
    if (! listArea().contains (pt)) return -1;
    const int i = (pt.y - listArea().getY() - 2 + scroll) / 40;
    return juce::isPositiveAndBelow (i, names().size()) ? i : -1;
}

TracksPanel::Zone TracksPanel::zoneAt (juce::Point<int> pt, int& row) const
{
    row = cellAt (pt);
    if (row < 0) return Zone::none;
    const auto r = cellBounds (row);
    return soloBounds (r).expanded (2).contains (pt) ? Zone::solo : muteBounds (r).expanded (2).contains (pt) ? Zone::mute : Zone::row;
}

void TracksPanel::paint (juce::Graphics& g)
{
    // Liste façon Pip-Boy : la piste en cours en barre verte pleine
    auto& s = proc.getSession();
    auto n = names();

    // Ce qu'on entend avec Play
    int heard = 0;
    juce::String only;
    for (auto& t : n) if (s.isAudible (t)) { ++heard; only = t; }
    g.setFont (caps (12.5f));
    g.setColour (heard == n.size() ? dim : warn);
    g.drawText (heard == n.size() ? u8 ("PISTES  (jouent toutes ensemble)")
                : heard == 1 ? u8 ("TU ENTENDS : ") + only
                : u8 ("TU ENTENDS ") + juce::String (heard) + u8 (" PISTES SUR ") + juce::String (n.size()),
                getLocalBounds().removeFromTop (22).withTrimmedLeft (2).withTrimmedRight (allBtn.isVisible() ? 92 : 0), juce::Justification::centredLeft);

    g.setFont (font (11.5f));
    g.setColour (text.withAlpha (0.7f));
    g.drawText (u8 ("Glisse une piste dans FL : ses notes en MIDI"), getLocalBounds().withTrimmedBottom (36).removeFromBottom (16).withTrimmedLeft (2), juce::Justification::centredLeft);

    const auto list = listArea();
    scroll = juce::jlimit (0, juce::jmax (0, n.size() * 40 - list.getHeight()), scroll);
    juce::Graphics::ScopedSaveState save (g);
    g.reduceClipRegion (list);
    for (int i = 0; i < n.size(); ++i)
    {
        auto r = cellBounds (i);
        if (! r.intersects (list)) continue;
        const bool current = n[i] == proc.getTrackId();
        const bool audible = s.isAudible (n[i]);
        auto* t = s.getTrack (n[i]);
        if (current)
        {
            g.setColour (text.withAlpha (0.2f));
            g.fillRect (r.expanded (2, 1));
            g.setColour (text);
            g.fillRect (r);
        }
        else if (i == hoverRow)
        {
            g.setColour (text.withAlpha (0.08f));
            g.fillRect (r);
            g.setColour (dim);
            g.drawRect (r, 1);
        }
        const auto col = (current ? ink : text).withMultipliedAlpha (audible ? 1.0f : 0.45f);

        // S et M : pleins quand ils sont actifs
        auto pad = [&] (juce::Rectangle<int> b, const char* letter, bool on, juce::Colour c, bool over)
        {
            const auto line = current ? ink : text;
            if (on) { g.setColour (current ? ink : c); g.fillRect (b); }
            else if (over) { g.setColour (line.withAlpha (0.2f)); g.fillRect (b); }
            g.setColour (on ? (current ? ink : c) : line.withAlpha (0.55f));
            g.drawRect (b, 1);
            g.setFont (caps (13.0f));
            g.setColour (on ? (current ? c : ink) : line.withAlpha (0.85f));
            g.drawText (letter, b, juce::Justification::centred);
        };
        pad (soloBounds (r), "S", s.isSolo (n[i]), warn, i == hoverRow && hoverZone == Zone::solo);
        pad (muteBounds (r), "M", s.isMuted (n[i]), ledRed, i == hoverRow && hoverZone == Zone::mute);

        // qui est sur cette piste
        int dx = soloBounds (r).getX() - 10;
        for (auto& [uid, u] : s.getUsers())
        {
            if (! (uid == s.getMyId() ? current : u.track == n[i])) continue;
            auto c = colourForUser ? colourForUser (uid) : text;
            g.setColour (current ? ink : c);
            g.fillRect (dx - 4, r.getCentreY() - 4, 7, 7);
            dx -= 11;
        }

        const int textW = dx - r.getX() - 10;
        g.setColour (col);
        g.setFont (caps (17.0f));
        g.drawText (n[i], r.getX() + 10, r.getY(), textW, r.getHeight() - 12, juce::Justification::centredLeft);
        const bool synth = t != nullptr && t->patch.isNotEmpty() && lh::mod::Patch::fromJson (t->patch).active;
        juce::String sub = t != nullptr && t->hasInstrument() ? t->firstInstrumentName() + (synth ? " + Synth" : "")
                         : synth ? juce::String ("localHeart Synth") : u8 ("piano intégré");
        g.setColour (col.withMultipliedAlpha (current ? 0.8f : 0.65f));
        g.setFont (font (10.5f));
        g.drawText (sub, r.getX() + 10, r.getBottom() - 15, textW, 15, juce::Justification::centredLeft);
    }

    // Petite barre quand la liste dépasse
    if (n.size() * 40 > list.getHeight())
    {
        const float total = (float) n.size() * 40.0f, h = (float) list.getHeight();
        g.setColour (text.withAlpha (0.5f));
        g.fillRect ((float) getWidth() - 2.0f, (float) list.getY() + h * (float) scroll / total, 2.0f, h * h / total);
    }
}

juce::String TracksPanel::getTooltip()
{
    int row = -1;
    switch (zoneAt (getMouseXYRelative(), row))
    {
        case Zone::solo: return u8 ("Solo : n'entendre que cette piste (Maj + clic pour en ajouter une)");
        case Zone::mute: return u8 ("Muet : couper cette piste, chez toi seulement");
        case Zone::row:  return u8 ("Clic : ouvrir. Glisser dans FL : ses notes en MIDI. Clic droit : plus d'options");
        case Zone::none: break;
    }
    return {};
}

void TracksPanel::mouseMove (const juce::MouseEvent& e)
{
    int c = -1;
    const auto z = zoneAt (e.getPosition(), c);
    if (c != hoverRow || z != hoverZone) { hoverRow = c; hoverZone = z; repaint(); }
    setMouseCursor (c >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
}

void TracksPanel::mouseExit (const juce::MouseEvent&) { hoverRow = -1; hoverZone = Zone::none; repaint(); }

void TracksPanel::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    scroll = juce::jlimit (0, juce::jmax (0, names().size() * 40 - listArea().getHeight()), scroll - juce::roundToInt (w.deltaY * 200.0f));
    repaint();
}

void TracksPanel::mouseDown (const juce::MouseEvent& e)
{
    int row = -1;
    const auto z = zoneAt (e.getPosition(), row);
    pressed.clear();
    dragged = false;
    if (row < 0) return;
    const auto name = names()[row];
    auto& s = proc.getSession();
    if (e.mods.isPopupMenu()) showMenu (name);
    else if (z == Zone::solo) s.toggleSolo (name, ! (e.mods.isShiftDown() || e.mods.isCommandDown()));
    else if (z == Zone::mute) s.setMuted (name, ! s.isMuted (name));
    else pressed = name;
}

void TracksPanel::mouseDrag (const juce::MouseEvent& e)
{
    if (pressed.isEmpty() || dragged || e.getDistanceFromDragStart() < 8) return;
    dragged = true;
    auto* t = proc.getSession().getTrack (pressed);
    if (t == nullptr || t->notes.empty()) return;
    auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("localHeart")
                    .getChildFile (juce::File::createLegalFileName (pressed) + ".mid");
    if (lh::exportMidiFile (file, { *t }))
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this);
}

void TracksPanel::mouseUp (const juce::MouseEvent&)
{
    if (pressed.isNotEmpty() && ! dragged) proc.openTrack (pressed);
    pressed.clear();
}

void TracksPanel::showMenu (const juce::String& track)
{
    auto& s = proc.getSession();
    juce::PopupMenu m;
    m.addSectionHeader (track);
    m.addItem (1, "Solo", true, s.isSolo (track));
    m.addItem (2, "Muet", true, s.isMuted (track));
    m.addItem (3, u8 ("Tout jouer"), s.anySolo() || ! s.getMuted().empty());
    m.addSeparator();
    m.addItem (4, u8 ("Exporter toutes les pistes en MIDI…"));
    m.addSeparator();
    m.addItem (5, u8 ("Supprimer la piste (pour tout le monde)…"));
    juce::Component::SafePointer<TracksPanel> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options(), [safe, track] (int r)
    {
        if (safe == nullptr) return;
        auto& se = safe->proc.getSession();
        if (r == 1) se.toggleSolo (track, true);
        else if (r == 2) se.setMuted (track, ! se.isMuted (track));
        else if (r == 3) se.playAll();
        else if (r == 4) safe->exportAll();
        else if (r == 5)
            juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::WarningIcon, "Supprimer " + track + " ?",
                                                u8 ("Ses notes et ses plugins disparaissent pour toute la room. C'est définitif."), "Supprimer", "Annuler", nullptr,
                                                juce::ModalCallbackFunction::create ([safe, track] (int ok) { if (ok == 1 && safe != nullptr) safe->proc.getSession().deleteTrack (track); }));
    });
}

void TracksPanel::exportAll()
{
    chooser = std::make_unique<juce::FileChooser> (u8 ("Exporter toutes les pistes"),
                                                   juce::File::getSpecialLocation (juce::File::userDesktopDirectory).getChildFile ("localHeart.mid"), "*.mid");
    juce::Component::SafePointer<TracksPanel> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                          [safe] (const juce::FileChooser& fc)
    {
        const auto f = fc.getResult();
        if (safe == nullptr || f == juce::File()) return;
        std::vector<lh::Track> all;
        for (auto& n : safe->names())
            if (auto* t = safe->proc.getSession().getTrack (n); t != nullptr && ! t->notes.empty()) all.push_back (*t);
        if (! lh::exportMidiFile (f.withFileExtension ("mid"), all))
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "localHeart", u8 ("Impossible d'écrire ce fichier."));
    });
}

//==============================================================================
MidiPanel::MidiPanel (LocalHeartProcessor& p, SharedPianoRoll& r) : proc (p), roll (r)
{
    importBtn.setButtonText (u8 ("Importer un MIDI\xe2\x80\xa6"));
    importBtn.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Importer un fichier MIDI", juce::File(), "*.mid;*.midi");
        juce::Component::SafePointer<MidiPanel> safe (this);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                                | juce::FileBrowserComponent::canSelectMultipleItems,
                              [safe] (const juce::FileChooser& fc)
        {
            if (safe == nullptr) return;
            juce::StringArray files;
            for (auto& f : fc.getResults()) files.add (f.getFullPathName());
            safe->roll.importMidiFiles (files, 0.0, false);
        });
    };
    addAndMakeVisible (importBtn);
    proc.getSession().addChangeListener (this);
}

MidiPanel::~MidiPanel() { proc.getSession().removeChangeListener (this); }

void MidiPanel::changeListenerCallback (juce::ChangeBroadcaster*)
{
    juce::String sig;
    for (auto& m : proc.getSession().getMidiLibrary()) sig << m.id << ";";
    if (sig == lastSig) return;
    lastSig = sig;
    repaint();
}

void MidiPanel::resized() { importBtn.setBounds (getLocalBounds().removeFromTop (32)); }

juce::Rectangle<int> MidiPanel::listArea() const { return getLocalBounds().withTrimmedTop (40); }

int MidiPanel::rowAt (int y) const
{
    const int top = listArea().getY() + 6;
    const int r = (y - top) / rowH;
    return y >= top && juce::isPositiveAndBelow (r, (int) proc.getSession().getMidiLibrary().size()) ? r : -1;
}

void MidiPanel::paint (juce::Graphics& g)
{
    auto& s = proc.getSession();
    auto& lib = s.getMidiLibrary();
    auto area = listArea();

    lcd (g, area.toFloat());
    auto inner = area.reduced (8, 6);

    if (dropHover)
    {
        g.setColour (lcdGreen.withAlpha (0.12f));
        g.fillRect (inner);
    }

    if (lib.empty())
    {
        g.setColour (lcdGreen.withAlpha (0.75f));
        g.setFont (lcdFont (17.0f));
        g.drawFittedText (u8 ("GLISSE UN .MID ICI\nOU CLIQUE IMPORTER.\n\nPARTAG\xc3\x89 AVEC LA ROOM.\nGLISSE-LE DANS LE\nPIANO ROLL POUR L'AJOUTER."),
                          inner, juce::Justification::centredTop, 8);
        return;
    }

    int y = inner.getY();
    for (int i = 0; i < (int) lib.size(); ++i)
    {
        if (y + rowH > inner.getBottom()) break;
        auto& m = lib[(size_t) i];
        juce::Rectangle<int> r (inner.getX(), y, inner.getWidth(), rowH - 4);
        const bool hot = i == hoverRow;
        if (hot)
        {
            g.setColour (lcdGreen.withAlpha (0.85f));
            g.fillRect (r);
        }
        const auto c = hot ? lcdBg : lcdGreen;
        lcdText (g, "> " + m.name.toUpperCase(), r.withHeight (20).withTrimmedRight (24), 19.0f, juce::Justification::centredLeft, c);
        auto who = s.nameFor (m.by);
        juce::String sub = juce::String ((int) m.notes.size()) + " NOTES  " + juce::String ((int) (m.beats / 4.0)) + " MES.";
        if (who.isNotEmpty()) sub << "  " << who.toUpperCase();
        g.setColour (c.withAlpha (0.7f));
        g.setFont (lcdFont (15.0f));
        g.drawText (sub, r.withY (r.getY() + 19).withHeight (16).withTrimmedLeft (16), juce::Justification::centredLeft, false);
        if (hot)
        {
            g.setColour (lcdBg);
            g.setFont (lcdFont (20.0f));
            g.drawText ("X", r.removeFromRight (22), juce::Justification::centred);
        }
        y += rowH;
    }
}

void MidiPanel::mouseMove (const juce::MouseEvent& e)
{
    const int r = rowAt (e.y);
    if (r != hoverRow) { hoverRow = r; repaint(); }
    setMouseCursor (r >= 0 ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
}

void MidiPanel::mouseExit (const juce::MouseEvent&) { hoverRow = -1; repaint(); }

void MidiPanel::mouseDown (const juce::MouseEvent& e)
{
    dragStarted = false;
    const int r = rowAt (e.y);
    if (r >= 0 && e.x > getWidth() - 32)   // X
        proc.getSession().removeMidi (proc.getSession().getMidiLibrary()[(size_t) r].id);
}

void MidiPanel::mouseDrag (const juce::MouseEvent& e)
{
    const int r = rowAt (e.getMouseDownY());
    if (r < 0 || dragStarted || e.getDistanceFromDragStart() < 6) return;
    if (auto* dnd = juce::DragAndDropContainer::findParentDragContainerFor (this))
    {
        dragStarted = true;
        auto& m = proc.getSession().getMidiLibrary()[(size_t) r];
        juce::Image ghost (juce::Image::ARGB, 160, 26, true);
        {
            juce::Graphics g (ghost);
            plate (g, { 0.0f, 0.0f, 160.0f, 26.0f }, green);
            g.setColour (text);
            g.setFont (title (13.0f));
            g.drawText (m.name, 8, 0, 150, 26, juce::Justification::centredLeft);
        }
        dnd->startDragging ("lhmidi:" + m.id, this, juce::ScaledImage (ghost));
    }
}

void MidiPanel::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int r = rowAt (e.y);
    if (r >= 0)
        roll.insertMidi (proc.getSession().getMidiLibrary()[(size_t) r].id, proc.isRegionOn() ? proc.getRegionStart() : 0.0);
}

bool MidiPanel::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
        if (f.endsWithIgnoreCase (".mid") || f.endsWithIgnoreCase (".midi")) return true;
    return false;
}

void MidiPanel::filesDropped (const juce::StringArray& files, int, int)
{
    dropHover = false;
    roll.importMidiFiles (files, 0.0, false);
    repaint();
}

//==============================================================================
CustomizePanel::CustomizePanel (std::function<void (bool)> setEdit, bool editing)
    : setToolbarEdit (std::move (setEdit)), toolbarEditing (editing)
{
    bgChoose.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> (u8 ("Image d'arri\xc3\xa8re-plan"), juce::File(), "*.png;*.jpg;*.jpeg");
        juce::Component::SafePointer<CustomizePanel> safe (this);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [safe] (const juce::FileChooser& fc)
        {
            if (safe != nullptr && fc.getResult().existsAsFile())
                safe->ui->set ("background", fc.getResult().getFullPathName());
        });
    };
    bgClear.onClick = [this] { ui->set ("background", juce::String()); };

    for (auto* s : { &bgOpacity, &crackle })
    {
        s->setSliderStyle (juce::Slider::LinearHorizontal);
        s->setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        s->setRange (0.0, 1.0, 0.01);
        addAndMakeVisible (s);
    }
    bgOpacity.setValue (ui->backgroundOpacity(), juce::dontSendNotification);
    crackle.setValue (ui->crackle(), juce::dontSendNotification);
    bgOpacity.onDragEnd = [this] { ui->set ("bgOpacity", bgOpacity.getValue()); };
    crackle.onDragEnd = [this] { ui->set ("wear", crackle.getValue()); };

    rackSide.setButtonText (ui->rackOnRight() ? "Rack : a droite" : "Rack : a gauche");
    rackSide.onClick = [this]
    {
        ui->set ("rackRight", ! ui->rackOnRight());
        rackSide.setButtonText (ui->rackOnRight() ? "Rack : a droite" : "Rack : a gauche");
    };

    reorder.setButtonText (toolbarEditing ? "Terminer" : u8 ("D\xc3\xa9placer les outils"));
    reorder.onClick = [this]
    {
        toolbarEditing = ! toolbarEditing;
        setToolbarEdit (toolbarEditing);
        reorder.setButtonText (toolbarEditing ? "Terminer" : u8 ("D\xc3\xa9placer les outils"));
    };
    resetTools.setButtonText (u8 ("Par d\xc3\xa9" "faut"));
    resetTools.onClick = [this] { ui->set ("toolOrder", juce::String()); };

    for (auto* b : { &bgChoose, &bgClear, &rackSide, &reorder, &resetTools })
        addAndMakeVisible (b);

    setSize (440, 372);
}

void CustomizePanel::resized()
{
    auto r = getLocalBounds().reduced (16);
    r.removeFromTop (22 + 22);                          // titre + « couleur »
    swatchArea = r.removeFromTop (32);
    r.removeFromTop (14 + 20);                          // « arrière-plan »
    auto row = r.removeFromTop (30);
    bgChoose.setBounds (row.removeFromLeft (190));
    row.removeFromLeft (8);
    bgClear.setBounds (row.removeFromLeft (100));
    r.removeFromTop (6);
    bgOpacity.setBounds (r.removeFromTop (24));
    r.removeFromTop (8 + 20);                           // « craquelures »
    crackle.setBounds (r.removeFromTop (24));
    r.removeFromTop (10 + 20);                          // « disposition »
    row = r.removeFromTop (30);
    rackSide.setBounds (row.removeFromLeft (150));
    row.removeFromLeft (8);
    reorder.setBounds (row.removeFromLeft (150));
    row.removeFromLeft (8);
    resetTools.setBounds (row);
}

void CustomizePanel::paint (juce::Graphics& g)
{
    g.fillAll (moduleCol);
    auto r = getLocalBounds().reduced (16);
    g.setColour (text);
    g.setFont (caps (17.0f));
    g.drawText ("PERSONNALISER", r.removeFromTop (22), juce::Justification::centredLeft);

    drawPanelTitle (g, "COULEUR", r.removeFromTop (22), dim);
    for (int i = 0; i < numAccents; ++i)
    {
        juce::Rectangle<float> sw ((float) swatchArea.getX() + i * 44.0f, (float) swatchArea.getY(), 32.0f, 32.0f);
        roundPad (g, sw, accents()[i], i == ui->accent(), false, false);
    }
    r.removeFromTop (32 + 14);
    drawPanelTitle (g, u8 ("ARRI\xc3\x88RE-PLAN (et son opacit\xc3\xa9)"), r.removeFromTop (20), dim);
    r.removeFromTop (30 + 6 + 24 + 8);
    drawPanelTitle (g, "USURE (GRAIN)", r.removeFromTop (20), dim);
    r.removeFromTop (24 + 10);
    drawPanelTitle (g, "DISPOSITION", r.removeFromTop (20), dim);
}

void CustomizePanel::mouseDown (const juce::MouseEvent& e)
{
    if (! swatchArea.contains (e.getPosition())) return;
    const int i = (e.x - swatchArea.getX()) / 44;
    if (juce::isPositiveAndBelow (i, numAccents))
    {
        ui->set ("accent", i);
        repaint();
    }
}

//==============================================================================
MacroKnob::MacroKnob (LocalHeartProcessor& p, juce::String l, lh::mod::Type t, int pi)
    : proc (p), label (std::move (l)), type (t), param (pi)
{
    setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
    setTooltip (label + juce::String::fromUTF8 (" du synth\xc3\xa9 (glisser haut/bas, double-clic = d\xc3\xa9" "faut)"));
}

lh::mod::ModuleState* MacroKnob::target()
{
    for (auto& m : patch.modules) if (m.type == type) return &m;
    return nullptr;
}

float MacroKnob::norm (float v) const
{
    auto& d = lh::mod::defOf (type).params[(size_t) param];
    return d.log ? std::log (v / d.min) / std::log (d.max / d.min) : (v - d.min) / (d.max - d.min);
}

float MacroKnob::denorm (float n) const
{
    auto& d = lh::mod::defOf (type).params[(size_t) param];
    n = juce::jlimit (0.0f, 1.0f, n);
    return d.log ? d.min * std::pow (d.max / d.min, n) : d.min + n * (d.max - d.min);
}

void MacroKnob::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    auto* m = target();
    const float v = m != nullptr ? m->params[(size_t) param] : 0.0f;
    const float n = m != nullptr ? norm (v) : 0.0f;

    g.setColour (dim);
    g.setFont (caps (10.0f));
    g.drawText (label, b.removeFromTop (13.0f), juce::Justification::centred);
    const float d = juce::jmin (b.getWidth(), b.getHeight() - 12.0f) - 4.0f;
    auto k = juce::Rectangle<float> (d, d).withCentre ({ b.getCentreX(), b.getY() + d * 0.5f + 2.0f });
    const float a0 = juce::MathConstants<float>::pi * -0.75f, a1 = juce::MathConstants<float>::pi * 0.75f, a = a0 + (a1 - a0) * n;

    recess (g, k, d * 0.5f);
    juce::Path arc;
    arc.addCentredArc (k.getCentreX(), k.getCentreY(), d * 0.5f - 3.0f, d * 0.5f - 3.0f, 0.0f, a0, a, true);
    g.setColour (accent());
    g.strokePath (arc, juce::PathStrokeType (2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    auto cap = k.reduced (d * 0.24f);
    juce::ColourGradient cg (juce::Colour (0xff1d7a3c), cap.getX(), cap.getY(), juce::Colour (0xff06170c), cap.getX(), cap.getBottom(), false);
    g.setGradientFill (cg);
    g.fillEllipse (cap);
    g.setColour (text);
    g.drawLine (k.getCentreX() + std::sin (a) * d * 0.1f, k.getCentreY() - std::cos (a) * d * 0.1f,
                k.getCentreX() + std::sin (a) * d * 0.3f, k.getCentreY() - std::cos (a) * d * 0.3f, 2.0f);

    juce::String val;
    auto& pd = lh::mod::defOf (type).params[(size_t) param];
    if (juce::String (pd.unit) == "Hz") val = v >= 1000.0f ? juce::String (v / 1000.0f, 1) + "k" : juce::String ((int) v);
    else if (juce::String (pd.unit) == "s") val = v < 1.0f ? juce::String ((int) (v * 1000.0f)) + "ms" : juce::String (v, 2) + "s";
    else val = juce::String ((int) std::round (n * 100.0f)) + "%";
    g.setColour (text);
    g.setFont (font (10.5f, 600));
    g.drawText (m != nullptr ? val : juce::String ("-"), b.withTop (k.getBottom() + 1.0f), juce::Justification::centredTop);
}

void MacroKnob::mouseDown (const juce::MouseEvent&)
{
    patch = proc.getPatch();
    if (auto* m = target()) startNorm = norm (m->params[(size_t) param]);
}

void MacroKnob::mouseDrag (const juce::MouseEvent& e)
{
    auto* m = target();
    if (m == nullptr) return;
    m->params[(size_t) param] = denorm (startNorm - e.getDistanceFromDragStartY() / (e.mods.isShiftDown() ? 800.0f : 180.0f));
    proc.setPatch (patch);
    repaint();
}

void MacroKnob::mouseDoubleClick (const juce::MouseEvent&)
{
    patch = proc.getPatch();
    if (auto* m = target())
    {
        m->params[(size_t) param] = lh::mod::defOf (type).params[(size_t) param].def;
        proc.setPatch (patch);
        repaint();
    }
}
