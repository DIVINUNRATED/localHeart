#pragma once
// Mixer : routage des pistes, effets (ordre, contournement, wet/dry), fader, pan, mute, solo,
// envois entre inserts, sidechain, Master, sampler, projet.   lhtest --mixer-test
#include <iostream>
#include "MixTest.h"
#include "ControlTest.h"
#include "../Source/PluginEditor.h"
#include "../Source/BuiltinFx.h"
#include "../Source/SampleStore.h"

namespace mixertest
{
inline int failures = 0;
inline void check (bool ok, const juce::String& what)
{
    std::cout << (ok ? "OK    " : "ECHEC ") << what << std::endl;
    if (! ok) ++failures;
}

inline juce::PluginDescription builtinDesc (const char* id) { return lh::builtin::describe (*lh::builtin::find (id)); }

inline juce::AudioPluginInstance* param (lh::MixerEngine& m, int idx, int slot, const char* pid, float plain)
{
    auto* inst = m.instance (idx, slot);
    if (inst == nullptr) return nullptr;
    for (auto* p : inst->getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p); r != nullptr && r->getParameterID() == pid)
            r->setValueNotifyingHost (r->convertTo0to1 (plain));
    return inst;
}

inline double rms (const juce::AudioBuffer<float>& b, int ch) { return b.getRMSLevel (ch, 0, b.getNumSamples()); }

