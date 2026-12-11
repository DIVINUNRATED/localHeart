#include "InstrumentPanel.h"
#include "Icons.h"

using namespace theme;
using namespace icons;

InstrumentPanel::InstrumentPanel (LocalHeartProcessor& p) : proc (p)
{
    titleLbl.setFont (caps (15.0f));
    titleLbl.setColour (juce::Label::textColourId, text);
    titleLbl.setMinimumHorizontalScale (0.6f);
    addAndMakeVisible (titleLbl);

    for (int i = 0; i < lh::kNumSlots; ++i)
    {
        auto& r = rows[(size_t) i];
        r.label.setFont (caps (10.5f));
        r.label.setColour (juce::Label::textColourId, dim);
        r.hint.setFont (font (10.0f));
        r.hint.setJustificationType (juce::Justification::centredRight);
        r.removeBtn.setButtonText (u8 ("×"));
        r.pluginBtn.onClick = [this, i] { showRackMenu (proc.getTrack().slots[(size_t) i].isInstrument(), i, &rows[(size_t) i].pluginBtn); };
        r.pluginBtn.setTooltip ("Remplacer ce plugin");
        r.editBtn.onClick = [this, i] { proc.openPluginWindow (i); };
        r.removeBtn.onClick = [this, i] { proc.removePlugin (i); };
        r.editBtn.setTooltip ("Ouvrir l'interface du plugin");
        r.removeBtn.setTooltip ("Retirer du rack");
        for (auto* c : std::initializer_list<juce::Component*> { &r.label, &r.hint, &r.pluginBtn, &r.editBtn, &r.removeBtn })
            rackContent.addChildComponent (c);
    }
    for (auto* l : { &instTitle, &fxTitle })
    {
        l->setFont (caps (11.5f));
        l->setColour (juce::Label::textColourId, text);
        rackContent.addAndMakeVisible (l);
    }
    instTitle.setText (u8 ("INSTRUMENTS (en parallèle)"), juce::dontSendNotification);
    fxTitle.setText (u8 ("EFFETS (en série)"), juce::dontSendNotification);
    addInstBtn.setButtonText ("+ Instrument");
    addFxBtn.setButtonText ("+ Effet");
    addInstBtn.setTooltip (u8 ("Ajouter un instrument (ils jouent tous les mêmes notes)"));
    addFxBtn.setTooltip (u8 ("Ajouter un effet à la fin de la chaîne"));
    addInstBtn.onClick = [this] { showRackMenu (true, -1, &addInstBtn); };
    addFxBtn.onClick = [this] { showRackMenu (false, -1, &addFxBtn); };
    rackContent.addAndMakeVisible (addInstBtn);
    rackContent.addAndMakeVisible (addFxBtn);

    builtinBtn.onClick = [this] { showRackMenu (true, -2, &builtinBtn); };
    builtinBtn.setTooltip (u8 ("Changer de son intégré (piano, presets du synthé)"));
    builtinOpen.onClick = [this] { if (onOpenSoundDesign) onOpenSoundDesign(); };
    builtinOpen.setTooltip (u8 ("Ouvrir le Sound Design du synthé"));
    builtinRemove.setButtonText (u8 ("×"));
    builtinRemove.setTooltip (u8 ("Couper le synthé"));
    builtinRemove.onClick = [this] { proc.useBuiltinPiano(); };
    builtinHint.setFont (font (10.0f));
    builtinHint.setJustificationType (juce::Justification::centredRight);
    for (auto* c : std::initializer_list<juce::Component*> { &builtinBtn, &builtinOpen, &builtinRemove, &builtinHint })
        rackContent.addChildComponent (c);

    macros[0] = std::make_unique<MacroKnob> (proc, "CUTOFF", lh::mod::Type::vcf, 0);
    macros[1] = std::make_unique<MacroKnob> (proc, u8 ("RÉSO"), lh::mod::Type::vcf, 1);
    macros[2] = std::make_unique<MacroKnob> (proc, "ATTAQUE", lh::mod::Type::env, 0);
    macros[3] = std::make_unique<MacroKnob> (proc, "RELEASE", lh::mod::Type::env, 3);
    for (auto& m : macros) rackContent.addChildComponent (*m);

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
    addAndMakeVisible (scanLbl);

    wingsBtn.setTint (text, panel);
    wingsBtn.setTooltip (u8 ("Sound Design : construire son propre son (synthé modulaire)"));
    wingsBtn.onClick = [this] { if (onOpenSoundDesign) onOpenSoundDesign(); };
    addAndMakeVisible (wingsBtn);
    refresh();
}

void InstrumentPanel::restyle()
{
    titleLbl.setColour (juce::Label::textColourId, text);
    instTitle.setColour (juce::Label::textColourId, text);
    fxTitle.setColour (juce::Label::textColourId, text);
    scanLbl.setColour (juce::Label::textColourId, dim);
    for (auto& r : rows) r.label.setColour (juce::Label::textColourId, dim);
    wingsBtn.setTint (text, panel);
    refresh();
    repaint();
}

