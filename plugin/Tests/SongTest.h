#pragma once
// Test des patterns, de la playlist, du transport, de l'annulation, des outils, du projet .lh4
// et de l'interface (souris simulée) :   lhtest --song-test
#include <iostream>
#include "../Source/PluginEditor.h"
#include "../Source/NoteTools.h"
#include "ControlTest.h"

namespace songtest
{
inline int failures = 0;
inline void check (bool ok, const juce::String& what)
{
    std::cout << (ok ? "OK    " : "ECHEC ") << what << std::endl;
    if (! ok) ++failures;
}

struct Head : juce::AudioPlayHead
{
    std::atomic<bool> playing { false };
    std::atomic<double> ppq { 0.0 };
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p;
        p.setIsPlaying (playing.load());
        p.setBpm (120.0);
        p.setPpqPosition (ppq.load());
        p.setTimeSignature (TimeSignature { 4, 4 });
        return p;
    }
};

/** Joue `seconds` secondes (sans attendre) ; rend le niveau max par demi-seconde */
inline std::vector<double> render (LocalHeartProcessor& proc, Head& head, double seconds, const std::function<void()>& pump)
{
    juce::AudioBuffer<float> buf (2, 512);
    juce::MidiBuffer midi;
    std::vector<double> half;
    const int n = (int) (seconds * 48000.0 / 512.0);
    for (int i = 0; i < n; ++i)
    {
        buf.clear();
        midi.clear();
        proc.processBlock (buf, midi);
        if (head.playing) head.ppq = head.ppq.load() + 512.0 / 48000.0 * 2.0;
        const double rms = 0.5 * (buf.getRMSLevel (0, 0, 512) + buf.getRMSLevel (1, 0, 512));
        const size_t slot = (size_t) (i * 512 / 24000);
        if (half.size() <= slot) half.resize (slot + 1, 0.0);
        half[slot] = juce::jmax (half[slot], rms);
        if (i % 8 == 0) pump();
    }
    return half;
}

inline lh::Note note (lh::Session& s, int pitch, double start, double len)
{
    lh::Note n;
    n.id = s.newId();
    n.pitch = pitch;
    n.start = start;
    n.len = len;
    n.vel = 100;
    n.by = s.getMyId();
    return n;
}

