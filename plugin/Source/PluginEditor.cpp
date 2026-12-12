#include "PluginEditor.h"
#include "HostWindow.h"
#include "Icons.h"
#include "MidiImport.h"
#include "DragTypes.h"

using namespace theme;
using namespace icons;

//==============================================================================
LocalHeartEditor::LocalHeartEditor (LocalHeartProcessor& p)
    : AudioProcessorEditor (p), proc (p), topBar (p), collabBar (p), playlist (p), rack (p), rollPanel (p), instPanel (p),
      settings (p, workspace), mixerView (p), browserView (p), recPanel (p),
      playlistWin ("playlist", "PLAYLIST", playlist),
      rackWin ("rack", "CHANNEL RACK", rack),
      rollWin ("piano", "PIANO ROLL", rollPanel),
      instWin ("instrument", juce::String::fromUTF8 ("INSTRUMENT ET EFFETS"), instPanel),
      settingsWin ("settings", juce::String::fromUTF8 ("PARAMÈTRES"), settings),
      mixerWin ("mixer", "MIXER", mixerView),
      browserWin ("browser", "BROWSER", browserView),
      recWin ("rec", u8 ("REC : MICRO"), recPanel)
{
    applyUiTheme (*ui);
    laf.refreshColours();
    setLookAndFeel (&laf);
    root.setLookAndFeel (&laf);        // il garde son style même dans la fenêtre plein écran
    setWantsKeyboardFocus (true);
    root.setWantsKeyboardFocus (true);
    root.onPaint = [this] (juce::Graphics& g) { g.fillAll (bg); };
    root.onPaintOver = [this] (juce::Graphics& g) { paintGrain (g); };
    root.onResized = [this]
    {
        auto r = root.getLocalBounds();
        topBar.setBounds (r.removeFromTop (TopBar::height));
        collabBar.setBounds (r.removeFromBottom (CollabBar::height));
        workspace.setBounds (r);
        cursors.setBounds (root.getLocalBounds());
    };
    root.onKey = [this] (const juce::KeyPress& k) { return handleKey (k); };
    root.fileInterest = [this] (const juce::StringArray& f) { return isInterestedInFileDrag (f); };
    root.fileDrop = [this] (const juce::StringArray& f, int x, int y) { filesDropped (f, x, y); };
    root.dragInterest = [this] (const SourceDetails& d) { return isInterestedInDragSource (d); };
    root.dragDrop = [this] (const SourceDetails& d) { itemDropped (d); };
    addAndMakeVisible (root);

    // --- Barre du haut --------------------------------------------------------
    topBar.windows = { { "browser", u8 ("Browser : plugins, samples, MIDI, projets (Alt+F8)"), browserIcon() },
                       { "playlist", u8 ("Playlist (F5)"), playlistIcon() },
                       { "rack", u8 ("Channel rack (F6)"), rackIcon() },
                       { "piano", u8 ("Piano roll (F7)"), pianoIcon() },
                       { "instrument", u8 ("Instrument et effets de la piste (F8)"), plugIcon() },
                       { "mixer", u8 ("Mixer : inserts, effets, envois (F9)"), mixerIcon() } };
    topBar.isWindowOpen = [this] (const juce::String& id) { return workspace.isOpen (id); };
    topBar.toggleWindow = [this] (const juce::String& id) { if (workspace.isOpen (id)) workspace.show (id, false); else showWindow (id); };
    topBar.onFileMenu = [this] (juce::Rectangle<int> r) { showFileMenu (r); };
    topBar.onSettings = [this] { if (workspace.isOpen ("settings")) workspace.show ("settings", false); else showWindow ("settings"); };
    topBar.onRec = [this] { toggleRec(); };
    topBar.onFullScreen = [this] { setFullScreen (! isFullScreen()); };
    topBar.isFullScreen = [this] { return isFullScreen(); };
    root.addAndMakeVisible (topBar);
    topBar.resized();

    collabBar.colourForUser = [this] (const juce::String& id) { return colourForUser (id); };
    collabBar.onUpdateClicked = [this]
    {
        if (proc.getSession().getUpdater().getState() == lh::Updater::State::manual) juce::URL (lh::Updater::releasePage).launchInDefaultBrowser();
        else showWindow ("settings");
    };
    root.addAndMakeVisible (collabBar);

    // --- Fenêtres --------------------------------------------------------------
    playlist.colourForUser = [this] (const juce::String& id) { return colourForUser (id); };
    playlist.onOpenPattern = [this] (const juce::String& pat)
    {
        proc.getSession().setCurrentPattern (pat);
        showWindow ("piano");
    };
    rack.colourForUser = [this] (const juce::String& id) { return colourForUser (id); };
    rack.onOpenPianoRoll = [this] (const juce::String&) { showWindow ("piano"); };
    rack.onOpenInstrument = [this] (const juce::String& track)
    {
        proc.openTrack (track);
        // Piste sampler : sa fenêtre de réglages, comme un double-clic sur un channel dans FL
        if (auto* t = proc.getSession().getTrack (track))
            for (int i = 0; i < lh::kNumSlots; ++i)
                if (const auto& sl = t->slots[(size_t) i]; sl.used && sl.plugin.getProperty ("file", "").toString() == "lh:sampler")
                    if (proc.open().getInstance (i) != nullptr) { proc.openPluginWindow (i); return; }
        showWindow ("instrument");
    };
    rack.onOpenMixer = [this] (int insert) { mixerView.select (insert); showWindow ("mixer"); };
    rack.onAddChannel = [this] (juce::Component* target)
    {
        // Nouvelle piste : on choisit son instrument tout de suite (ou le piano intégré)
        juce::PopupMenu m;
        m.addItem (1, u8 ("Nouvelle piste (piano intégré)"));
        m.addItem (2, u8 ("Nouvelle piste avec un instrument…"));
        juce::Component::SafePointer<LocalHeartEditor> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target), [safe, target] (int r)
        {
            if (safe == nullptr || r == 0) return;
            auto& se = safe->proc.getSession();
            int n = 1;
            while (se.getTrack ("Piste " + juce::String (n)) != nullptr && se.getTrack ("Piste " + juce::String (n))->hasContent()) ++n;
            safe->proc.openTrack ("Piste " + juce::String (n));
            if (r == 2) { safe->showWindow ("instrument"); safe->instPanel.showRackMenu (true, -1, target); }
        });
    };
    rollPanel.roll.colourForUser = [this] (const juce::String& id) { return colourForUser (id); };
    settings.setToolbarEdit = [this] (bool on) { rollPanel.setToolbarEditMode (on); if (on) showWindow ("piano"); };
    settings.isToolbarEdit = [this] { return rollPanel.isToolbarEditMode(); };

    browserView.onOpenProject = [this] (const juce::File& f) { openProjectFile (f); };
    browserView.onImportMidi = [this] (const juce::File& f) { filesDropped ({ f.getFullPathName() }, -1, -1); };
    browserView.onAddEffect = [this] (const juce::PluginDescription& d) { showWindow ("mixer"); mixerView.addEffectToSelected (d); };
    browserView.onApplyPreset = [this] (const juce::File& f) { showWindow ("mixer"); mixerView.applyPresetFile (f); };
    browserView.onShowWindow = [this] (const juce::String& id) { showWindow (id); };

    workspace.addPanel (browserWin,  { 0.00f, 0.00f, 0.17f, 1.00f }, true);
    workspace.addPanel (rackWin,     { 0.17f, 0.00f, 0.33f, 0.60f }, true);
    workspace.addPanel (rollWin,     { 0.50f, 0.00f, 0.50f, 0.60f }, true);
    workspace.addPanel (playlistWin, { 0.17f, 0.60f, 0.83f, 0.40f }, true);
    workspace.addPanel (instWin,     { 0.62f, 0.04f, 0.36f, 0.86f }, false);
    workspace.addPanel (settingsWin, { 0.24f, 0.05f, 0.52f, 0.90f }, false);
    workspace.addPanel (mixerWin,    { 0.17f, 0.30f, 0.83f, 0.70f }, false);
    workspace.addPanel (recWin,      { 0.33f, 0.14f, 0.34f, 0.46f }, false);
    workspace.onPanelsChanged = [this] { topBar.refresh(); };
    workspace.paintBackground = [this] (juce::Graphics& g)
    {
        if (background.isValid())
        {
            g.setOpacity (ui->backgroundOpacity());
            g.drawImage (background, workspace.getLocalBounds().toFloat(), juce::RectanglePlacement::fillDestination);
            g.setOpacity (1.0f);
        }
        g.setColour (faint);
        g.setFont (title (28.0f));
        g.drawText (u8 ("localHeart"), workspace.getLocalBounds().removeFromBottom (60), juce::Justification::centred);
    };
    root.addAndMakeVisible (workspace);
    cursors.colourForUser = [this] (const juce::String& id) { return colourForUser (id); };
    root.addAndMakeVisible (cursors);

    proc.addChangeListener (this);
    proc.getSession().addChangeListener (this);
    proc.getLibrary().addChangeListener (this);
    ui->addChangeListener (this);

    setResizable (true, true);
    setResizeLimits (1060, 640, 3200, 2000);
    setSize (juce::jlimit (1060, 3200, ui->getInt ("editorW", 1280)), juce::jlimit (640, 2000, ui->getInt ("editorH", 800)));
    applyUiSettings();
    // Entrée audio : rouverte si elle l'était (seulement ici, à l'ouverture de la fenêtre : jamais pendant un scan de FL)
    if (auto* ai = proc.findAudioInput(); (ai != nullptr && ai->isOpen())
        || (ui->getBool ("audioIn.on", false) && proc.getSession().isMainInstance (&proc)))
    {
        settings.getAudioPage().setInputOn (true);
        proc.getAudioInput().monitor = ui->getBool ("audioIn.monitor", false);     // rouverte toute seule : pas de retour surprise
    }
    // Entrée audio branchée sur un insert du mixer
    if (const int k = ui->getInt ("audioIn.insert", -1); k >= 0)
    {
        auto& ai = proc.getAudioInput();
        if (ai.routeInsert.load() < 0) { ai.routeInsert = k; ai.routeChans = juce::jlimit (0, 2, ui->getInt ("audioIn.chans", 0)); }
    }
    mixerView.onOpenAudioInput = [this] { settings.getAudioPage().setInputOn (true); };
    mixerView.onAudioSettings = [this] { settings.showTab (6); showWindow ("settings"); };
    recPanel.onAudioSettings = [this] { settings.showTab (6); showWindow ("settings"); };
    proc.onTakePlaced = [this] { workspace.show ("playlist", true); if (recWin.isVisible()) workspace.bringToFront (recWin); topBar.refresh(); };
    rollPanel.centreOnNotes();
    refresh();
    startTimerHz (30);
    proc.getSession().beginUpdates();
}

