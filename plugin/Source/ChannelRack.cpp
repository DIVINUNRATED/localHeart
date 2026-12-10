#include "ChannelRack.h"
#include "DragTypes.h"
#include "BrowserIndex.h"
#include "Icons.h"
#include "MidiImport.h"
#include "BuiltinFx.h"
#include "ColourPalette.h"
#include "SampleStore.h"

using namespace theme;
using namespace icons;

ChannelRackView::ChannelRackView (LocalHeartProcessor& p) : proc (p)
{
    proc.getSession().addChangeListener (this);
    proc.addChangeListener (this);
}

ChannelRackView::~ChannelRackView()
{
    proc.getSession().removeChangeListener (this);
    proc.removeChangeListener (this);
}

void ChannelRackView::changeListenerCallback (juce::ChangeBroadcaster*)
{
    // Ne redessine que si quelque chose de visible a changé
    auto& s = proc.getSession();
    juce::String sig = proc.getTrackId() + s.getCurrentPattern() + juce::String (s.notesRevSum()) + juce::String (s.patternLength (s.getCurrentPattern()));
    for (auto& n : channels())
        if (auto* t = s.getTrack (n))
            sig << "|" << n << (s.isSolo (n) ? "S" : "") << (s.isMuted (n) ? "M" : "") << t->firstInstrumentName()
                << juce::String (t->chVol, 2) << juce::String (t->chPan, 2) << (juce::int64) t->colour << t->patch.length();
    for (auto& [id, u] : s.getUsers()) sig << "#" << id << u.track;
    if (sig == lastSig) return;
    lastSig = sig;
    repaint();
}

juce::StringArray ChannelRackView::channels() const
{
    juce::StringArray n;
    for (auto& [id, t] : proc.getSession().getTracks())
        if (t.hasContent() || id == proc.getTrackId()) n.add (id);
    n.sortNatural();
    return n;
}

int ChannelRackView::stepsPerRow() const
{
    const double L = proc.getSession().patternLength (proc.getSession().getCurrentPattern());
    return juce::jmax (16, (int) std::round (L * 4.0));
}

juce::Rectangle<int> ChannelRackView::stepBounds (int row, int step) const
{
    const int n = stepsPerRow();
    const int avail = juce::jmax (100, getWidth() - stepsX - 12);
    const int w = juce::jlimit (8, 24, avail / n);
    auto r = rowBounds (row);
    return { stepsX + step * w + (step / 4) * 0, r.getY() + 5, w - 2, rowH - 10 };
}

juce::Rectangle<int> ChannelRackView::addBounds() const
{
    const int y = headerH + channels().size() * rowH - scroll + 6;
    return { ledX + 18 + knobW * 2 + 8, y, nameW, 26 };
}

juce::Rectangle<int> ChannelRackView::insertBox (int row) const
{
    const auto r = rowBounds (row);
    return { ledX + 18 + knobW * 2 + 8 + nameW - insertW, r.getY() + 4, insertW, rowH - 8 };
}

void ChannelRackView::insertMenu (const juce::String& track)
{
    auto& s = proc.getSession();
    auto* t = s.getTrack (track);
    if (t == nullptr) return;
    juce::PopupMenu m;
    m.addSectionHeader (u8 ("Insert du mixer pour « ") + track + u8 (" »"));
    for (int i : s.insertOrder())
        m.addItem (1 + i, (i == 0 ? juce::String ("M") : juce::String (s.insertNumber (i))) + "  " + s.findInsert (i)->name, true, t->insert == i);
    m.addSeparator();
    m.addItem (1000, u8 ("Nouvel insert pour cette piste"));
    m.addItem (1001, u8 ("Voir dans le mixer (F9)"));
    juce::Component::SafePointer<ChannelRackView> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [safe, track] (int r)
    {
        if (safe == nullptr || r == 0) return;
        auto& p = safe->proc;
        if (r == 1000)
        {
            p.beginEdit();
            const int n = p.mixAddInsert();
            if (n > 0)
            {
                if (auto* in = p.getSession().findInsert (n))
                {
                    auto named = *in;
                    named.name = track.substring (0, 40);
                    if (auto* tr = p.getSession().getTrack (track); tr != nullptr && tr->colour != 0) named.colour = (juce::uint32) tr->colour;
                    p.mixSetInsert (n, named);
                }
                p.setInsertOf (track, n);
            }
            p.endEdit();
            if (safe->onOpenMixer && n > 0) safe->onOpenMixer (n);
        }
        else if (r == 1001)
        {
            if (safe->onOpenMixer)
                if (auto* tr = p.getSession().getTrack (track)) safe->onOpenMixer (tr->insert);
        }
        else p.setInsertOf (track, r - 1);
    });
}