inline int run (const std::function<void()>& pumpOnce)
{
    using mixtest::hz;
    using mixtest::level;
    auto pump = [&] { for (int i = 0; i < 12; ++i) pumpOnce(); };
    auto r = std::make_unique<mixtest::Rig>();
    auto& s = r->lh.getSession();
    auto& mx = r->lh.getMixer();
    const int A = 72;                                    // Lead : do aigu (523 Hz)
    const double on = 0.02, off = 0.002;

    r->lh.openTrack ("Lead");
    for (double b = 0.0; b < 8.0; b += 1.0) r->note (A, b, 0.95);
    pump();
    const double ref = level (r->play (8, pump), hz (A));
    check (ref > on, "piste sans insert : elle sort par le Master " + juce::String (ref, 4));

    // Insert 1 : même son (fader à 0 dB)
    const int i1 = s.addInsert();
    r->lh.setInsertOf ("Lead", i1);
    pump();
    double l = level (r->play (8, pump), hz (A));
    check (i1 == 1 && s.getTrack ("Lead")->insert == 1 && std::abs (l - ref) < 0.05 * ref, "piste envoyee dans l'insert 1 : meme niveau " + juce::String (l, 4));

    auto setIns = [&] (int idx, const std::function<void (lh::Insert&)>& fn) { auto in = *s.findInsert (idx); fn (in); s.setInsert (idx, in); pump(); };
    setIns (i1, [] (auto& in) { in.vol = 0.0f; });
    l = level (r->play (8, pump), hz (A));
    check (l < off, "fader de l'insert a zero : silence " + juce::String (l, 5));
    setIns (i1, [] (auto& in) { in.vol = 0.8f; in.muted = true; });
    l = level (r->play (8, pump), hz (A));
    check (l < off, "insert muet : silence " + juce::String (l, 5));
    setIns (i1, [] (auto& in) { in.muted = false; in.pan = -1.0f; });
    {
        auto b = r->play (8, pump);
        check (rms (b, 0) > 0.01 && rms (b, 1) < 0.001, "pan de l'insert a gauche : rien a droite " + juce::String (rms (b, 0), 4) + " / " + juce::String (rms (b, 1), 5));
    }
    setIns (i1, [] (auto& in) { in.pan = 0.0f; });

    // Effet : LH Filtre passe-bas à 150 Hz
    juce::String err;
    check (mx.loadFx (i1, 0, builtinDesc ("filter"), err) && s.findInsert (i1)->fx[0].used, "LH Filtre charge dans l'insert 1 " + err);
    param (mx, i1, 0, "cut", 150.0f);
    pump();
    const double filtered = level (r->play (8, pump), hz (A));
    check (filtered < 0.3 * ref, "filtre passe-bas : le do aigu est coupe " + juce::String (filtered, 4) + " / " + juce::String (ref, 4));
    {
        bool shared = false;
        auto* inst = mx.instance (i1, 0);
        for (auto& [p, v] : s.findInsert (i1)->fx[0].params)
            if (inst != nullptr && p < inst->getParameters().size()
                && dynamic_cast<juce::RangedAudioParameter*> (inst->getParameters()[p])->getParameterID() == "cut"
                && std::abs (v - inst->getParameters()[p]->getValue()) < 1.0e-4f)
                shared = true;
        check (shared, "reglage du filtre partage avec la room (op mfx_param)");
    }
    s.setFxOpt (i1, 0, false, 1.0f);
    pump();
    l = level (r->play (8, pump), hz (A));
    check (std::abs (l - ref) < 0.05 * ref, "effet contourne (bypass) : son d'origine " + juce::String (l, 4));
    s.setFxOpt (i1, 0, true, 0.5f);
    pump();
    l = level (r->play (8, pump), hz (A));
    check (l > filtered * 1.3 && l < ref * 0.8, "wet/dry a 50 % : entre les deux " + juce::String (l, 4));
    s.setFxOpt (i1, 0, true, 1.0f);

    // Ordre : une saturation après le filtre, puis déplacée avant
    check (mx.loadFx (i1, 1, builtinDesc ("sat"), err), "LH Saturation dans l'emplacement 2");
    pump();
    mx.moveFx (i1, 1, 0);
    pump();
    check (s.findInsert (i1)->chain[0] == 1 && s.findInsert (i1)->chain[1] == 0, "effet deplace en tete de chaine (ordre de traitement)");
    mx.removeFx (i1, 1);
    pump();
    check (! s.findInsert (i1)->fx[1].used && mx.instance (i1, 1) == nullptr, "effet retire");
    s.setFxOpt (i1, 0, false, 1.0f);

    // Routage : insert 1 -> insert 2 -> Master
    const int i2 = s.addInsert();
    setIns (i1, [&] (auto& in) { in.sends.clear(); in.sends[i2] = {}; });
    l = level (r->play (8, pump), hz (A));
    check (std::abs (l - ref) < 0.05 * ref, "insert 1 envoye dans l'insert 2, puis au Master " + juce::String (l, 4));
    setIns (i2, [] (auto& in) { in.muted = true; });
    l = level (r->play (8, pump), hz (A));
    check (l < off, "insert 2 muet : le signal passait bien par lui " + juce::String (l, 5));
    setIns (i2, [] (auto& in) { in.muted = false; });
    check (s.wouldLoop (i2, i1) && ! s.wouldLoop (i1, 0), "un envoi qui bouclerait est refuse");

    // Comme FL : EQ, polarité, gauche / droite, séparation stéréo de l'insert
    setIns (i2, [&] (auto& in) { in.eq[1] = { 12.0f, (float) hz (A), 1.0f }; });
    l = level (r->play (8, pump), hz (A));
    check (l > 3.0 * ref && l < 5.0 * ref, "EQ de l'insert : +12 dB sur la note -> 4 fois plus fort " + juce::String (l / ref, 2));
    setIns (i2, [&] (auto& in) { in.eq = lh::defaultEq(); });
    setIns (i1, [&] (auto& in) { in.sends.clear(); in.sends[i2] = {}; in.sends[0] = {}; });
    setIns (i2, [] (auto& in) { in.phase = true; });
    l = level (r->play (8, pump), hz (A));
    check (l < off, "polarite inversee sur l'insert 2 + le meme signal en direct : ils s'annulent " + juce::String (l, 5));
    setIns (i2, [] (auto& in) { in.phase = false; });
    setIns (i1, [&] (auto& in) { in.sends.clear(); in.sends[i2] = {}; in.pan = -1.0f; });
    setIns (i2, [] (auto& in) { in.swapLR = true; });
    {
        auto b = r->play (8, pump);
        check (rms (b, 0) < 0.001 && rms (b, 1) > 0.01, "gauche / droite inverses : le son a gauche sort a droite " + juce::String (rms (b, 0), 5) + " / " + juce::String (rms (b, 1), 4));
    }
    setIns (i2, [] (auto& in) { in.swapLR = false; in.sep = -1.0f; });
    {
        auto b = r->play (8, pump);
        check (rms (b, 1) > 0.01 && std::abs (rms (b, 0) - rms (b, 1)) < 0.05 * rms (b, 0), "separation stereo a fond a gauche : mono (meme niveau des deux cotes)");
    }
    setIns (i2, [] (auto& in) { in.sep = 0.0f; });
    setIns (i1, [] (auto& in) { in.pan = 0.0f; });

    // Sidechain : un kick sur l'insert 3, envoyé dans l'entrée sidechain du compresseur de l'insert 2
    r->lh.openTrack ("Kick");
    for (double b = 0.0; b < 8.0; b += 0.5) r->note (36, b, 0.4);
    const int i3 = s.addInsert();
    r->lh.setInsertOf ("Kick", i3);
    pump();
    check (mx.loadFx (i2, 0, builtinDesc ("comp"), err), "LH Compresseur sur l'insert 2");
    param (mx, i2, 0, "thr", -50.0f);
    param (mx, i2, 0, "ratio", 20.0f);
    param (mx, i2, 0, "sc", 1.0f);
    pump();
    const double before = level (r->play (8, pump), hz (A));
    setIns (i3, [&] (auto& in) { in.sends[i2] = { 0.8f, true }; });
    const double ducked = level (r->play (8, pump), hz (A));
    check (ducked < 0.7 * before, "sidechain : le kick fait baisser le Lead " + juce::String (before, 4) + " -> " + juce::String (ducked, 4));
    mx.removeFx (i2, 0);
    setIns (i3, [&] (auto& in) { in.sends.erase (i2); });

    // Solo de l'insert 3 : le Lead (inserts 1 et 2) se tait, le kick reste
    s.toggleInsertSolo (i3, true);
    pump();
    {
        auto b = r->play (8, pump);
        check (level (b, hz (A)) < off && rms (b, 0) > 0.005, "solo de l'insert 3 : seul le kick s'entend");
    }
    s.toggleInsertSolo (i3, true);
    pump();

    // Master : LH Gain et stéréo à -12 dB
    check (mx.loadFx (0, 0, builtinDesc ("util"), err), "effet sur le Master");
    param (mx, 0, 0, "gain", -12.0f);
    pump();
    l = level (r->play (8, pump), hz (A));
    check (std::abs (l / ref - 0.251) < 0.05, "Master a -12 dB : tout baisse " + juce::String (l / ref, 3));
    mx.removeFx (0, 0);

    // Sampler : un sample (sinus 440 Hz) joué par une piste
    {
        const auto wav = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("lh-test-sine.wav");
        {
            juce::AudioBuffer<float> sine (1, 48000);
            for (int i = 0; i < 48000; ++i) sine.setSample (0, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * i / 48000.0));
            wav.deleteFile();
            std::unique_ptr<juce::FileOutputStream> os (wav.createOutputStream());
            juce::WavAudioFormat fmt;
            std::unique_ptr<juce::AudioFormatWriter> w (fmt.createWriterFor (os.get(), 48000.0, 1, 16, {}, 0));
            if (w != nullptr) { os.release(); w->writeFromAudioSampleBuffer (sine, 0, 48000); }
        }
        auto& store = s.getSamples();
        const auto id = store.addFile (wav, err);
        for (int i = 0; i < 100 && store.get (id) == nullptr; ++i) pumpOnce();
        check (id.isNotEmpty() && store.get (id) != nullptr, "sample ajoute et decode : " + id);
        r->lh.openTrack ("Smp");
        auto t = r->lh.getTrack();
        t.slots[0].used = true;
        t.slots[0].plugin = lh::PluginLibrary::describe (builtinDesc ("sampler"));
        t.slots[0].state = lh::builtin::samplerStateFor (id, 69);      // note de base : la4 (440 Hz)
        s.publishTrack (t);
        for (double b = 0.0; b < 8.0; b += 1.0) r->note (69 + 12, b, 0.9);   // une octave au-dessus : 880 Hz
        pump();
        auto b = r->play (8, pump);
        check (level (b, 880.0) > 0.02 && level (b, 440.0) < 0.3 * level (b, 880.0),
               "sampler : la note jouee une octave plus haut sonne a 880 Hz " + juce::String (level (b, 880.0), 4));
        check (lh::builtin::sampleOfState (s.getTrack ("Smp")->slots[0].state) == id, "le sample est retrouve dans l'etat du sampler");

        // Projet .lh4 : mixer et samples
        const auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("lh-mixer-test.lh4");
        mx.loadFx (i1, 0, builtinDesc ("filter"), err);
        param (mx, i1, 0, "cut", 150.0f);
        pump();
        check (r->lh.saveProject (f) && LocalHeartProcessor::samplesFolderFor (f).getChildFile (id).existsAsFile(), "projet enregistre, sample copie a cote");
        r->lh.newProject();
        pump();
        check (s.getInserts().size() == 1 && ! s.findInsert (0)->fx[0].used, "nouveau projet : mixer vide");
        store.fileFor (id).deleteFile();                  // comme sur un autre ordinateur
        const auto msg = r->lh.loadProject (f);
        for (int i = 0; i < 60; ++i) pumpOnce();
        pump();
        check (s.findInsert (i1) != nullptr && s.findInsert (i1)->fx[0].used && s.findInsert (i2) != nullptr
               && s.getTrack ("Lead") != nullptr && s.getTrack ("Lead")->insert == i1,
               "projet rouvert : inserts, effets et routage reviennent " + msg);
        check (store.hasFile (id), "projet rouvert : le sample est repris dans le dossier du projet");
        r->lh.openTrack ("Lead");
        pump();
        for (int i = 0; i < 30; ++i) { mx.tick(); pumpOnce(); }
        l = level (r->play (8, pump), hz (A));
        check (l < 0.3 * ref, "projet rouvert : le filtre de l'insert 1 agit toujours " + juce::String (l, 4));
        f.deleteFile();
        LocalHeartProcessor::samplesFolderFor (f).deleteRecursively();
        wav.deleteFile();
    }

    // Fenêtre Mixer : clics et glissés comme avec la souris
    {
        using controltest::gesture;
        r->lh.newProject();
        pump();
        std::unique_ptr<juce::AudioProcessorEditor> edp (r->lh.createEditorIfNeeded());
        auto* ed = dynamic_cast<LocalHeartEditor*> (edp.get());
        ed->setSize (1400, 900);
        ed->showWindow ("mixer");
        pump();
        auto& mv = ed->getMixerView();
        check (ed->getWorkspace().isOpen ("mixer") && mv.getWidth() > 600, "F9 : la fenetre Mixer s'ouvre " + juce::String (mv.getWidth()) + "x" + juce::String (mv.getHeight()));

        const auto before = s.getInserts().size();
        gesture (mv, { mv.addBounds().getCentre().withY (80) });
        pump();
        const int a = mv.getSelected();
        check (s.getInserts().size() == before + 1 && a > 0, "bouton + : un insert est ajoute et choisi (" + juce::String (a) + ")");
        gesture (mv, { mv.addBounds().getCentre().withY (80) });
        pump();
        const int b = mv.getSelected();
        check (b > 0 && b != a, "deuxieme insert");

        auto fy = mv.faderY (b, 0.8f);
        gesture (mv, { { mv.faderBounds (b).getCentreX(), fy }, { mv.faderBounds (b).getCentreX(), fy + 30 }, { mv.faderBounds (b).getCentreX(), fy + 60 } });
        pump();
        const float v = s.findInsert (b)->vol;
        check (v < 0.75f, "fader glisse vers le bas : volume " + juce::String (v, 3) + " (" + juce::String (lh::faderDb (v), 1) + " dB)");
        r->lh.undo();
        pump();
        check (std::abs (s.findInsert (b)->vol - 0.8f) < 1.0e-4f, "Ctrl+Z : le fader revient a 0 dB");
        gesture (mv, { mv.faderBounds (b).getCentre() }, 2);
        pump();
        check (std::abs (s.findInsert (b)->vol - 0.8f) < 1.0e-4f, "double-clic sur le fader : 0 dB");

        gesture (mv, { mv.panBounds (b).getCentre(), mv.panBounds (b).getCentre().translated (0, -40) });
        pump();
        check (s.findInsert (b)->pan > 0.3f, "pan tourne vers la droite " + juce::String (s.findInsert (b)->pan, 2));
        gesture (mv, { mv.muteBounds (b).getCentre() });
        pump();
        check (s.findInsert (b)->muted, "clic sur le voyant : insert coupe");
        gesture (mv, { mv.muteBounds (b).getCentre() });
        pump();
        check (! s.findInsert (b)->muted, "re-clic : insert actif");
        gesture (mv, { mv.soloBounds (b).getCentre() });
        pump();
        check (s.getSoloInserts().count (b) > 0, "solo de l'insert");
        gesture (mv, { mv.soloBounds (b).getCentre() });
        pump();

        // Routage : on choisit l'insert a, puis on clique la flèche sous l'insert b
        gesture (mv, { mv.stripBounds (a).withHeight (20).getCentre() });
        pump();
        check (mv.getSelected() == a, "clic sur le nom : insert choisi");
        gesture (mv, { mv.routeBounds (b).getCentre() });
        pump();
        check (s.findInsert (a)->sends.count (b) > 0, "fleche de routage : a est envoye vers b");
        gesture (mv, { mv.sendKnobBounds (b).getCentre(), mv.sendKnobBounds (b).getCentre().translated (0, 40) });
        pump();
        check (s.findInsert (a)->sends.count (b) > 0 && s.findInsert (a)->sends.at (b).level < 0.7f, "niveau de l'envoi baisse en glissant");
        mv.select (b);
        pump();
        check (! s.wouldLoop (b, 0) && s.wouldLoop (b, a), "depuis b, envoyer vers a ferait une boucle (refuse)");
        gesture (mv, { mv.routeBounds (a).getCentre() });
        pump();
        check (s.findInsert (b)->sends.count (a) == 0, "clic sur une fleche en boucle : rien ne se passe");

        // Comme FL : séparation stéréo, polarité, gauche / droite sur chaque tranche
        gesture (mv, { mv.sepBounds (b).getCentre(), mv.sepBounds (b).getCentre().translated (0, -50) });
        pump();
        check (s.findInsert (b)->sep > 0.4f, "potard de separation stereo tourne (plus large) " + juce::String (s.findInsert (b)->sep, 2));
        gesture (mv, { mv.sepBounds (b).getCentre() }, 2);
        pump();
        check (s.findInsert (b)->sep == 0.0f, "double-clic : separation remise a zero");
        gesture (mv, { mv.phaseBounds (b).getCentre() });
        gesture (mv, { mv.swapBounds (b).getCentre() });
        pump();
        check (s.findInsert (b)->phase && s.findInsert (b)->swapLR, "boutons polarite et gauche/droite");
        gesture (mv, { mv.phaseBounds (b).getCentre() });
        gesture (mv, { mv.swapBounds (b).getCentre() });
        pump();
        check (! s.findInsert (b)->phase && ! s.findInsert (b)->swapLR, "re-clic : eteints");

        // Égaliseur de l'insert choisi : poignée 2 tirée vers le haut, potard de fréquence de la bande 1
        const auto h2 = mv.eqHandle (1);
        gesture (mv, { h2, h2.translated (0, -20), h2.translated (0, -30) });
        pump();
        check (s.findInsert (b)->eq[1].gain > 5.0f && std::abs (s.findInsert (b)->eq[1].freq - 1500.0f) < 200.0f,
               "EQ : poignee 2 tiree vers le haut -> +" + juce::String (s.findInsert (b)->eq[1].gain, 1) + " dB vers 1,5 kHz");
        gesture (mv, { mv.eqKnobBounds (0, 1).getCentre(), mv.eqKnobBounds (0, 1).getCentre().translated (0, -40) });
        pump();
        check (s.findInsert (b)->eq[0].freq > 160.0f && s.findInsert (b)->eq[0].freq < 200.0f,
               "EQ : potard frequence de la bande 1 (une octave plus haut : " + juce::String (s.findInsert (b)->eq[0].freq, 0) + " Hz)");
        gesture (mv, { mv.eqHandle (1) }, 2);
        pump();
        check (s.findInsert (b)->eq[1].gain == 0.0f, "EQ : double-clic sur la poignee -> gain 0");
        r->lh.undo();
        pump();
        r->lh.undo();
        pump();
        check (s.findInsert (b)->eq[1].gain > 5.0f, "EQ : Ctrl+Z defait le double-clic");
        {
            auto x = *s.findInsert (b);
            x.eq = lh::defaultEq();
            r->lh.mixSetInsert (b, x);
            pump();
        }

        // Tranches vides au bout : un clic crée les inserts jusqu'à elle (comme si elles existaient déjà)
        {
            const int n0 = (int) s.insertOrder().size() - 1;
            check (mv.totalStrips() >= n0 + 8, "tranches vides affichees apres les inserts (" + juce::String (mv.totalStrips()) + ")");
            gesture (mv, { mv.positionBounds (n0 + 3).getCentre().withY (80) });
            pump();
            const int n1 = (int) s.insertOrder().size() - 1;
            check (n1 == n0 + 3 && s.insertNumber (mv.getSelected()) == n0 + 3, "clic sur la 3e tranche vide : 3 inserts crees, le dernier choisi");
            r->lh.undo();
            pump();
            check ((int) s.insertOrder().size() - 1 == n0, "Ctrl+Z : les 3 d'un coup");
            mv.select (a);
            pump();
            gesture (mv, { mv.routeBounds (b).withX (mv.positionBounds (n0 + 1).getX() + 5).getCentre() });
            pump();
            const auto order = s.insertOrder();
            check ((int) order.size() - 1 == n0 + 1 && s.findInsert (a)->sends.count (order.back()) > 0 && mv.getSelected() == a,
                   "fleche d'une tranche vide : l'insert est cree et a y est envoye");
            r->lh.undo();
            pump();
            mv.select (a);
            pump();
        }

        // Effets : glissés depuis le Browser sur un emplacement
        mv.select (a);
        pump();
        check (mv.dropEffect (builtinDesc ("reverb"), mv.slotBounds (0).getCentre()) && mx.status (a, 0) == lh::MixerEngine::FxStatus::local,
               "LH Reverb lachee sur l'emplacement 1");
        check (mv.dropEffect (builtinDesc ("delay"), mv.stripBounds (a).getCentre()) && s.findInsert (a)->fx[1].used,
               "LH Delay lache sur la tranche : premier emplacement libre (2)");
        gesture (mv, { mv.slotLedBounds (0).getCentre() });
        pump();
        check (! s.findInsert (a)->fx[0].on, "clic sur le voyant de l'effet : contourne");
        gesture (mv, { mv.slotWetBounds (1).getCentre(), mv.slotWetBounds (1).getCentre().translated (0, 50) });
        pump();
        check (s.findInsert (a)->fx[1].mix < 0.7f, "bouton wet du delay baisse " + juce::String (s.findInsert (a)->fx[1].mix, 2));
        gesture (mv, { mv.slotBounds (1).getCentre(), mv.slotBounds (1).getCentre().translated (0, -10), mv.slotBounds (0).getCentre() });
        pump();
        check (s.findInsert (a)->chain[0] == 1 && s.findInsert (a)->chain[1] == 0, "delay glisse au-dessus de la reverb : ordre change");
        r->lh.undo();
        pump();
        check (s.findInsert (a)->chain[0] == 0, "Ctrl+Z : ordre d'origine");

        // Channel rack : la piste dans l'insert a
        r->lh.openTrack ("Lead");
        r->lh.setInsertOf ("Lead", a);
        pump();
        for (int i = 0; i < 20; ++i) pumpOnce();
        r->play (4, pump);
        for (int i = 0; i < 6; ++i) pumpOnce();
        check (s.getTrack ("Lead")->insert == a, "piste Lead envoyee dans l'insert a");

        if (const auto snap = juce::SystemStats::getEnvironmentVariable ("LH_MIXER_SNAPSHOT", {}); snap.isNotEmpty())
        {
            auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
            juce::File f (snap);
            f.deleteFile();
            juce::FileOutputStream os (f);
            juce::PNGImageFormat().writeImageToStream (img, os);
        }
        r->lh.mixDeleteInsert (a);
        pump();
        check (s.findInsert (a) == nullptr && s.getTrack ("Lead")->insert == 0, "insert supprime : sa piste repart au Master");
        r->lh.undo();
        pump();
        for (int i = 0; i < 20; ++i) { mx.tick(); pumpOnce(); }
        check (s.findInsert (a) != nullptr && s.findInsert (a)->fx[0].used && s.findInsert (a)->fx[1].used && s.getTrack ("Lead")->insert == a,
               "Ctrl+Z : l'insert revient avec ses effets et sa piste");
        edp.reset();
    }

    std::cout << "MIXER : " << failures << " echec(s)" << std::endl;
    return failures == 0 ? 0 : 1;
}
} // namespace mixertest