LocalHeartEditor::~LocalHeartEditor()
{
    setFullScreen (false);
    stopTimer();
    proc.onTakePlaced = nullptr;
    proc.removeChangeListener (this);
    proc.getSession().removeChangeListener (this);
    proc.getLibrary().removeChangeListener (this);
    ui->removeChangeListener (this);
    root.setLookAndFeel (nullptr);
    setLookAndFeel (nullptr);
}

//==============================================================================
// Plein écran
namespace
{
    // Fenêtre sans bord qui couvre tout l'écran (barre des menus et Dock masqués sur Mac)
    struct FullScreenWindow : public juce::Component
    {
        FullScreenWindow (juce::Component& content, juce::Rectangle<int> area) : inner (content)
        {
            setOpaque (true);
            addAndMakeVisible (inner);
            setBounds (area);
            addToDesktop (juce::ComponentPeer::windowAppearsOnTaskbar);
            setVisible (true);
            juce::Desktop::getInstance().setKioskModeComponent (this, false);
            toFront (true);
        }
        ~FullScreenWindow() override
        {
            if (juce::Desktop::getInstance().getKioskModeComponent() == this)
                juce::Desktop::getInstance().setKioskModeComponent (nullptr, false);
            removeChildComponent (&inner);
        }
        void resized() override
        {
            // Mac à encoche : la bande de la caméra reste noire, l'interface commence en dessous
            int top = 0;
            if (auto* d = juce::Desktop::getInstance().getDisplays().getDisplayForRect (getScreenBounds()))
                top = juce::jlimit (0, 80, d->safeAreaInsets.getTop());
            inner.setBounds (getLocalBounds().withTrimmedTop (top));
        }
        void paint (juce::Graphics& g) override { g.fillAll (juce::Colours::black); }
        juce::Component& inner;
    };
}