juce::Colour ChannelRackView::channelColour (const lh::Track& t, int i) const
{
    return t.colour != 0 ? juce::Colour (t.colour) : padColour (i);
}

bool ChannelRackView::isStepPattern (const lh::Track& t) const
{
    const auto pat = proc.getSession().getCurrentPattern();
    for (auto& [id, n] : t.notes)
    {
        if (n.pat != pat) continue;
        const double st = n.start * 4.0;
        if (n.pitch != stepPitch || n.len > 0.25 + 1.0e-6 || std::abs (st - std::round (st)) > 1.0e-4) return false;
    }
    return true;
}

const lh::Note* ChannelRackView::stepNote (const lh::Track& t, int step) const
{
    const auto pat = proc.getSession().getCurrentPattern();
    for (auto& [id, n] : t.notes)
        if (n.pat == pat && n.pitch == stepPitch && std::abs (n.start - step * 0.25) < 1.0e-4) return &n;
    return nullptr;
}

void ChannelRackView::toggleStep (const juce::String& track, int step, bool on)
{
    auto& s = proc.getSession();
    auto* t = s.getTrack (track);
    if (t == nullptr) return;
    auto* existing = stepNote (*t, step);
    if ((existing != nullptr) == on) return;
    if (track != proc.getTrackId()) proc.openTrack (track);       // les pas s'écrivent dans la piste ouverte
    if (on)
    {
        lh::Note n;
        n.id = s.newId();
        n.pitch = stepPitch;
        n.start = step * 0.25;
        n.len = 0.25;
        n.vel = 100;
        n.by = s.getMyId();
        proc.setNote (n);
        proc.auditionNote (stepPitch, 100);
    }
    else
        proc.deleteNote (existing->id);
}

ChannelRackView::Zone ChannelRackView::zoneAt (juce::Point<int> p, int& row, int& step) const
{
    row = -1; step = -1;
    if (addBounds().contains (p)) return Zone::add;
    if (p.y < headerH) return Zone::none;
    const auto names = channels();
    const int r = (p.y - headerH + scroll) / rowH;
    if (r < 0 || r >= names.size()) return Zone::none;
    row = r;
    const int x = p.x;
    if (x < ledX + 16) return Zone::led;
    if (x < ledX + 18 + knobW) return Zone::pan;
    if (x < ledX + 18 + knobW * 2 + 4) return Zone::vol;
    if (insertBox (r).contains (p)) return Zone::insert;
    if (x < stepsX - 4) return Zone::name;
    auto* t = proc.getSession().getTrack (names[r]);
    if (t == nullptr) return Zone::none;
    if (! isStepPattern (*t)) return Zone::preview;
    for (int i = 0; i < stepsPerRow(); ++i)
        if (stepBounds (r, i).expanded (1, 0).contains (p)) { step = i; return Zone::steps; }
    return Zone::none;
}

void ChannelRackView::resized() {}

