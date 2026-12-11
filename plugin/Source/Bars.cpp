#include "Bars.h"
#include "Icons.h"
#include "FlBridge.h"

using namespace theme;
using namespace icons;

//==============================================================================
TopBar::TopBar (LocalHeartProcessor& p) : proc (p)
{
    bpmEdit.setFont (lcdFont (26.0f));
    bpmEdit.setJustification (juce::Justification::centred);
    bpmEdit.setIndents (0, 0);
    bpmEdit.setInputRestrictions (6, "0123456789.");
    restyle();
    bpmEdit.setTooltip (u8 ("Tempo commun de la room (Entrée pour l'envoyer) · molette pour l'ajuster"));
    bpmEdit.onReturnKey = [this] { applyBpm(); bpmEdit.unfocusAllComponents(); };
    bpmEdit.onFocusLost = [this] { applyBpm(); };
    addAndMakeVisible (bpmEdit);
    refresh();
}

void TopBar::restyle()
{
    bpmEdit.setColour (juce::TextEditor::backgroundColourId, lcdBg);
    bpmEdit.setColour (juce::TextEditor::textColourId, lcdGreen);
    bpmEdit.setColour (juce::TextEditor::outlineColourId, faint);
    bpmEdit.applyColourToAllText (lcdGreen);
    repaint();
}

void TopBar::applyBpm()
{
    const double v = bpmEdit.getText().getDoubleValue();
    auto& s = proc.getSession();
    if (v >= 20.0 && v <= 999.0 && std::abs (v - proc.getTempo()) > 1.0e-3)
    {
        s.setSharedBpm (v);
        const auto st = proc.getFlBridge().getStatus();
        if (lh::FlBridge::option ("flTempo") && st.flFound && ! st.alive && ! flHintShown)
            showFlHint();
    }
    refresh();
}

void TopBar::showFlHint()
{
    auto* top = getTopLevelComponent();
    if (top == nullptr || ! isShowing()) return;
    flHintShown = true;
    flHint = std::make_unique<juce::BubbleMessageComponent> (400);
    top->addChildComponent (*flHint);
    juce::AttributedString t;
    t.setJustification (juce::Justification::centredLeft);
   #if JUCE_WINDOWS
    t.append (u8 ("FL ne suit pas encore ce tempo.\nDans loopMIDI : un port nommé « localHeart ».\nPuis dans FL : Options > Réglages MIDI, entrée « localHeart »,\ntype « localHeart (user) », Enable.\nEnsuite le tempo se règle des deux côtés."),
              juce::FontOptions (14.0f), juce::Colours::white);
   #else
    t.append (u8 ("FL ne suit pas encore ce tempo.\nDans FL : Options > Réglages MIDI, entrée « localHeart »,\ntype « localHeart (user) », puis Enable.\nEnsuite le tempo se règle des deux côtés."),
              juce::FontOptions (14.0f), juce::Colours::white);
   #endif
    flHint->setColour (juce::BubbleComponent::backgroundColourId, juce::Colour (0xf0201830));
    flHint->setColour (juce::BubbleComponent::outlineColourId, theme::accent());
    flHint->showAt (&bpmEdit, t, 9000, true, false);
}

void TopBar::refresh()
{
    {
        const auto st = proc.getFlBridge().getStatus();
        if (st.alive != lastFlAlive || bpmEdit.getTooltip().isEmpty())
        {
            lastFlAlive = st.alive;
            bpmEdit.setTooltip (u8 ("Tempo commun de la room (Entrée pour l'envoyer) · molette pour l'ajuster\n")
                                + (st.alive ? u8 ("FL suit ce tempo, et un tempo changé dans FL arrive ici.")
                                            : u8 ("Un tempo changé dans FL arrive ici. Pour que FL suive celui-ci : active le script « localHeart » dans FL (Options > Réglages MIDI).")));
        }
    }
    if (! bpmEdit.hasKeyboardFocus (true))
    {
        const double b = proc.getTempo();
        bpmEdit.setText (juce::String (b, std::abs (b - std::round (b)) < 1.0e-3 ? 0 : 2), false);
    }
    // Ne redessine que si l'état visible a changé
    auto& s = proc.getSession();
    juce::String sig;
    sig << (s.isSongMode() ? "S" : "P") << (s.isMetronomeOn() ? "M" : "") << (s.isRecording() ? "R" : "") << (proc.isPlaying() ? ">" : "")
        << (proc.isHostPlaying() ? "H" : "") << s.getCurrentPattern() << s.patternName (s.getCurrentPattern()) << (juce::int64) s.getSongRev();
    for (auto& w : windows) sig << (isWindowOpen && isWindowOpen (w.id) ? "1" : "0");
    if (sig != lastSig) { lastSig = sig; repaint(); }
}

