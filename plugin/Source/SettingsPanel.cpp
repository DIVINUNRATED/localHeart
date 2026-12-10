#include "SettingsPanel.h"
#include "Workspace.h"
#include "Icons.h"

using namespace theme;
using namespace icons;

namespace
{
    const char* tabNames[] = { "APPARENCE", "INTERFACE", u8"FENÊTRES", "RACCOURCIS", "SERVEUR" };
    constexpr int presetH = 30, slotH = 30;

    // Sélecteur de couleur : chaque changement s'applique tout de suite
    struct ColourPick : juce::Component, juce::ChangeListener
    {
        ColourPick (juce::Colour c, std::function<void (juce::Colour)> f) : apply (std::move (f))
        {
            sel.setCurrentColour (c, juce::dontSendNotification);
            sel.addChangeListener (this);
            addAndMakeVisible (sel);
            setSize (300, 300);
        }
        ~ColourPick() override { sel.removeChangeListener (this); }
        void resized() override { sel.setBounds (getLocalBounds()); }
        void changeListenerCallback (juce::ChangeBroadcaster*) override { if (apply) apply (sel.getCurrentColour()); }
        juce::ColourSelector sel { juce::ColourSelector::showColourAtTop | juce::ColourSelector::showSliders | juce::ColourSelector::showColourspace
                                   | juce::ColourSelector::editableColour };
        std::function<void (juce::Colour)> apply;
    };
}

const juce::StringArray& SettingsPanel::shortcutList()
{
    static const char* raw[] = {
        u8"Ctrl/Cmd + A|Tout sélectionner",
        u8"Ctrl/Cmd + C / X / V|Copier / couper / coller",
        u8"Ctrl/Cmd + Z|Annuler",
        u8"Ctrl/Cmd + Y  ou  Ctrl/Cmd + Maj + Z|Rétablir",
        u8"Ctrl/Cmd + B|Dupliquer la sélection à la suite",
        u8"Suppr / Retour arrière|Supprimer la sélection",
        u8"Ctrl/Cmd + Q|Quantize (piano roll)",
        u8"Page haut / Page bas|Zoom avant / arrière",
        u8"Espace|Lecture / stop",
        u8"Alt/Option + N|Grille magnétique on / off",
        u8"Alt/Option + A|Arpégiateur (piano roll)",
        u8"Alt/Option + R|Randomiseur (piano roll)",
        u8"Alt/Option + S|Strum (piano roll)",
        u8"Alt/Option + X|Niveaux : vélocité, pan… (piano roll)",
        u8"Flèches (Maj = octave)|Déplacer les notes sélectionnées",
        u8"Échap|Désélectionner",
        u8"Ctrl/Cmd + S|Enregistrer le projet (.lh4)",
        u8"Ctrl/Cmd + O|Ouvrir un projet",
        u8"Ctrl/Cmd + N|Nouveau projet",
        u8"F5 / F6 / F7|Playlist / Channel rack / Piano roll",
        u8"F8|Instrument et effets",
        u8"Clic droit|Effacer (notes, clips)",
        u8"Ctrl/Cmd + glisser|Sélectionner au rectangle",
        u8"Clic droit glissé + Ctrl, ou clic molette|Déplacer la vue",
        u8"Ctrl/Cmd + molette|Zoom horizontal",
        u8"Alt/Option + molette|Hauteur des notes / des pistes",
        u8"Règle : clic / glisser / double-clic|Placer la tête / tracer une boucle / l'enlever",
    };
    static const juce::StringArray s = []
    {
        juce::StringArray a;
        for (auto* r : raw) a.add (juce::String::fromUTF8 (r));
        return a;
    }();
    return s;
}

