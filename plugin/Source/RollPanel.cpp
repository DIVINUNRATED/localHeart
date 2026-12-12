#include "RollPanel.h"
#include "Icons.h"
#include "MidiImport.h"
#include "NoteTools.h"

using namespace theme;
using namespace icons;

RollPanel::RollPanel (LocalHeartProcessor& p) : roll (p), ruler (p, roll), lane (p, roll), proc (p)
{
    trackLbl.setFont (caps (15.0f));
    trackLbl.setColour (juce::Label::textColourId, text);
    trackLbl.setMinimumHorizontalScale (0.6f);
    addAndMakeVisible (trackLbl);
    statusLbl.setFont (font (11.0f));
    statusLbl.setJustificationType (juce::Justification::centredRight);
    statusLbl.setMinimumHorizontalScale (0.6f);
    addAndMakeVisible (statusLbl);

    gridBox.addItem ("1/4", 1);
    gridBox.addItem ("1/8", 2);
    gridBox.addItem ("1/16", 4);
    gridBox.addItem ("1/32", 8);
    gridBox.addItem ("1/3 (triolet)", 3);
    gridBox.addItem ("1/6 (triolet)", 6);
    gridBox.setSelectedId (4, juce::dontSendNotification);
    gridBox.setTooltip (u8 ("Grille : pas des notes et de la règle (Alt + N : sans grille)"));
    gridBox.onChange = [this] { roll.gridBeats = 1.0 / juce::jmax (1, gridBox.getSelectedId()); roll.repaint(); };
    addAndMakeVisible (gridBox);

    toolSelect  = std::make_unique<IconButton> (u8 ("Sélection : rectangle pour sélectionner (ou Ctrl + glisser)"), selectIcon());
    toolDraw    = std::make_unique<IconButton> (u8 ("Crayon : poser, déplacer, allonger par le bord droit"), pencilIcon());
    toolCut     = std::make_unique<IconButton> ("Couper une note en deux", scissorsIcon());
    toolChop    = std::make_unique<IconButton> ("Chop : hacher une note selon la grille", chopIcon());
    toolStretch = std::make_unique<IconButton> (u8 ("Étirer : glisser une note, ou dans le vide pour tout étirer"), stretchIcon());
    loopBtn     = std::make_unique<IconButton> (u8 ("Boucle on / off (glisse dans la règle pour la tracer)"), loopIcon());
    zoomInBtn   = std::make_unique<IconButton> (u8 ("Zoom + (Page haut, Ctrl + molette)"), zoomIcon (true));
    zoomOutBtn  = std::make_unique<IconButton> ("Zoom - (Page bas)", zoomIcon (false));
    fitBtn      = std::make_unique<IconButton> ("Voir tout le pattern", fitIcon());
    snapBtn     = std::make_unique<IconButton> (u8 ("Grille magnétique on / off (Alt + N)"), magnetIcon());
    for (auto* b : { toolSelect.get(), toolDraw.get(), toolCut.get(), toolChop.get(), toolStretch.get(), loopBtn.get(),
                     zoomInBtn.get(), zoomOutBtn.get(), fitBtn.get(), snapBtn.get() })
        b->colour = text;
    toolSelect->onClick  = [this] { setTool (SharedPianoRoll::Tool::select); };
    toolDraw->onClick    = [this] { setTool (SharedPianoRoll::Tool::draw); };
    toolCut->onClick     = [this] { setTool (SharedPianoRoll::Tool::cut); };
    toolChop->onClick    = [this] { setTool (SharedPianoRoll::Tool::chop); };
    toolStretch->onClick = [this] { setTool (SharedPianoRoll::Tool::stretch); };
    loopBtn->onClick = [this]
    {
        auto start = proc.getRegionStart(), len = proc.getRegionLength();
        if (! proc.isRegionOn() && len <= 0.0) { start = 0.0; len = roll.patternBeats(); }
        if (proc.getSession().isSongMode()) proc.getSession().setSongMode (false);
        proc.setRegion (start, len, ! proc.isRegionOn());
    };
    zoomInBtn->onClick  = [this] { roll.zoomBy (1.4, roll.viewX() + viewport.getWidth() * 0.5); };
    zoomOutBtn->onClick = [this] { roll.zoomBy (1.0 / 1.4, roll.viewX() + viewport.getWidth() * 0.5); };
    fitBtn->onClick     = [this] { roll.fit(); };
    snapBtn->onClick    = [this] { roll.snapOn = ! roll.snapOn; refresh(); roll.repaint(); };
    x2Btn.setButtonText (u8 ("×2"));
    half2Btn.setButtonText (u8 ("÷2"));
    x2Btn.setTooltip (u8 ("Étirer (2 fois plus long) — la sélection, sinon tout"));
    half2Btn.setTooltip (u8 ("Compresser (2 fois plus court) — la sélection, sinon tout"));
    x2Btn.onClick = [this] { roll.scaleAll (2.0); };
    half2Btn.onClick = [this] { roll.scaleAll (0.5); };
    toolItems = { { "select", toolSelect.get() }, { "draw", toolDraw.get() }, { "cut", toolCut.get() }, { "chop", toolChop.get() },
                  { "stretch", toolStretch.get() }, { "x2", &x2Btn }, { "half", &half2Btn }, { "loop", loopBtn.get() },
                  { "zoomin", zoomInBtn.get() }, { "zoomout", zoomOutBtn.get() }, { "fit", fitBtn.get() }, { "snap", snapBtn.get() } };
    applyToolOrder();
    toolbar.onOrderChanged = [this] (const juce::StringArray& order) { ui->set ("toolOrder", order.joinIntoString (",")); };
    addAndMakeVisible (toolbar);

    scaleBtn.setTooltip (u8 ("Tonalité et gamme : surligne les notes de la gamme, garde les nouvelles notes dedans"));
    scaleBtn.onClick = [this] { roll.chooseScale (&scaleBtn); };
    addAndMakeVisible (scaleBtn);
    toolsBtn.setButtonText (u8 ("OUTILS ▾"));
    toolsBtn.setTooltip (u8 ("Quantize, arpégiateur, randomiseur, strum, niveaux, accords, transposer"));
    toolsBtn.onClick = [this]
    {
        juce::PopupMenu m;
        m.addItem (1, "Quantize (Ctrl+Q)");
        m.addItem (2, u8 ("Quantize avancé…"));
        m.addSeparator();
        m.addItem (3, u8 ("Arpégiateur… (Alt+A)"));
        m.addItem (4, u8 ("Randomiseur… (Alt+R)"));
        m.addItem (5, u8 ("Strum… (Alt+S)"));
        m.addItem (6, u8 ("Niveaux… (Alt+X)"));
        m.addItem (7, u8 ("Accords…"));
        m.addItem (8, u8 ("Transposer…"));
        m.addSeparator();
        m.addItem (9, u8 ("Dupliquer (Ctrl+B)"));
        m.addItem (10, u8 ("Annuler (Ctrl+Z)"), proc.canUndo());
        m.addItem (11, u8 ("Rétablir (Ctrl+Y)"), proc.canRedo());
        juce::Component::SafePointer<RollPanel> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&toolsBtn), [safe] (int r)
        {
            if (safe == nullptr) return;
            auto& ro = safe->roll;
            switch (r)
            {
                case 1: ro.quantizeNotes(); break;
                case 2: ro.openTool (4); break;
                case 3: ro.openTool (0); break;
                case 4: ro.openTool (1); break;
                case 5: ro.openTool (2); break;
                case 6: ro.openTool (3); break;
                case 7: ro.openTool (5); break;
                case 8: ro.openTool (6); break;
                case 9: ro.duplicateSelection(); break;
                case 10: safe->proc.undo(); ro.repaint(); break;
                case 11: safe->proc.redo(); ro.repaint(); break;
                default: break;
            }
        });
    };
    addAndMakeVisible (toolsBtn);

    dragHandle.setTooltip (u8 ("Glisse-moi dans FL (playlist ou channel rack) : le pattern de cette piste en MIDI"));
    dragHandle.onDragOut = [this] { exportDrag(); };
    addAndMakeVisible (dragHandle);

    roll.onViewChanged = [this] { ruler.repaint(); lane.repaint(); refresh(); };
    viewport.setViewedComponent (&roll, false);
    viewport.setScrollBarsShown (true, true);
    viewport.setScrollBarThickness (9);
    viewport.onMoved = [this]
    {
        roll.updateSize();             // la toile grandit quand on va vers la droite
        ruler.repaint(); roll.repaint(); lane.repaint();
    };
    addAndMakeVisible (viewport);
    addAndMakeVisible (ruler);
    addAndMakeVisible (lane);
    laneHeight = ui->laneHeight();
    lane.onResize = [this] (int h, bool done)
    {
        laneHeight = h <= 0 ? 0 : h + 2;
        if (done) ui->setQuiet ("laneH", laneHeight);
        resized();
    };
    setTool (SharedPianoRoll::Tool::draw);
    refresh();
}