void LocalHeartEditor::setFullScreen (bool on)
{
    if (on == isFullScreen()) return;
    if (on)
    {
        // L'écran où se trouve la fenêtre du plugin
        const auto* d = juce::Desktop::getInstance().getDisplays().getDisplayForRect (getScreenBounds());
        const auto area = d != nullptr ? d->totalArea : juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->totalArea;
        // Les fenêtres de FL qui portent le plugin vont être vides (cadre noir) : on les cache, avant de créer
        // la fenêtre plein écran (pour ne pas la prendre pour l'une d'elles)
        if (auto* peer = getPeer()) hostWindowHidden = lh::host::hideWindow (peer->getNativeHandle());
        removeChildComponent (&root);
        fullWindow = std::make_unique<FullScreenWindow> (root, area);
        fullWindow->resized();
        if (auto* fp = fullWindow->getPeer()) lh::host::raiseFullScreenWindow (fp->getNativeHandle());
        root.grabKeyboardFocus();
    }
    else
    {
        lh::host::showWindow (std::exchange (hostWindowHidden, nullptr));
        fullWindow.reset();                       // rend le contenu
        addAndMakeVisible (root);
        root.setBounds (getLocalBounds());
        grabKeyboardFocus();
    }
    topBar.refresh();
    topBar.repaint();
    repaint();
}

