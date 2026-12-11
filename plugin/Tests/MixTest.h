#pragma once
// Plusieurs pistes en même temps : toutes jouent, solo, mute, zone de boucle, renommage,
// suppression, sauvegarde du projet, et pas de doublon avec deux instances.   (lhtest --mix-test)
#include "../Source/PluginProcessor.h"
#include "../Source/MidiImport.h"
#include <iostream>

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

namespace mixtest
{
inline int failures = 0;
inline void check (bool ok, const juce::String& what)
{
    std::cout << (ok ? "OK    " : "ECHEC ") << what << std::endl;
    if (! ok) ++failures;
}

struct Head final : juce::AudioPlayHead
{
    double ppq = 0.0, bpm = 120.0;
    bool playing = true;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p;
        p.setIsPlaying (playing);
        p.setBpm (bpm);
        p.setPpqPosition (ppq);
        return p;
    }
};

inline double hz (int pitch) { return juce::MidiMessage::getMidiNoteInHertz (pitch); }

// Niveau moyen d'une fréquence dans un son (Goertzel sur des fenêtres courtes : insensible aux relances de note)
inline double level (const juce::AudioBuffer<float>& b, double f)
{
    const int W = 4096;
    const double w = juce::MathConstants<double>::twoPi * f / 48000.0, c = 2.0 * std::cos (w);
    double sum = 0.0;
    int count = 0;
    for (int start = 0; start + W <= b.getNumSamples(); start += W, ++count)
    {
        double s1 = 0.0, s2 = 0.0;
        for (int i = 0; i < W; ++i)
        {
            const double hann = 0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * i / W);
            const double s = hann * b.getSample (0, start + i) + c * s1 - s2;
            s2 = s1;
            s1 = s;
        }
        sum += 4.0 * std::sqrt (juce::jmax (0.0, s1 * s1 + s2 * s2 - c * s1 * s2)) / W;
    }
    return count > 0 ? sum / count : 0.0;
}

struct Rig
{
    Rig() : proc (createPluginFilter()), lh (dynamic_cast<LocalHeartProcessor&> (*proc))
    {
        proc->setPlayHead (&head);
        proc->setPlayConfigDetails (0, 2, 48000.0, 512);
        proc->prepareToPlay (48000.0, 512);
    }

    /** Joue 'beats' temps depuis le début du morceau ; garde le son de la 2e moitié. */
    juce::AudioBuffer<float> play (double beats, const std::function<void()>& pump)
    {
        juce::AudioBuffer<float> buf (2, 512);
        juce::MidiBuffer midi;
        head.playing = false;
        for (int i = 0; i < 400; ++i) { proc->processBlock (buf, midi); if (i % 40 == 0) pump(); }   // les queues s'éteignent
        head.playing = true;
        head.ppq = 0.0;
        const int blocks = (int) (beats * 24000.0 / 512.0);
        juce::AudioBuffer<float> out (2, (blocks - blocks / 2) * 512);
        for (int i = 0; i < blocks; ++i)
        {
            proc->processBlock (buf, midi);
            head.ppq += 512.0 / 24000.0;
            if (i >= blocks / 2)
                for (int c = 0; c < 2; ++c) out.copyFrom (c, (i - blocks / 2) * 512, buf, c, 0, 512);
        }
        head.playing = false;
        return out;
    }

    void note (int pitch, double start, double len)
    {
        lh::Note n;
        n.id = lh.getSession().newId();
        n.pitch = pitch;
        n.start = start;
        n.len = len;
        lh.setNote (n);
    }

    Head head;
    std::unique_ptr<juce::AudioProcessor> proc;
    LocalHeartProcessor& lh;
};