RollPanel::~RollPanel() = default;

void RollPanel::restyle()
{
    trackLbl.setColour (juce::Label::textColourId, text);
    for (auto* b : { toolSelect.get(), toolDraw.get(), toolCut.get(), toolChop.get(), toolStretch.get(), loopBtn.get(),
                     zoomInBtn.get(), zoomOutBtn.get(), fitBtn.get(), snapBtn.get() })
        b->colour = text;
    lastSig.clear();
    refresh();
    repaint();
}

void RollPanel::applyToolOrder()
{
    if (! toolbar.isEditMode()) toolbar.setItems (toolItems, ui->toolOrder());
}

void RollPanel::setTool (SharedPianoRoll::Tool t)
{
    roll.tool = t;
    toolSelect->setToggleState (t == SharedPianoRoll::Tool::select, juce::dontSendNotification);
    toolDraw->setToggleState (t == SharedPianoRoll::Tool::draw, juce::dontSendNotification);
    toolCut->setToggleState (t == SharedPianoRoll::Tool::cut, juce::dontSendNotification);
    toolChop->setToggleState (t == SharedPianoRoll::Tool::chop, juce::dontSendNotification);
    toolStretch->setToggleState (t == SharedPianoRoll::Tool::stretch, juce::dontSendNotification);
    roll.repaint();
}