SettingsPanel::SettingsPanel (lh::Session& s, Workspace& w) : session (s), workspace (w)
{
    auto label = [this] (juce::Label& l, const juce::String& t)
    {
        l.setText (t, juce::dontSendNotification);
        l.setFont (caps (12.0f));
        l.setColour (juce::Label::textColourId, dim);
        addChildComponent (l);
    };
    // Apparence
    resetColours.onClick = [this]
    {
        for (auto& sl : colourSlots()) ui->remove (sl.key);
        repaint();
    };
    addChildComponent (resetColours);

    // Interface
    label (bgLbl, "IMAGE DE FOND");
    label (opLbl, u8x ("OPACITÉ DE L'IMAGE"));
    label (grainLbl, "USURE (GRAIN)");
    label (toolsLbl, "OUTILS DU PIANO ROLL");
    bgChoose.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Image de fond", juce::File::getSpecialLocation (juce::File::userPicturesDirectory), "*.png;*.jpg;*.jpeg");
        juce::Component::SafePointer<SettingsPanel> safe (this);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [safe] (const juce::FileChooser& fc)
        {
            if (safe != nullptr && fc.getResult().existsAsFile()) safe->ui->set ("background", fc.getResult().getFullPathName());
        });
    };
    bgClear.onClick = [this] { ui->set ("background", juce::String()); };
    for (auto* sl : { &bgOpacity, &grain })
    {
        sl->setSliderStyle (juce::Slider::LinearHorizontal);
        sl->setTextBoxStyle (juce::Slider::TextBoxRight, false, 56, 22);
        sl->setRange (0.0, 1.0, 0.01);
        sl->textFromValueFunction = [] (double v) { return juce::String (juce::roundToInt (v * 100)) + " %"; };
        addChildComponent (sl);
    }
    bgOpacity.onValueChange = [this] { ui->set ("bgOpacity", bgOpacity.getValue()); };
    grain.onValueChange = [this] { ui->set ("wear", grain.getValue()); };
    reorder.onClick = [this]
    {
        if (setToolbarEdit && isToolbarEdit) setToolbarEdit (! isToolbarEdit());
        syncControls();
    };
    resetTools.onClick = [this] { ui->remove ("toolOrder"); };
    for (auto* b : { &bgChoose, &bgClear, &reorder, &resetTools }) addChildComponent (b);

    // Fenêtres
    label (layoutsLbl, u8x ("DISPOSITIONS ENREGISTRÉES"));
    label (startupLbl, u8x ("AU DÉMARRAGE"));
    resetLayout.onClick = [this] { workspace.resetLayout(); };
    saveLayout.onClick = [this]
    {
        auto* aw = new juce::AlertWindow (u8x ("Enregistrer la disposition"), u8x ("Nom de la disposition :"), juce::MessageBoxIconType::NoIcon, this);
        aw->addTextEditor ("name", "Ma disposition");
        aw->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
        aw->addButton ("Annuler", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        juce::Component::SafePointer<SettingsPanel> safe (this);
        aw->enterModalState (true, juce::ModalCallbackFunction::create ([safe, aw] (int r)
        {
            const auto n = aw->getTextEditorContents ("name").trim();
            if (safe == nullptr || r != 1 || n.isEmpty()) return;
            safe->workspace.saveLayoutAs (n);
            safe->syncControls();
        }), true);
    };
    loadLayout.onClick = [this] { if (layoutsBox.getText().isNotEmpty()) workspace.loadLayoutNamed (layoutsBox.getText()); };
    deleteLayout.onClick = [this]
    {
        if (layoutsBox.getText().isEmpty()) return;
        workspace.deleteLayoutNamed (layoutsBox.getText());
        if (ui->getString ("startupLayout") == layoutsBox.getText()) ui->setQuiet ("startupLayout", juce::String());
        syncControls();
    };
    startupBox.onChange = [this]
    {
        ui->setQuiet ("startupLayout", startupBox.getSelectedId() <= 1 ? juce::String() : startupBox.getText());
    };
    for (auto* c : std::initializer_list<juce::Component*> { &resetLayout, &saveLayout, &loadLayout, &deleteLayout, &layoutsBox, &startupBox })
        addChildComponent (c);

    // Serveur
    label (serverLbl, "ADRESSE DU SERVEUR");
    label (updatesLbl, u8x ("MISES À JOUR"));
    serverEdit.setFont (font (13.0f));
    serverEdit.setText (session.getServer(), false);
    serverEdit.setIndents (8, 0);
    serverEdit.setJustification (juce::Justification::centredLeft);
    serverOk.onClick = [this] { session.setServer (serverEdit.getText()); };
    serverReset.onClick = [this] { serverEdit.setText (lh::Session::defaultServer, false); };
    autoBtn.setClickingTogglesState (true);
    autoBtn.onClick = [this] { session.setAutoUpdate (autoBtn.getToggleState()); syncControls(); };
    pageBtn.onClick = [] { juce::URL (lh::Updater::releasePage).launchInDefaultBrowser(); };
    for (auto* c : std::initializer_list<juce::Component*> { &serverEdit, &serverOk, &serverReset, &autoBtn, &pageBtn })
        addChildComponent (c);

    setTab (ui->getInt ("settingsTab", 0));
    setSize (560, 560);
    startTimerHz (4);
}

SettingsPanel::~SettingsPanel()
{
    if (setToolbarEdit && isToolbarEdit && isToolbarEdit()) setToolbarEdit (false);
}

