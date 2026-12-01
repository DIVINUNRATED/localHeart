#include "EditorParts.h"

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
    setMouseCursor (juce::MouseCursor::IBeamCursor);
    setTooltip (u8 ("Glisse ici pour cr\xc3\xa9" "er une boucle \xc2\xb7 double-clic pour l'enlever"));
}

double RulerBar::beatAt (int x) const
{
    return juce::jlimit (0.0, proc.getTrack().loopBeats, roll.xToBeat (x + roll.viewX()));
}

void RulerBar::paint (juce::Graphics& g)
{
    const double L = proc.getTrack().loopBeats;
    const int vx = roll.viewX();
    auto b = getLocalBounds();

    juce::ColourGradient bgGrad (juce::Colour (0xff0c2716), 0.0f, 0.0f, juce::Colour (0xff071a0e), 0.0f, (float) b.getHeight(), false);
    g.setGradientFill (bgGrad);
    g.fillRect (b);
    g.setColour (juce::Colours::black);
    g.drawHorizontalLine (b.getBottom() - 1, 0.0f, (float) b.getWidth());

    const bool on = proc.isRegionOn();
    double ra = proc.getRegionStart(), rb = ra + proc.getRegionLength();
    if (dragging) { ra = juce::jmin (dragA, dragB); rb = juce::jmax (dragA, dragB); }
    if (on || dragging)
    {
        const float x0 = (float) (roll.beatToX (ra) - vx), x1 = (float) (roll.beatToX (rb) - vx);
        juce::Rectangle<float> band (x0, 4.0f, x1 - x0, (float) b.getHeight() - 8.0f);
        g.setColour (accent().withAlpha (on && ! dragging ? 0.35f : 0.2f));
        g.fillRoundedRectangle (band, 4.0f);
        g.setColour (accent());
        g.drawRoundedRectangle (band, 4.0f, 1.2f);
    }

    for (double beat = 0.0; beat < L - 1.0e-6; beat += 1.0)
    {
        const int x = (int) roll.beatToX (beat) - vx;
        if (x < SharedPianoRoll::keysW - 2 || x > b.getRight()) continue;
        const bool bar = std::fmod (beat, 4.0) < 1.0e-6;
        g.setColour (bar ? text.withAlpha (0.45f) : faint);
        if (bar) g.fillRect (x, 6, 1, b.getHeight() - 6);
        else     g.fillRect (x, b.getBottom() - 6, 1, 5);
        if (bar)
        {
            g.setColour (text);
            g.setFont (caps (13.0f));
            g.drawText (juce::String ((int) (beat / 4.0) + 1), x + 6, 0, 40, b.getHeight(), juce::Justification::centredLeft);
        }
    }

    // Coin : bouton boucle
    auto corner = juce::Rectangle<int> (0, 0, SharedPianoRoll::keysW, b.getHeight());
    g.setColour (juce::Colour (0xff041009));
    g.fillRect (corner);
    led (g, { (float) corner.getX() + 12.0f, (float) corner.getCentreY() }, 4.0f, accent(), on);
    g.setColour (on ? text : dim);
    g.setFont (caps (11.0f));
    g.drawText ("LOOP", corner.withTrimmedLeft (22), juce::Justification::centredLeft);

    if (proc.isPlaying())
    {
        const float x = (float) (roll.beatToX (proc.getDisplayBeat()) - vx);
        juce::Path tri;
        tri.addTriangle (x - 6.0f, 3.0f, x + 6.0f, 3.0f, x, (float) b.getHeight() - 4.0f);
        g.setColour (lcdGreen);
        g.fillPath (tri);
    }
}

void RulerBar::mouseDown (const juce::MouseEvent& e)
{
    if (e.x < SharedPianoRoll::keysW)
    {
        // Clic sur « BOUCLE / MOTIF » : active / désactive la boucle
        proc.setRegion (proc.getRegionStart(), proc.getRegionLength(), ! proc.isRegionOn());
        return;
    }
    dragA = dragB = std::floor (beatAt (e.x) / roll.gridBeats) * roll.gridBeats;
    dragging = true;
    repaint();
}

void RulerBar::mouseDrag (const juce::MouseEvent& e)
{
    if (! dragging) return;
    dragB = std::round (beatAt (e.x) / roll.gridBeats) * roll.gridBeats;
    repaint();
}

void RulerBar::mouseUp (const juce::MouseEvent&)
{
    if (! dragging) return;
    dragging = false;
    const double a = juce::jmin (dragA, dragB), len = std::abs (dragB - dragA);
    if (len >= roll.gridBeats - 1.0e-6)
        proc.setRegion (a, len, true);
    repaint();
    roll.repaint();
}