juce::Colour LocalHeartEditor::colourForUser (const juce::String& id) const
{
    auto& s = proc.getSession();
    if (id.isEmpty() || id == s.getMyId()) return accent();
    int i = 0;
    for (auto& [uid, u] : s.getUsers())
    {
        if (uid == s.getMyId()) continue;
        if (uid == id) return padColour (i + 1 + (padColour (i + 1) == accent() ? 1 : 0));
        ++i;
    }
    return juce::Colour (0xff8e959f);
}

void LocalHeartEditor::showWindow (const juce::String& id)
{
    workspace.show (id, true);
    if (id == "piano") rollPanel.roll.grabKeyboardFocus();
    topBar.refresh();
}

//==============================================================================
void LocalHeartEditor::applyUiSettings()
{
    // Thème : on ne recalcule les couleurs que si elles ont changé
    juce::String sig (ui->themeIndex());
    for (auto& sl : colourSlots()) sig << ui->getString (sl.key);
    if (sig != themeSig)
    {
        themeSig = sig;
        applyUiTheme (*ui);
        laf.refreshColours();
        restyle();
        sendLookAndFeelChange();
        root.sendLookAndFeelChange();
    }
    if (ui->background() != backgroundPath)
    {
        backgroundPath = ui->background();
        background = backgroundPath.isNotEmpty() ? juce::ImageFileFormat::loadFrom (juce::File (backgroundPath)) : juce::Image();
    }
    textureCrackle = -1.0f;
    rollPanel.applyToolOrder();
    rollPanel.resized();
    repaint();
    root.repaint();
    for (auto* c : std::initializer_list<juce::Component*> { &workspace, &playlist, &rack, &rollPanel, &rollPanel.roll, &rollPanel.ruler,
                                                             &rollPanel.lane, &instPanel, &settings, &topBar, &collabBar })
        c->repaint();
}

void LocalHeartEditor::restyle()
{
    topBar.restyle();
    collabBar.restyle();
    rollPanel.restyle();
    instPanel.restyle();
}

void LocalHeartEditor::paint (juce::Graphics& g)
{
    g.fillAll (bg);
    if (isFullScreen())
    {
        g.setColour (text);
        g.setFont (caps (15.0f));
        g.drawFittedText (u8 ("localHeart est en plein écran.\nÉchap ou F11 pour en sortir."), getLocalBounds().reduced (20),
                          juce::Justification::centred, 3);
    }
}

