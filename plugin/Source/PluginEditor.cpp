#include "PluginEditor.h"

using namespace theme;

namespace
{
    juce::String u8 (const char* s) { return juce::String::fromUTF8 (s); }


    // --- Icônes ---------------------------------------------------------------
    juce::Path selectIcon()
    {
        juce::Path p;
        p.addRectangle (3.0f, 3.0f, 13.0f, 13.0f);
        p.startNewSubPath (12, 12); p.lineTo (21, 21);
        p.startNewSubPath (13, 19); p.lineTo (12, 12); p.lineTo (19, 13);
        return p;
    }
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
        p.addEllipse (3, 14, 6, 6); p.addEllipse (3, 4, 6, 6);
        p.startNewSubPath (8.2f, 8.5f); p.lineTo (21, 17);
        p.startNewSubPath (8.2f, 15.5f); p.lineTo (21, 7);
        return p;
    }
    juce::Path chopIcon()
    {
        juce::Path p;
        p.addRectangle (3.0f, 8.0f, 18.0f, 8.0f);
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
        return p;
    }
    juce::Path loopIcon()
    {
        juce::Path p;
        p.addCentredArc (12, 12, 8, 6, 0.0f, 0.4f, juce::MathConstants<float>::pi - 0.4f, true);
        p.addCentredArc (12, 12, 8, 6, 0.0f, juce::MathConstants<float>::pi + 0.4f, juce::MathConstants<float>::twoPi - 0.4f, true);
        p.startNewSubPath (17, 4); p.lineTo (20, 7); p.lineTo (16, 9);
        p.startNewSubPath (7, 20); p.lineTo (4, 17); p.lineTo (8, 15);
        return p;
    }
    juce::Path zoomIcon (bool in)
    {
        juce::Path p;
        p.addEllipse (3, 3, 13, 13);
        p.startNewSubPath (14, 14); p.lineTo (21, 21);
        p.startNewSubPath (6.5f, 9.5f); p.lineTo (12.5f, 9.5f);
        if (in) { p.startNewSubPath (9.5f, 6.5f); p.lineTo (9.5f, 12.5f); }
        return p;
    }
    juce::Path fitIcon()
    {
        juce::Path p;
        p.startNewSubPath (7, 4); p.lineTo (3, 4); p.lineTo (3, 20); p.lineTo (7, 20);
        p.startNewSubPath (17, 4); p.lineTo (21, 4); p.lineTo (21, 20); p.lineTo (17, 20);
        p.startNewSubPath (8, 12); p.lineTo (16, 12);
        return p;
    }

    // Petite fenêtre : adresse du serveur et mises à jour
    struct ServerSettings final : public juce::Component, private juce::Timer
    {
        ServerSettings (lh::Session& se) : session (se)
        {
            edit.setFont (font (13.0f));
            edit.setText (se.getServer(), false);
            edit.setIndents (8, 0);
            edit.setJustification (juce::Justification::centredLeft);
            addAndMakeVisible (edit);
            ok.setColour (juce::TextButton::buttonColourId, green);
            ok.onClick = [this] { session.setServer (edit.getText()); if (auto* cb = findParentComponentOfClass<juce::CallOutBox>()) cb->dismiss(); };
            reset.onClick = [this] { edit.setText (lh::Session::defaultServer, false); };
            addAndMakeVisible (ok);
            addAndMakeVisible (reset);
            autoBtn.setClickingTogglesState (true);
            autoBtn.setToggleState (se.isAutoUpdate(), juce::dontSendNotification);
            autoBtn.setColour (juce::TextButton::buttonOnColourId, text);
            autoBtn.onClick = [this] { session.setAutoUpdate (autoBtn.getToggleState()); tick(); };
            addAndMakeVisible (autoBtn);
            pageBtn.onClick = [] { juce::URL (lh::Updater::releasePage).launchInDefaultBrowser(); };
            addAndMakeVisible (pageBtn);
            setSize (440, 210);
            tick();
            startTimerHz (4);
        }
        void timerCallback() override { tick(); }
        void tick()
        {
            autoBtn.setButtonText (autoBtn.getToggleState() ? u8 ("Automatiques : oui") : u8 ("Automatiques : non"));
            if (const auto d = session.getUpdater().describe(); d != updateLine) { updateLine = d; repaint(); }
        }
        void paint (juce::Graphics& g) override
        {
            g.fillAll (panel);
            g.setColour (dim);
            g.setFont (caps (11.0f));
            g.drawText ("ADRESSE DU SERVEUR", 14, 10, 300, 18, juce::Justification::centredLeft);
            g.drawText (u8 ("MISES À JOUR"), 14, 116, 300, 18, juce::Justification::centredLeft);
            g.setColour (text);
            g.setFont (font (13.0f));
            g.drawFittedText (updateLine, 14, 136, getWidth() - 28, 20, juce::Justification::centredLeft, 1, 0.8f);
        }
        void resized() override
        {
            auto r = getLocalBounds().reduced (14);
            r.removeFromTop (20);
            edit.setBounds (r.removeFromTop (30));
            r.removeFromTop (8);
            auto row = r.removeFromTop (30);
            ok.setBounds (row.removeFromRight (80));
            row.removeFromRight (8);
            reset.setBounds (row.removeFromRight (120));
            auto u = getLocalBounds().reduced (14).removeFromBottom (30);
            autoBtn.setBounds (u.removeFromLeft (170));
            u.removeFromLeft (8);
            pageBtn.setBounds (u.removeFromLeft (190));
        }
        lh::Session& session;
        juce::TextEditor edit;
        juce::String updateLine;
        juce::TextButton autoBtn, pageBtn { u8 ("Page de téléchargement") };
        juce::TextButton ok { "OK" }, reset { u8 ("Par d\xc3\xa9" "faut") };
    };
}