void RollPanel::centreOnNotes()
{
    int lo = 127, hi = 0;
    for (auto& [id, n] : proc.patternNotes()) { lo = juce::jmin (lo, n.pitch); hi = juce::jmax (hi, n.pitch); }
    const int centre = lo <= hi ? (lo + hi) / 2 : 72;
    viewport.setViewPosition (viewport.getViewPositionX(), juce::jmax (0, roll.pitchToY (centre) - viewport.getHeight() / 2));
}

juce::String RollPanel::notesSignature() const
{
    auto& t = proc.getTrack();
    return proc.getTrackId() + ":" + proc.getSession().getCurrentPattern() + ":" + juce::String ((juce::int64) t.rev)
         + (proc.isRegionOn() ? "R" : "") + juce::String (proc.getRegionStart()) + juce::String (proc.getRegionLength())
         + (proc.getSession().isSongMode() ? "S" : "P") + juce::String ((juce::int64) proc.getSession().getSongRev());
}

void RollPanel::refresh()
{
    auto& s = proc.getSession();
    trackLbl.setText (proc.getTrackId().toUpperCase() + u8 ("  ·  ") + s.patternName (s.getCurrentPattern()).toUpperCase(), juce::dontSendNotification);
    loopBtn->setToggleState (proc.isRegionOn() && ! s.isSongMode(), juce::dontSendNotification);
    snapBtn->setToggleState (roll.snapOn, juce::dontSendNotification);
    scaleBtn.setButtonText (roll.scaleType > 0 ? juce::String (lh::tools::keyName (roll.keyRoot)) + " " + lh::tools::scales()[(size_t) roll.scaleType].name
                                               : u8 ("GAMME ▾"));

    // État : plugin absent (son rendu par un autre), BPM différent de FL…
    juce::String status;
    auto col = dim;
    bool anyMissing = false;
    auto& t = proc.getTrack();
    for (int i = 0; i < lh::kNumSlots; ++i)
        if (t.slots[(size_t) i].used && proc.getSlotStatus (i) == LocalHeartProcessor::SlotStatus::missing) anyMissing = true;
    const double sb = s.getSharedBpm(), fb = proc.getBpm();
    if (anyMissing)
    {
        status = proc.getRenderStatus().isNotEmpty() ? proc.getRenderStatus() : u8 ("Plugin absent chez toi : le son vient d'un autre participant");
        col = warn;
    }
    else if (s.getStatus() == lh::Session::Status::online && sb > 0.0 && fb > 0.0 && std::abs (sb - fb) > 0.05 && proc.isHostPlaying())
    {
        status = u8 ("FL est à ") + juce::String (fb, 1) + u8 (" BPM — mets FL à ") + juce::String (sb, 1);
        col = warn;
    }
    statusLbl.setText (status, juce::dontSendNotification);
    statusLbl.setColour (juce::Label::textColourId, col);

    const auto sig = notesSignature();
    if (sig != lastSig)
    {
        const bool trackChanged = lastSig.upToFirstOccurrenceOf (":", false, false) != sig.upToFirstOccurrenceOf (":", false, false);
        lastSig = sig;
        roll.updateSize();
        if (! roll.isDragging()) roll.repaint();
        lane.repaint();
        ruler.repaint();
        if (trackChanged) centreOnNotes();
    }
}