void LocalHeartEditor::mouseDown (const juce::MouseEvent&)
{
    // Un clic ici ne quitte pas le plein écran : il le remet devant
    if (isFullScreen()) fullWindow->toFront (true);
}

void LocalHeartEditor::paintOverChildren (juce::Graphics&) {}

void LocalHeartEditor::paintGrain (juce::Graphics& g)
{
    // Usure (grain) par-dessus tout, très légère
    if (ui->crackle() <= 0.02f) return;
    const int w = root.getWidth(), h = root.getHeight();
    if (! texture.isValid() || texture.getWidth() < w || texture.getHeight() < h || std::abs (textureCrackle - ui->crackle()) > 1.0e-3)
    {
        textureCrackle = ui->crackle();
        texture = makeCrackle (w, h, textureCrackle);
    }
    g.drawImageAt (texture, 0, 0);
}

void LocalHeartEditor::resized()
{
    if (! isFullScreen()) root.setBounds (getLocalBounds());
    if (getWidth() >= 1060 && getHeight() >= 640)
    {
        ui->setQuiet ("editorW", getWidth());
        ui->setQuiet ("editorH", getHeight());
    }
}

//==============================================================================
void LocalHeartEditor::refresh()
{
    topBar.refresh();
    collabBar.refresh();
    rollPanel.refresh();
    instPanel.refresh();
}

void LocalHeartEditor::changeListenerCallback (juce::ChangeBroadcaster* b)
{
    if (b == &(*ui)) { applyUiSettings(); return; }
    needsRefresh = true;     // regroupé : au plus 30 fois par seconde
}

void LocalHeartEditor::timerCallback()
{
    if (needsRefresh) { needsRefresh = false; refresh(); playlist.repaint(); }
    topBar.animate();
    if (workspace.isOpen ("piano")) rollPanel.animate();
    if (workspace.isOpen ("playlist")) playlist.animate();
    cursors.tick();
    // Fenêtre REC fermée et rien en cours : le micro qu'elle avait ouvert se referme
    if (recOwnsInput && ! recWin.isVisible() && ! proc.getSession().isRecording())
        if (auto* ai = proc.findAudioInput(); ai == nullptr || ! ai->isRecording())
        {
            recOwnsInput = false;
            if (ai != nullptr && ai->routeInsert.load() < 0) ai->close();
        }
    if (++ticks % 15 == 0) refresh();
}

void LocalHeartEditor::toggleRec()
{
    auto* ai = proc.findAudioInput();
    const bool wasOpen = ai != nullptr && ai->isOpen(), hidden = ! recWin.isVisible();
    if (hidden) showWindow ("rec");
    if (! (hidden && proc.getSession().isRecording() && wasOpen)) recPanel.toggle();      // déjà armé, fenêtre fermée : on la remontre
    if (! wasOpen) recOwnsInput = true;
    topBar.refresh();
}

bool LocalHeartEditor::keyPressed (const juce::KeyPress& k)
{
    return handleKey (k);
}