//==============================================================================
LocalHeartEditor::LocalHeartEditor (LocalHeartProcessor& p)
    : AudioProcessorEditor (p), proc (p), pianoRoll (p), ruler (p, pianoRoll), lane (p, pianoRoll),
      tracksPanel (p), midiPanel (p, pianoRoll), soundPage (p)
{
    setLookAndFeel (&laf);
    auto& s = proc.getSession();

    logo = juce::ImageCache::getFromMemory (BinaryData::logohand_png, BinaryData::logohand_pngSize);
    if (logo.isValid()) { logo = logo.createCopy(); logo.desaturate(); logoGreen = phosphorize (logo, text); }
    wingsBtn.setTint (text);

    auto setupCapsLabel = [this] (juce::Label& l, const juce::String& t)
    {
        l.setText (t, juce::dontSendNotification);
        l.setFont (caps (11.0f));
        l.setColour (juce::Label::textColourId, dim);
        l.setBorderSize ({ 0, 2, 0, 0 });
        addAndMakeVisible (l);
    };
    auto setupEdit = [this] (juce::TextEditor& ed, const juce::String& value)
    {
        ed.setFont (font (13.5f, 600));
        ed.setIndents (10, 0);
        ed.setJustification (juce::Justification::centredLeft);
        ed.setText (value, false);
        addAndMakeVisible (ed);
    };

    // --- En-tête ---------------------------------------------------------------
    setupCapsLabel (nameLbl, "PSEUDO");
    setupCapsLabel (codeLbl, "CODE DE LA ROOM");
    setupCapsLabel (bpmLbl, "BPM");
    setupEdit (nameEdit, s.getName());
    setupEdit (codeEdit, "");
    codeEdit.setFont (lcdFont (26.0f));
    codeEdit.setColour (juce::TextEditor::backgroundColourId, lcdBg);
    codeEdit.setColour (juce::TextEditor::textColourId, lcdGreen);
    codeEdit.setInputRestrictions (7, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-");
    codeEdit.setTextToShowWhenEmpty ("K7M-2QX", lcdGreen.withAlpha (0.25f));
    codeEdit.onReturnKey = [this] { joinBtn.triggerClick(); };

    orLbl.setText ("ou", juce::dontSendNotification);
    orLbl.setFont (title (13.0f));
    orLbl.setColour (juce::Label::textColourId, faint);
    orLbl.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (orLbl);

    setupEdit (bpmEdit, "");
    bpmEdit.setInputRestrictions (6, "0123456789.");
    bpmEdit.setJustification (juce::Justification::centred);
    bpmEdit.setIndents (0, 0);
    bpmEdit.setFont (lcdFont (28.0f));
    bpmEdit.setColour (juce::TextEditor::backgroundColourId, lcdBg);
    bpmEdit.setColour (juce::TextEditor::textColourId, lcdGreen);
    bpmEdit.setTooltip (u8 ("Tempo commun de la session (Entr\xc3\xa9" "e pour l'envoyer)"));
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
    createBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2c8a4a));
    createBtn.setTooltip (u8 ("Lance une room et donne un code \xc3\xa0 envoyer \xc3\xa0 ton pote"));
    createBtn.onClick = [this] { proc.getSession().createRoom (nameEdit.getText()); };
    joinBtn.setButtonText ("Rejoindre");
    joinBtn.onClick = [this]
    {
        auto code = codeEdit.getText().trim();
        if (code.isEmpty()) { codeEdit.grabKeyboardFocus(); return; }
        proc.getSession().joinRoom (code, nameEdit.getText());
    };
    leaveBtn.setButtonText ("Quitter");
    leaveBtn.onClick = [this] { proc.getSession().disconnect(); };
    copyBtn.setButtonText ("Copier");
    copyBtn.setTooltip ("Copier le code pour l'envoyer");
    copyBtn.onClick = [this]
    {
        juce::SystemClipboard::copyTextToClipboard (lh::Session::formatCode (proc.getSession().getRoom()));
        copyBtn.setButtonText (u8 ("Copi\xc3\xa9"));
        juce::Timer::callAfterDelay (1500, [safe = juce::Component::SafePointer<juce::TextButton> (&copyBtn)]
        {
            if (safe != nullptr) safe->setButtonText ("Copier");
        });
    };
    setupCapsLabel (modeLbl, "ENSEMBLE");
    liveBtn.setButtonText ("LIVE");
    liveBtn.setColour (juce::TextButton::buttonOnColourId, text);
    liveBtn.setTooltip (u8 ("Écoute en direct : tu entends les notes que les autres essaient, leur clavier, et leur lecture quand ton FL est à l'arrêt"));
    liveBtn.onClick = [this] { auto& se = proc.getSession(); se.setLive (! se.isLive()); refresh(); };
    lockBtn.setButtonText ("LOCK IN");
    lockBtn.setColour (juce::TextButton::buttonOnColourId, warn);
    lockBtn.setTooltip (u8 ("Chacun de son côté : tes modifs restent chez toi et celles des autres attendent. Re-clique pour revenir et tout réunir"));
    lockBtn.onClick = [this] { toggleLock(); };
    addAndMakeVisible (liveBtn);
    addAndMakeVisible (lockBtn);
    settingsBtn.setButtonText (u8 ("Réglages"));
    settingsBtn.setTooltip (u8 ("Adresse du serveur et mises à jour"));
    settingsBtn.onClick = [this] { showServerSettings(); };
    customizeBtn.setButtonText ("Interface");
    customizeBtn.setTooltip (u8 ("Personnaliser : couleur, arri\xc3\xa8re-plan, craquelures, place des outils"));
    customizeBtn.onClick = [this] { showCustomize(); };
    for (auto* b : { &createBtn, &joinBtn, &leaveBtn, &copyBtn, &settingsBtn, &customizeBtn })
        addAndMakeVisible (b);

    statusLbl.setFont (font (11.5f));
    statusLbl.setJustificationType (juce::Justification::centredRight);
    statusLbl.setMinimumHorizontalScale (0.7f);
    addAndMakeVisible (statusLbl);

    // --- Barre de piste --------------------------------------------------------
    setupCapsLabel (trackLbl, "PISTE");
    setupCapsLabel (loopLbl, "LONGUEUR");
    setupCapsLabel (gridLbl, "GRILLE");
    setupEdit (trackEdit, proc.getTrackId());
    trackEdit.setFont (caps (17.0f));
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

    toolSelect  = std::make_unique<IconButton> (u8 ("S\xc3\xa9lection : rectangle pour s\xc3\xa9lectionner (ou Ctrl + glisser)"), selectIcon());
    toolDraw    = std::make_unique<IconButton> (u8 ("Crayon : poser, d\xc3\xa9placer, allonger par le bord droit"), pencilIcon());
    toolCut     = std::make_unique<IconButton> ("Couper une note en deux", scissorsIcon());
    toolChop    = std::make_unique<IconButton> ("Chop : hacher une note selon la grille", chopIcon());
    toolStretch = std::make_unique<IconButton> (u8 ("\xc3\x89tirer : glisser une note, ou dans le vide pour tout \xc3\xa9tirer"), stretchIcon());
    loopBtn     = std::make_unique<IconButton> (u8 ("Boucle on / off (trace la zone dans la r\xc3\xa8gle)"), loopIcon());
    zoomInBtn   = std::make_unique<IconButton> ("Zoom + (Ctrl + molette)", zoomIcon (true));
    zoomOutBtn  = std::make_unique<IconButton> ("Zoom -", zoomIcon (false));
    fitBtn      = std::make_unique<IconButton> ("Tout voir", fitIcon());
    for (auto* b : { toolSelect.get(), toolDraw.get(), toolCut.get(), toolChop.get(), toolStretch.get(), loopBtn.get(), zoomInBtn.get(), zoomOutBtn.get(), fitBtn.get() })
        b->colour = text;   // monochrome phosphore
    toolSelect->onClick  = [this] { setTool (SharedPianoRoll::Tool::select); };
    toolDraw->onClick    = [this] { setTool (SharedPianoRoll::Tool::draw); };
    toolCut->onClick     = [this] { setTool (SharedPianoRoll::Tool::cut); };
    toolChop->onClick    = [this] { setTool (SharedPianoRoll::Tool::chop); };
    toolStretch->onClick = [this] { setTool (SharedPianoRoll::Tool::stretch); };
    loopBtn->onClick     = [this]
    {
        auto start = proc.getRegionStart(), len = proc.getRegionLength();
        if (! proc.isRegionOn() && len <= 0.0) { start = 0.0; len = proc.getTrack().loopBeats; }
        proc.setRegion (start, len, ! proc.isRegionOn());
    };
    zoomInBtn->onClick  = [this] { pianoRoll.zoomBy (1.4, pianoRoll.viewX() + viewport.getWidth() * 0.5); };
    zoomOutBtn->onClick = [this] { pianoRoll.zoomBy (1.0 / 1.4, pianoRoll.viewX() + viewport.getWidth() * 0.5); };
    fitBtn->onClick     = [this] { pianoRoll.fit(); };

    x2Btn.setButtonText (u8 ("\xc3\x97" "2"));
    half2Btn.setButtonText (u8 ("\xc3\xb7" "2"));
    x2Btn.setTooltip (u8 ("\xc3\x89tirer (2 fois plus long) \xe2\x80\x94 la s\xc3\xa9lection, sinon tout"));
    half2Btn.setTooltip (u8 ("Compresser (2 fois plus court) \xe2\x80\x94 la s\xc3\xa9lection, sinon tout"));
    x2Btn.onClick = [this] { pianoRoll.scaleAll (2.0); };
    half2Btn.onClick = [this] { pianoRoll.scaleAll (0.5); };

    toolItems = { { "select", toolSelect.get() }, { "draw", toolDraw.get() }, { "cut", toolCut.get() },
                        { "chop", toolChop.get() }, { "stretch", toolStretch.get() }, { "x2", &x2Btn }, { "half", &half2Btn },
                        { "loop", loopBtn.get() }, { "zoomin", zoomInBtn.get() }, { "zoomout", zoomOutBtn.get() }, { "fit", fitBtn.get() } };
    toolbar.setItems (toolItems, ui->toolOrder());
    toolbar.onOrderChanged = [this] (const juce::StringArray& order) { ui->set ("toolOrder", order.joinIntoString (",")); };
    addAndMakeVisible (toolbar);

    trackStatusLbl.setFont (font (11.5f));
    trackStatusLbl.setJustificationType (juce::Justification::centredRight);
    trackStatusLbl.setMinimumHorizontalScale (0.65f);
    addAndMakeVisible (trackStatusLbl);

    // --- Rack ------------------------------------------------------------------
    rackTitle.setText ("RACK", juce::dontSendNotification);
    rackTitle.setFont (caps (13.0f));
    rackTitle.setColour (juce::Label::textColourId, text);
    rackTitle.setBorderSize ({ 0, 2, 0, 0 });
    addAndMakeVisible (rackTitle);

    for (int i = 0; i < lh::kNumSlots; ++i)
    {
        auto& r = rows[(size_t) i];
        r.label.setFont (caps (10.5f));
        r.label.setColour (juce::Label::textColourId, dim);
        r.label.setBorderSize ({ 0, 2, 0, 0 });
        r.hint.setFont (font (10.0f));
        r.hint.setJustificationType (juce::Justification::centredRight);
        r.hint.setBorderSize ({ 0, 0, 0, 2 });
        r.removeBtn.setButtonText (u8 ("\xc3\x97"));
        r.pluginBtn.onClick = [this, i] { showRackMenu (proc.getTrack().slots[(size_t) i].isInstrument(), i, &rows[(size_t) i].pluginBtn); };
        r.pluginBtn.setTooltip ("Remplacer ce plugin");
        r.editBtn.onClick = [this, i] { proc.openPluginWindow (i); };
        r.removeBtn.onClick = [this, i] { proc.removePlugin (i); };
        r.editBtn.setTooltip ("Ouvrir l'interface du plugin");
        r.removeBtn.setTooltip ("Retirer du rack");
        for (auto* c : std::initializer_list<juce::Component*> { &r.label, &r.hint, &r.pluginBtn, &r.editBtn, &r.removeBtn })
            rackContent.addChildComponent (c);
    }

    // Sections du rack
    for (auto* l : { &instTitle, &fxTitle })
    {
        l->setFont (caps (11.5f));
        l->setColour (juce::Label::textColourId, text);
        l->setBorderSize ({ 0, 2, 0, 0 });
        rackContent.addAndMakeVisible (l);
    }
    instTitle.setText (u8 ("INSTRUMENTS  (en parall\xc3\xa8le)"), juce::dontSendNotification);
    fxTitle.setText (u8 ("EFFETS  (en s\xc3\xa9rie)"), juce::dontSendNotification);
    addInstBtn.setButtonText ("+ Instrument");
    addFxBtn.setButtonText ("+ Effet");
    addInstBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2c8a4a));
    addFxBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2b5f8a));
    addInstBtn.setTooltip ("Ajouter un instrument (ils jouent tous les mêmes notes)");
    addFxBtn.setTooltip (u8 ("Ajouter un effet \xc3\xa0 la fin de la cha\xc3\xaene"));
    addInstBtn.onClick = [this] { showRackMenu (true, -1, &addInstBtn); };
    addFxBtn.onClick = [this] { showRackMenu (false, -1, &addFxBtn); };
    rackContent.addAndMakeVisible (addInstBtn);
    rackContent.addAndMakeVisible (addFxBtn);

    // Son intégré (synthé localHeart ou piano)
    builtinBtn.onClick = [this] { showRackMenu (true, -2, &builtinBtn); };
    builtinBtn.setTooltip (u8 ("Changer de son int\xc3\xa9gr\xc3\xa9 (piano, presets du synth\xc3\xa9)"));
    builtinOpen.onClick = [this] { soundPage.setVisible (true); soundPage.toFront (true); soundPage.open(); };
    builtinOpen.setTooltip (u8 ("Ouvrir le Sound Design du synth\xc3\xa9"));
    builtinRemove.setButtonText (u8 ("\xc3\x97"));
    builtinRemove.setTooltip (u8 ("Couper le synth\xc3\xa9"));
    builtinRemove.onClick = [this] { proc.useBuiltinPiano(); };
    builtinHint.setFont (font (10.0f));
    builtinHint.setJustificationType (juce::Justification::centredRight);
    for (auto* c : std::initializer_list<juce::Component*> { &builtinBtn, &builtinOpen, &builtinRemove, &builtinHint })
        rackContent.addChildComponent (c);

    rackContent.painter = [this] (juce::Graphics& g) { paintRackContent (g); };
    rackView.setViewedComponent (&rackContent, false);
    rackView.setScrollBarsShown (true, false);
    rackView.setScrollBarThickness (7);
    addAndMakeVisible (rackView);

    scanBtn.onClick = [this] { proc.getLibrary().startScan(); };
    addAndMakeVisible (scanBtn);
    scanLbl.setFont (font (10.5f));
    scanLbl.setColour (juce::Label::textColourId, dim);
    scanLbl.setMinimumHorizontalScale (0.6f);
    scanLbl.setBorderSize ({ 0, 2, 0, 0 });
    addAndMakeVisible (scanLbl);

    tabTracks.setButtonText ("Pistes");
    tabMidi.setButtonText (u8 ("MIDI partag\xc3\xa9s"));
    tabTracks.setTooltip (u8 ("Toutes les pistes de la room : clique pour passer dessus"));
    tabMidi.setTooltip (u8 ("Fichiers MIDI partag\xc3\xa9s avec la room"));
    tabTracks.onClick = [this] { setSideTab (0); };
    tabMidi.onClick = [this] { setSideTab (1); };
    addAndMakeVisible (tabTracks);
    addAndMakeVisible (tabMidi);
    tracksPanel.colourForUser = [this] (const juce::String& id) { return colourForUser (id); };
    addChildComponent (tracksPanel);
    addChildComponent (midiPanel);
    setSideTab (0);

    // --- Piano roll --------------------------------------------------------------
    pianoRoll.colourForUser = [this] (const juce::String& id) { return colourForUser (id); };
    pianoRoll.onViewChanged = [this] { ruler.repaint(); lane.repaint(); };
    viewport.setViewedComponent (&pianoRoll, false);
    viewport.setScrollBarsShown (true, true);
    viewport.setScrollBarThickness (9);
    viewport.onMoved = [this] { ruler.repaint(); pianoRoll.repaint(); lane.repaint(); };
    addAndMakeVisible (viewport);
    addAndMakeVisible (ruler);
    addAndMakeVisible (lane);
    laneHeight = ui->laneHeight();
    lane.onResize = [this] (int h, bool done)
    {
        laneHeight = h <= 0 ? 0 : h + 2;             // +2 : marge au-dessus de la piste
        if (done) ui->set ("laneH", laneHeight);     // mémorisé (et remet la page en place)
        else { resized(); repaint(); }
    };

    // Potards rapides du synthé localHeart (visibles quand il joue)
    macros[0] = std::make_unique<MacroKnob> (proc, "CUTOFF", lh::mod::Type::vcf, 0);
    macros[1] = std::make_unique<MacroKnob> (proc, juce::String::fromUTF8 ("R\xc3\x89SO"), lh::mod::Type::vcf, 1);
    macros[2] = std::make_unique<MacroKnob> (proc, "ATTAQUE", lh::mod::Type::env, 0);
    macros[3] = std::make_unique<MacroKnob> (proc, "RELEASE", lh::mod::Type::env, 3);
    for (auto& m : macros) rackContent.addChildComponent (*m);

    // Ailes : ouvrent la page Sound Design
    wingsBtn.onClick = [this]
    {
        soundPage.setVisible (true);
        soundPage.toFront (true);
        soundPage.open();
    };
    addAndMakeVisible (wingsBtn);
    soundPage.onClose = [this] { soundPage.setVisible (false); pianoRoll.grabKeyboardFocus(); };
    addChildComponent (soundPage);

    proc.addChangeListener (this);
    proc.getSession().addChangeListener (this);
    proc.getLibrary().addChangeListener (this);
    ui->addChangeListener (this);

    setTool (SharedPianoRoll::Tool::draw);
    setResizable (true, true);
    setResizeLimits (1060, 640, 2800, 1800);
    setSize (1280, 800);

    applyUiSettings();
    {
        // La vue s'ouvre centrée sur les notes de la piste (autour de C5 si elle est vide)
        int lo = 127, hi = 0;
        for (auto& [id, n] : proc.getTrack().notes) { lo = juce::jmin (lo, n.pitch); hi = juce::jmax (hi, n.pitch); }
        const int centre = lo <= hi ? (lo + hi) / 2 : 72;
        viewport.setViewPosition (0, juce::jmax (0, pianoRoll.pitchToY (centre) - viewport.getHeight() / 2));
    }
    refresh();
    startTimerHz (30);
    s.beginUpdates();
}