void ChannelRackView::paintKnob (juce::Graphics& g, juce::Rectangle<int> r, float norm, bool centred, juce::Colour c)
{
    auto rf = r.toFloat().withSizeKeepingCentre (20.0f, 20.0f);
    const float a0 = juce::MathConstants<float>::pi * 1.25f, a1 = juce::MathConstants<float>::pi * 2.75f;
    juce::Path track;
    track.addCentredArc (rf.getCentreX(), rf.getCentreY(), 8.0f, 8.0f, 0.0f, a0, a1, true);
    g.setColour (faint);
    g.strokePath (track, juce::PathStrokeType (2.0f));
    juce::Path val;
    const float mid = (a0 + a1) * 0.5f, a = a0 + norm * (a1 - a0);
    val.addCentredArc (rf.getCentreX(), rf.getCentreY(), 8.0f, 8.0f, 0.0f, centred ? juce::jmin (mid, a) : a0, centred ? juce::jmax (mid, a) : a, true);
    g.setColour (c);
    g.strokePath (val, juce::PathStrokeType (2.4f));
    g.drawLine (rf.getCentreX(), rf.getCentreY(), rf.getCentreX() + std::sin (a) * 7.0f, rf.getCentreY() - std::cos (a) * 7.0f, 1.6f);
}