void InstrumentPanel::paint (juce::Graphics& g)
{
    g.fillAll (panel);
    auto& lib = proc.getLibrary();
    if (lib.isScanning() && ! scanBarArea.isEmpty())
    {
        g.setColour (recessCol);
        g.fillRect (scanBarArea);
        g.setColour (text);
        g.fillRect (scanBarArea.reduced (1).withWidth ((int) ((scanBarArea.getWidth() - 2) * lib.getProgress())));
    }
}

void InstrumentPanel::resized()
{
    auto r = getLocalBounds().reduced (10, 8);
    auto top = r.removeFromTop (34);
    wingsBtn.setBounds (top.removeFromRight (86).expanded (0, 4));
    titleLbl.setBounds (top);
    r.removeFromTop (6);
    auto bottom = r.removeFromBottom (60);
    scanBtn.setBounds (bottom.removeFromTop (28));
    bottom.removeFromTop (4);
    scanBarArea = bottom.removeFromTop (5);
    bottom.removeFromTop (2);
    scanLbl.setBounds (bottom);
    r.removeFromBottom (6);
    rackView.setBounds (r);
    layoutRack();
}

void InstrumentPanel::refresh()
{
    auto& s = proc.getSession();
    auto& t = proc.getTrack();
    titleLbl.setText (proc.getTrackId().toUpperCase(), juce::dontSendNotification);
    synthOn = proc.isSynthActive();
    lh::mod::Patch synthPatch;
    if (synthOn) { synthPatch = proc.getPatch(); for (auto& m : macros) m->setPatch (synthPatch); }

    int instNo = 0, fxNo = 0;
    for (int i = 0; i < lh::kNumSlots; ++i)
    {
        auto& slot = t.slots[(size_t) i];
        if (! slot.used) continue;
        auto& row = rows[(size_t) i];
        const auto st = proc.getSlotStatus (i);
        row.label.setText (slot.isInstrument() ? "INSTRUMENT " + juce::String (++instNo) : "EFFET " + juce::String (++fxNo), juce::dontSendNotification);
        juce::String hint;
        if (st == LocalHeartProcessor::SlotStatus::missing) hint = u8 ("pas chez toi : son rendu par un autre");
        else if (slot.by.isNotEmpty() && slot.by != s.getMyId() && s.nameFor (slot.by).isNotEmpty()) hint = "par " + s.nameFor (slot.by);
        row.pluginBtn.setButtonText (slot.pluginName());
        row.pluginBtn.setColour (juce::TextButton::textColourOffId, st == LocalHeartProcessor::SlotStatus::missing ? warn : text);
        row.hint.setText (hint, juce::dontSendNotification);
        row.hint.setColour (juce::Label::textColourId, st == LocalHeartProcessor::SlotStatus::missing ? warn : text);
        row.editBtn.setEnabled (st == LocalHeartProcessor::SlotStatus::local);
    }
    builtinBtn.setButtonText (synthOn ? "localHeart Synth" + (synthPatch.presetName.isNotEmpty() ? juce::String (" - ") + synthPatch.presetName : juce::String())
                                      : u8 ("Piano intégré"));
    builtinHint.setText (synthOn ? (t.hasInstrument() ? u8 ("en couche") : u8 ("synthé intégré")) : u8 ("par défaut"), juce::dontSendNotification);
    builtinHint.setColour (juce::Label::textColourId, text);

    juce::String sig (synthOn ? "S" : "-");
    for (int i = 0; i < lh::kNumSlots; ++i)
        if (t.slots[(size_t) i].used) sig << i << (t.slots[(size_t) i].isInstrument() ? "i" : "f");
    if (sig != rackLayoutSig) { rackLayoutSig = sig; layoutRack(); }
    rackContent.repaint();

    auto& lib = proc.getLibrary();
    scanBtn.setEnabled (! lib.isScanning());
    scanBtn.setButtonText (lib.isScanning() ? u8 ("Scan en cours…") : juce::String ("Scanner les nouveaux plugins"));
    scanLbl.setText (lib.isScanning() ? lib.getScanText() + "   " + juce::String ((int) (lib.getProgress() * 100)) + " %"
                                      : lib.getScanText().isNotEmpty() ? lib.getScanText() : juce::String (lib.getNumKnown()) + " plugins",
                     juce::dontSendNotification);
    if (lib.isScanning()) repaint (scanBarArea);
}