bool LocalHeartEditor::handleKey (const juce::KeyPress& k)
{
    const auto m = k.getModifiers();
    const bool c = cmd (m);
    const int code = k.getKeyCode();
    auto is = [&] (char letter) { return c && (code == letter || code == juce::CharacterFunctions::toUpperCase ((juce::juce_wchar) letter)); };
    if (code == juce::KeyPress::spaceKey && ! c) { proc.togglePlay(); return true; }
    if ((code == 'R' || code == 'r') && ! c && ! m.isAltDown() && ! m.isCtrlDown()) { toggleRec(); return true; }
    if (code == juce::KeyPress::F11Key || (k.getModifiers().isCommandDown() && k.getModifiers().isCtrlDown() && (code == 'F' || code == 'f')))
    {
        setFullScreen (! isFullScreen());
        return true;
    }
    if (code == juce::KeyPress::escapeKey && isFullScreen()) { setFullScreen (false); return true; }
    if (is ('z') && m.isShiftDown()) { proc.redo(); return true; }
    if (is ('z')) { proc.undo(); return true; }
    if (is ('y')) { proc.redo(); return true; }
    if (is ('s')) { saveProject (m.isShiftDown()); return true; }
    if (is ('o')) { openProject(); return true; }
    if (is ('n')) { newProject(); return true; }
    if (code == juce::KeyPress::F5Key) { topBar.toggleWindow ("playlist"); return true; }
    if (code == juce::KeyPress::F6Key) { topBar.toggleWindow ("rack"); return true; }
    if (code == juce::KeyPress::F7Key) { topBar.toggleWindow ("piano"); return true; }
    if (code == juce::KeyPress::F8Key && m.isAltDown()) { topBar.toggleWindow ("browser"); return true; }
    if (code == juce::KeyPress::F8Key) { topBar.toggleWindow ("instrument"); return true; }
    if (code == juce::KeyPress::F9Key) { topBar.toggleWindow ("mixer"); return true; }
    if (m.isAltDown() && (code == 'N' || code == 'n'))
    {
        rollPanel.roll.snapOn = ! rollPanel.roll.snapOn;
        playlist.snapOn = ! playlist.snapOn;
        rollPanel.refresh();
        playlist.repaint();
        return true;
    }
    return false;
}

//==============================================================================
// Fichier
void LocalHeartEditor::showFileMenu (juce::Rectangle<int> screenArea)
{
    juce::PopupMenu m, recent, exp;
    const auto list = juce::StringArray::fromLines (ui->getString ("recent"));
    for (int i = 0; i < list.size(); ++i)
        if (list[i].isNotEmpty()) recent.addItem (200 + i, juce::File (list[i]).getFileName(), juce::File (list[i]).existsAsFile());
    m.addItem (1, u8 ("Nouveau projet (Ctrl+N)"));
    m.addItem (2, u8 ("Ouvrir… (Ctrl+O)"));
    m.addSubMenu (u8 ("Ouvrir récent"), recent, recent.getNumItems() > 0);
    m.addItem (3, "Enregistrer (Ctrl+S)");
    m.addItem (4, u8 ("Enregistrer sous… (Ctrl+Maj+S)"));
    m.addSeparator();
    m.addItem (5, u8 ("Importer un MIDI… (nouveau pattern)"));
    exp.addItem (6, u8 ("Pattern en cours (toutes les pistes)…"));
    exp.addItem (7, u8 ("Morceau entier — playlist (toutes les pistes)…"));
    m.addSubMenu ("Exporter en MIDI", exp);
    m.addSeparator();
    m.addItem (8, u8 ("Infos du projet"));
    juce::Component::SafePointer<LocalHeartEditor> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (screenArea), [safe, list] (int r)
    {
        if (safe == nullptr) return;
        switch (r)
        {
            case 1: safe->newProject(); break;
            case 2: safe->openProject(); break;
            case 3: safe->saveProject (false); break;
            case 4: safe->saveProject (true); break;
            case 5: safe->importMidi(); break;
            case 6: safe->exportMidi (false); break;
            case 7: safe->exportMidi (true); break;
            case 8: safe->showProjectInfo(); break;
            default:
                if (r >= 200 && r - 200 < list.size()) safe->openProjectFile (juce::File (list[r - 200]));
                break;
        }
    });
}

void LocalHeartEditor::addRecent (const juce::File& f)
{
    auto list = juce::StringArray::fromLines (ui->getString ("recent"));
    list.removeString (f.getFullPathName());
    list.removeEmptyStrings();
    list.insert (0, f.getFullPathName());
    while (list.size() > 8) list.remove (8);
    ui->setQuiet ("recent", list.joinIntoString ("\n"));
}

void LocalHeartEditor::newProject()
{
    const bool online = proc.getSession().getStatus() == lh::Session::Status::online;
    juce::Component::SafePointer<LocalHeartEditor> safe (this);
    juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::WarningIcon, "Nouveau projet ?",
                                        online ? u8 ("Toutes les pistes, patterns et la playlist seront vidés pour toute la room.")
                                               : u8 ("Toutes les pistes, patterns et la playlist seront vidés."),
                                        "Vider", "Annuler", this,
                                        juce::ModalCallbackFunction::create ([safe] (int ok)
                                        {
                                            if (safe != nullptr && ok == 1) { safe->proc.newProject(); safe->refresh(); }
                                        }));
}