void SettingsPanel::timerCallback()
{
    if (tab != 4) return;
    if (const auto d = session.getUpdater().describe(); d != updateLine) { updateLine = d; repaint(); }
}

void SettingsPanel::setTab (int t)
{
    tab = juce::jlimit (0, 4, t);
    scroll = 0;
    ui->setQuiet ("settingsTab", tab);
    resetColours.setVisible (tab == 0);
    for (auto* c : std::initializer_list<juce::Component*> { &bgLbl, &opLbl, &grainLbl, &toolsLbl, &bgChoose, &bgClear, &reorder, &resetTools, &bgOpacity, &grain })
        c->setVisible (tab == 1);
    for (auto* c : std::initializer_list<juce::Component*> { &layoutsLbl, &startupLbl, &resetLayout, &saveLayout, &loadLayout, &deleteLayout, &layoutsBox, &startupBox })
        c->setVisible (tab == 2);
    for (auto* c : std::initializer_list<juce::Component*> { &serverLbl, &updatesLbl, &serverEdit, &serverOk, &serverReset, &autoBtn, &pageBtn })
        c->setVisible (tab == 4);
    syncControls();
    resized();
    repaint();
}

void SettingsPanel::syncControls()
{
    bgOpacity.setValue (ui->backgroundOpacity(), juce::dontSendNotification);
    grain.setValue (ui->crackle(), juce::dontSendNotification);
    const bool editing = isToolbarEdit && isToolbarEdit();
    reorder.setButtonText (editing ? u8x ("Terminer (glisse les outils dans la barre du piano roll)") : u8x ("Déplacer les outils du piano roll"));
    reorder.setToggleState (editing, juce::dontSendNotification);
    layoutsBox.clear (juce::dontSendNotification);
    startupBox.clear (juce::dontSendNotification);
    startupBox.addItem (u8x ("Comme à la dernière fermeture"), 1);
    const auto names = workspace.savedLayouts();
    for (int i = 0; i < names.size(); ++i) { layoutsBox.addItem (names[i], i + 1); startupBox.addItem (names[i], i + 2); }
    if (! names.isEmpty()) layoutsBox.setSelectedItemIndex (0, juce::dontSendNotification);
    const auto start = ui->getString ("startupLayout");
    startupBox.setSelectedId (names.indexOf (start) >= 0 ? names.indexOf (start) + 2 : 1, juce::dontSendNotification);
    loadLayout.setEnabled (! names.isEmpty());
    deleteLayout.setEnabled (! names.isEmpty());
    autoBtn.setToggleState (session.isAutoUpdate(), juce::dontSendNotification);
    autoBtn.setButtonText (session.isAutoUpdate() ? u8x ("Automatiques : oui") : u8x ("Automatiques : non"));
}

juce::Rectangle<int> SettingsPanel::presetRect (int i) const
{
    const int cols = 2, w = (content.getWidth() - 10) / cols;
    return { content.getX() + (i % cols) * (w + 10), content.getY() + 22 + (i / cols) * (presetH + 6) - scroll, w, presetH };
}

juce::Rectangle<int> SettingsPanel::swatchRect (int slot) const
{
    const int presetRows = ((int) themePresets().size() + 1) / 2;
    const int y0 = content.getY() + 22 + presetRows * (presetH + 6) + 40;
    return { content.getX(), y0 + slot * (slotH + 4) - scroll, 54, slotH };
}

juce::Rectangle<int> SettingsPanel::resetRect (int slot) const
{
    auto s = swatchRect (slot);
    return { content.getRight() - 90, s.getY(), 90, s.getHeight() };
}