void RollPanel::animate()
{
    roll.animate();
    // La règle : seulement autour de la tête de lecture (ancienne et nouvelle place)
    const double pb = proc.patternBeat();
    const int x = pb >= 0.0 ? (int) (roll.beatToX (pb) - roll.viewX()) : -1000;
    if (x == lastRulerX) return;
    if (lastRulerX > -1000) ruler.repaint (lastRulerX - 12, 0, 24, ruler.getHeight());
    if (x > -1000) ruler.repaint (x - 12, 0, 24, ruler.getHeight());
    lastRulerX = x;
}

void RollPanel::exportDrag()
{
    auto& s = proc.getSession();
    const auto& t = proc.getTrack();
    auto arranged = s.arrange (t, false, s.getCurrentPattern());
    if (arranged.notes.empty())
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "localHeart", u8 ("Ce pattern n'a pas encore de notes sur cette piste."));
        return;
    }
    auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("localHeart")
                    .getChildFile (juce::File::createLegalFileName (proc.getTrackId() + " - " + s.patternName (s.getCurrentPattern())) + ".mid");
    if (lh::exportMidiFile (file, { arranged }))
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this);
}

void RollPanel::DragHandle::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (isMouseOver() ? text : text.withAlpha (0.15f));
    g.fillRect (r);
    g.setColour (text);
    g.drawRect (r, 1.0f);
    draw (g, dragIcon(), r.removeFromLeft (r.getHeight()).reduced (5.0f), isMouseOver() ? ink : text);
    g.setColour (isMouseOver() ? ink : text);
    g.setFont (caps (12.5f));
    g.drawText (u8 ("MIDI → FL"), r.toNearestInt(), juce::Justification::centredLeft);
}

void RollPanel::paint (juce::Graphics& g)
{
    g.fillAll (panel);
    g.setColour (panel2);
    g.fillRect (0, 0, getWidth(), barH);
    g.setColour (faint);
    g.drawHorizontalLine (barH - 1, 0.0f, (float) getWidth());
}

void RollPanel::resized()
{
    auto r = getLocalBounds();
    auto bar = r.removeFromTop (barH).reduced (6, 5);
    dragHandle.setBounds (bar.removeFromRight (110));
    bar.removeFromRight (6);
    trackLbl.setBounds (bar.removeFromLeft (juce::jlimit (120, 240, bar.getWidth() / 5)));
    bar.removeFromLeft (4);
    gridBox.setBounds (bar.removeFromLeft (80));
    bar.removeFromLeft (6);
    toolbar.setBounds (bar.removeFromLeft (juce::jmin (toolbar.requiredWidth(), juce::jmax (0, bar.getWidth() - 260))));
    bar.removeFromLeft (6);
    toolsBtn.setBounds (bar.removeFromLeft (92));
    bar.removeFromLeft (4);
    scaleBtn.setBounds (bar.removeFromLeft (juce::jmin (150, bar.getWidth())));
    bar.removeFromLeft (6);
    statusLbl.setBounds (bar);

    auto ruleRow = r.removeFromTop (24);
    const int laneDefault = juce::jlimit (90, 160, r.getHeight() / 4);
    auto laneRow = r.removeFromBottom (juce::jlimit (60, juce::jmax (60, r.getHeight() * 2 / 3), laneHeight > 0 ? laneHeight : laneDefault));
    viewport.setBounds (r);
    roll.fitWidth = juce::jmax (200, r.getWidth() - viewport.getScrollBarThickness());
    roll.updateSize();
    ruler.setBounds (ruleRow.withWidth (roll.fitWidth));
    lane.setBounds (laneRow.withWidth (roll.fitWidth).withTrimmedTop (2));
}