void TopBar::animate()
{
    const double beat = proc.getDisplayBeat();
    const double bpm = juce::jmax (1.0, proc.getTempo());
    juce::String c;
    if (showTime)
    {
        const double secs = beat * 60.0 / bpm;
        c = juce::String ((int) secs / 60) + ":" + juce::String ((int) secs % 60).paddedLeft ('0', 2) + "." + juce::String ((int) (secs * 100.0) % 100).paddedLeft ('0', 2);
    }
    else
    {
        const int bar = (int) (beat / 4.0) + 1, b = (int) std::fmod (beat, 4.0) + 1, tick = (int) (std::fmod (beat, 1.0) * 96.0);
        c = juce::String (bar) + ":" + juce::String (b) + ":" + juce::String (tick).paddedLeft ('0', 2);
    }
    if (c != lastCounter)
    {
        lastCounter = c;
        for (auto& h : hits) if (h.item == counter) repaint (h.r);
    }
    refresh();
}

void TopBar::resized()
{
    hits.clear();
    auto r = getLocalBounds().reduced (8, 6);
    auto add = [&] (Item it, int w, int idx = 0, int gap = 4) { hits.push_back ({ it, idx, r.removeFromLeft (w) }); r.removeFromLeft (gap); };
    r.removeFromLeft (118);                                 // nom
    add (file, 84);
    add (settings, 34, 0, 14);
    add (play, 38); add (stop, 38); add (rec, 38, 0, 14);
    add (pat, 46, 0, 0); add (song, 52, 0, 14);
    bpmEdit.setBounds (r.removeFromLeft (78));
    r.removeFromLeft (4);
    add (metro, 34, 0, 14);
    add (patPrev, 22, 0, 2); add (patName, 150, 0, 2); add (patNext, 22, 0, 2); add (patAdd, 26, 0, 14);
    add (counter, 112, 0, 14);
    hits.push_back ({ full, 0, r.removeFromRight (34) });
    r.removeFromRight (10);
    const int n = (int) windows.size();
    auto wr = r.removeFromRight (juce::jmin (r.getWidth(), n * 38));
    for (int i = 0; i < n; ++i) hits.push_back ({ win, i, wr.removeFromLeft (38).reduced (2, 0) });
}

const TopBar::Hit* TopBar::hitAt (juce::Point<int> p) const
{
    for (auto& h : hits) if (h.r.contains (p)) return &h;
    return nullptr;
}

