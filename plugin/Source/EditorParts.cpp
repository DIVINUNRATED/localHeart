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
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    const bool on = getToggleState();
    plate (g, r, on ? green : (over ? panel2.brighter (0.06f) : panel2), down || on);
    if (on)
    {
        g.setColour (accent().withAlpha (0.8f));
        g.fillRect (r.getX() + 4.0f, r.getBottom() - 3.0f, r.getWidth() - 8.0f, 1.5f);
    }
    auto area = r.reduced (r.getWidth() * 0.26f);
    auto p = icon;
    p.applyTransform (p.getTransformToScaleToFit (area, true));
    g.setColour (on ? theme::text : (over ? theme::text.withAlpha (0.9f) : theme::dim));
    if (filled) g.fillPath (p);
    else g.strokePath (p, juce::PathStrokeType (1.5f, juce::PathStrokeType::mitered, juce::PathStrokeType::square));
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

    g.setColour (juce::Colour (0xf00d1510));
    g.fillRect (b);
    g.setColour (juce::Colours::black);
    g.drawHorizontalLine (b.getBottom() - 1, 0.0f, (float) b.getWidth());

    // Zone de boucle
    const bool on = proc.isRegionOn();
    double ra = proc.getRegionStart(), rb = ra + proc.getRegionLength();
    if (dragging) { ra = juce::jmin (dragA, dragB); rb = juce::jmax (dragA, dragB); }
    if (on || dragging)
    {
        const float x0 = (float) (roll.beatToX (ra) - vx), x1 = (float) (roll.beatToX (rb) - vx);
        g.setColour (accent().withAlpha (on && ! dragging ? 0.30f : 0.18f));
        g.fillRect (x0, 3.0f, x1 - x0, (float) b.getHeight() - 6.0f);
        g.setColour (accent());
        g.fillRect (x0, 3.0f, 2.0f, (float) b.getHeight() - 6.0f);
        g.fillRect (x1 - 2.0f, 3.0f, 2.0f, (float) b.getHeight() - 6.0f);
    }

    for (double beat = 0.0; beat < L - 1.0e-6; beat += 1.0)
    {
        const int x = (int) roll.beatToX (beat) - vx;
        if (x < SharedPianoRoll::keysW - 2 || x > b.getRight()) continue;
        const bool bar = std::fmod (beat, 4.0) < 1.0e-6;
        g.setColour (bar ? text.withAlpha (0.55f) : faint);
        if (bar) g.fillRect (x, 4, 1, b.getHeight() - 4);
        else     g.fillRect (x, b.getBottom() - 6, 1, 5);
        if (bar)
        {
            g.setColour (text.withAlpha (0.9f));
            g.setFont (title (14.0f));
            g.drawText (juce::String ((int) (beat / 4.0) + 1), x + 6, 0, 40, b.getHeight(), juce::Justification::centredLeft);
        }
    }

    // Coin du clavier
    g.setColour (juce::Colour (0xff070806));
    g.fillRect (0, 0, SharedPianoRoll::keysW, b.getHeight());
    g.setColour (on ? accent() : faint);
    g.setFont (caps (10.0f));
    g.drawText (on ? "BOUCLE" : "MOTIF", 0, 0, SharedPianoRoll::keysW, b.getHeight(), juce::Justification::centred);

    if (proc.isPlaying())
    {
        const float x = (float) (roll.beatToX (proc.getDisplayBeat()) - vx);
        juce::Path tri;
        tri.addTriangle (x - 6.0f, 3.0f, x + 6.0f, 3.0f, x, (float) b.getHeight() - 4.0f);
        g.setColour (text);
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

void TracksPanel::changeListenerCallback (juce::ChangeBroadcaster*) { repaint(); }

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

void TracksPanel::paint (juce::Graphics& g)
{
    auto& s = proc.getSession();
    auto n = names();
    auto area = getLocalBounds().withTrimmedBottom (40);
    int y = area.getY();

    for (int i = 0; i < n.size(); ++i)
    {
        if (y + rowH > area.getBottom()) break;
        juce::Rectangle<int> r (area.getX(), y, area.getWidth(), rowH - 4);
        const bool current = n[i] == proc.getTrackId();
        auto* t = s.getTrack (n[i]);

        plate (g, r.toFloat(), current ? green.darker (0.2f) : (i == hoverRow ? panel2.brighter (0.05f) : panel2), current);
        if (current)
        {
            g.setColour (accent());
            g.fillRect (r.getX(), r.getY(), 3, r.getHeight());
        }

        g.setColour (faint);
        g.setFont (font (10.0f, 600));
        g.drawText (juce::String (i + 1).paddedLeft ('0', 2), r.getX() + 10, r.getY(), 20, r.getHeight(), juce::Justification::centredLeft);

        g.setColour (current ? text : text.withAlpha (0.85f));
        g.setFont (title (15.0f));
        g.drawText (n[i], r.getX() + 34, r.getY() + 3, r.getWidth() - 80, 18, juce::Justification::centredLeft);

        juce::String sub = t != nullptr && t->slots[0].used ? t->slots[0].pluginName() : u8 ("piano int\xc3\xa9gr\xc3\xa9");
        sub << u8 (" \xc2\xb7 ") << (t != nullptr ? (int) t->notes.size() : 0) << " notes";
        g.setColour (dim);
        g.setFont (font (10.0f));
        g.drawText (sub, r.getX() + 34, r.getY() + 19, r.getWidth() - 80, 14, juce::Justification::centredLeft);

        // Qui est sur cette piste
        int dx = r.getRight() - 14;
        for (auto& [uid, u] : s.getUsers())
        {
            const bool here = uid == s.getMyId() ? current : u.track == n[i];
            if (! here) continue;
            g.setColour (colourForUser ? colourForUser (uid) : text);
            g.fillEllipse ((float) dx - 4.0f, (float) r.getCentreY() - 4.0f, 8.0f, 8.0f);
            g.setColour (juce::Colours::black);
            g.drawEllipse ((float) dx - 4.0f, (float) r.getCentreY() - 4.0f, 8.0f, 8.0f, 1.0f);
            dx -= 12;
        }
        y += rowH;
    }

    if (n.isEmpty())
    {
        g.setColour (dim);
        g.setFont (font (11.0f));
        g.drawFittedText ("Aucune piste pour l'instant.", area, juce::Justification::centredTop, 2);
    }
}

void TracksPanel::mouseMove (const juce::MouseEvent& e)
{
    const int r = e.y / rowH;
    if (r != hoverRow) { hoverRow = r < names().size() && e.y < getHeight() - 40 ? r : -1; repaint(); }
}

void TracksPanel::mouseExit (const juce::MouseEvent&) { hoverRow = -1; repaint(); }

void TracksPanel::mouseDown (const juce::MouseEvent& e)
{
    auto n = names();
    const int r = e.y / rowH;
    if (e.y < getHeight() - 40 && juce::isPositiveAndBelow (r, n.size()))
        proc.openTrack (n[r]);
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

void MidiPanel::changeListenerCallback (juce::ChangeBroadcaster*) { repaint(); }

void MidiPanel::resized() { importBtn.setBounds (getLocalBounds().removeFromTop (32)); }

juce::Rectangle<int> MidiPanel::listArea() const { return getLocalBounds().withTrimmedTop (40); }

int MidiPanel::rowAt (int y) const
{
    const int r = (y - listArea().getY()) / rowH;
    return y >= listArea().getY() && juce::isPositiveAndBelow (r, (int) proc.getSession().getMidiLibrary().size()) ? r : -1;
}

void MidiPanel::paint (juce::Graphics& g)
{
    auto& s = proc.getSession();
    auto& lib = s.getMidiLibrary();
    auto area = listArea();

    if (dropHover)
    {
        g.setColour (accent().withAlpha (0.12f));
        g.fillRect (area);
        g.setColour (accent());
        g.drawRect (area, 1);
    }

    if (lib.empty())
    {
        g.setColour (dim);
        g.setFont (font (11.0f));
        g.drawFittedText (u8 ("Glisse un .mid ici, ou clique Importer.\nTout le monde dans la room y a acc\xc3\xa8s.\n\nEnsuite : glisse un MIDI dans le piano roll (ou double-clic)."),
                          area.reduced (4, 8), juce::Justification::centredTop, 6);
        return;
    }

    int y = area.getY();
    for (int i = 0; i < (int) lib.size(); ++i)
    {
        if (y + rowH > area.getBottom()) break;
        auto& m = lib[(size_t) i];
        juce::Rectangle<int> r (area.getX(), y, area.getWidth(), rowH - 4);
        plate (g, r.toFloat(), i == hoverRow ? panel2.brighter (0.06f) : panel2);

        // petite icône partition
        g.setColour (accent());
        for (int k = 0; k < 4; ++k)
            g.fillRect (r.getX() + 9 + k * 4, r.getCentreY() + 4 - (k % 3) * 4, 3, 3);

        g.setColour (text);
        g.setFont (title (14.0f));
        g.drawText (m.name, r.getX() + 32, r.getY() + 3, r.getWidth() - 60, 18, juce::Justification::centredLeft);
        auto who = s.nameFor (m.by);
        juce::String sub = juce::String ((int) m.notes.size()) + " notes " + u8 ("\xc2\xb7 ") + juce::String ((int) (m.beats / 4.0)) + " mes.";
        if (who.isNotEmpty()) sub << u8 (" \xc2\xb7 par ") << who;
        g.setColour (dim);
        g.setFont (font (10.0f));
        g.drawText (sub, r.getX() + 32, r.getY() + 19, r.getWidth() - 60, 14, juce::Justification::centredLeft);

        if (i == hoverRow)
        {
            g.setColour (dim);
            g.setFont (title (16.0f));
            g.drawText (u8 ("\xc3\x97"), r.removeFromRight (26), juce::Justification::centred);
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
    if (r >= 0 && e.x > getWidth() - 26)   // ×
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
    crackle.onDragEnd = [this] { ui->set ("crackle", crackle.getValue()); };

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
    g.fillAll (panel);
    auto r = getLocalBounds().reduced (16);
    g.setColour (text);
    g.setFont (title (18.0f));
    g.drawText ("Personnaliser", r.removeFromTop (22), juce::Justification::centredLeft);

    drawPanelTitle (g, "COULEUR", r.removeFromTop (22), dim);
    for (int i = 0; i < numAccents; ++i)
    {
        juce::Rectangle<float> sw ((float) swatchArea.getX() + i * 44.0f, (float) swatchArea.getY(), 36.0f, 28.0f);
        plate (g, sw, accents()[i]);
        if (i == ui->accent())
        {
            g.setColour (text);
            g.drawRect (sw.expanded (3.0f), 1.5f);
        }
    }
    r.removeFromTop (32 + 14);
    drawPanelTitle (g, u8 ("ARRI\xc3\x88RE-PLAN (et son opacit\xc3\xa9)"), r.removeFromTop (20), dim);
    r.removeFromTop (30 + 6 + 24 + 8);
    drawPanelTitle (g, "CRAQUELURES", r.removeFromTop (20), dim);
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