void ChannelRackView::paint (juce::Graphics& g)
{
    auto& s = proc.getSession();
    g.fillAll (panel);
    // En-tête
    auto head = getLocalBounds().removeFromTop (headerH);
    g.setColour (panel2);
    g.fillRect (head);
    g.setColour (s.patternColour (s.getCurrentPattern()));
    g.fillRect (head.removeFromLeft (5));
    g.setColour (text);
    g.setFont (caps (13.0f));
    g.drawText (s.patternName (s.getCurrentPattern()).toUpperCase() + "   " + juce::String (stepsPerRow()) + " PAS", head.reduced (8, 0), juce::Justification::centredLeft);
    if (s.anySolo() || ! s.getMuted().empty())
    {
        g.setColour (warn);
        g.drawText ("SOLO / MUET ACTIFS", head.reduced (10, 0), juce::Justification::centredRight);
    }

    juce::Graphics::ScopedSaveState ss (g);
    g.reduceClipRegion (getLocalBounds().withTrimmedTop (headerH));
    const auto names = channels();
    for (int i = 0; i < names.size(); ++i)
    {
        auto r = rowBounds (i);
        if (r.getBottom() < headerH || r.getY() > getHeight()) continue;
        auto* t = s.getTrack (names[i]);
        if (t == nullptr) continue;
        const bool open = names[i] == proc.getTrackId();
        const auto col = channelColour (*t, i);
        if (open) { g.setColour (text.withAlpha (0.07f)); g.fillRect (r); }
        g.setColour (lineSoft);
        g.drawHorizontalLine (r.getBottom() - 1, 0.0f, (float) getWidth());

        // Voyant : allumé = joue
        const bool audible = s.isAudible (names[i]);
        led (g, { (float) ledX + 6.0f, (float) r.getCentreY() }, 5.0f, s.isSolo (names[i]) ? warn : text, audible);
        // Pan, volume
        paintKnob (g, { ledX + 18, r.getY(), knobW, rowH }, (t->chPan + 1.0f) * 0.5f, true, text);
        paintKnob (g, { ledX + 18 + knobW, r.getY(), knobW, rowH }, t->chVol / 1.5f, false, text);
        // Nom
        juce::Rectangle<int> nb (ledX + 18 + knobW * 2 + 8, r.getY() + 4, nameW - insertW - 3, rowH - 8);
        {
            // Insert du mixer qui reçoit la piste
            const auto ib = insertBox (i);
            const int ins = s.findInsert (t->insert) != nullptr ? t->insert : 0;
            g.setColour (rollBgAlt);
            g.fillRect (ib);
            g.setColour (ins == 0 ? faint : text);
            g.drawRect (ib, 1);
            g.setFont (caps (12.0f));
            g.drawText (ins == 0 ? juce::String ("M") : juce::String (s.insertNumber (ins)), ib, juce::Justification::centred);
        }
        g.setColour (open ? col : col.withAlpha (0.35f));
        g.fillRect (nb);
        const auto nameCol = open ? (col.getPerceivedBrightness() > 0.5f ? juce::Colours::black : juce::Colours::white) : text;
        g.setColour (nameCol);
        g.setFont (caps (13.5f));
        auto inst = t->firstInstrumentName();
        if (inst.isEmpty()) inst = t->patch.isNotEmpty() ? juce::String ("Synth") : juce::String ("Piano");
        g.drawFittedText (names[i], nb.reduced (6, 0).withTrimmedBottom (nb.getHeight() / 2 - 2), juce::Justification::bottomLeft, 1, 0.75f);
        g.setFont (font (10.5f));
        g.setColour (nameCol.withAlpha (0.75f));
        g.drawFittedText (inst, nb.reduced (6, 0).withTrimmedTop (nb.getHeight() / 2 + 1), juce::Justification::topLeft, 1, 0.8f);
        // Liée à un channel de FL (même nom) : ses notes y sont en pas, FL la joue pendant sa lecture
        if (proc.getFlBridge().isLinked (names[i]))
        {
            auto fb = juce::Rectangle<int> (nb.getRight() - 24, nb.getBottom() - 15, 20, 12);
            g.setColour (nameCol);
            g.drawRect (fb, 1);
            g.setFont (caps (9.5f));
            g.drawText ("FL", fb, juce::Justification::centred);
        }
        // Qui est dessus
        int ux = nb.getRight() - 8;
        for (auto& [uid, u] : s.getUsers())
            if (uid != s.getMyId() && u.track == names[i] && colourForUser) { led (g, { (float) ux, (float) nb.getY() + 6.0f }, 3.0f, colourForUser (uid), true); ux -= 9; }

        // Pas ou aperçu
        if (isStepPattern (*t))
        {
            const int n = stepsPerRow();
            for (int k = 0; k < n; ++k)
            {
                auto sb = stepBounds (i, k);
                if (sb.getRight() > getWidth() - 4) break;
                const bool on = stepNote (*t, k) != nullptr;
                const bool alt = (k / 4) % 2 == 1;
                g.setColour (on ? col : (alt ? rollBg.interpolatedWith (text, 0.10f) : rollBg.interpolatedWith (text, 0.04f)));
                g.fillRect (sb);
                g.setColour (on ? col.brighter (0.4f) : faint);
                g.drawRect (sb, 1);
            }
        }
        else
        {
            auto pr = juce::Rectangle<int> (stepsX, r.getY() + 4, getWidth() - stepsX - 12, rowH - 8);
            g.setColour (rollBgAlt);
            g.fillRect (pr);
            g.setColour (faint);
            g.drawRect (pr, 1);
            int lo = 127, hi = 0;
            const auto pat = s.getCurrentPattern();
            for (auto& [id, n] : t->notes) if (n.pat == pat) { lo = juce::jmin (lo, n.pitch); hi = juce::jmax (hi, n.pitch); }
            const double L = s.patternLength (pat);
            g.setColour (col);
            for (auto& [id, n] : t->notes)
            {
                if (n.pat != pat) continue;
                const float x = pr.getX() + (float) (n.start / L) * pr.getWidth();
                const float w = juce::jmax (2.0f, (float) (n.len / L) * pr.getWidth() - 1.0f);
                const float y = hi == lo ? (float) pr.getCentreY() : pr.getBottom() - 4.0f - (float) (n.pitch - lo) / (hi - lo) * (pr.getHeight() - 8);
                g.fillRect (x, y - 1.0f, w, 2.5f);
            }
        }
    }

    // Glisser depuis le Browser : la ligne visée (ou le bouton + pour une nouvelle piste)
    if (dropRow >= 0) { g.setColour (warn); g.drawRect (rowBounds (dropRow), 2); }
    else if (dropRow == -1) { g.setColour (warn); g.drawRect (addBounds().expanded (2), 2); }

    // Bouton + (ajouter un instrument)
    auto add = addBounds();
    const bool hot = add.contains (hover);
    g.setColour (hot ? text : dim);
    g.drawRect (add, 1);
    if (hot) { g.setColour (text.withAlpha (0.12f)); g.fillRect (add); }
    g.setColour (text);
    g.setFont (caps (14.0f));
    g.drawText ("+  INSTRUMENT", add, juce::Justification::centred);
}