LocalHeartEditor::~LocalHeartEditor()
{
    stopTimer();
    proc.removeChangeListener (this);
    proc.getSession().removeChangeListener (this);
    proc.getLibrary().removeChangeListener (this);
    ui->removeChangeListener (this);
    setLookAndFeel (nullptr);
}

juce::Colour LocalHeartEditor::colourForUser (const juce::String& id) const
{
    auto& s = proc.getSession();
    if (id.isEmpty() || id == s.getMyId()) return accent();       // toi : couleur d'accent
    int i = 0;
    for (auto& [uid, u] : s.getUsers())
    {
        if (uid == s.getMyId()) continue;
        if (uid == id) return padColour (i + 1 + (padColour (i + 1) == accent() ? 1 : 0));
        ++i;
    }
    return juce::Colour (0xff8e959f);
}

void LocalHeartEditor::setTool (SharedPianoRoll::Tool t)
{
    pianoRoll.tool = t;
    toolSelect->setToggleState (t == SharedPianoRoll::Tool::select, juce::dontSendNotification);
    toolDraw->setToggleState (t == SharedPianoRoll::Tool::draw, juce::dontSendNotification);
    toolCut->setToggleState (t == SharedPianoRoll::Tool::cut, juce::dontSendNotification);
    toolChop->setToggleState (t == SharedPianoRoll::Tool::chop, juce::dontSendNotification);
    toolStretch->setToggleState (t == SharedPianoRoll::Tool::stretch, juce::dontSendNotification);
    pianoRoll.repaint();
}