inline int run (LocalHeartProcessor& proc, const std::function<void()>& pump)
{
    auto& s = proc.getSession();
    auto settle = [&] { for (int i = 0; i < 12; ++i) pump(); };
    juce::SharedResourcePointer<UiSettings> uiKeep;
    const auto layout0 = uiKeep->getString ("layout"), w0 = uiKeep->getString ("editorW"), h0 = uiKeep->getString ("editorH");
    uiKeep->setQuiet ("layout", juce::String());       // disposition par défaut pendant le test
    Head head;
    proc.setPlayHead (&head);
    proc.setPlayConfigDetails (0, 2, 48000.0, 512);
    proc.prepareToPlay (48000.0, 512);
    settle();
    for (auto& [id, n] : std::map<juce::String, lh::Note> (proc.getTrack().notes)) proc.deleteNote (id);

    // --- Patterns ---------------------------------------------------------------
    check (s.findPattern (lh::defaultPattern) != nullptr && s.getCurrentPattern() == lh::defaultPattern, "pattern 1 present et choisi au depart");
    const auto p1 = s.getCurrentPattern();
    const auto p2 = s.addPattern();
    check (p2.isNotEmpty() && s.patternName (p2) == "Pattern 2", "nouveau pattern : " + s.patternName (p2));
    s.setCurrentPattern (p2);
    proc.setNote (note (s, 64, 9.0, 1.0));
    bool inP2 = false;
    for (auto& [id, n] : proc.getTrack().notes) inP2 = inP2 || n.pat == p2;
    check (inP2 && proc.patternNotes().size() == 1, "la note va dans le pattern en cours");
    check (std::abs (s.patternLength (p2) - 12.0) < 1.0e-6, "longueur automatique du pattern (fin de mesure) : " + juce::String (s.patternLength (p2)));
    proc.setNote (note (s, 65, 70.0, 1.0));
    check (s.patternLength (p2) >= 72.0 - 1.0e-6, "pas de limite de longueur : note a la mesure 18 -> " + juce::String (s.patternLength (p2)) + " temps");
    s.setCurrentPattern (p1);
    proc.setNote (note (s, 60, 0.0, 1.0));
    check (proc.patternNotes().size() == 1, "le piano roll ne montre que le pattern en cours");

    // --- Playlist ---------------------------------------------------------------
    for (auto& [id, c] : std::map<juce::String, lh::Clip> (s.getClips())) s.deleteClip (id);
    lh::Clip c1; c1.id = s.newId(); c1.pat = p1; c1.lane = 0; c1.start = 0.0; c1.len = 4.0;
    lh::Clip c2; c2.id = s.newId(); c2.pat = p2; c2.lane = 1; c2.start = 8.0; c2.len = 12.0;
    proc.setClip (c1);
    proc.setClip (c2);
    check (s.getClips().size() == 2 && s.songLength() >= 20.0 - 1.0e-6, "2 clips, longueur du morceau " + juce::String (s.songLength()));
    {
        auto a = s.arrange (proc.getTrack(), true, {});
        std::vector<double> starts;
        for (auto& [id, n] : a.notes) starts.push_back (n.start);
        std::sort (starts.begin(), starts.end());
        check (starts.size() == 2 && std::abs (starts[0]) < 1e-6 && std::abs (starts[1] - 17.0) < 1e-6,
               "mode song : notes posees selon les clips (0 et 17), la note hors du clip est coupee");
    }

    // --- Annuler / rétablir -------------------------------------------------------
    {
        const auto count = proc.getTrack().notes.size();
        proc.beginEdit();
        for (int i = 0; i < 3; ++i) proc.setNote (note (s, 70 + i, 1.0 + i, 0.5));
        proc.endEdit();
        check (proc.getTrack().notes.size() == count + 3, "3 notes ajoutees en un geste");
        proc.undo();
        check (proc.getTrack().notes.size() == count, "Ctrl+Z annule le geste entier");
        proc.redo();
        check (proc.getTrack().notes.size() == count + 3, "Ctrl+Y le refait");
        proc.undo();
        lh::Clip c3 = c1; c3.id = s.newId(); c3.start = 32.0;
        proc.setClip (c3);
        pump();
        proc.undo();
        check (s.getClips().count (c3.id) == 0, "annuler la pose d'un clip");
    }

    // --- Outils -----------------------------------------------------------------
    {
        std::vector<lh::Note> chord { note (s, 60, 0, 1), note (s, 64, 0, 1), note (s, 67, 0, 1) };
        juce::Random rnd (1);
        auto arp = lh::tools::arpeggiate (chord, 0, 0.25, 1.0, 1, rnd, [&s] { return s.newId(); });
        check (arp.write.size() == 4 && arp.remove.size() == 3 && arp.write[0].pitch == 60 && arp.write[1].pitch == 64 && arp.write[2].pitch == 67,
               "arpegiateur : accord -> 4 notes montantes");
        auto st = lh::tools::strum (chord, 0.3, 0.0, 0);
        std::vector<double> starts;
        for (auto& n : st.write) starts.push_back (n.start);
        std::sort (starts.begin(), starts.end());
        check (std::abs (starts[1] - 0.15) < 1e-6 && std::abs (starts[2] - 0.3) < 1e-6, "strum : notes decalees 0 / 0.15 / 0.3");
        auto q = lh::tools::quantize ({ note (s, 60, 0.1, 1) }, 0.25, 1.0, false);
        check (std::abs (q.write[0].start) < 1e-6, "quantize : 0.1 -> 0");
        auto lv = lh::tools::scaleLevels ({ note (s, 60, 0, 1) }, 0, 0.5, 0.0);
        check (lv.write[0].vel == 50, "niveaux : velocite x 0.5 -> " + juce::String (lv.write[0].vel));
        check (lh::tools::snapToScale (61, 0, 1) == 60 || lh::tools::snapToScale (61, 0, 1) == 62, "gamme : C# ramene dans do majeur");
    }

    // --- Transport (FL à l'arrêt : localHeart joue lui-même) ------------------------
    {
        s.setSongMode (false);
        s.setCurrentPattern (p1);
        head.playing = false;
        proc.locate (2.0);
        render (proc, head, 0.05, pump);
        check (std::abs (proc.getDisplayBeat() - 2.0) < 1e-3, "clic dans la regle : tete de lecture a 2");
        proc.play();
        render (proc, head, 0.5, pump);
        check (proc.isPlaying() && std::abs (proc.getDisplayBeat() - 3.0) < 0.3, "lecture interne : 0.5 s plus tard -> " + juce::String (proc.getDisplayBeat(), 2));
        proc.stop();
        render (proc, head, 0.05, pump);
        check (! proc.isPlaying() && std::abs (proc.getDisplayBeat() - 2.0) < 1e-3, "stop : retour au repere");
    }

    // --- Son en mode song (piano intégré) -------------------------------------------
    {
        s.setSongMode (true);
        proc.locate (0.0);
        render (proc, head, 0.05, pump);
        proc.play();
        auto half = render (proc, head, 10.0, pump);
        proc.stop();
        render (proc, head, 0.05, pump);
        const double start = half.size() > 1 ? juce::jmax (half[0], half[1]) : 0.0;
        double gap = 0.0, at17 = 0.0;
        for (size_t i = 6; i < 14 && i < half.size(); ++i) gap = juce::jmax (gap, half[i]);      // 3 s .. 7 s : aucun clip
        for (size_t i = 16; i < 19 && i < half.size(); ++i) at17 = juce::jmax (at17, half[i]);   // temps 17 = 8.5 s
        check (start > 1.0e-3, "mode song : son au debut (clip du pattern 1) " + juce::String (start, 4));
        check (gap < start * 0.05, "mode song : silence la ou il n'y a pas de clip " + juce::String (gap, 5));
        check (at17 > 1.0e-3, "mode song : son a 8.5 s (note du pattern 2 dans son clip) " + juce::String (at17, 4));
        s.setSongMode (false);
    }

    // --- Projet .lh4 -------------------------------------------------------------
    {
        const auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("lh-test.lh4");
        const auto notesBefore = proc.getTrack().notes.size();
        const auto patsBefore = s.getPatterns().size(), clipsBefore = s.getClips().size();
        check (proc.saveProject (f) && f.loadFileAsString().contains ("localHeart-project"), "projet enregistre (.lh4)");
        const auto trackName = proc.getTrackId();
        proc.newProject();
        int content = 0;
        for (auto& [id, t] : s.getTracks()) if (t.hasContent()) ++content;
        check (content == 0 && s.getClips().empty() && s.getPatterns().size() == 1, "nouveau projet : tout est vide");
        const auto msg = proc.loadProject (f);
        auto* t = s.getTrack (trackName);
        check (msg.isEmpty() && t != nullptr && t->notes.size() == notesBefore && s.getPatterns().size() == patsBefore && s.getClips().size() == clipsBefore,
               "projet rouvert : pistes, notes, patterns et playlist reviennent" + (msg.isNotEmpty() ? " (" + msg + ")" : juce::String()));
        if (trackName != proc.getTrackId()) proc.openTrack (trackName);
        juce::MemoryBlock mb;
        proc.getStateInformation (mb);
        check (mb.toString().contains ("\"song\"") && mb.toString().contains ("\"clips\""), "patterns et playlist gardes dans le projet FL");
        f.deleteFile();
    }

    // --- Interface (souris simulée) -------------------------------------------------
    {
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditorIfNeeded());
        settle();
        auto* lhed = dynamic_cast<LocalHeartEditor*> (ed.get());
        check (lhed != nullptr, "editeur cree");
        if (lhed == nullptr) return 1;
        auto& ws = lhed->getWorkspace();
        ws.show ("playlist", true); ws.show ("rack", true); ws.show ("piano", true);
        settle();
        auto& rack = lhed->getChannelRack();
        auto& pl = lhed->getPlaylist();
        auto& rp = lhed->getRollPanel();

        // Séquenceur pas à pas : clic sur le pas 5 d'un pattern vide
        const auto p3 = s.addPattern();
        s.setCurrentPattern (p3);
        settle();
        const int row = rack.channels().indexOf (proc.getTrackId());
        check (row >= 0, "la piste ouverte est dans le channel rack");
        if (row >= 0)
        {
            controltest::gesture (rack, { rack.stepBounds (row, 4).getCentre() });
            bool on = false;
            for (auto& [id, n] : proc.patternNotes()) on = on || (n.pitch == 60 && std::abs (n.start - 1.0) < 1e-6);
            check (on, "channel rack : clic sur le pas 5 -> note au temps 1");
            controltest::gesture (rack, { rack.stepBounds (row, 4).getCentre() });
            check (proc.patternNotes().empty(), "re-clic : le pas s'eteint");
        }

        // Playlist : glisser le pattern 1 de la liste vers la piste 3, mesure 5
        s.setCurrentPattern (p1);
        pl.pxPerBeat = 4.0;                      // toute la zone visible, quelle que soit la taille de la fenêtre
        pl.scrollBeats = 0.0;
        pl.resized();
        const auto clipsBefore = s.getClips().size();
        const juce::Point<int> from (60, pl.toolbarH + pl.rulerH + 6 + 12);       // 1re ligne de la liste
        const auto to = juce::Point<int> (pl.beatToX (16.0) + 1, pl.laneY (2) + pl.laneH / 2);
        controltest::gesture (pl, { from, from + juce::Point<int> (20, 0), to });
        bool placed = false;
        for (auto& [id, c] : s.getClips()) placed = placed || (c.lane == 2 && std::abs (c.start - 16.0) < 1e-6 && c.pat == s.patternList().front()->id);
        check (s.getClips().size() == clipsBefore + 1 && placed, "playlist : pattern glisse sur la piste 3, mesure 5");

        // Règle de la playlist : clic à la mesure 3 -> tête de lecture, mode song
        controltest::gesture (pl, { { pl.beatToX (8.0), pl.toolbarH + pl.rulerH / 2 } });
        check (s.isSongMode() && std::abs (s.getTransportCmd().pos - 8.0) < 1e-6, "playlist : clic dans la regle -> lecture a la mesure 3 (mode song)");

        // Règle du piano roll : clic après la fin du pattern (navigation libre), glisser = boucle
        s.setSongMode (false);
        settle();
        auto& roll = rp.roll;
        rp.viewport.setViewPosition (0, rp.viewport.getViewPositionY());
        controltest::gesture (rp.ruler, { { (int) roll.beatToX (6.0) - roll.viewX() + 2, 12 } });
        check (std::abs (s.getTransportCmd().pos - 6.0) < 1e-6, "piano roll : clic dans la regle apres la fin du pattern -> tete a 6");
        controltest::gesture (rp.ruler, { { (int) roll.beatToX (4.0) - roll.viewX() + 2, 12 }, { (int) roll.beatToX (8.0) - roll.viewX(), 12 },
                                          { (int) roll.beatToX (12.0) - roll.viewX() + 2, 12 } });
        check (proc.isRegionOn() && std::abs (proc.getRegionStart() - 4.0) < 1e-6 && std::abs (proc.getRegionLength() - 8.0) < 1e-6,
               "piano roll : boucle tracee de 4 a 12 (au-dela de la fin)");
        controltest::gesture (rp.ruler, { { (int) roll.beatToX (6.0) - roll.viewX() + 2, 12 } }, 2);
        check (! proc.isRegionOn(), "double-clic dans la regle : boucle enlevee");

        // Note posée très loin (mesure 20) : la toile s'agrandit
        const int w0 = roll.getWidth();
        proc.setNote (note (s, 72, 76.0, 1.0));
        settle();
        check (roll.getWidth() > w0 && roll.getWidth() >= (int) roll.beatToX (80.0), "piano roll : la toile suit la longueur du pattern");

        // Raccourcis
        const auto n0 = proc.patternNotes().size();
        roll.keyPressed (juce::KeyPress ('z', juce::ModifierKeys::commandModifier, 0));
        check (proc.patternNotes().size() == n0 - 1, "Ctrl+Z dans le piano roll annule");
        roll.keyPressed (juce::KeyPress ('y', juce::ModifierKeys::commandModifier, 0));
        check (proc.patternNotes().size() == n0, "Ctrl+Y retablit");
        const double z0 = roll.pxPerBeat();
        roll.keyPressed (juce::KeyPress (juce::KeyPress::pageUpKey));
        check (roll.pxPerBeat() > z0, "Page haut : zoom avant");
        const bool snap0 = roll.snapOn;
        roll.keyPressed (juce::KeyPress ('n', juce::ModifierKeys::altModifier, 0));
        check (roll.snapOn != snap0, "Alt+N : grille on / off");
        roll.snapOn = snap0;
        lhed->keyPressed (juce::KeyPress (juce::KeyPress::spaceKey));
        check (s.getTransportCmd().playing, "Espace : lecture");
        lhed->keyPressed (juce::KeyPress (juce::KeyPress::spaceKey));
        render (proc, head, 0.05, pump);
        lhed->keyPressed (juce::KeyPress (juce::KeyPress::spaceKey));
        render (proc, head, 0.05, pump);
        proc.stop();

        // Capture de toute l'interface  (LH_SNAPSHOT=image.png)
        if (const auto shot = juce::SystemStats::getEnvironmentVariable ("LH_SNAPSHOT", {}); shot.isNotEmpty())
        {
            s.setSongMode (true);
            settle();
            juce::File f (shot);
            f.deleteFile();
            juce::FileOutputStream os (f);
            juce::PNGImageFormat().writeImageToStream (ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f), os);
            s.setSongMode (false);
        }

        // Couleurs (Paramètres) : thème Ambre puis fond du piano roll perso
        juce::SharedResourcePointer<UiSettings> ui;
        const int theme0 = ui->themeIndex();
        const auto roll0 = ui->getString ("c.rollBg");
        ui->set ("theme", 1);
        settle();
        check (theme::text == juce::Colour (0xffffb641), "theme Ambre applique a toute l'interface");
        ui->set ("c.rollBg", juce::Colour (0xff334455).toString());
        settle();
        check (theme::rollBg == juce::Colour (0xff334455), "couleur du fond du piano roll reglee a part");
        ui->set ("theme", theme0);
        if (roll0.isEmpty()) ui->remove ("c.rollBg"); else ui->set ("c.rollBg", roll0);
        settle();
    }

    uiKeep->setQuiet ("layout", layout0);
    uiKeep->setQuiet ("editorW", w0);
    uiKeep->setQuiet ("editorH", h0);
    std::cout << "SONG : " << failures << " echec(s)" << std::endl;
    return failures == 0 ? 0 : 1;
}
} // namespace songtest