void RulerBar::mouseDoubleClick (const juce::MouseEvent&)
{
    dragging = false;
    proc.setRegion (proc.getRegionStart(), proc.getRegionLength(), false);
    roll.repaint();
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
        w->addButton (juce::String::fromUTF8 ("Créer"), 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton ("Annuler", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        juce::Component::SafePointer<TracksPanel> safe (this);
        w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, w] (int r)
        {
            if (safe != nullptr && r == 1)
                safe->proc.openTrack (w->getTextEditorContents ("name"));
        }), true);
    };
    addAndMakeVisible (addBtn);
    proc.getSession().addChangeListener (this);
    proc.addChangeListener (this);
}

TracksPanel::~TracksPanel()
{
    proc.getSession().removeChangeListener (this);
    proc.removeChangeListener (this);
}

void TracksPanel::changeListenerCallback (juce::ChangeBroadcaster*)
{
    // Ne redessine que si la liste des pistes, leur instrument ou qui est dessus a changé
    auto& s = proc.getSession();
    juce::String sig = proc.getTrackId();
    for (auto& n : names())
    {
        auto* t = s.getTrack (n);
        sig << "|" << n << (t != nullptr ? t->firstInstrumentName() + t->patch.substring (0, 20) : juce::String());
    }
    for (auto& [id, u] : s.getUsers()) sig << "#" << id << u.track;
    if (sig == lastSig) return;
    lastSig = sig;
    repaint();
}

juce::StringArray TracksPanel::names() const
{
    juce::StringArray n;
    for (auto& [id, t] : proc.getSession().getTracks())
    {
        bool content = ! t.notes.empty();
        for (auto& s : t.slots) content = content || s.used;
        if (content || id == proc.getTrackId()) n.add (id);
    }
    n.sortNatural();
    return n;
}

void TracksPanel::resized()
{
    addBtn.setBounds (getLocalBounds().removeFromBottom (32));
}

juce::Rectangle<int> TracksPanel::cellBounds (int i) const
{
    return { 2, 2 + i * 40, getWidth() - 4, 36 };
}

int TracksPanel::cellAt (juce::Point<int> pt) const
{
    if (pt.y >= getHeight() - 40) return -1;
    const int i = (pt.y - 2) / 40;
    return juce::isPositiveAndBelow (i, names().size()) ? i : -1;
}

void TracksPanel::paint (juce::Graphics& g)
{
    // Liste façon Pip-Boy : la piste en cours en barre verte pleine, numéro à droite
    auto& s = proc.getSession();
    auto n = names();
    for (int i = 0; i < n.size(); ++i)
    {
        auto r = cellBounds (i);
        if (r.getBottom() > getHeight() - 40) break;
        const bool current = n[i] == proc.getTrackId();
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
        const auto col = current ? ink : text;
        g.setColour (col);
        g.setFont (caps (17.0f));
        g.drawText (n[i], r.withTrimmedLeft (10).withTrimmedRight (40).withHeight (r.getHeight() - 12), juce::Justification::centredLeft);
        const bool synth = t != nullptr && t->patch.isNotEmpty() && lh::mod::Patch::fromJson (t->patch).active;
        juce::String sub = t != nullptr && t->hasInstrument() ? t->firstInstrumentName() + (synth ? " + Synth" : "")
                         : synth ? juce::String ("localHeart Synth") : u8 ("piano int\xc3\xa9gr\xc3\xa9");
        g.setColour (col.withAlpha (current ? 0.75f : 0.6f));
        g.setFont (font (10.5f));
        g.drawText (sub, r.withTrimmedLeft (10).withTop (r.getBottom() - 15), juce::Justification::centredLeft);
        g.setColour (col);
        g.setFont (caps (17.0f));
        g.drawText (juce::String (i + 1), r.withTrimmedRight (10), juce::Justification::centredRight);

        // qui est sur cette piste
        int dx = r.getRight() - 34;
        for (auto& [uid, u] : s.getUsers())
        {
            if (! (uid == s.getMyId() ? current : u.track == n[i])) continue;
            auto c = colourForUser ? colourForUser (uid) : text;
            g.setColour (current ? ink : c);
            g.fillRect (dx - 4, r.getCentreY() - 4, 7, 7);
            dx -= 11;
        }
    }
    if (n.isEmpty())
    {
        g.setColour (dim);
        g.setFont (font (11.0f));
        g.drawFittedText ("Aucune piste pour l'instant.", getLocalBounds().withTrimmedBottom (40), juce::Justification::centredTop, 2);
    }
}

void TracksPanel::mouseMove (const juce::MouseEvent& e)
{
    const int c = cellAt (e.getPosition());
    if (c != hoverRow) { hoverRow = c; repaint(); }
    setMouseCursor (c >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
}

void TracksPanel::mouseExit (const juce::MouseEvent&) { hoverRow = -1; repaint(); }

void TracksPanel::mouseDown (const juce::MouseEvent& e)
{
    auto n = names();
    const int c = cellAt (e.getPosition());
    if (c >= 0) proc.openTrack (n[c]);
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