void LocalHeartEditor::setSideTab (int t)
{
    sideTab = t;
    tracksPanel.setVisible (t == 0);
    midiPanel.setVisible (t == 1);
    tabTracks.setColour (juce::TextButton::buttonColourId, t == 0 ? juce::Colour (0xff4a525e) : panel2);
    tabMidi.setColour (juce::TextButton::buttonColourId, t == 1 ? juce::Colour (0xff4a525e) : panel2);
    tabTracks.setColour (juce::TextButton::textColourOffId, t == 0 ? text : dim);
    tabMidi.setColour (juce::TextButton::textColourOffId, t == 1 ? text : dim);
}

void LocalHeartEditor::applyUiSettings()
{
    if (ui->background() != backgroundPath)
    {
        backgroundPath = ui->background();
        background = backgroundPath.isNotEmpty() ? juce::ImageFileFormat::loadFrom (juce::File (backgroundPath)) : juce::Image();
    }
    textureCrackle = -1.0f;   // texture régénérée au prochain dessin
    chromeDirty = true;
    if (! toolbar.isEditMode()) toolbar.setItems (toolItems, ui->toolOrder());
    resized();
    repaint();
}

//==============================================================================
void LocalHeartEditor::paint (juce::Graphics& g)
{
    // Châssis
    juce::ColourGradient screenGlow (juce::Colour (0xff0b2614), getWidth() * 0.5f, getHeight() * 0.45f, bg, 0.0f, 0.0f, true);
    g.setGradientFill (screenGlow);
    g.fillAll();

    if (background.isValid())
    {
        g.setOpacity (ui->backgroundOpacity());
        g.drawImage (background, getLocalBounds().toFloat(), juce::RectanglePlacement::fillDestination);
        g.setOpacity (1.0f);
    }

    // Modules (dessinés une fois dans une image : les ombres coûtent cher)
    if (chromeDirty || chrome.getWidth() != getWidth() || chrome.getHeight() != getHeight())
    {
        chromeDirty = false;
        chrome = juce::Image (juce::Image::ARGB, juce::jmax (1, getWidth()), juce::jmax (1, getHeight()), true);
        juce::Graphics cg (chrome);
        module (cg, headerArea.reduced (8, 8).toFloat(), 12.0f);
        module (cg, rackArea.reduced (8, 0).withTrimmedBottom (8).toFloat(), 12.0f);
        auto screen = trackBarArea.getUnion (viewport.getBounds()).getUnion (ruler.getBounds()).getUnion (lane.getBounds());
        module (cg, screen.expanded (8, 0).withTrimmedBottom (-8).toFloat(), 12.0f);
        recess (cg, ruler.getBounds().getUnion (viewport.getBounds()).getUnion (lane.getBounds()).expanded (3).toFloat(), 6.0f, juce::Colour (0xff0b0c0e));
        paintBrand (cg, brandArea);
    }
    g.drawImageAt (chrome, 0, 0);

    // Usure optionnelle
    if (ui->crackle() > 0.02f)
    {
        if (! texture.isValid() || texture.getWidth() < getWidth() || texture.getHeight() < getHeight()
            || std::abs (textureCrackle - ui->crackle()) > 1.0e-3)
        {
            textureCrackle = ui->crackle();
            texture = makeCrackle (getWidth(), getHeight(), textureCrackle);
        }
        g.drawImageAt (texture, 0, 0);
    }

    paintUsers (g, usersArea);
    paintTabs (g);
    paintStatusBar (g);

    // Voyant de connexion
    {
        auto& se = proc.getSession();
        const bool online = se.getStatus() == lh::Session::Status::online;
        const bool connecting = se.getStatus() == lh::Session::Status::connecting;
        led (g, { (float) statusLbl.getRight() + 10.0f, (float) statusLbl.getBounds().getCentreY() }, 4.5f,
             online ? ledGreen : connecting ? ledYellow : ledRed, online || connecting || se.getLastError().isNotEmpty());
    }

    // Code de la room sur écran LCD
    if (! roomCodeArea.isEmpty())
    {
        auto& se = proc.getSession();
        lcd (g, roomCodeArea.toFloat());
        const auto code = se.getRoom().isNotEmpty() ? lh::Session::formatCode (se.getRoom()) : juce::String ("....");
        lcdText (g, code, roomCodeArea, 30.0f);
    }

    // Barre de scan
    auto& lib = proc.getLibrary();
    if (lib.isScanning())
    {
        recess (g, scanBarArea.toFloat(), 2.5f);
        g.setColour (accent());
        g.fillRoundedRectangle (scanBarArea.toFloat().reduced (1.0f).withWidth ((scanBarArea.getWidth() - 2) * lib.getProgress()), 2.0f);
    }
}

void LocalHeartEditor::paintBrand (juce::Graphics& g, juce::Rectangle<int> area)
{
    // Logo phosphore (la main) + nom, comme le titre « Fallout »
    auto r = area.toFloat().reduced (0.0f, 10.0f);
    if (logoGreen.isValid())
        g.drawImage (logoGreen, r.removeFromTop (r.getHeight() * 0.56f).reduced (0.0f, 2.0f), juce::RectanglePlacement::centred);
    auto f = title (30.0f, -0.01f);
    g.setFont (f);
    g.setColour (text.withAlpha (0.22f));
    for (auto d : { juce::Point<float> (-1, 0), juce::Point<float> (1, 0), juce::Point<float> (0, -1), juce::Point<float> (0, 1) })
        g.drawText ("localHeart", r.withHeight (30.0f).translated (d.x, d.y), juce::Justification::centred);
    g.setColour (text);
    g.drawText ("localHeart", r.withHeight (30.0f), juce::Justification::centred);
    g.setColour (dim);
    g.setFont (caps (11.0f));
    g.drawText ("SESSION LIVE", r.withTrimmedTop (30.0f).withHeight (14.0f), juce::Justification::centred);
}