void ChannelRackView::mouseMove (const juce::MouseEvent& e)
{
    const bool was = addBounds().contains (hover);
    hover = e.getPosition();
    if (was != addBounds().contains (hover)) repaint (addBounds());
}

void ChannelRackView::mouseExit (const juce::MouseEvent&)
{
    hover = { -1, -1 };
    repaint (addBounds());
}

void ChannelRackView::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    const int maxScroll = juce::jmax (0, headerH + channels().size() * rowH + 50 - getHeight());
    scroll = juce::jlimit (0, maxScroll, scroll - (int) (w.deltaY * 200.0f));
    repaint();
}

void ChannelRackView::mouseDown (const juce::MouseEvent& e)
{
    auto& s = proc.getSession();
    int row = -1, step = -1;
    dragZone = zoneAt (e.getPosition(), row, step);
    dragged = false;
    painted.clear();
    if (dragZone == Zone::add) { if (onAddChannel) onAddChannel (this); return; }
    if (row < 0) return;
    dragTrack = channels()[row];
    auto* t = s.getTrack (dragTrack);
    if (t == nullptr) return;

    if (dragZone == Zone::insert) { insertMenu (dragTrack); dragZone = Zone::none; return; }
    switch (dragZone)
    {
        case Zone::led:
            if (e.mods.isPopupMenu() || cmd (e.mods)) s.toggleSolo (dragTrack, true);
            else s.setMuted (dragTrack, ! s.isMuted (dragTrack));
            break;
        case Zone::pan: dragStartValue = t->chPan; break;
        case Zone::vol: dragStartValue = t->chVol; break;
        case Zone::name:
            if (e.mods.isPopupMenu()) { channelMenu (dragTrack); dragZone = Zone::none; }
            else if (dragTrack != proc.getTrackId()) proc.openTrack (dragTrack);
            break;
        case Zone::steps:
            proc.beginEdit();
            paintOn = ! e.mods.isPopupMenu() && stepNote (*t, step) == nullptr;
            toggleStep (dragTrack, step, paintOn);
            painted.insert (step);
            break;
        case Zone::preview:
            if (dragTrack != proc.getTrackId()) proc.openTrack (dragTrack);
            if (onOpenPianoRoll) onOpenPianoRoll (dragTrack);
            break;
        default: break;
    }
    repaint();
}

void ChannelRackView::mouseDrag (const juce::MouseEvent& e)
{
    auto* t = proc.getSession().getTrack (dragTrack);
    if (t == nullptr) return;
    const float dy = (float) -e.getDistanceFromDragStartY() / 120.0f;
    if (dragZone == Zone::pan)
        proc.setChannelOf (dragTrack, t->chVol, juce::jlimit (-1.0f, 1.0f, dragStartValue + dy * 2.0f), t->chPitch);
    else if (dragZone == Zone::vol)
        proc.setChannelOf (dragTrack, juce::jlimit (0.0f, 1.5f, dragStartValue + dy * 1.5f), t->chPan, t->chPitch);
    else if (dragZone == Zone::steps)
    {
        int row = -1, step = -1;
        if (zoneAt (e.getPosition(), row, step) == Zone::steps && channels()[row] == dragTrack && painted.insert (step).second)
            toggleStep (dragTrack, step, paintOn);
    }
    else if (dragZone == Zone::name && ! dragged && e.getDistanceFromDragStart() > 10)
    {
        dragged = true;
        exportDrag (dragTrack);
    }
    repaint();
}