void LocalHeartEditor::openProject()
{
    chooser = std::make_unique<juce::FileChooser> ("Ouvrir un projet localHeart", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*.lh4");
    juce::Component::SafePointer<LocalHeartEditor> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [safe] (const juce::FileChooser& fc)
    {
        if (safe != nullptr && fc.getResult().existsAsFile()) safe->openProjectFile (fc.getResult());
    });
}

void LocalHeartEditor::openProjectFile (const juce::File& f)
{
    auto doOpen = [safe = juce::Component::SafePointer<LocalHeartEditor> (this), f]
    {
        if (safe == nullptr) return;
        const auto msg = safe->proc.loadProject (f);
        if (safe->proc.getProjectFile() == f) safe->addRecent (f);
        if (msg.isNotEmpty())
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "localHeart", msg);
        safe->refresh();
        safe->rollPanel.centreOnNotes();
    };
    if (proc.getSession().getStatus() == lh::Session::Status::online)
    {
        juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "Ouvrir " + f.getFileName() + " ?",
                                            u8 ("Le projet remplace celui de la room, pour tout le monde."), "Ouvrir", "Annuler", this,
                                            juce::ModalCallbackFunction::create ([doOpen] (int ok) { if (ok == 1) doOpen(); }));
        return;
    }
    doOpen();
}

void LocalHeartEditor::saveProject (bool saveAs)
{
    auto f = proc.getProjectFile();
    if (! saveAs && f != juce::File())
    {
        if (! proc.saveProject (f)) juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "localHeart", u8 ("Impossible d'écrire ce fichier."));
        return;
    }
    const auto start = f != juce::File() ? f : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("localHeart").getChildFile ("Projet.lh4");
    start.getParentDirectory().createDirectory();
    chooser = std::make_unique<juce::FileChooser> ("Enregistrer le projet", start, "*.lh4");
    juce::Component::SafePointer<LocalHeartEditor> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                          [safe] (const juce::FileChooser& fc)
    {
        auto out = fc.getResult();
        if (safe == nullptr || out == juce::File()) return;
        out = out.withFileExtension ("lh4");
        if (safe->proc.saveProject (out)) safe->addRecent (out);
        else juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "localHeart", u8 ("Impossible d'écrire ce fichier."));
    });
}

void LocalHeartEditor::importMidi()
{
    chooser = std::make_unique<juce::FileChooser> ("Importer un MIDI", juce::File::getSpecialLocation (juce::File::userHomeDirectory), "*.mid;*.midi");
    juce::Component::SafePointer<LocalHeartEditor> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [safe] (const juce::FileChooser& fc)
    {
        if (safe == nullptr || ! fc.getResult().existsAsFile()) return;
        safe->filesDropped ({ fc.getResult().getFullPathName() }, -1, -1);
    });
}

void LocalHeartEditor::exportMidi (bool song)
{
    auto& s = proc.getSession();
    std::vector<lh::Track> all;
    for (auto& [id, t] : s.getTracks())
    {
        auto a = s.arrange (t, song, s.getCurrentPattern());
        if (! a.notes.empty()) all.push_back (a);
    }
    if (all.empty())
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "localHeart",
                                                song ? u8 ("La playlist est vide : glisse des patterns dedans.") : u8 ("Ce pattern n'a pas de notes."));
        return;
    }
    const auto name = song ? (proc.getProjectFile() != juce::File() ? proc.getProjectFile().getFileNameWithoutExtension() : juce::String ("localHeart"))
                           : s.patternName (s.getCurrentPattern());
    chooser = std::make_unique<juce::FileChooser> ("Exporter en MIDI",
                                                   juce::File::getSpecialLocation (juce::File::userDesktopDirectory).getChildFile (juce::File::createLegalFileName (name) + ".mid"), "*.mid");
    juce::Component::SafePointer<LocalHeartEditor> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                          [safe, all] (const juce::FileChooser& fc)
    {
        const auto f = fc.getResult();
        if (safe == nullptr || f == juce::File()) return;
        if (! lh::exportMidiFile (f.withFileExtension ("mid"), all))
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "localHeart", u8 ("Impossible d'écrire ce fichier."));
    });
}