void LocalHeartEditor::paintTabs (juce::Graphics& g)
{
    // Barre d'onglets : ligne horizontale, crochet autour de l'onglet actif (comme « STAT »)
    auto b = tabBarArea.toFloat();
    const float lineY = b.getBottom() - 6.0f;
    const int active = soundPage.isVisible() ? 2 : sideTab;
    static const char* names[] = { "PISTES", "MIDI", "SOUND DESIGN" };
    juce::Path line;
    const auto ar = tabRects[(size_t) active].toFloat();
    line.startNewSubPath (b.getX() + 14.0f, lineY);
    line.lineTo (ar.getX() - 6.0f, lineY);
    line.lineTo (ar.getX() - 6.0f, ar.getY() + 6.0f);
    line.lineTo (ar.getX() + 4.0f, ar.getY() + 6.0f);
    line.startNewSubPath (ar.getRight() - 4.0f, ar.getY() + 6.0f);
    line.lineTo (ar.getRight() + 6.0f, ar.getY() + 6.0f);
    line.lineTo (ar.getRight() + 6.0f, lineY);
    line.lineTo (b.getRight() - 14.0f, lineY);
    line.startNewSubPath (b.getX() + 14.0f, lineY); line.lineTo (b.getX() + 14.0f, lineY + 6.0f);
    line.startNewSubPath (b.getRight() - 14.0f, lineY); line.lineTo (b.getRight() - 14.0f, lineY + 6.0f);
    glowStroke (g, line, text, 1.6f);
    for (int i = 0; i < 3; ++i)
    {
        g.setFont (title (22.0f, 0.04f));
        g.setColour (i == active ? text : dim);
        g.drawText (names[i], tabRects[(size_t) i], juce::Justification::centred);
    }
}

juce::String LocalHeartEditor::updateText() const
{
    auto& u = proc.getSession().getUpdater();
    if (u.getState() == lh::Updater::State::ready)  return "V" + u.getNewVersion() + u8 (" PRÊTE : FERME FL POUR L'INSTALLER");
    if (u.getState() == lh::Updater::State::manual) return "V" + u.getNewVersion() + u8 (" DISPONIBLE : CLIQUE ICI");
    return {};
}

void LocalHeartEditor::paintStatusBar (juce::Graphics& g)
{
    // Barre d'état : [ BPM ] [ piste + position de lecture ] [ ROOM ]  (comme HP / barre / AP)
    auto b = statusBarArea.reduced (14, 6);
    auto left = b.removeFromLeft (150);
    auto right = b.removeFromRight (230);
    updateArea = {};
    const auto news = updateText();
    if (news.isNotEmpty()) { b.removeFromRight (10); updateArea = b.removeFromRight (juce::jmin (300, b.getWidth() / 2)); }
    b = b.reduced (10, 0);
    auto box = [&] (juce::Rectangle<int> r)
    {
        g.setColour (text.withAlpha (0.10f));
        g.fillRect (r);
        g.setColour (dim);
        g.drawRect (r, 1);
    };
    auto& s = proc.getSession();
    if (news.isNotEmpty())
    {
        g.setColour (text);
        g.fillRect (updateArea);
        g.setColour (bg);
        g.setFont (caps (15.0f));
        g.drawFittedText (news, updateArea.reduced (8, 0), juce::Justification::centred, 1, 0.7f);
    }
    box (left);
    g.setColour (text);
    g.setFont (caps (15.0f));
    const double bpm = s.getSharedBpm() > 0.0 ? s.getSharedBpm() : proc.getBpm();
    g.drawText ("BPM  " + juce::String (bpm, std::abs (bpm - std::round (bpm)) < 1.0e-3 ? 0 : 1), left.reduced (10, 0), juce::Justification::centredLeft);

    box (b);
    auto label = b.reduced (10, 0).removeFromLeft (juce::jmin (260, b.getWidth() / 3));
    g.drawText (proc.getTrackId().toUpperCase() + (proc.isPlaying() ? "  >" : "  ||"), label, juce::Justification::centredLeft);
    auto bar = b.reduced (10, 0).withTrimmedLeft (label.getWidth() + 10).reduced (0, 8);
    g.setColour (faint);
    g.drawRect (bar, 1);
    const double L = proc.isRegionOn() ? proc.getRegionLength() : proc.getTrack().loopBeats;
    const double pos = proc.isRegionOn() ? proc.getDisplayBeat() - proc.getRegionStart() : proc.getDisplayBeat();
    const float frac = proc.isPlaying() && L > 0.0 ? (float) juce::jlimit (0.0, 1.0, pos / L) : 0.0f;
    g.setColour (text);
    g.fillRect (bar.reduced (2).withWidth ((int) ((bar.getWidth() - 4) * frac)));

    box (right);
    g.setColour (text);
    const auto st = s.getStatus();
    juce::String rt = st == lh::Session::Status::online ? "ROOM  " + lh::Session::formatCode (s.getRoom()) + "   " + juce::String ((int) s.getUsers().size()) + " CO."
                    : st == lh::Session::Status::connecting ? juce::String ("CONNEXION...") : juce::String ("HORS LIGNE");
    g.drawText (rt, right.reduced (10, 0), juce::Justification::centredRight);
}

void LocalHeartEditor::paintOverChildren (juce::Graphics& g)
{
    if (soundPage.isVisible()) return;        // la page Sound Design a ses propres bandes
    // Bandes de l'écran sur le cadre seulement : le rack et le piano roll restent nets
    g.excludeClipRegion (workArea);
    g.excludeClipRegion (rackArea);
    scanlines (g, getLocalBounds());
}

void LocalHeartEditor::mouseDown (const juce::MouseEvent& e)
{
    if (updateArea.contains (e.getPosition()))
    {
        if (proc.getSession().getUpdater().getState() == lh::Updater::State::manual)
            juce::URL (lh::Updater::releasePage).launchInDefaultBrowser();
        else
            showServerSettings();
        return;
    }
    for (int i = 0; i < 3; ++i)
        if (tabRects[(size_t) i].contains (e.getPosition()))
        {
            if (i == 2) { soundPage.setVisible (true); soundPage.toFront (true); soundPage.open(); }
            else setSideTab (i);
            repaint (tabBarArea);
            return;
        }
}

void LocalHeartEditor::paintUsers (juce::Graphics& g, juce::Rectangle<int> area)
{
    auto& s = proc.getSession();
    int x = area.getX();

    if (s.getUsers().empty())
    {
        g.setFont (font (12.0f));
        g.setColour (dim);
        g.drawText (juce::String::fromUTF8 ("Personne connect\xc3\xa9 \xe2\x80\x94 cr\xc3\xa9" "e une room, ou entre le code de ton pote puis Rejoindre."),
                    area, juce::Justification::centredLeft);
        return;
    }

    for (auto& [id, u] : s.getUsers())
    {
        const bool me = id == s.getMyId();
        auto label = u.name.toUpperCase() + (me ? " (TOI)" : "");
        const bool isLocked = me ? s.isLocked() : u.locked, isLive = me ? s.isLive() : u.live;
        auto focus = isLocked ? juce::String ("LOCK IN") : u.focus.isNotEmpty() ? u.focus : juce::String ("...");
        if (isLive && ! isLocked) focus << u8 (" · écoute");
        auto fName = caps (13.0f), fFocus = font (10.5f);
        const int w = juce::jmax (juce::GlyphArrangement::getStringWidthInt (fName, label),
                                  juce::GlyphArrangement::getStringWidthInt (fFocus, focus)) + 40;
        juce::Rectangle<int> chip (x, area.getY() + 1, w, area.getHeight() - 2);
        if (chip.getRight() > area.getRight()) break;
        recess (g, chip.toFloat(), 8.0f, juce::Colour (0xff1a1d21));
        led (g, { (float) chip.getX() + 15.0f, (float) chip.getCentreY() }, 4.5f, colourForUser (id), true);
        g.setColour (text);
        g.setFont (fName);
        g.drawText (label, chip.getX() + 28, chip.getY() + 3, w - 32, chip.getHeight() / 2 - 1, juce::Justification::bottomLeft);
        g.setColour (isLocked ? warn : dim);
        g.setFont (fFocus);
        g.drawText (focus, chip.getX() + 28, chip.getCentreY() + 1, w - 32, chip.getHeight() / 2 - 3, juce::Justification::topLeft);
        x += w + 8;
    }
}