void TopBar::paint (juce::Graphics& g)
{
    auto& s = proc.getSession();
    g.setColour (panel2);
    g.fillAll();
    g.setColour (faint);
    g.drawHorizontalLine (getHeight() - 1, 0.0f, (float) getWidth());

    // Nom
    g.setColour (text);
    g.setFont (title (22.0f, -0.01f));
    g.drawText ("localHeart", 12, 0, 112, getHeight(), juce::Justification::centredLeft);

    const auto* hv = hitAt (hover);
    for (auto& h : hits)
    {
        auto r = h.r.toFloat();
        const bool over = hv == &h;
        auto box = [&] (bool on)
        {
            g.setColour (on ? text : (over ? text.withAlpha (0.14f) : recessCol));
            g.fillRect (r);
            g.setColour (on ? text : faint);
            g.drawRect (r, 1.0f);
        };
        auto label = [&] (const juce::String& t, bool on, float size = 13.0f)
        {
            g.setColour (on ? ink : text);
            g.setFont (caps (size));
            g.drawFittedText (t, h.r.reduced (4, 0), juce::Justification::centred, 1, 0.7f);
        };
        switch (h.item)
        {
            case file:     box (false); label (u8 ("FICHIER ▾"), false); break;
            case settings: box (false); draw (g, gearIcon(), r.reduced (7.0f), text); break;
            case full:
            {
                const bool on = isFullScreen && isFullScreen();
                box (on);
                draw (g, fullScreenIcon (on), r.reduced (8.0f), on ? ink : text);
                break;
            }
            case play:
            {
                const bool on = proc.isPlaying() || s.getTransportCmd().playing;
                box (on);
                draw (g, on && ! proc.isHostPlaying() ? pauseIcon() : playIcon(), r.reduced (9.0f), on ? ink : text, true);
                break;
            }
            case stop:     box (false); draw (g, stopIcon(), r.reduced (10.0f), text, true); break;
            case rec:
            {
                const bool on = s.isRecording();
                box (false);
                draw (g, recordIcon(), r.reduced (10.0f), on ? juce::Colour (ledRed) : dim, true);
                break;
            }
            case pat:      box (! s.isSongMode()); label ("PAT", ! s.isSongMode()); break;
            case song:     box (s.isSongMode()); label ("SONG", s.isSongMode()); break;
            case metro:    box (s.isMetronomeOn()); draw (g, metronomeIcon(), r.reduced (7.0f), s.isMetronomeOn() ? ink : text); break;
            case patPrev:  box (false); label ("<", false); break;
            case patNext:  box (false); label (">", false); break;
            case patAdd:   box (false); label ("+", false, 16.0f); break;
            case patName:
            {
                const auto pid = s.getCurrentPattern();
                box (false);
                g.setColour (s.patternColour (pid));
                g.fillRect (r.withWidth (5.0f).reduced (0.0f, 1.0f));
                g.setColour (text);
                g.setFont (caps (13.5f));
                g.drawFittedText (s.patternName (pid) + u8 (" ▾"), h.r.withTrimmedLeft (10).reduced (4, 0), juce::Justification::centredLeft, 1, 0.7f);
                break;
            }
            case counter:
                lcd (g, r);
                lcdText (g, lastCounter, h.r, 24.0f);
                break;
            case win:
            {
                if (h.index >= (int) windows.size()) break;
                const bool on = isWindowOpen && isWindowOpen (windows[(size_t) h.index].id);
                box (on);
                draw (g, windows[(size_t) h.index].icon, r.reduced (7.0f), on ? ink : text);
                break;
            }
            case none: break;
        }
    }
}

juce::String TopBar::getTooltip()
{
    const auto* h = hitAt (hover);
    if (h == nullptr) return {};
    const bool fl = proc.isHostPlaying();
    switch (h->item)
    {
        case file:     return u8 ("Nouveau, ouvrir, enregistrer un projet .lh4, importer / exporter du MIDI");
        case settings: return u8 ("Paramètres : couleurs, interface, fenêtres, raccourcis, serveur");
        case full:     return u8 ("Plein écran on / off (F11 ou Ctrl+Cmd+F, Échap pour sortir)");
        case play:     return fl ? u8 ("FL joue : c'est son transport qui mène") : u8 ("Lecture / pause (Espace)");
        case stop:     return fl ? u8 ("FL joue : arrête-le depuis FL") : u8 ("Stop : retour au repère de départ");
        case rec:      return u8 ("Enregistrer : les notes jouées au clavier MIDI (dans FL) s'écrivent dans le pattern");
        case pat:      return u8 ("Mode pattern : on joue le pattern en cours en boucle");
        case song:     return u8 ("Mode song : on joue la playlist");
        case metro:    return u8 ("Métronome");
        case patPrev:  return u8 ("Pattern précédent");
        case patNext:  return u8 ("Pattern suivant");
        case patAdd:   return u8 ("Nouveau pattern");
        case patName:  return u8 ("Choisir, renommer, cloner, supprimer un pattern (molette : changer)");
        case counter:  return u8 ("Position (mesure:temps:tic) · clic : minutes:secondes");
        case win:      return h->index < (int) windows.size() ? windows[(size_t) h->index].tip : juce::String();
        case none:     break;
    }
    return {};
}