void ChannelRackView::mouseUp (const juce::MouseEvent&)
{
    if (dragZone == Zone::steps) proc.endEdit();
    dragZone = Zone::none;
}

void ChannelRackView::mouseDoubleClick (const juce::MouseEvent& e)
{
    int row = -1, step = -1;
    const auto z = zoneAt (e.getPosition(), row, step);
    if (row < 0) return;
    const auto name = channels()[row];
    auto* t = proc.getSession().getTrack (name);
    if (t == nullptr) return;
    if (z == Zone::pan) proc.setChannelOf (name, t->chVol, 0.0f, t->chPitch);
    else if (z == Zone::vol) proc.setChannelOf (name, 1.0f, t->chPan, t->chPitch);
    else if (z == Zone::name && onOpenInstrument) onOpenInstrument (name);
}

void ChannelRackView::exportDrag (const juce::String& track)
{
    auto& s = proc.getSession();
    auto* t = s.getTrack (track);
    if (t == nullptr) return;
    // Piste sampler : son fichier, au nom de la piste. FL en fait un channel du même nom, que le lien relie tout seul.
    for (auto& sl : t->slots)
        if (sl.used)
            if (const auto sid = lh::builtin::sampleOfState (sl.state); sid.isNotEmpty() && s.getSamples().hasFile (sid))
            {
                const auto src = s.getSamples().fileFor (sid);
                auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("localHeart")
                                .getChildFile (juce::File::createLegalFileName (track) + src.getFileExtension());
                file.getParentDirectory().createDirectory();
                if (src.copyFileTo (file))
                {
                    juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this);
                    return;
                }
            }
    // Sinon : les notes du pattern en cours, en fichier MIDI
    auto arranged = s.arrange (*t, false, s.getCurrentPattern());
    if (arranged.notes.empty()) return;
    auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("localHeart")
                    .getChildFile (juce::File::createLegalFileName (track + " - " + s.patternName (s.getCurrentPattern())) + ".mid");
    if (lh::exportMidiFile (file, { arranged }))
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this);
}

void ChannelRackView::channelMenu (const juce::String& track)
{
    auto& s = proc.getSession();
    juce::PopupMenu m;
    m.addSectionHeader (track);
    m.addItem (1, "Piano roll");
    m.addItem (2, "Instrument et effets");
    m.addItem (3, "Renommer");
    m.addItem (98, juce::String::fromUTF8 ("Couleur…"));
    m.addSeparator();
    m.addItem (4, "Solo", true, s.isSolo (track));
    m.addItem (5, "Muet", true, s.isMuted (track));
    m.addItem (6, "Tout jouer", s.anySolo() || ! s.getMuted().empty());
    m.addSeparator();
    m.addItem (7, u8 ("Supprimer l'instrument (pour toute la room)…"));
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(),
                     [this, track, safe = juce::Component::SafePointer<ChannelRackView> (this)] (int r)
    {
        if (safe == nullptr) return;
        auto& se = proc.getSession();
        auto* t = se.getTrack (track);
        if (r == 1 && onOpenPianoRoll) { proc.openTrack (track); onOpenPianoRoll (track); }
        if (r == 2 && onOpenInstrument) onOpenInstrument (track);
        if (r == 3)
        {
            auto* aw = new juce::AlertWindow ("Renommer", {}, juce::MessageBoxIconType::NoIcon, this);
            aw->addTextEditor ("name", track);
            aw->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
            aw->addButton ("Annuler", 0, juce::KeyPress (juce::KeyPress::escapeKey));
            aw->setLookAndFeel (&getLookAndFeel());
            aw->enterModalState (true, juce::ModalCallbackFunction::create ([this, aw, track, safe] (int ok)
            {
                if (safe == nullptr || ok != 1) return;
                proc.openTrack (track);
                proc.setTrackId (aw->getTextEditorContents ("name"));
            }), true);
        }
        if (r == 98 && t != nullptr)
        {
            const auto at = juce::Rectangle<int> (10, 10).withCentre (juce::Desktop::getMousePosition());
            ColourPalette::show (channelColour (*t, channels().indexOf (track)), [this, track, safe] (juce::Colour c)
            {
                if (safe == nullptr) return;
                if (auto* tt = proc.getSession().getTrack (track))
                    proc.setChannelOf (track, tt->chVol, tt->chPan, tt->chPitch, c.isTransparent() ? 0 : (juce::int64) c.getARGB());
            }, *this, true, at, true);
        }
        if (r == 4) se.toggleSolo (track, true);
        if (r == 5) se.setMuted (track, ! se.isMuted (track));
        if (r == 6) se.playAll();
        if (r == 7)
            juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::WarningIcon, "Supprimer " + track + " ?",
                                                u8 ("Ses notes et ses plugins disparaissent pour toute la room. C'est définitif."), "Supprimer", "Annuler", nullptr,
                                                juce::ModalCallbackFunction::create ([safe, this, track] (int ok)
                                                {
                                                    if (ok == 1 && safe != nullptr) proc.getSession().deleteTrack (track);
                                                }));
        repaint();
    });
}