void LocalHeartEditor::showProjectInfo()
{
    auto& s = proc.getSession();
    int tracks = 0, notes = 0;
    for (auto& [id, t] : s.getTracks()) if (t.hasContent()) { ++tracks; notes += (int) t.notes.size(); }
    const double len = s.songLength(), bpm = juce::jmax (1.0, proc.getTempo());
    const int secs = (int) (len * 60.0 / bpm);
    juce::String msg;
    msg << "Fichier : " << (proc.getProjectFile() != juce::File() ? proc.getProjectFile().getFullPathName() : u8 ("pas encore enregistré")) << "\n"
        << "Pistes : " << tracks << "   Notes : " << notes << "\n"
        << "Patterns : " << (int) s.getPatterns().size() << "   Clips dans la playlist : " << (int) s.getClips().size() << "\n"
        << "Longueur du morceau : " << (int) std::ceil (len / 4.0) << " mesures (" << secs / 60 << ":" << juce::String (secs % 60).paddedLeft ('0', 2) << ")\n"
        << "Tempo : " << juce::String (bpm, 1) << " BPM\n"
        << "Room : " << (s.getRoom().isNotEmpty() ? lh::Session::formatCode (s.getRoom()) : juce::String ("aucune")) << "   Participants : " << (int) s.getUsers().size();
    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Infos du projet", msg);
}

bool LocalHeartEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
        if (f.endsWithIgnoreCase (".lh4") || f.endsWithIgnoreCase (".mid") || f.endsWithIgnoreCase (".midi")
            || juce::isPositiveAndBelow (lh::BrowserIndex::kindOf (juce::File (f)), 2)) return true;
    return false;
}

bool LocalHeartEditor::isInterestedInDragSource (const SourceDetails& d)
{
    const auto s = d.description.toString();
    return s.startsWith ("lhfile:") || s.startsWith ("lhplug:");
}

void LocalHeartEditor::itemDropped (const SourceDetails& d)
{
    // Lâché ailleurs : on fait comme un double-clic dans le Browser (import selon le type de fichier)
    juce::PluginDescription desc;
    if (const auto f = lh::dnd::fileOf (d.description); f.existsAsFile()) browserView.activateFile (f);
    else if (lh::dnd::pluginOf (d.description, proc.getLibrary(), desc)) browserView.activatePlugin (desc);
}

void LocalHeartEditor::filesDropped (const juce::StringArray& files, int, int)
{
    for (auto& f : files)
        if (f.endsWithIgnoreCase (".lh4")) { openProjectFile (juce::File (f)); return; }

    // MIDI lâché ailleurs que sur le piano roll / la playlist : un nouveau pattern avec ses notes
    auto& s = proc.getSession();
    bool midi = false;
    for (auto& f : files)
    {
        if (juce::isPositiveAndBelow (lh::BrowserIndex::kindOf (juce::File (f)), 2)) { browserView.activateFile (juce::File (f)); continue; }
        if (lh::BrowserIndex::kindOf (juce::File (f)) != lh::BrowserIndex::midi) continue;
        midi = true;
        lh::MidiItem item;
        juce::String err;
        if (! lh::importMidiFile (juce::File (f), item, err))
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "localHeart", juce::File (f).getFileName() + " : " + err);
            continue;
        }
        const auto pat = s.addPattern();
        if (auto* p = s.findPattern (pat)) { auto q = *p; q.name = juce::File (f).getFileNameWithoutExtension(); s.setPattern (q); }
        s.setCurrentPattern (pat);
        proc.insertNotes (item.notes, 0.0, item.beats);
    }
    if (! midi) return;
    showWindow ("piano");
    rollPanel.roll.fit();
    rollPanel.centreOnNotes();
}
