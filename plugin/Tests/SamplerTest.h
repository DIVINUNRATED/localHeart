#pragma once
// --studio-test, partie sampler : la fenêtre du channel (double-clic dans le channel rack) et tout ce qu'elle règle
#include "../Source/Sampler.h"

namespace studiotest
{
template <class T> T* childNamed (juce::Component& c, const juce::String& name)
{
    for (auto* k : c.getChildren())
    {
        if (auto* t = dynamic_cast<T*> (k))
        {
            if (auto* b = dynamic_cast<juce::Button*> (k); b != nullptr && b->getButtonText() == name) return t;
            if (k->getName() == name) return t;
        }
        if (auto* t = childNamed<T> (*k, name)) return t;
    }
    return nullptr;
}

/** Sample de test : 0,1 s de silence puis 0,5 s de sinus 440 Hz (gauche 0,5 + DC 0,1, droite 0,25), 48 kHz */
inline juce::File makeTestSample()
{
    auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("lh-sampler-test").getChildFile ("Snare test.wav");
    f.getParentDirectory().createDirectory();
    f.deleteFile();
    juce::AudioBuffer<float> b (2, 28800);
    b.clear();
    for (int i = 4800; i < 28800; ++i)
    {
        const float s = (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * (i - 4800) / 48000.0);
        b.setSample (0, i, 0.5f * s + 0.1f);
        b.setSample (1, i, 0.25f * s);
    }
    std::unique_ptr<juce::OutputStream> os (new juce::FileOutputStream (f));
    auto w = juce::WavAudioFormat().createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (48000.0).withNumChannels (2).withBitsPerSample (24));
    w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    w.reset();
    return f;
}

inline double hzOf (const juce::AudioBuffer<float>& a, int ch, int from, int to, double rate)
{
    int crossings = 0;
    float mean = 0.0f;
    for (int i = from; i < to; ++i) mean += a.getSample (ch, i);
    mean /= (float) juce::jmax (1, to - from);
    for (int i = from + 1; i < to; ++i) if ((a.getSample (ch, i - 1) < mean) != (a.getSample (ch, i) < mean)) ++crossings;
    return crossings / 2.0 / ((to - from) / rate);
}

/** Joue une note sur un sampler (48 kHz) : tenue 'hold' s, rendu 'total' s */
inline juce::AudioBuffer<float> playNote (juce::AudioPluginInstance& inst, int note, float vel, double hold, double total,
                                          std::vector<std::pair<int, int>> extraOn = {})
{
    inst.prepareToPlay (48000.0, 512);
    const int n = (int) (total * 48000.0), off = (int) (hold * 48000.0);
    juce::AudioBuffer<float> out (2, n), buf (2, 512);
    for (int at = 0; at < n; at += 512)
    {
        juce::MidiBuffer m;
        if (at == 0) m.addEvent (juce::MidiMessage::noteOn (1, note, vel), 0);
        for (auto& [pos, nn] : extraOn) if (pos >= at && pos < at + 512) m.addEvent (juce::MidiMessage::noteOn (1, nn, vel), pos - at);
        if (off >= at && off < at + 512) m.addEvent (juce::MidiMessage::noteOff (1, note), off - at);
        inst.processBlock (buf, m);
        for (int c = 0; c < 2; ++c) out.copyFrom (c, at, buf, c, 0, juce::jmin (512, n - at));
    }
    return out;
}

/** Durée (s) pendant laquelle ça sonne (au-dessus de -50 dB) */
inline double soundingFor (const juce::AudioBuffer<float>& a)
{
    int last = 0;
    for (int i = 0; i < a.getNumSamples(); ++i) if (std::abs (a.getSample (0, i)) > 0.003f) last = i;
    return last / 48000.0;
}