void InstrumentPanel::showRackMenu (bool instrument, int replaceSlot, juce::Component* target)
{
    auto types = proc.getLibrary().getTypes();
    juce::PopupMenu menu;
    std::map<juce::String, juce::PopupMenu> byMaker;
    juce::Array<juce::PluginDescription> flat;
    for (auto& d : types)
    {
        if (instrument != d.isInstrument) continue;
        flat.add (d);
        byMaker[d.manufacturerName.isNotEmpty() ? d.manufacturerName : juce::String ("Autres")].addItem (flat.size(), d.name + "   " + d.pluginFormatName);
    }
    if (instrument)
    {
        menu.addSectionHeader ("localHeart");
        menu.addItem (9001, u8 ("Piano intégré (couper le synthé)"));
        juce::PopupMenu synthMenu;
        auto names = lh::mod::Patch::presetNames();
        for (int i = 0; i < names.size(); ++i) synthMenu.addItem (9101 + i, names[i]);
        menu.addSubMenu (u8 ("Synthé localHeart"), synthMenu);
        menu.addSeparator();
        menu.addSectionHeader (replaceSlot >= 0 ? "Remplacer par" : "Ajouter un instrument");
    }
    else
        menu.addSectionHeader (replaceSlot >= 0 ? "Remplacer par" : u8 ("Ajouter un effet (à la fin)"));
    if (flat.isEmpty())
        menu.addItem (-1, u8 ("Aucun plugin : clique sur « Scanner les nouveaux plugins »"), false);
    else
        for (auto& [maker, sub] : byMaker) menu.addSubMenu (maker, sub);

    proc.getSession().setPresence (u8 ("Choisit un plugin · ") + proc.getTrackId(), proc.getTrackId(), false, 0, 0);
    juce::Component::SafePointer<InstrumentPanel> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target), [safe, replaceSlot, flat] (int result)
    {
        if (safe == nullptr) return;
        auto& pr = safe->proc;
        if (result == 9001) pr.useBuiltinPiano();
        else if (result >= 9101 && result < 9200) pr.useSynthPreset (result - 9101);
        else if (result > 0 && result <= flat.size())
        {
            if (replaceSlot >= 0) pr.loadPlugin (replaceSlot, flat[result - 1]);
            else pr.addPlugin (flat[result - 1]);
        }
    });
}

void InstrumentPanel::layoutRack()
{
    auto& t = proc.getTrack();
    const int W = juce::jmax (100, rackView.getWidth() - rackView.getScrollBarThickness() - 2);
    int y = 0;
    auto rowAt = [&] (juce::Component& label, juce::Component& hint, juce::Component& main, juce::Component* open, juce::Component* remove)
    {
        label.setBounds (0, y, W / 2, 15);
        hint.setBounds (W / 2, y, W - W / 2, 15);
        y += 17;
        juce::Rectangle<int> ln (0, y, W, 30);
        if (remove != nullptr) { remove->setBounds (ln.removeFromRight (30)); ln.removeFromRight (4); }
        if (open != nullptr)   { open->setBounds (ln.removeFromRight (62)); ln.removeFromRight (4); }
        ln.removeFromLeft (18);
        main.setBounds (ln);
        y += 36;
    };
    instTitle.setBounds (0, y, W - 112, 24);
    addInstBtn.setBounds (W - 110, y, 110, 24);
    y += 30;
    const bool showBuiltin = synthOn || ! t.hasInstrument();
    builtinBtn.setVisible (showBuiltin);
    builtinHint.setVisible (showBuiltin);
    builtinOpen.setVisible (showBuiltin && synthOn);
    builtinRemove.setVisible (showBuiltin && synthOn);
    for (auto& m : macros) m->setVisible (synthOn);
    if (showBuiltin)
    {
        builtinHint.setBounds (W / 2, y, W - W / 2, 15);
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
    for (int pass = 0; pass < 2; ++pass)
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
        if (pass == 1 && ! any) { noFxArea = { 0, y, W, 24 }; y += 28; }
    }
    rackContent.setSize (W, y + 4);
}

void InstrumentPanel::paintRackContent (juce::Graphics& g)
{
    auto& t = proc.getTrack();
    auto ledFor = [&] (juce::Component& btn, juce::Colour c, bool on)
    {
        if (btn.isVisible()) led (g, { (float) btn.getX() - 10.0f, (float) btn.getBounds().getCentreY() }, 4.0f, c, on);
    };
    ledFor (builtinBtn, ledGreen, true);
    for (int i = 0; i < lh::kNumSlots; ++i)
        if (t.slots[(size_t) i].used)
            ledFor (rows[(size_t) i].pluginBtn, proc.getSlotStatus (i) == LocalHeartProcessor::SlotStatus::missing ? juce::Colour (ledOrange) : ledGreen, true);
    if (! noFxArea.isEmpty())
    {
        g.setColour (text.withAlpha (0.6f));
        g.setFont (font (11.5f));
        g.drawText (u8 ("Aucun effet — « + Effet » pour en ajouter"), noFxArea, juce::Justification::centredLeft);
    }
}