void LocalHeartEditor::resized()
{
    auto r = getLocalBounds();

    // --- Onglets (haut) et barre d'état (bas) ----------------------------------
    tabBarArea = r.removeFromTop (46);
    {
        auto tb = tabBarArea.reduced (20, 6);
        settingsBtn.setBounds (tb.removeFromRight (100).reduced (0, 2));
        tb.removeFromRight (8);
        customizeBtn.setBounds (tb.removeFromRight (110).reduced (0, 2));
        int x = tb.getX() + 40;
        const int widths[] = { 110, 80, 190 };
        for (int i = 0; i < 3; ++i) { tabRects[(size_t) i] = { x, tabBarArea.getY() + 4, widths[i], tabBarArea.getHeight() - 12 }; x += widths[i] + 30; }
    }
    statusBarArea = r.removeFromBottom (44);

    // --- En-tête --------------------------------------------------------------
    headerArea = r.removeFromTop (118);
    auto head = headerArea.reduced (18, 0);
    brandArea = head.removeFromLeft (150);
    head.removeFromLeft (30);

    auto labels = head.withY (headerArea.getY() + 18).withHeight (16);
    auto fields = head.withY (headerArea.getY() + 36).withHeight (36);
    const bool inRoom = proc.getSession().getStatus() != lh::Session::Status::offline;

    auto take = [&] (int w, juce::Label* l, juce::Component* c, int gap = 10)
    {
        auto lr = labels.removeFromLeft (w); auto fr = fields.removeFromLeft (w);
        if (l != nullptr) l->setBounds (lr);
        if (c != nullptr) c->setBounds (fr);
        labels.removeFromLeft (gap); fields.removeFromLeft (gap);
        return fr;
    };


    take (150, &nameLbl, &nameEdit, 16);
    if (! inRoom)
    {
        take (164, nullptr, &createBtn, 4);
        take (30, nullptr, &orLbl, 4);
        take (130, &codeLbl, &codeEdit, 6);
        take (116, nullptr, &joinBtn, 16);
        roomCodeArea = {};
    }
    else
    {
        roomCodeArea = take (176, &codeLbl, nullptr, 6);
        take (88, nullptr, &copyBtn, 6);
        take (100, nullptr, &leaveBtn, 16);
    }
    take (74, &bpmLbl, &bpmEdit, 16);
    if (inRoom)
    {
        const int w = juce::jlimit (80, 130, (fields.getWidth() - 8) / 2);
        modeLbl.setBounds (labels.withWidth (w * 2 + 8));
        liveBtn.setBounds (fields.removeFromLeft (w));
        fields.removeFromLeft (8);
        lockBtn.setBounds (fields.removeFromLeft (w));
    }

    auto rowB = head.withY (headerArea.getY() + 84).withHeight (34);
    rowB.removeFromRight (22);                  // voyant de connexion
    statusLbl.setBounds (rowB.removeFromRight (300));
    usersArea = rowB;

    // --- Rack (gauche ou droite) ----------------------------------------------
    rackArea = ui->rackOnRight() ? r.removeFromRight (290) : r.removeFromLeft (290);
    auto left = rackArea.reduced (18, 16);
    rackTitle.setBounds (left.removeFromTop (18));
    left.removeFromTop (6);
    {
        // La liste du rack prend la place qu'il lui faut, le reste va aux pistes / MIDI (défile au-delà)
        const int reservedBelow = 60 + 16 + 40 + 150;
        const int avail = juce::jmax (120, left.getHeight() - reservedBelow);
        rackView.setBounds (left.removeFromTop (juce::jmin (avail, juce::jmax (120, rackContent.getHeight()))));
        layoutRack();
    }
    left.removeFromTop (10);
    scanBtn.setBounds (left.removeFromTop (30));
    left.removeFromTop (5);
    scanBarArea = left.removeFromTop (5);
    left.removeFromTop (2);
    scanLbl.setBounds (left.removeFromTop (18));
    left.removeFromTop (12);
    tabTracks.setVisible (false);     // remplacés par les onglets du haut
    tabMidi.setVisible (false);
    sideArea = left;
    tracksPanel.setBounds (sideArea);
    midiPanel.setBounds (sideArea);

    // --- Barre de piste -------------------------------------------------------
    trackBarArea = r.removeFromTop (74);
    auto bar = trackBarArea.reduced (16, 0);
    auto barLabels = bar.withY (trackBarArea.getY() + 12).withHeight (16);
    auto barFields = bar.withY (trackBarArea.getY() + 30).withHeight (34);
    auto col = [&] (int w, juce::Label* l, juce::Component* c)
    {
        if (l != nullptr) l->setBounds (barLabels.removeFromLeft (w)); else barLabels.removeFromLeft (w);
        if (c != nullptr) c->setBounds (barFields.removeFromLeft (w)); else barFields.removeFromLeft (w);
        barLabels.removeFromLeft (10);
        barFields.removeFromLeft (10);
    };
    const bool narrow = trackBarArea.getWidth() < 1000;
    col (narrow ? 130 : 170, &trackLbl, &trackEdit);
    col (narrow ? 108 : 120, &loopLbl, &loopBox);
    col (narrow ? 70 : 80, &gridLbl, &gridBox);
    barFields.removeFromLeft (6);
    const int tbW = 12 * 40 + 40;
    juce::ignoreUnused (tbW);
    toolbar.setBounds (barFields.removeFromLeft (juce::jmin (toolbar.requiredWidth(), barFields.getWidth() - 100)));
    barFields.removeFromLeft (10);
    wingsBtn.setBounds (barFields.removeFromLeft (96).expanded (0, 6));
    trackStatusLbl.setBounds (barLabels);         // au-dessus des outils : il y a la place de tout lire
    soundPage.setBounds (getLocalBounds());
    chromeDirty = true;

    // --- Règle + piano roll ---------------------------------------------------
    auto ruleRow = r.removeFromTop (26);
    const int laneDefault = juce::jlimit (110, 170, r.getHeight() / 4);
    auto laneRow = r.removeFromBottom (juce::jlimit (80, juce::jmax (80, r.getHeight() * 2 / 3), laneHeight > 0 ? laneHeight : laneDefault));
    viewport.setBounds (r);
    pianoRoll.fitWidth = r.getWidth() - viewport.getScrollBarThickness();
    pianoRoll.updateSize();
    ruler.setBounds (ruleRow.withWidth (pianoRoll.fitWidth));
    lane.setBounds (laneRow.withWidth (pianoRoll.fitWidth).withTrimmedTop (2));
    workArea = ruleRow.getUnion (laneRow).getUnion (r);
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
    modeLbl.setVisible (inRoom);
    liveBtn.setVisible (inRoom);
    lockBtn.setVisible (inRoom);
    liveBtn.setToggleState (s.isLive() && ! s.isLocked(), juce::dontSendNotification);
    liveBtn.setEnabled (online && ! s.isLocked());
    lockBtn.setToggleState (s.isLocked(), juce::dontSendNotification);
    lockBtn.setEnabled (online || s.isLocked());
    leaveBtn.setButtonText (online ? "Quitter" : "Annuler");
    nameEdit.setEnabled (! inRoom);
    codeLbl.setText (inRoom ? "ROOM" : "CODE DE LA ROOM", juce::dontSendNotification);
    if (inRoom != (roomCodeArea.getWidth() > 0)) resized();

    const auto lockText = u8 ("Lock in · ") + juce::String (s.getLockedChanges()) + (s.getLockedChanges() > 1 ? " modifs" : " modif") + u8 (" à toi, ")
                        + juce::String (s.getWaitingChanges()) + " en attente des autres";
    statusLbl.setText (s.isLocked() ? lockText : s.getStatusText(), juce::dontSendNotification);
    statusLbl.setColour (juce::Label::textColourId, s.isLocked() ? warn : online ? accent().brighter (0.3f) : (s.getLastError().isNotEmpty() ? warn : dim));

    if (! trackEdit.hasKeyboardFocus (true))
        trackEdit.setText (proc.getTrackId(), false);

    if (! bpmEdit.hasKeyboardFocus (true))
    {
        const double b = s.getSharedBpm() > 0.0 ? s.getSharedBpm() : proc.getBpm();
        bpmEdit.setText (juce::String (b, std::abs (b - std::round (b)) < 1.0e-3 ? 0 : 2), false);
    }

    loopBox.setSelectedId ((int) proc.getTrack().loopBeats, juce::dontSendNotification);
    loopBtn->setToggleState (proc.isRegionOn(), juce::dontSendNotification);

    synthOn = proc.isSynthActive();
    lh::mod::Patch synthPatch;
    if (synthOn) { synthPatch = proc.getPatch(); for (auto& m : macros) m->setPatch (synthPatch); }

    auto& t = proc.getTrack();
    bool anyMissing = false;
    int instNo = 0, fxNo = 0;
    for (int i = 0; i < lh::kNumSlots; ++i)
    {
        auto& slot = t.slots[(size_t) i];
        if (! slot.used) continue;
        auto& row = rows[(size_t) i];
        auto st = proc.getSlotStatus (i);
        row.label.setText (slot.isInstrument() ? "INSTRUMENT " + juce::String (++instNo) : "EFFET " + juce::String (++fxNo), juce::dontSendNotification);
        juce::String hint;
        if (st == LocalHeartProcessor::SlotStatus::missing) { hint = "pas chez toi"; anyMissing = true; }
        else if (slot.by.isNotEmpty() && slot.by != s.getMyId() && s.nameFor (slot.by).isNotEmpty()) hint = "par " + s.nameFor (slot.by);
        row.pluginBtn.setButtonText (slot.pluginName());
        row.pluginBtn.setColour (juce::TextButton::textColourOffId, st == LocalHeartProcessor::SlotStatus::missing ? warn : text);
        row.hint.setText (hint, juce::dontSendNotification);
        row.hint.setColour (juce::Label::textColourId, st == LocalHeartProcessor::SlotStatus::missing ? warn : accent());
        row.editBtn.setEnabled (st == LocalHeartProcessor::SlotStatus::local);
    }
    builtinBtn.setButtonText (synthOn ? "localHeart Synth" + (synthPatch.presetName.isNotEmpty() ? juce::String (" - ") + synthPatch.presetName : juce::String())
                                      : u8 ("Piano int\xc3\xa9gr\xc3\xa9"));
    builtinHint.setText (synthOn ? (t.hasInstrument() ? u8 ("en couche") : u8 ("synth\xc3\xa9 int\xc3\xa9gr\xc3\xa9")) : u8 ("par d\xc3\xa9" "faut"), juce::dontSendNotification);
    builtinHint.setColour (juce::Label::textColourId, accent());

    // Mise en page du rack seulement si la liste a changé
    juce::String rackSig (synthOn ? "S" : "-");
    for (int i = 0; i < lh::kNumSlots; ++i)
        if (t.slots[(size_t) i].used) rackSig << i << (t.slots[(size_t) i].isInstrument() ? "i" : "f");
    if (rackSig != rackLayoutSig) { rackLayoutSig = rackSig; resized(); chromeDirty = true; }
    rackContent.repaint();

    juce::String status;
    juce::Colour statusCol = dim;
    const double sb = s.getSharedBpm(), fb = proc.getBpm();
    if (const auto who = proc.getFollowedName(); who.isNotEmpty())
    {
        status = u8 ("LIVE : tu écoutes la lecture de ") + who;
        statusCol = accent();
    }
    else if (anyMissing)
    {
        status = proc.getRenderStatus().isNotEmpty() ? proc.getRenderStatus()
                                                     : u8 ("Plugin manquant : le son vient d'un autre participant");
        statusCol = warn;
    }
    else if (online && sb > 0.0 && std::abs (sb - fb) > 0.05)
    {
        status = u8 ("FL est \xc3\xa0 ") + juce::String (fb, 1) + u8 (" BPM \xe2\x80\x94 mets FL \xc3\xa0 ") + juce::String (sb, 1);
        statusCol = warn;
    }
    else if (proc.getRenderStatus().isNotEmpty())
        status = proc.getRenderStatus();
    else if (online && sb > 0.0)
    {
        status = u8 ("Cal\xc3\xa9 sur ") + juce::String (sb, 1) + " BPM";
        statusCol = accent();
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

    if (updateText().isNotEmpty() == updateArea.isEmpty()) repaint (statusBarArea);

    pianoRoll.updateSize();

    // Fluidité : on ne redessine que ce qui a changé
    const auto sig = computeNotesSignature();
    if (sig != notesSignature)
    {
        notesSignature = sig;
        if (! pianoRoll.isDragging()) pianoRoll.repaint();   // pendant un glisser, le piano roll se redessine lui-même par zones
        lane.repaint();
        ruler.repaint();
    }
    repaint (headerArea);
    repaint (rackArea.withHeight (sideArea.getY() - rackArea.getY()));
}

juce::String LocalHeartEditor::computeNotesSignature()
{
    auto& t = proc.getTrack();
    juce::int64 h = (juce::int64) t.notes.size() * 1000003 + (juce::int64) (t.loopBeats * 97.0) + (juce::int64) (t.chVol * 1000.0f)
                  + (juce::int64) (t.chPan * 3000.0f) + (juce::int64) (t.chPitch * 7.0f);
    for (auto& [id, n] : t.notes)
        h = h * 31 + n.pitch * 131 + (juce::int64) (n.start * 4096.0) + (juce::int64) (n.len * 65536.0) + n.vel * 7
              + (juce::int64) (n.pan * 977.0f) + (juce::int64) (n.rel * 541.0f) + (juce::int64) n.fine + n.rep * 13 + id.hashCode();
    return proc.getTrackId() + ":" + juce::String (h) + (proc.isRegionOn() ? "R" : "") + juce::String (proc.getRegionStart());
}

void LocalHeartEditor::changeListenerCallback (juce::ChangeBroadcaster* b)
{
    if (b == &(*ui)) { applyUiSettings(); return; }
    needsRefresh = true;   // regroupé : au plus 30 fois par seconde (timer)
}

void LocalHeartEditor::timerCallback()
{
    if (soundPage.isVisible()) return;   // la page sound design a son propre rafraîchissement
    if (needsRefresh) { needsRefresh = false; refresh(); }
    pianoRoll.animate();                 // seulement les zones qui bougent
    if (proc.isPlaying()) { ruler.repaint(); repaint (statusBarArea); }
    if (++ticks % 15 == 0) refresh();
}

void LocalHeartEditor::showRackMenu (bool instrument, int replaceSlot, juce::Component* target)
{
    auto types = proc.getLibrary().getTypes();
    juce::PopupMenu menu;
    std::map<juce::String, juce::PopupMenu> byMaker;
    juce::Array<juce::PluginDescription> flat;

    for (auto& d : types)
    {
        if (instrument != d.isInstrument) continue;
        flat.add (d);
        byMaker[d.manufacturerName.isNotEmpty() ? d.manufacturerName : juce::String ("Autres")]
            .addItem (flat.size(), d.name + "   " + d.pluginFormatName);
    }

    if (instrument)
    {
        menu.addSectionHeader ("localHeart");
        menu.addItem (9001, u8 ("Piano int\xc3\xa9gr\xc3\xa9 (couper le synth\xc3\xa9)"));
        juce::PopupMenu synthMenu;
        auto names = lh::mod::Patch::presetNames();
        for (int i = 0; i < names.size(); ++i) synthMenu.addItem (9101 + i, names[i]);
        menu.addSubMenu (u8 ("Synth\xc3\xa9 localHeart"), synthMenu);
        menu.addSeparator();
        menu.addSectionHeader (replaceSlot >= 0 ? "Remplacer par" : "Ajouter un instrument");
    }
    else
        menu.addSectionHeader (replaceSlot >= 0 ? "Remplacer par" : u8 ("Ajouter un effet (\xc3\xa0 la fin)"));

    if (flat.isEmpty())
        menu.addItem (-1, u8 ("Aucun plugin : clique sur \xc2\xab Scanner les nouveaux plugins \xc2\xbb"), false);
    else
        for (auto& [maker, sub] : byMaker)
            menu.addSubMenu (maker, sub);

    proc.getSession().setPresence (u8 ("Choisit un plugin \xc2\xb7 ") + proc.getTrackId(), proc.getTrackId(), false, 0, 0);

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target),
                        [this, replaceSlot, flat] (int result)
    {
        if (result == 9001) proc.useBuiltinPiano();
        else if (result >= 9101 && result < 9200) proc.useSynthPreset (result - 9101);
        else if (result > 0 && result <= flat.size())
        {
            if (replaceSlot >= 0) proc.loadPlugin (replaceSlot, flat[result - 1]);
            else proc.addPlugin (flat[result - 1]);
        }
    });
}