void SettingsPanel::resized()
{
    auto r = getLocalBounds().reduced (14, 10);
    auto tabsRow = r.removeFromTop (30);
    const int tw = tabsRow.getWidth() / 5;
    for (int i = 0; i < 5; ++i) tabRects[(size_t) i] = tabsRow.removeFromLeft (tw);
    r.removeFromTop (12);
    content = r;

    if (tab == 0)
    {
        const int n = (int) colourSlots().size();
        auto last = swatchRect (n - 1);
        resetColours.setBounds (content.getX(), last.getBottom() + 12, juce::jmin (360, content.getWidth()), 30);
    }
    else if (tab == 1)
    {
        auto c = content;
        bgLbl.setBounds (c.removeFromTop (18));
        auto row = c.removeFromTop (30);
        bgChoose.setBounds (row.removeFromLeft (170));
        row.removeFromLeft (8);
        bgClear.setBounds (row.removeFromLeft (100));
        c.removeFromTop (14);
        opLbl.setBounds (c.removeFromTop (18));
        bgOpacity.setBounds (c.removeFromTop (28));
        c.removeFromTop (14);
        grainLbl.setBounds (c.removeFromTop (18));
        grain.setBounds (c.removeFromTop (28));
        c.removeFromTop (14);
        toolsLbl.setBounds (c.removeFromTop (18));
        reorder.setBounds (c.removeFromTop (30));
        c.removeFromTop (6);
        resetTools.setBounds (c.removeFromTop (30).withWidth (260));
    }
    else if (tab == 2)
    {
        auto c = content;
        resetLayout.setBounds (c.removeFromTop (30).withWidth (300));
        c.removeFromTop (18);
        layoutsLbl.setBounds (c.removeFromTop (18));
        auto row = c.removeFromTop (30);
        layoutsBox.setBounds (row.removeFromLeft (220));
        row.removeFromLeft (6);
        loadLayout.setBounds (row.removeFromLeft (90));
        row.removeFromLeft (6);
        deleteLayout.setBounds (row.removeFromLeft (100));
        c.removeFromTop (6);
        saveLayout.setBounds (c.removeFromTop (30).withWidth (300));
        c.removeFromTop (18);
        startupLbl.setBounds (c.removeFromTop (18));
        startupBox.setBounds (c.removeFromTop (30).withWidth (300));
    }
    else if (tab == 4)
    {
        auto c = content;
        serverLbl.setBounds (c.removeFromTop (18));
        serverEdit.setBounds (c.removeFromTop (30));
        c.removeFromTop (6);
        auto row = c.removeFromTop (30);
        serverOk.setBounds (row.removeFromRight (80));
        row.removeFromRight (8);
        serverReset.setBounds (row.removeFromRight (120));
        c.removeFromTop (24);
        updatesLbl.setBounds (c.removeFromTop (18));
        c.removeFromTop (30);                       // ligne d'état (dessinée)
        auto u = c.removeFromTop (30);
        autoBtn.setBounds (u.removeFromLeft (180));
        u.removeFromLeft (8);
        pageBtn.setBounds (u.removeFromLeft (200));
    }
}

void SettingsPanel::paint (juce::Graphics& g)
{
    g.fillAll (panel);
    for (int i = 0; i < 5; ++i)
    {
        auto r = tabRects[(size_t) i];
        const bool on = i == tab;
        g.setColour (on ? text : panel2);
        g.fillRect (r.reduced (2, 0));
        g.setColour (on ? ink : text);
        g.setFont (caps (12.5f));
        g.drawFittedText (juce::String::fromUTF8 (tabNames[i]), r, juce::Justification::centred, 1, 0.7f);
    }

    juce::Graphics::ScopedSaveState ss (g);
    g.reduceClipRegion (content.withTrimmedTop (-4));
    if (tab == 0)
    {
        g.setColour (dim);
        g.setFont (caps (12.0f));
        g.drawText (u8x ("THÈMES"), content.getX(), content.getY() - scroll, content.getWidth(), 18, juce::Justification::centredLeft);
        const int cur = ui->themeIndex();
        auto& pre = themePresets();
        for (int i = 0; i < (int) pre.size(); ++i)
        {
            auto r = presetRect (i);
            g.setColour (juce::Colour (pre[(size_t) i].back));
            g.fillRect (r);
            g.setColour (juce::Colour (pre[(size_t) i].fg));
            g.drawRect (r, i == cur ? 3 : 1);
            g.setFont (caps (13.0f));
            g.drawText (pre[(size_t) i].name, r.reduced (10, 0), juce::Justification::centredLeft);
        }
        const int presetRows = ((int) pre.size() + 1) / 2;
        g.setColour (dim);
        g.setFont (caps (12.0f));
        g.drawText (u8x ("COULEURS UNE PAR UNE (clic sur le carré)"), content.getX(), content.getY() + 22 + presetRows * (presetH + 6) + 14 - scroll,
                    content.getWidth(), 18, juce::Justification::centredLeft);
        auto slots = colourSlots();
        for (int i = 0; i < (int) slots.size(); ++i)
        {
            auto sw = swatchRect (i);
            const bool custom = ui->getString (slots[(size_t) i].key).isNotEmpty();
            auto c = *slots[(size_t) i].target;
            if (c.getARGB() == 0) c = text;          // « mes notes » : couleur de chacun
            g.setColour (c);
            g.fillRect (sw);
            g.setColour (i == hoverSlot ? text : faint);
            g.drawRect (sw, 1);
            g.setColour (text);
            g.setFont (font (13.5f));
            auto name = juce::String::fromUTF8 (slots[(size_t) i].label);
            if (juce::String (slots[(size_t) i].key) == "c.note" && ! custom) name << u8x ("  (couleur de chaque participant)");
            g.drawText (name, sw.getRight() + 12, sw.getY(), content.getWidth() - 170, sw.getHeight(), juce::Justification::centredLeft);
            if (custom)
            {
                auto rr = resetRect (i);
                g.setColour (dim);
                g.drawRect (rr, 1);
                g.setFont (caps (11.5f));
                g.drawText (u8x ("PAR DÉFAUT"), rr, juce::Justification::centred);
            }
        }
    }
    else if (tab == 3)
    {
        auto& list = shortcutList();
        int y = content.getY() - scroll;
        for (auto& line : list)
        {
            const auto keys = line.upToFirstOccurrenceOf ("|", false, false), what = line.fromFirstOccurrenceOf ("|", false, false);
            g.setColour (text.withAlpha (0.08f));
            g.fillRect (content.getX(), y, content.getWidth(), 24);
            g.setColour (text);
            g.setFont (caps (12.5f));
            g.drawFittedText (keys, content.getX() + 8, y, content.getWidth() / 2 - 8, 24, juce::Justification::centredLeft, 1, 0.7f);
            g.setColour (dim);
            g.setFont (font (12.5f));
            g.drawFittedText (what, content.getX() + content.getWidth() / 2, y, content.getWidth() / 2, 24, juce::Justification::centredLeft, 1, 0.7f);
            y += 27;
        }
    }
    else if (tab == 4)
    {
        g.setColour (text);
        g.setFont (font (13.0f));
        g.drawFittedText (updateLine, updatesLbl.getX(), updatesLbl.getBottom() + 4, content.getWidth(), 22, juce::Justification::centredLeft, 1, 0.8f);
    }
}

