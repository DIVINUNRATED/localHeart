#pragma once
// REC (touche R), retour micro, clavier (Espace / BPM). Utilise la carte son de test de StudioTest.h
#include "../Source/DriftFifo.h"

namespace studiotest::rectest
{
// Carte son et FL simulés : l'onde qui sort doit rester lisse (ni trou, ni saut), quelles que soient les tailles de blocs
inline void fifoCase (const juce::String& name, double devRate, int devBlock, double hostRate, int hostBurst,
                      const std::vector<int>& cuts, double drift)
{
    auto f = std::make_unique<lh::DriftFifo>();
    const double freq = 440.0, secs = 20.0, realRate = devRate * (1.0 + drift);
    std::vector<float> l ((size_t) devBlock);
    juce::int64 sample = 0;
    double nextDev = 0.0031;
    float worst = 0.0f, prev = 0.0f, prev2 = 0.0f;
    juce::int64 outCount = 0, from = -1;
    double late = 0.0;
    size_t cut = 0;
    // Un instant de jeu (gigue) sur chaque bloc de la carte, comme en vrai
    juce::Random rnd (7);
    double jitter = 0.0;
    for (int burst = 0; burst * hostBurst / hostRate < secs; ++burst)
    {
        const double now = burst * hostBurst / hostRate;
        while (nextDev + jitter <= now)
        {
            for (int i = 0; i < devBlock; ++i, ++sample) l[(size_t) i] = 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * freq * (double) sample / devRate);
            f->write (l.data(), l.data(), devBlock);
            nextDev += devBlock / realRate;
            jitter = rnd.nextDouble() * 0.0006;
        }
        for (int left = hostBurst; left > 0;)
        {
            const int n = juce::jmin (left, cuts[cut++ % cuts.size()]);
            left -= n;
            std::vector<float> a ((size_t) n, 0.0f), b ((size_t) n, 0.0f);
            f->addTo (a.data(), b.data(), n, devRate / hostRate, devBlock, hostBurst);
            for (float v : a)
            {
                if (from < 0 && std::abs (v) > 1.0e-4f) from = outCount;
                if (from >= 0 && outCount > from + 400) worst = juce::jmax (worst, std::abs (v - 2.0f * prev + prev2));
                prev2 = prev;
                prev = v;
                ++outCount;
            }
        }
        if (now > secs - 2.0) late = juce::jmax (late, (double) f->latency() / devRate * 1000.0);
    }
    // Pour un sinus parfait, la dérivée seconde ne dépasse pas A * w^2
    const double w = juce::MathConstants<double>::twoPi * freq / hostRate;
    check (from >= 0 && f->gaps() == 0 && worst < 0.5 * w * w * 1.6, "RETOUR " + name + " : aucun trou ni saut en 20 s (" + juce::String (f->gaps()) + " trou, ecart "
           + juce::String (worst / (0.5 * w * w), 2) + "x), avance " + juce::String (late, 1) + " ms");
    check (late < (devBlock / devRate + hostBurst / hostRate) * 1000.0 + 3.0, "RETOUR " + name + " : pas de retard qui s'accumule");
}

inline void fifo()
{
    fifoCase ("44,1 kHz 512 / FL 512", 44100.0, 512, 44100.0, 512, { 512 }, 0.0);
    fifoCase ("FL en petits blocs variables", 44100.0, 512, 44100.0, 512, { 64, 17, 128, 33, 270 }, 0.00008);
    fifoCase ("carte a 48 kHz, FL a 44,1", 48000.0, 256, 44100.0, 512, { 100, 412 }, -0.0001);
    fifoCase ("petits buffers 64 / 128", 48000.0, 64, 48000.0, 128, { 128 }, 0.0001);
}

// Espace et R doivent toujours arriver aux raccourcis, jamais dans le BPM
inline void keyboard (mixtest::Rig& r, LocalHeartEditor& ed, const std::function<void()>& pump)
{
    auto& p = r.lh;
    juce::StringArray wrong;
    std::function<void (juce::Component&)> visit = [&] (juce::Component& c)
    {
        if (dynamic_cast<juce::TextEditor*> (&c) != nullptr) return;        // lui, on peut y écrire
        if (auto t = c.createKeyboardFocusTraverser(); t == nullptr || t->getDefaultComponent (&c) != nullptr)
            wrong.addIfNotAlreadyThere (typeid (c).name());
        for (auto* k : c.getChildren()) visit (*k);
    };
    visit (ed.getRoot());
    check (wrong.isEmpty(), "CLAVIER : aucun clic ne donne le clavier au BPM (" + wrong.joinIntoString (", ") + ")");

    const juce::KeyPress space (juce::KeyPress::spaceKey, {}, ' ');
    auto& bpm = ed.getTopBar().bpmField();
    const auto before = bpm.getText();
    bpm.setText ("133", false);
    const bool took = bpm.keyPressed (space);
    pump();
    check (took && std::abs (p.getSession().getSharedBpm() - 133.0) < 1.0e-6 && p.getSession().getTransportCmd().playing && ! bpm.getText().containsChar (' '),
           "CLAVIER : Espace dans le BPM -> tempo valide et lecture");
    p.stop();
    p.getSession().setSharedBpm (juce::jmax (20.0, before.getDoubleValue()));
    pump();
    check (! ed.getRollPanel().roll.keyPressed (juce::KeyPress ('r', {}, 'r')) && ! ed.getPlaylist().keyPressed (juce::KeyPress ('r', {}, 'r')),
           "CLAVIER : R passe du piano roll et de la playlist aux raccourcis");
}