void LocalHeartEditor::layoutRack()
{
    auto& t = proc.getTrack();
    const int W = juce::jmax (100, rackView.getWidth() - rackView.getScrollBarThickness() - 2);
    int y = 0;
    auto rowAt = [&] (juce::Component& label, juce::Component& hint, juce::Component& main, juce::Component* open, juce::Component* remove)
    {
        label.setBounds (0, y, W - 130, 15);
        hint.setBounds (W - 130, y, 130, 15);
        y += 17;
        juce::Rectangle<int> ln (0, y, W, 30);
        if (remove != nullptr) { remove->setBounds (ln.removeFromRight (30)); ln.removeFromRight (4); }
        if (open != nullptr)   { open->setBounds (ln.removeFromRight (62)); ln.removeFromRight (4); }
        ln.removeFromLeft (18);   // voyant
        main.setBounds (ln);
        y += 36;
    };

    instTitle.setBounds (0, y, W - 112, 24);
    addInstBtn.setBounds (W - 110, y, 110, 24);
    y += 30;

    // Son intégré : synthé (avec potards rapides) ou piano quand aucun instrument
    const bool showBuiltin = synthOn || ! t.hasInstrument();
    builtinBtn.setVisible (showBuiltin);
    builtinHint.setVisible (showBuiltin);
    builtinOpen.setVisible (showBuiltin && synthOn);
    builtinRemove.setVisible (showBuiltin && synthOn);
    for (auto& m : macros) m->setVisible (synthOn);
    if (showBuiltin)
    {
        builtinHint.setBounds (W - 130, y, 130, 15);
        y += 17;
        juce::Rectangle<int> ln (0, y, W, 30);
        if (synthOn) { builtinRemove.setBounds (ln.removeFromRight (30)); ln.removeFromRight (4); builtinOpen.setBounds (ln.removeFromRight (62)); ln.removeFromRight (4); }
        ln.removeFromLeft (18);
        builtinBtn.setBounds (ln);
        y += 36;
        if (synthOn)
        {
            juce::Rectangle<int> mr (18, y, W - 18, 58);
            const int w = mr.getWidth() / 4;
            for (auto& m : macros) m->setBounds (mr.removeFromLeft (w));
            y += 64;
        }
    }

    for (auto& r : rows)
        for (auto* c : std::initializer_list<juce::Component*> { &r.label, &r.hint, &r.pluginBtn, &r.editBtn, &r.removeBtn })
            c->setVisible (false);

    for (int pass = 0; pass < 2; ++pass)   // 0 : instruments, 1 : effets
    {
        if (pass == 1)
        {
            y += 6;
            fxTitle.setBounds (0, y, W - 112, 24);
            addFxBtn.setBounds (W - 110, y, 110, 24);
            y += 30;
            noFxArea = {};
        }
        bool any = false;
        for (int i = 0; i < lh::kNumSlots; ++i)
        {
            auto& slot = t.slots[(size_t) i];
            if (! slot.used || slot.isInstrument() != (pass == 0)) continue;
            auto& r = rows[(size_t) i];
            for (auto* c : std::initializer_list<juce::Component*> { &r.label, &r.hint, &r.pluginBtn, &r.editBtn, &r.removeBtn })
                c->setVisible (true);
            any = true;
            rowAt (r.label, r.hint, r.pluginBtn, &r.editBtn, &r.removeBtn);
        }
        if (pass == 1 && ! any)
        {
            noFxArea = { 0, y, W, 24 };
            y += 28;
        }
    }
    rackContent.setSize (W, y + 4);
}