void SettingsPanel::mouseMove (const juce::MouseEvent& e)
{
    int h = -1;
    if (tab == 0)
        for (int i = 0; i < (int) colourSlots().size(); ++i) if (swatchRect (i).contains (e.getPosition())) h = i;
    if (h != hoverSlot) { hoverSlot = h; repaint(); }
}

void SettingsPanel::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    if (tab != 0 && tab != 3) return;
    const int total = tab == 0 ? resetColours.getBottom() + scroll - content.getY() + 10 : (int) shortcutList().size() * 27;
    scroll = juce::jlimit (0, juce::jmax (0, total - content.getHeight()), scroll - (int) (w.deltaY * 200.0f));
    resized();
    repaint();
}

void SettingsPanel::mouseDown (const juce::MouseEvent& e)
{
    for (int i = 0; i < 5; ++i)
        if (tabRects[(size_t) i].contains (e.getPosition())) { setTab (i); return; }
    if (tab != 0 || ! content.contains (e.getPosition())) return;
    for (int i = 0; i < (int) themePresets().size(); ++i)
        if (presetRect (i).contains (e.getPosition()))
        {
            for (auto& sl : colourSlots()) ui->setQuiet (sl.key, juce::String());   // un thème remplace les couleurs perso
            ui->set ("theme", i);
            repaint();
            return;
        }
    auto slots = colourSlots();
    for (int i = 0; i < (int) slots.size(); ++i)
    {
        if (swatchRect (i).contains (e.getPosition())) { pickColour (i, localAreaToGlobal (swatchRect (i))); return; }
        if (ui->getString (slots[(size_t) i].key).isNotEmpty() && resetRect (i).contains (e.getPosition()))
        {
            ui->remove (slots[(size_t) i].key);
            repaint();
            return;
        }
    }
}

void SettingsPanel::pickColour (int slot, juce::Rectangle<int> screenArea)
{
    auto slots = colourSlots();
    const juce::String key (slots[(size_t) slot].key);
    auto c = *slots[(size_t) slot].target;
    if (c.getARGB() == 0) c = text;
    juce::Component::SafePointer<SettingsPanel> safe (this);
    auto pick = std::make_unique<ColourPick> (c, [safe, key] (juce::Colour col)
    {
        if (safe == nullptr) return;
        safe->ui->set (key, col.withAlpha (1.0f).toString());
        safe->repaint();
    });
    auto* top = getTopLevelComponent();
    juce::CallOutBox::launchAsynchronously (std::move (pick), top->getLocalArea (nullptr, screenArea), top);
}