void TopBar::mouseMove (const juce::MouseEvent& e)
{
    const auto* before = hitAt (hover);
    hover = e.getPosition();
    if (before != hitAt (hover)) repaint();
}

void TopBar::mouseExit (const juce::MouseEvent&)
{
    hover = { -1, -1 };
    repaint();
}

void TopBar::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const auto* h = hitAt (e.getPosition());
    if (h == nullptr) return;
    auto& s = proc.getSession();
    const int d = w.deltaY > 0 ? -1 : 1;
    if (h->item == patName || h->item == patPrev || h->item == patNext)
    {
        const auto list = s.patternList();
        int i = 0;
        for (int k = 0; k < (int) list.size(); ++k) if (list[(size_t) k]->id == s.getCurrentPattern()) i = k;
        s.setCurrentPattern (list[(size_t) juce::jlimit (0, (int) list.size() - 1, i + d)]->id);
    }
}

void TopBar::mouseDown (const juce::MouseEvent& e)
{
    const auto* h = hitAt (e.getPosition());
    if (h == nullptr) return;
    auto& s = proc.getSession();
    const auto list = s.patternList();
    int cur = 0;
    for (int k = 0; k < (int) list.size(); ++k) if (list[(size_t) k]->id == s.getCurrentPattern()) cur = k;
    switch (h->item)
    {
        case file:     if (onFileMenu) onFileMenu (localAreaToGlobal (h->r)); break;
        case settings: if (onSettings) onSettings(); break;
        case full:     if (onFullScreen) onFullScreen(); break;
        case play:     if (s.getTransportCmd().playing) proc.pause(); else proc.play(); break;
        case stop:     proc.stop(); break;
        case rec:      s.setRecording (! s.isRecording()); break;
        case pat:      s.setSongMode (false); break;
        case song:     s.setSongMode (true); break;
        case metro:    s.setMetronome (! s.isMetronomeOn()); break;
        case patPrev:  s.setCurrentPattern (list[(size_t) juce::jmax (0, cur - 1)]->id); break;
        case patNext:
            if (cur + 1 < (int) list.size()) s.setCurrentPattern (list[(size_t) cur + 1]->id);
            else s.setCurrentPattern (s.addPattern());           // comme FL : après le dernier, un nouveau
            break;
        case patAdd:   s.setCurrentPattern (s.addPattern()); break;
        case patName:  patternMenu(); break;
        case counter:  showTime = ! showTime; lastCounter.clear(); animate(); break;
        case win:      if (toggleWindow && h->index < (int) windows.size()) toggleWindow (windows[(size_t) h->index].id); break;
        case none:     break;
    }
    refresh();
    repaint();
}

void TopBar::patternMenu()
{
    auto& s = proc.getSession();
    const auto cur = s.getCurrentPattern();
    juce::PopupMenu m;
    const auto list = s.patternList();
    for (int i = 0; i < (int) list.size(); ++i)
    {
        juce::PopupMenu::Item it (s.patternName (list[(size_t) i]->id));
        it.itemID = 1000 + i;
        it.isTicked = list[(size_t) i]->id == cur;
        it.colour = s.patternColour (list[(size_t) i]->id);
        m.addItem (it);
    }
    m.addSeparator();
    m.addItem (1, "Nouveau pattern");
    m.addItem (2, u8 ("Renommer…"));
    m.addItem (3, "Cloner");
    m.addItem (4, "Supprimer", list.size() > 1);
    juce::Rectangle<int> target;
    for (auto& h : hits) if (h.item == patName) target = h.r;
    juce::Component::SafePointer<TopBar> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (target)), [safe, list, cur] (int r)
    {
        if (safe == nullptr || r == 0) return;
        auto& se = safe->proc.getSession();
        if (r >= 1000 && r - 1000 < (int) list.size()) se.setCurrentPattern (list[(size_t) r - 1000]->id);
        if (r == 1) se.setCurrentPattern (se.addPattern());
        if (r == 3) se.setCurrentPattern (se.clonePattern (cur));
        if (r == 4)
            juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "Supprimer le pattern ?",
                                                se.patternName (cur) + u8 (" et ses notes disparaissent pour toute la room."), "Supprimer", "Annuler", safe,
                                                juce::ModalCallbackFunction::create ([safe, cur] (int ok)
                                                {
                                                    if (safe != nullptr && ok == 1) safe->proc.getSession().deletePattern (cur);
                                                }));
        if (r == 2)
        {
            auto* aw = new juce::AlertWindow ("Renommer le pattern", {}, juce::MessageBoxIconType::NoIcon, safe);
            aw->addTextEditor ("name", se.patternName (cur));
            aw->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
            aw->addButton ("Annuler", 0, juce::KeyPress (juce::KeyPress::escapeKey));
            aw->enterModalState (true, juce::ModalCallbackFunction::create ([safe, aw, cur] (int ok)
            {
                if (safe == nullptr || ok != 1) return;
                auto& s2 = safe->proc.getSession();
                if (auto* p = s2.findPattern (cur)) { auto q = *p; q.name = aw->getTextEditorContents ("name").trim(); if (q.name.isNotEmpty()) s2.setPattern (q); }
            }), true);
        }
    });
}