//==============================================================================
namespace
{
    bool isSound (const juce::File& f)
    {
        const int k = lh::BrowserIndex::kindOf (f);
        return k == lh::BrowserIndex::samples || k == lh::BrowserIndex::audio;
    }
}

bool ChannelRackView::isInterestedInDragSource (const SourceDetails& d)
{
    if (isSound (lh::dnd::fileOf (d.description))) return true;
    juce::PluginDescription desc;
    return lh::dnd::pluginOf (d.description, proc.getLibrary(), desc) && desc.isInstrument;
}

void ChannelRackView::itemDragMove (const SourceDetails& d)
{
    int row = -1, step = -1;
    zoneAt (d.localPosition, row, step);
    if (row != dropRow) { dropRow = row; repaint(); }
}

void ChannelRackView::itemDragExit (const SourceDetails&)   { dropRow = -2; repaint(); }

void ChannelRackView::itemDropped (const SourceDetails& d)
{
    dropRow = -2;
    juce::PluginDescription desc;
    if (const auto f = lh::dnd::fileOf (d.description); isSound (f)) dropAt (f, nullptr, d.localPosition);
    else if (lh::dnd::pluginOf (d.description, proc.getLibrary(), desc)) dropAt ({}, &desc, d.localPosition);
    repaint();
}

bool ChannelRackView::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files) if (isSound (juce::File (f))) return true;
    return false;
}

void ChannelRackView::fileDragMove (const juce::StringArray&, int x, int y)
{
    int row = -1, step = -1;
    zoneAt ({ x, y }, row, step);
    if (row != dropRow) { dropRow = row; repaint(); }
}

void ChannelRackView::fileDragExit (const juce::StringArray&) { dropRow = -2; repaint(); }

void ChannelRackView::filesDropped (const juce::StringArray& files, int x, int y)
{
    dropRow = -2;
    proc.beginEdit();
    int n = 0;
    for (auto& f : files)
        if (isSound (juce::File (f)))
            dropAt (juce::File (f), nullptr, n++ == 0 ? juce::Point<int> (x, y) : juce::Point<int> (-1, -1));   // les suivants : nouvelles pistes
    proc.endEdit();
    repaint();
}

juce::String ChannelRackView::dropAt (const juce::File& file, const juce::PluginDescription* plugin, juce::Point<int> p)
{
    int row = -1, step = -1;
    zoneAt (p, row, step);
    juce::String err, track;
    if (plugin != nullptr) track = proc.addInstrumentTrack (*plugin);
    else
    {
        const auto names = channels();
        if (row >= 0 && row < names.size() && proc.setTrackSample (names[row], file, err)) track = names[row];
        else if (err.isEmpty()) track = proc.addSampleTrack (file, err);
    }
    if (err.isNotEmpty()) juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "localHeart", err);
    repaint();
    return track;
}