inline int run (const std::function<void()>& pumpOnce)
{
    auto pump = [&] { for (int i = 0; i < 12; ++i) pumpOnce(); };
    const int A = 57, B = 64, C = 71;             // trois pistes, trois hauteurs
    const double on = 0.02, off = 0.002;
    auto r = std::make_unique<Rig>();
    auto& s = r->lh.getSession();

    auto longNotes = [&] (int pitch, double beats) { for (double b = 0.0; b < beats; b += 1.0) r->note (pitch, b, 0.95); };
    // Un pattern a une seule longueur (celle de la piste la plus longue), comme dans FL : la basse remplit 8 temps
    r->lh.openTrack ("Basse"); r->lh.setLoopBeats (8);  longNotes (A, 8);
    r->lh.openTrack ("Pad");   r->lh.setLoopBeats (8);  longNotes (B, 8);
    r->lh.openTrack ("Lead");  r->lh.setLoopBeats (16); longNotes (C, 16);
    pump();
    check (r->lh.getNumEngines() == 3, "un moteur par piste : " + juce::String (r->lh.getNumEngines()));

    auto levels = [&] (const juce::AudioBuffer<float>& b) { return std::array<double, 3> { level (b, hz (A)), level (b, hz (B)), level (b, hz (C)) }; };
    auto show = [] (const std::array<double, 3>& l) { return " (" + juce::String (l[0], 4) + " / " + juce::String (l[1], 4) + " / " + juce::String (l[2], 4) + ")"; };

    auto all = levels (r->play (8, pump));
    check (all[0] > on && all[1] > on && all[2] > on, "Play : les 3 pistes s'entendent ensemble" + show (all));

    r->lh.openTrack ("Pad");
    auto l = levels (r->play (8, pump));
    check (l[0] > on && l[1] > on && l[2] > on, "en ouvrant une autre piste aussi" + show (l));

    s.toggleSolo ("Pad", true); pump();
    l = levels (r->play (8, pump));
    check (l[0] < off && l[1] > on && l[2] < off, "solo : une seule piste" + show (l));
    s.toggleSolo ("Basse", false); pump();
    l = levels (r->play (8, pump));
    check (l[0] > on && l[1] > on && l[2] < off, "deux solos a la fois" + show (l));
    s.playAll(); s.setMuted ("Basse", true); pump();
    l = levels (r->play (8, pump));
    check (l[0] < off && l[1] > on && l[2] > on, "mute" + show (l));
    s.playAll(); pump();
    l = levels (r->play (8, pump));
    check (std::abs (l[0] - all[0]) < 0.1 * all[0] && l[1] > on && l[2] > on, "tout remettre" + show (l));

    // Piste coupée : une note essayée s'entend quand même
    s.toggleSolo ("Basse", true); pump();
    {
        juce::AudioBuffer<float> buf (2, 512), cap (2, 512 * 20);
        juce::MidiBuffer midi;
        r->play (1, pump);
        for (int i = 0; i < 400; ++i) r->proc->processBlock (buf, midi);
        r->lh.auditionNote (84);
        for (int i = 0; i < 20; ++i) { r->proc->processBlock (buf, midi); cap.copyFrom (0, i * 512, buf, 0, 0, 512); }
        check (level (cap, hz (84)) > 0.01, "note essayee sur une piste coupee : on l'entend");
    }
    s.playAll(); pump();

    // Zone de boucle : toutes les pistes restent dans la zone
    r->lh.openTrack ("Lead");
    r->note (87, 8.0, 0.9);                        // hors de la zone : ne doit pas s'entendre
    r->lh.setRegion (4.0, 4.0, true); pump();
    auto reg = r->play (12, pump);
    l = levels (reg);
    check (l[0] > on && l[1] > on && l[2] > on && level (reg, hz (87)) < off, "zone de boucle : commune a toutes les pistes" + show (l));
    r->lh.setRegion (4.0, 4.0, false); pump();

    // Renommer : pas de doublon
    r->lh.setTrackId ("Lead 2"); pump();
    auto ren = levels (r->play (8, pump));
    check (r->lh.getNumEngines() == 3 && s.getTrack ("Lead") == nullptr && std::abs (ren[2] - all[2]) < 0.1 * all[2], "renommer une piste : elle ne joue pas en double" + show (ren));

    // Deux instances dans le même FL : chaque piste ne sort que d'une seule
    {
        Rig second;
        second.lh.openTrack ("Pad"); pump();
        auto a = levels (r->play (8, pump)), b = levels (second.play (8, pump));
        check (a[0] > on && a[1] < off && a[2] > on && b[0] < off && b[1] > on && b[2] < off, "2 instances : chacune ses pistes, aucun doublon" + show (a) + show (b));
    }
    pump();
    l = levels (r->play (8, pump));
    check (l[0] > on && l[1] > on && l[2] > on, "2e instance retiree : la 1re reprend sa piste" + show (l));

    // Projet FL enregistré puis rouvert
    s.setMuted ("Basse", true);
    juce::MemoryBlock state;
    r->proc->getStateInformation (state);
    r.reset();                                     // dernière instance partie : la session aussi
    r = std::make_unique<Rig>();
    r->proc->setStateInformation (state.getData(), (int) state.getSize()); pump();
    auto& s2 = r->lh.getSession();
    check (r->lh.getNumEngines() == 3 && r->lh.getTrackId() == "Lead 2" && s2.isMuted ("Basse"), "projet rouvert : les 3 pistes et le mute sont la");
    s2.playAll(); pump();
    l = levels (r->play (8, pump));
    check (l[0] > on && l[1] > on && l[2] > on, "projet rouvert : tout joue" + show (l));

    // Glisser vers FL : le .mid relu contient les mêmes notes
    {
        auto f = juce::File::createTempFile (".mid");
        auto* t = s2.getTrack ("Pad");
        lh::MidiItem item;
        juce::String err;
        const bool ok = t != nullptr && lh::exportMidiFile (f, { *t }) && lh::importMidiFile (f, item, err);
        check (ok && item.notes.size() == t->notes.size() && item.beats == 8.0 && item.notes[1].pitch == B && std::abs (item.notes[1].start - 1.0) < 0.01,
               "piste exportee en MIDI : " + juce::String ((int) item.notes.size()) + " notes");
        f.deleteFile();
    }

    // Supprimer la piste ouverte
    s2.deleteTrack ("Lead 2"); pump();
    l = levels (r->play (8, pump));
    check (r->lh.getTrackId() != "Lead 2" && r->lh.getNumEngines() == 2 && l[2] < off && l[0] > on, "supprimer la piste ouverte : on passe sur une autre" + show (l));

    // Son en direct compressé : fidèle à l'original
    {
        lh::adpcm::Channel c[2];
        std::vector<float> in (4800), gl, gr;
        for (size_t i = 0; i < in.size(); ++i) in[i] = 0.5f * (float) std::sin (i * 0.0576);
        juce::MemoryBlock mb;
        lh::adpcm::encode (c, in.data(), in.data(), 2400, mb);
        lh::adpcm::encode (c, in.data() + 2400, in.data() + 2400, 2400, mb);
        const int n = lh::adpcm::decode (mb.getData(), mb.getSize(), gl, gr);
        double err = 0.0;
        for (int i = 0; i < n; ++i) err = juce::jmax (err, (double) std::abs (gl[(size_t) i] - in[(size_t) (2400 + i)]));
        check (n == 2400 && err < 0.02, "son en direct compresse : ecart max " + juce::String (err, 4));
    }

    std::cout << (failures == 0 ? "PISTES : tout est OK" : "PISTES : " + std::to_string (failures) + " echec(s)") << std::endl;
    return failures == 0 ? 0 : 1;
}
} // namespace mixtest