//==============================================================================
CollabBar::CollabBar (LocalHeartProcessor& p) : proc (p)
{
    auto& s = proc.getSession();
    nameEdit.setText (s.getName(), false);
    nameEdit.setTextToShowWhenEmpty ("Pseudo", dim);
    nameEdit.setTooltip (u8 ("Ton pseudo (les autres le voient)"));
    nameEdit.setFont (font (13.5f, 600));
    nameEdit.setIndents (8, 0);
    nameEdit.setJustification (juce::Justification::centredLeft);
    codeEdit.setFont (lcdFont (22.0f));
    codeEdit.setInputRestrictions (7, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-");
    codeEdit.setTextToShowWhenEmpty ("CODE", lcdGreen.withAlpha (0.3f));
    codeEdit.setJustification (juce::Justification::centred);
    codeEdit.onReturnKey = [this] { joinBtn.triggerClick(); };
    createBtn.setButtonText (u8 ("Créer une room"));
    createBtn.setTooltip (u8 ("Lance une room et donne un code à envoyer à ton pote"));
    createBtn.onClick = [this] { proc.getSession().createRoom (nameEdit.getText()); };
    joinBtn.setButtonText ("Rejoindre");
    joinBtn.onClick = [this]
    {
        auto code = codeEdit.getText().trim();
        if (code.isEmpty()) { codeEdit.grabKeyboardFocus(); return; }
        proc.getSession().joinRoom (code, nameEdit.getText());
    };
    copyBtn.setButtonText ("Copier");
    copyBtn.setTooltip ("Copier le code pour l'envoyer");
    copyBtn.onClick = [this]
    {
        juce::SystemClipboard::copyTextToClipboard (lh::Session::formatCode (proc.getSession().getRoom()));
        copyBtn.setButtonText (u8 ("Copié"));
        juce::Timer::callAfterDelay (1500, [safe = juce::Component::SafePointer<juce::TextButton> (&copyBtn)] { if (safe != nullptr) safe->setButtonText ("Copier"); });
    };
    leaveBtn.setButtonText ("Quitter");
    leaveBtn.onClick = [this] { proc.getSession().disconnect(); };
    liveBtn.setButtonText ("LIVE");
    liveBtn.setTooltip (u8 ("Écoute en direct : tu entends les notes que les autres essaient, et leur lecture quand ton FL est à l'arrêt"));
    liveBtn.onClick = [this] { auto& se = proc.getSession(); se.setLive (! se.isLive()); refresh(); };
    lockBtn.setButtonText ("LOCK IN");
    lockBtn.setTooltip (u8 ("Chacun de son côté : tes modifs restent chez toi et celles des autres attendent. Re-clique pour tout réunir"));
    lockBtn.onClick = [this] { toggleLock(); };
    for (auto* c : std::initializer_list<juce::Component*> { &nameEdit, &codeEdit, &createBtn, &joinBtn, &copyBtn, &leaveBtn, &liveBtn, &lockBtn, &statusLbl })
        addAndMakeVisible (c);
    statusLbl.setFont (font (11.5f));
    statusLbl.setJustificationType (juce::Justification::centredRight);
    statusLbl.setMinimumHorizontalScale (0.7f);
    restyle();
    refresh();
}

void CollabBar::restyle()
{
    codeEdit.setColour (juce::TextEditor::backgroundColourId, lcdBg);
    codeEdit.setColour (juce::TextEditor::textColourId, lcdGreen);
    codeEdit.applyColourToAllText (lcdGreen);
    codeEdit.setTextToShowWhenEmpty ("CODE", lcdGreen.withAlpha (0.3f));
    nameEdit.setTextToShowWhenEmpty ("Pseudo", dim);
    lockBtn.setColour (juce::TextButton::buttonOnColourId, warn);
    sig.clear();
    refresh();
    repaint();
}

juce::String CollabBar::updateText() const
{
    auto& u = proc.getSession().getUpdater();
    if (u.getState() == lh::Updater::State::ready)  return "V" + u.getNewVersion() + u8 (" PRÊTE : FERME FL POUR L'INSTALLER");
    if (u.getState() == lh::Updater::State::manual) return "V" + u.getNewVersion() + u8 (" DISPONIBLE : CLIQUE ICI");
    return {};
}

void CollabBar::refresh()
{
    auto& s = proc.getSession();
    const bool online = s.getStatus() == lh::Session::Status::online;
    const bool inRoom = s.getStatus() != lh::Session::Status::offline;
    createBtn.setVisible (! inRoom);
    codeEdit.setVisible (! inRoom);
    joinBtn.setVisible (! inRoom);
    copyBtn.setVisible (inRoom && s.getRoom().isNotEmpty());
    leaveBtn.setVisible (inRoom);
    liveBtn.setVisible (inRoom);
    lockBtn.setVisible (inRoom);
    liveBtn.setToggleState (s.isLive() && ! s.isLocked(), juce::dontSendNotification);
    liveBtn.setEnabled (online && ! s.isLocked());
    lockBtn.setToggleState (s.isLocked(), juce::dontSendNotification);
    lockBtn.setEnabled (online || s.isLocked());
    leaveBtn.setButtonText (online ? "Quitter" : "Annuler");
    nameEdit.setEnabled (! inRoom);

    juce::String status;
    auto col = dim;
    if (s.isLocked())
    {
        status = u8 ("Lock in · ") + juce::String (s.getLockedChanges()) + u8 (" modif(s) à toi, ") + juce::String (s.getWaitingChanges()) + " en attente";
        col = warn;
    }
    else if (const auto who = proc.getFollowedName(); who.isNotEmpty()) { status = u8 ("LIVE : tu écoutes la lecture de ") + who; col = text; }
    else if (proc.getRenderStatus().isNotEmpty()) { status = proc.getRenderStatus(); col = warn; }
    else
    {
        status = s.getStatusText();
        col = online ? text : (s.getLastError().isNotEmpty() ? warn : dim);
    }
    statusLbl.setText (status, juce::dontSendNotification);
    statusLbl.setColour (juce::Label::textColourId, col);

    juce::String ns;
    ns << (int) s.getStatus() << s.getRoom() << updateText() << (s.isLocked() ? "L" : "") << (s.isLive() ? "V" : "");
    for (auto& [id, u] : s.getUsers()) ns << id << u.name << u.focus << (u.locked ? "L" : "") << (u.live ? "V" : "");
    if (ns != sig)
    {
        const bool layoutChange = sig.isEmpty() || sig.substring (0, 1) != ns.substring (0, 1) || (updateText().isNotEmpty() == updateArea.isEmpty());
        sig = ns;
        if (layoutChange) resized();
        repaint();
    }
}

void CollabBar::resized()
{
    auto& s = proc.getSession();
    const bool inRoom = s.getStatus() != lh::Session::Status::offline;
    auto r = getLocalBounds().reduced (8, 7);
    nameEdit.setBounds (r.removeFromLeft (130));
    r.removeFromLeft (8);
    codeArea = {};
    if (! inRoom)
    {
        createBtn.setBounds (r.removeFromLeft (130));
        r.removeFromLeft (6);
        codeEdit.setBounds (r.removeFromLeft (110));
        r.removeFromLeft (4);
        joinBtn.setBounds (r.removeFromLeft (96));
        r.removeFromLeft (10);
    }
    else
    {
        codeArea = r.removeFromLeft (124);
        r.removeFromLeft (4);
        copyBtn.setBounds (r.removeFromLeft (74));
        r.removeFromLeft (4);
        leaveBtn.setBounds (r.removeFromLeft (80));
        r.removeFromLeft (10);
        liveBtn.setBounds (r.removeFromLeft (70));
        r.removeFromLeft (4);
        lockBtn.setBounds (r.removeFromLeft (86));
        r.removeFromLeft (10);
    }
    ledArea = r.removeFromRight (16);
    updateArea = {};
    if (updateText().isNotEmpty()) { updateArea = r.removeFromRight (300); r.removeFromRight (8); }
    statusLbl.setBounds (r.removeFromRight (juce::jmin (340, r.getWidth() / 2)));
    usersArea = r;
}

void CollabBar::paint (juce::Graphics& g)
{
    auto& s = proc.getSession();
    g.setColour (panel2);
    g.fillAll();
    g.setColour (faint);
    g.drawHorizontalLine (0, 0.0f, (float) getWidth());

    if (! codeArea.isEmpty())
    {
        lcd (g, codeArea.toFloat());
        lcdText (g, s.getRoom().isNotEmpty() ? lh::Session::formatCode (s.getRoom()) : juce::String ("...."), codeArea, 24.0f);
    }
    const bool online = s.getStatus() == lh::Session::Status::online;
    const bool connecting = s.getStatus() == lh::Session::Status::connecting;
    led (g, ledArea.getCentre().toFloat(), 4.5f, online ? ledGreen : connecting ? juce::Colour (ledYellow) : juce::Colour (ledRed),
         online || connecting || s.getLastError().isNotEmpty());

    if (! updateArea.isEmpty())
    {
        g.setColour (text);
        g.fillRect (updateArea);
        g.setColour (ink);
        g.setFont (caps (13.0f));
        g.drawFittedText (updateText(), updateArea.reduced (6, 0), juce::Justification::centred, 1, 0.7f);
    }

    // Participants
    int x = usersArea.getX();
    for (auto& [id, u] : s.getUsers())
    {
        const bool me = id == s.getMyId();
        const auto label = u.name.toUpperCase() + (me ? " (TOI)" : "");
        const bool isLocked = me ? s.isLocked() : u.locked, isLive = me ? s.isLive() : u.live;
        auto focus = isLocked ? juce::String ("LOCK IN") : u.focus.isNotEmpty() ? u.focus : juce::String ("...");
        if (isLive && ! isLocked) focus << u8 (" · écoute");
        auto fName = caps (12.5f), fFocus = font (10.0f);
        const int w = juce::jmin (220, juce::jmax (juce::GlyphArrangement::getStringWidthInt (fName, label),
                                                   juce::GlyphArrangement::getStringWidthInt (fFocus, focus)) + 34);
        juce::Rectangle<int> chip (x, usersArea.getY(), w, usersArea.getHeight());
        if (chip.getRight() > usersArea.getRight()) break;
        g.setColour (recessCol);
        g.fillRect (chip);
        led (g, { (float) chip.getX() + 12.0f, (float) chip.getCentreY() }, 4.0f, colourForUser ? colourForUser (id) : text, true);
        g.setColour (text);
        g.setFont (fName);
        g.drawFittedText (label, chip.getX() + 22, chip.getY() + 1, w - 26, chip.getHeight() / 2, juce::Justification::bottomLeft, 1, 0.8f);
        g.setColour (isLocked ? warn : dim);
        g.setFont (fFocus);
        g.drawFittedText (focus, chip.getX() + 22, chip.getCentreY() + 1, w - 26, chip.getHeight() / 2 - 1, juce::Justification::topLeft, 1, 0.8f);
        x += w + 6;
    }
}

void CollabBar::mouseDown (const juce::MouseEvent& e)
{
    if (updateArea.contains (e.getPosition()) && onUpdateClicked) onUpdateClicked();
}

void CollabBar::toggleLock()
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
    juce::Component::SafePointer<CollabBar> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&lockBtn), [safe] (int r)
    {
        if (safe == nullptr || (r != 1 && r != 2)) return;
        safe->proc.getSession().unlock (r == 1);
        safe->refresh();
    });
}