void LocalHeartEditor::paintRackContent (juce::Graphics& g)
{
    auto& t = proc.getTrack();
    // Voyants : vert = joue ici, orange = plugin absent (son reçu d'un autre)
    auto ledFor = [&] (juce::Component& btn, juce::Colour c, bool on)
    {
        if (! btn.isVisible()) return;
        led (g, { (float) btn.getX() - 10.0f, (float) btn.getBounds().getCentreY() }, 4.0f, c, on);
    };
    ledFor (builtinBtn, ledGreen, true);
    for (int i = 0; i < lh::kNumSlots; ++i)
        if (t.slots[(size_t) i].used)
            ledFor (rows[(size_t) i].pluginBtn, proc.getSlotStatus (i) == LocalHeartProcessor::SlotStatus::missing ? ledOrange : ledGreen, true);

    if (! noFxArea.isEmpty())
    {
        g.setColour (text.withAlpha (0.6f));
        g.setFont (font (11.5f));
        g.drawText (u8 ("Aucun effet \xe2\x80\x94 \xc2\xab + Effet \xc2\xbb pour en ajouter"), noFxArea, juce::Justification::centredLeft);
    }
}

void LocalHeartEditor::toggleLock()
{
    auto& s = proc.getSession();
    if (! s.isLocked()) { s.lockIn(); refresh(); return; }
    const int mine = s.getLockedChanges();
    if (mine == 0) { s.unlock (true); refresh(); return; }

    juce::PopupMenu m;
    m.addSectionHeader (u8 ("Revenir avec les autres"));
    m.addItem (1, u8 ("Partager mon travail (") + juce::String (mine) + (mine > 1 ? " modifs)" : " modif)"));
    m.addItem (2, u8 ("Jeter mon travail et reprendre la version de la room"));
    m.addSeparator();
    m.addItem (3, "Rester en Lock in");
    juce::Component::SafePointer<LocalHeartEditor> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&lockBtn), [safe] (int r)
    {
        if (safe == nullptr || (r != 1 && r != 2)) return;
        safe->proc.getSession().unlock (r == 1);
        safe->refresh();
    });
}

void LocalHeartEditor::showServerSettings()
{
    auto content = std::make_unique<ServerSettings> (proc.getSession());
    content->setLookAndFeel (&laf);
    juce::CallOutBox::launchAsynchronously (std::move (content), settingsBtn.getScreenBounds(), nullptr);
}

void LocalHeartEditor::showCustomize()
{
    juce::Component::SafePointer<LocalHeartEditor> safe (this);
    auto content = std::make_unique<CustomizePanel> ([safe] (bool on) { if (safe != nullptr) safe->toolbar.setEditMode (on); },
                                                     toolbar.isEditMode());
    content->setLookAndFeel (&laf);
    juce::CallOutBox::launchAsynchronously (std::move (content), customizeBtn.getScreenBounds(), nullptr);
}