inline void run (mixtest::Rig& r, LocalHeartEditor& ed, const std::function<void()>& pump)
{
    auto& p = r.lh;
    auto& s = p.getSession();
    auto& ai = p.getAudioInput();
    juce::SharedResourcePointer<UiSettings> ui;
    ui->setQuiet ("audioIn.monitor", true);
    fifo();
    keyboard (r, ed, pump);

    // Un pattern de 4 temps avec des notes, mode PAT, playlist vide : la situation de départ d'un morceau
    std::vector<juce::String> old;
    for (auto& [id, c] : s.getClips()) old.push_back (id);
    for (auto& id : old) p.deleteClip (id);
    const auto beat = s.addPattern();
    s.setCurrentPattern (beat);
    s.setSongMode (false);
    const auto track = p.getTrackId();
    for (int i = 0; i < 4; ++i)
    {
        lh::Note n;
        n.id = s.newId(); n.pitch = 60; n.start = i; n.len = 0.5;
        p.setNote (n);
    }
    s.setSharedBpm (120.0);
    p.locate (0.0);
    pump();

    juce::AudioBuffer<float> buf (2, 512);
    juce::MidiBuffer midi;
    auto play = [&] (double ms, const std::function<void()>& each = {})
    {
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        double next = t0;
        // Au moins quelques blocs, même si la machine est lente (CI Windows) : un seul serait le fondu de coupure
        for (int blocks = 0; blocks < 6 || juce::Time::getMillisecondCounterHiRes() - t0 < ms; ++blocks)
        {
            p.processBlock (buf, midi);
            if (each) each();
            pump();
            next += 512.0 * 1000.0 / 48000.0;
            if (const double w = next - juce::Time::getMillisecondCounterHiRes(); w > 1.0) juce::Thread::sleep ((int) w);
        }
    };
    auto waitTake = [&] { for (int i = 0; i < 300 && p.getLastTake().isEmpty(); ++i) { play (10.0); } };
    const juce::KeyPress keyR ('r', {}, 'r'), space (juce::KeyPress::spaceKey, {}, ' ');

    // Carte avec entrée + sortie, un seul micro branché sur l'entrée 1 (comme une Scarlett 2i2)
    fakeCard.outputs = true;
    fakeCard.oneMic = true;
    ed.getWorkspace().show ("rec", false);
    check (ed.handleKey (keyR), "REC : la touche R est prise");
    pump();
    auto& rec = ed.getRecPanel();
    check (rec.isShowing() && ai.isOpen() && ai.isArmed() && s.isRecording() && ! p.isPlaying(),
           "REC : R ouvre la fenetre REC, le micro, et arme (" + rec.stateText() + ")");
    play (400.0);
    check (ai.isDirect() && fakeCard.outRms.load() > 0.14f && buf.getMagnitude (0, 512) < 1.0e-4f,
           "RETOUR : direct par la carte, des deux cotes (" + juce::String (fakeCard.outRms.load(), 3) + "), et pas en double par FL");
    check (! ai.isRecording(), "REC : arme, mais rien ne s'enregistre avant la lecture");
    snapshot (ed, "LH_REC_SNAPSHOT");

    rec.pathBox().setSelectedId (2, juce::sendNotificationSync);
    float viaFl = 0.0f;
    play (500.0, [&] { viaFl = buf.getRMSLevel (0, 0, 512); });
    check (! ai.isDirect() && fakeCard.outRms.load() < 1.0e-4f && viaFl > 0.14f, "RETOUR : par FL au choix (" + juce::String (viaFl, 3) + ")");
    rec.hearButton().triggerClick();
    pump();
    play (100.0);
    check (! ai.monitor.load() && buf.getMagnitude (0, 512) < 1.0e-4f && fakeCard.outRms.load() < 1.0e-4f, "RETOUR : « M'entendre » decoche -> silence");
    rec.hearButton().triggerClick();
    rec.pathBox().setSelectedId (1, juce::sendNotificationSync);
    pump();

    // Espace lance la prise, Espace l'arrête
    const auto tracksBefore = s.getTracks().size();
    check (ed.handleKey (space), "REC : Espace");
    bool sawRec = false;
    play (2300.0, [&] { sawRec = sawRec || ai.isRecording(); });
    check (sawRec && rec.stateText().startsWith ("REC"), "REC : Espace -> ca enregistre (" + rec.stateText() + ")");
    ed.handleKey (space);
    play (60.0);
    waitTake();
    check (p.getLastTake().contains ("Micro") && s.getTracks().size() == tracksBefore + 1, "REC : Espace -> prise posee : " + p.getLastTake());
    check (! s.isRecording() && ! p.isPlaying(), "REC : s'eteint apres la prise (la lecture suivante la fait ecouter)");
    check (s.isSongMode() && p.getTrackId() == track && s.getCurrentPattern() == beat && ed.getWorkspace().isOpen ("playlist"),
           "REC : prise faite en mode PAT -> mode SONG, playlist ouverte, meme piste et meme pattern");
    int backing = 0;
    const lh::Clip* voice = nullptr;
    for (auto& [id, c] : s.getClips()) { if (c.pat == beat) ++backing; else voice = &c; }
    check (backing >= 2 && voice != nullptr && voice->start < 0.3 && voice->len > 3.0, "REC : la boucle est posee sous la voix (" + juce::String (backing) + " clips)");
    juce::String sid;
    if (voice != nullptr)
        for (auto& [id, t] : s.getTracks())
            for (auto& [nid, n] : t.notes)
                if (n.pat == voice->pat) for (auto& sl : t.slots) if (sl.used) sid = lh::builtin::sampleOfState (sl.state);
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (s.getSamples().fileFor (sid)));
    check (rd != nullptr && rd->numChannels == 1 && rd->lengthInSamples > 48000, "REC : un seul micro -> prise mono (la voix au centre, pas a gauche)");
    if (rd != nullptr)
    {
        juce::AudioBuffer<float> a (1, (int) rd->lengthInSamples);
        rd->read (&a, 0, a.getNumSamples(), 0, true, false);
        float worst = 0.0f;
        for (int i = 2; i < a.getNumSamples(); ++i) worst = juce::jmax (worst, std::abs (a.getSample (0, i) - 2.0f * a.getSample (0, i - 1) + a.getSample (0, i - 2)));
        const double w = juce::MathConstants<double>::twoPi * 440.0 / 48000.0;
        const float pk = a.getMagnitude (0, a.getNumSamples());
        check (worst < pk * w * w * 1.6, "REC : prise sans trou ni craquement");
    }
    // On réécoute : la voix sort (et plus rien ne s'enregistre)
    rec.hearButton().triggerClick();
    float heard = 0.0f;
    bool again = false;
    ed.handleKey (space);
    play (900.0, [&] { heard = juce::jmax (heard, buf.getRMSLevel (0, 0, 512)); again = again || ai.isRecording(); });
    ed.handleKey (space);
    play (60.0);
    check (heard > 0.1f && ! again && s.getTracks().size() == tracksBefore + 1, "REC : Espace fait reecouter la voix (" + juce::String (heard, 3) + "), sans refaire une prise");
    // Lecture lancée au milieu de la prise : on l'entend aussi
    p.locate (2.0);
    for (auto& [id, t] : s.getTracks()) if (id == track) s.setMuted (id, true);       // la voix seule
    pump();
    p.timerCallbackForTests();
    play (300.0);
    heard = 0.0f;
    ed.handleKey (space);
    play (250.0, [&] { heard = juce::jmax (heard, buf.getRMSLevel (0, 0, 512)); });
    ed.handleKey (space);
    play (60.0);
    s.setMuted (track, false);
    check (heard > 0.1f && heard < 0.3f, "REC : lecture lancee au milieu de la prise -> on l'entend (" + juce::String (heard, 3) + ")");
    p.locate (0.0);
    rec.hearButton().triggerClick();

    // Rien ne rentre : pas de piste muette, un message clair
    fakeCard.silent = true;
    const auto count = s.getTracks().size();
    ed.handleKey (keyR);
    ed.handleKey (space);
    play (2100.0);
    check (rec.message().contains ("Aucun son"), "REC : aucun son -> prevenu pendant la prise : " + rec.message());
    ed.handleKey (space);
    waitTake();
    check (s.getTracks().size() == count && p.getLastTake().contains ("Prise vide"), "REC : prise muette -> pas de piste vide, un message : " + p.getLastTake().upToFirstOccurrenceOf ("\n", false, false));
    fakeCard.silent = false;

    // Larsen : coupé tout seul
    fakeCard.howl = true;
    play (1300.0);
    check (! ai.monitor.load() && rec.message().contains ("Larsen"), "RETOUR : larsen -> coupe tout seul, avec l'explication");
    fakeCard.howl = false;
    rec.hearButton().triggerClick();
    pump();

    // R éteint ; fenêtre fermée : le micro se ferme
    ed.handleKey (keyR);
    const bool on = s.isRecording();
    ed.handleKey (keyR);
    check (on && ! s.isRecording() && ! ai.isArmed(), "REC : R allume, R eteint");
    ed.getWorkspace().show ("rec", false);
    for (int i = 0; i < 10; ++i) { pump(); juce::Thread::sleep (20); }
    check (! ai.isOpen(), "REC : fenetre fermee -> le micro se referme");
    s.setSongMode (false);
    fakeCard.outputs = fakeCard.oneMic = false;
    for (int i = 0; i < 12; ++i) if (! p.undo()) break;
}
}