inline void sampler (mixtest::Rig& r, LocalHeartEditor& ed, const std::function<void()>& pump)
{
    auto& p = r.lh;
    auto& s = p.getSession();
    juce::String err;
    const auto file = makeTestSample();
    const auto track = p.addSampleTrack (file, err);
    check (track.isNotEmpty(), "sampler : piste creee depuis un fichier (" + track + err + ")");
    int slot = -1;
    if (auto* t = s.getTrack (track))
        for (int i = 0; i < lh::kNumSlots; ++i) if (t->slots[(size_t) i].used) { slot = i; break; }
    // Attendre le moteur et le sample décodé
    lh::builtin::SamplerAccess* smp = nullptr;
    for (int k = 0; k < 300 && (smp == nullptr || smp->ready() == nullptr); ++k)
    {
        pump();
        p.openTrack (track);
        smp = slot >= 0 ? lh::builtin::asSampler (p.open().getInstance (slot)) : nullptr;
        juce::Thread::sleep (5);
    }
    check (smp != nullptr && smp->ready() != nullptr && smp->getTrackName() == track, "sampler : le sampler connait sa piste et son sample");
    if (smp == nullptr || smp->ready() == nullptr) return;
    auto* inst = p.open().getInstance (slot);

    // Double-clic sur le nom de la piste dans le channel rack -> la fenêtre du sampler
    ed.showWindow ("rack");
    pump();
    auto& rack = ed.getChannelRack();
    if (rack.onOpenInstrument) rack.onOpenInstrument (track);
    pump();
    auto* win = p.open().getPluginWindow (slot);
    auto* view = win != nullptr ? dynamic_cast<lh::builtin::SamplerViewAccess*> (win->getContentComponent()) : nullptr;
    check (view != nullptr && win->isShowing(), "sampler : double-clic sur le channel -> fenetre du sampler");
    if (view == nullptr) return;
    auto& vc = *win->getContentComponent();
    snapshot (vc, "LH_SAMPLER_SNAPSHOT");

    // En-tête : le channel partagé
    auto* vol = childNamed<juce::Slider> (vc, "VOL");
    auto* pan = childNamed<juce::Slider> (vc, "PAN");
    auto* pitch = childNamed<juce::Slider> (vc, "PITCH");
    if (vol != nullptr && pan != nullptr && pitch != nullptr)
    {
        vol->setValue (0.6, juce::sendNotificationSync);
        pan->setValue (-0.4, juce::sendNotificationSync);
        pitch->setValue (5.0, juce::sendNotificationSync);
        pump();
        auto* t = s.getTrack (track);
        check (t != nullptr && std::abs (t->chVol - 0.6f) < 0.01f && std::abs (t->chPan + 0.4f) < 0.01f && std::abs (t->chPitch - 5.0f) < 0.01f,
               "sampler : VOL, PAN, PITCH de l'en-tete reglent le channel (partage)");
    }
    else check (false, "sampler : potards VOL / PAN / PITCH trouves");
    if (auto* on = childNamed<juce::Button> (vc, "ON"))
    {
        on->triggerClick();
        pump();
        check (s.isMuted (track), "sampler : ON eteint le channel");
        on->triggerClick();
        pump();
        check (! s.isMuted (track), "sampler : ON le rallume");
    }
    const int ins = p.mixAddInsert();
    pump();
    view->setInsert (ins);
    pump();
    check (s.getTrack (track) != nullptr && s.getTrack (track)->insert == ins, "sampler : TRACK envoie le channel dans l'insert " + juce::String (ins));

    auto waitReady = [&]
    {
        smp->prepareNow();                           // le réglage vient de changer : le calcul part tout de suite
        for (int k = 0; k < 400 && smp->isPreparing(); ++k) { pump(); juce::Thread::sleep (5); }
    };
    auto setKnob = [&] (const juce::String& name, double v)
    {
        auto* k = childNamed<juce::Slider> (vc, name);
        if (k == nullptr) { check (false, "sampler : potard " + name + " trouve"); return; }
        k->setValue (v, juce::sendNotificationSync);
    };
    auto setToggle = [&] (const juce::String& name, bool on)
    {
        auto* b = childNamed<juce::ToggleButton> (vc, name);
        if (b == nullptr) { check (false, "sampler : case " + name + " trouvee"); return; }
        if (b->getToggleState() != on) b->triggerClick();
        pump();
    };
    auto setCombo = [&] (const juce::String& name, int id)
    {
        if (auto* c = childNamed<juce::ComboBox> (vc, name)) c->setSelectedId (id, juce::sendNotificationSync);
        else check (false, "sampler : menu " + name + " trouve");
    };
    const auto orig = smp->ready();
    const int N0 = orig->audio.getNumSamples();
    check (N0 == 28800, "sampler : sample tel quel (" + juce::String (N0) + ")");

    // Effets calculés, un par un, réglés depuis la fenêtre
    setKnob ("TRIM", 0.5);
    waitReady();
    auto rd = smp->ready();
    check (std::abs (rd->audio.getNumSamples() - 24000) < 20, "sampler : TRIM coupe le silence du debut (" + juce::String (rd->audio.getNumSamples()) + ")");
    setToggle ("Retirer le DC", true);
    waitReady();
    {
        rd = smp->ready();
        double m = 0.0;
        for (int i = 0; i < rd->audio.getNumSamples(); ++i) m += rd->audio.getSample (0, i);
        m /= rd->audio.getNumSamples();
        check (std::abs (m) < 0.003, "sampler : Retirer le DC (moyenne " + juce::String (m, 4) + ")");
    }
    setToggle ("Normaliser", true);
    waitReady();
    check (std::abs (smp->ready()->audio.getMagnitude (0, smp->ready()->audio.getNumSamples()) - 1.0f) < 0.001f, "sampler : Normaliser (crete 1)");
    setToggle ("Normaliser", false);
    setToggle ("Retirer le DC", false);
    waitReady();
    const auto trimmed = smp->ready();
    const int NT = trimmed->audio.getNumSamples();
    setToggle ("Inverser", true);
    waitReady();
    check (std::abs (smp->ready()->audio.getSample (0, 0) - trimmed->audio.getSample (0, NT - 1)) < 1.0e-6f, "sampler : Inverser (a l'envers)");
    setToggle ("Inverser", false);
    setToggle ("Inverser la phase", true);
    waitReady();
    check (std::abs (smp->ready()->audio.getSample (0, 100) + trimmed->audio.getSample (0, 100)) < 1.0e-6f, "sampler : Inverser la phase");
    setToggle ("Inverser la phase", false);
    setToggle (juce::String::fromUTF8 ("Échanger G / D"), true);
    waitReady();
    check (std::abs (smp->ready()->audio.getSample (0, 100) - trimmed->audio.getSample (1, 100)) < 1.0e-6f, "sampler : Echanger G / D");
    setToggle (juce::String::fromUTF8 ("Échanger G / D"), false);
    setToggle (juce::String::fromUTF8 ("Fondu stéréo"), true);
    waitReady();
    {
        const auto& a = smp->ready()->audio;
        const int n = a.getNumSamples();
        check (a.getMagnitude (1, 0, 400) < 0.05f && a.getMagnitude (0, n - 400, 400) < 0.05f && a.getMagnitude (0, 0, 400) > 0.2f
               && a.getMagnitude (1, n - 400, 400) > 0.2f,
               "sampler : Fondu stereo (de gauche a droite)");
    }
    setToggle (juce::String::fromUTF8 ("Fondu stéréo"), false);
    setKnob ("SMP START", 0.5);
    setKnob ("LENGTH", 0.5);
    waitReady();
    check (std::abs (smp->ready()->audio.getNumSamples() - NT / 4) < 4, "sampler : SMP START + LENGTH (" + juce::String (smp->ready()->audio.getNumSamples()) + ")");
    setKnob ("SMP START", 0.0);
    setKnob ("LENGTH", 1.0);
    setKnob ("IN", 0.5);
    setKnob ("OUT", 0.25);
    waitReady();
    {
        const auto& a = smp->ready()->audio;
        const int n = a.getNumSamples();
        check (a.getMagnitude (0, 0, 200) < 0.01f && a.getMagnitude (0, n - 100, 100) < 0.01f && a.getMagnitude (0, n / 2, 400) > 0.4f,
               "sampler : fondus IN et OUT");
    }
    setKnob ("IN", 0.0);
    setKnob ("OUT", 0.0);

    // Time stretching : étirer en gardant la hauteur
    setCombo ("Mode", 2);
    setKnob ("MUL", 2.0);
    waitReady();
    {
        const auto& a = smp->ready()->audio;
        const double hz = hzOf (a, 1, 2000, a.getNumSamples() - 2000, 48000.0);
        check (std::abs (a.getNumSamples() - 2 * NT) < NT / 50 && std::abs (hz - 440.0) < 10.0,
               "sampler : MUL x2 en mode Etirer -> 2 fois plus long, meme hauteur (" + juce::String (hz, 1) + " Hz)");
    }
    setKnob ("MUL", 1.0);
    setKnob ("STRETCH PITCH", 12.0);
    waitReady();
    {
        const auto& a = smp->ready()->audio;
        const double hz = hzOf (a, 1, 2000, a.getNumSamples() - 2000, 48000.0);
        check (std::abs (a.getNumSamples() - NT) < NT / 50 && std::abs (hz - 880.0) < 20.0,
               "sampler : PITCH +12 en mode Etirer -> une octave plus haut, meme duree (" + juce::String (hz, 1) + " Hz)");
    }
    setKnob ("STRETCH PITCH", 0.0);
    setCombo ("Mode", 1);
    setToggle ("Boucle", true);
    setKnob ("CROSSFADE", 0.5);
    waitReady();
    check (smp->ready()->loopStart > 1000, "sampler : CROSSFADE de boucle (la boucle repart apres le fondu : " + juce::String (smp->ready()->loopStart) + ")");
    setKnob ("CROSSFADE", 0.0);
    setToggle ("Boucle", false);
    waitReady();

    // Lecture : un sampler à part, réglé comme celui de la fenêtre (même état), pour écouter
    auto solo = lh::builtin::create ("sampler");
    auto copyState = [&]
    {
        juce::MemoryBlock mb;
        inst->getStateInformation (mb);
        solo->setStateInformation (mb.getData(), (int) mb.getSize());
        auto* sa = lh::builtin::asSampler (solo.get());
        sa->prepareNow();
        for (int k = 0; k < 400 && (sa->ready() == nullptr || sa->isPreparing()); ++k) { pump(); juce::Thread::sleep (5); }
    };
    copyState();
    const auto base = playNote (*solo, 60, 1.0f, 2.0, 2.0);
    const double baseLen = soundingFor (base);
    check (std::abs (baseLen - 0.5) < 0.02 && std::abs (hzOf (base, 1, 1000, 20000, 48000.0) - 440.0) < 5.0,
           "sampler : note de base -> le sample tel quel (" + juce::String (baseLen, 3) + " s)");
    setKnob ("MUL", 2.0);
    copyState();
    {
        const auto a = playNote (*solo, 60, 1.0f, 2.0, 2.0);
        check (std::abs (soundingFor (a) - 1.0) < 0.03 && std::abs (hzOf (a, 1, 1000, 40000, 48000.0) - 220.0) < 4.0,
               "sampler : MUL x2 en Resample -> 2 fois plus long et une octave plus bas");
    }
    setKnob ("MUL", 1.0);
    setKnob ("TIME", 2.0);
    copyState();
    check (std::abs (soundingFor (playNote (*solo, 60, 1.0f, 3.0, 3.0)) - 1.0) < 0.03, "sampler : TIME 2 temps a 120 BPM -> dure 1 s");
    setKnob ("TIME", 0.0);
    setKnob (juce::String::fromUTF8 ("DÉBUT"), 0.5);
    copyState();
    check (std::abs (soundingFor (playNote (*solo, 60, 1.0f, 2.0, 2.0)) - 0.25) < 0.02, "sampler : DEBUT a 50 % -> joue la 2e moitie");
    setToggle ("Boucle", true);
    copyState();
    {
        const auto a = playNote (*solo, 60, 1.0f, 1.8, 2.2);
        check (a.getMagnitude (1, (int) (1.5 * 48000), 2000) > 0.2f, "sampler : Boucle -> ca sonne tant que la note est tenue");
    }
    setToggle ("Aller-retour", true);
    copyState();
    check (playNote (*solo, 60, 1.0f, 1.8, 2.2).getMagnitude (1, (int) (1.5 * 48000), 2000) > 0.2f, "sampler : Boucle aller-retour");
    setToggle ("Aller-retour", false);
    setToggle ("Boucle", false);
    setKnob (juce::String::fromUTF8 ("DÉBUT"), 0.0);

    // Anti-clic : le sample finit sur le DC de 0,1 (la gauche) : sans anti-clic, la fin claque
    auto endClick = [&]
    {
        const auto a = playNote (*solo, 60, 1.0f, 1.0, 1.0);
        int last = 0;
        for (int i = 0; i < a.getNumSamples(); ++i) if (std::abs (a.getSample (0, i)) > 1.0e-6f) last = i;
        return a.getMagnitude (0, juce::jmax (0, last - 8), 9);
    };
    setCombo ("Anti-clic", 1);
    copyState();
    const float clickNone = endClick();
    setCombo ("Anti-clic", 4);
    copyState();
    const float clickSoft = endClick();
    check (clickNone > 0.05f && clickSoft < 0.01f, "sampler : anti-clic Doux -> pas de claquement a la fin du sample ("
           + juce::String (clickNone, 3) + " -> " + juce::String (clickSoft, 4) + ")");
    setCombo ("Anti-clic", 3);

    // Enveloppe, filtre, vélocité, polyphonie, one-shot
    view->setTab (1);
    pump();
    setKnob ("SUS", 0.0);
    setKnob ("DEC", 30.0);
    copyState();
    {
        const auto a = playNote (*solo, 60, 1.0f, 0.45, 0.5);
        check (a.getMagnitude (0, (int) (0.3 * 48000), 2000) < 0.01f, "sampler : DEC 30 ms + SUS 0 -> s'eteint meme note tenue");
    }
    setKnob ("SUS", 1.0);
    setKnob ("DEC", 300.0);
    setCombo ("Filtre", 2);
    setKnob ("COUPURE", 150.0);
    copyState();
    {
        const auto a = playNote (*solo, 60, 1.0f, 0.4, 0.4);
        const float rFilt = a.getRMSLevel (1, 2000, 10000), rBase = base.getRMSLevel (1, 2000, 10000);
        check (rFilt < rBase * 0.25f, "sampler : filtre passe-bas 150 Hz sur un 440 Hz (" + juce::String (rFilt / rBase, 3) + ")");
    }
    setCombo ("Filtre", 1);
    setKnob (juce::String::fromUTF8 ("VÉLOCITÉ"), 1.0);
    copyState();
    {
        const float soft = playNote (*solo, 60, 0.5f, 0.4, 0.4).getRMSLevel (1, 2000, 10000), loud = base.getRMSLevel (1, 2000, 10000);
        check (std::abs (soft / loud - 0.5f) < 0.06f, "sampler : velocite 0,5 -> moitie du volume (" + juce::String (soft / loud, 3) + ")");
    }
    view->setTab (2);
    pump();
    {
        copyState();
        // 2e note une période plus tard (109 échantillons à 440 Hz) : en phase, les deux s'ajoutent
        const float two = playNote (*solo, 60, 1.0f, 0.4, 0.4, { { 109, 60 } }).getMagnitude (1, 4000, 4000);
        if (auto* poly = childNamed<juce::Slider> (vc, "Polyphonie")) poly->setValue (1.0, juce::sendNotificationSync);
        copyState();
        const float one = playNote (*solo, 60, 1.0f, 0.4, 0.4, { { 109, 60 } }).getMagnitude (1, 4000, 4000);
        check (two > 0.4f && one < 0.27f, "sampler : polyphonie 1 -> la 2e note coupe la 1re (" + juce::String (two, 3) + " -> " + juce::String (one, 3) + ")");
        if (auto* poly = childNamed<juce::Slider> (vc, "Polyphonie")) poly->setValue (24.0, juce::sendNotificationSync);
    }
    setToggle (juce::String::fromUTF8 ("One-shot : joue tout le sample, même sur une note courte"), true);
    copyState();
    check (std::abs (soundingFor (playNote (*solo, 60, 1.0f, 0.05, 1.0)) - 0.5) < 0.02, "sampler : one-shot -> joue tout malgre une note courte");
    setToggle (juce::String::fromUTF8 ("One-shot : joue tout le sample, même sur une note courte"), false);
    setKnob ("REL", 5.0);
    copyState();
    check (soundingFor (playNote (*solo, 60, 1.0f, 0.05, 1.0)) < 0.3, "sampler : sans one-shot -> s'arrete au relachement");

    // Les réglages partent avec l'état de la piste (pour la room) : un TRIM réglé ici se retrouve dans l'état du slot
    view->setTab (0);
    pump();
    p.open().pushFullState (slot);
    {
        juce::MemoryBlock mb;
        mb.fromBase64Encoding (s.getTrack (track)->slots[(size_t) slot].state);
        auto x = juce::AudioProcessor::getXmlFromBinary (mb.getData(), (int) mb.getSize());
        check (x != nullptr && std::abs (x->getDoubleAttribute ("trim") - 0.5) < 0.01, "sampler : les reglages sont dans l'etat partage de la piste");
    }
    win->closeButtonPressed();
    pump();
}
}
