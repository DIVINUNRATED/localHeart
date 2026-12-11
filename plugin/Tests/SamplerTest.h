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

    using controltest::gesture;
    auto u8s = [] (const char* t) { return juce::String::fromUTF8 (t); };
    // En-tête : le channel partagé (ON, PAN, VOL, PITCH + RANGE, TRACK)
    auto* rangeC = childNamed<juce::Component> (vc, "RANGE");
    check (rangeC != nullptr, "sampler : afficheur RANGE");
    if (rangeC != nullptr)
    {
        // glisser vers le haut : l'étendue du PITCH grandit (2 -> 12)
        const auto c = rangeC->getLocalBounds().getCentre();
        gesture (*rangeC, { c, c.translated (0, -30), c.translated (0, -60) });
        pump();
        auto* pk = childNamed<juce::Slider> (vc, "PITCH");
        check (pk != nullptr && std::abs (pk->getMaximum() - 12.0) < 0.01, "sampler : RANGE glisse a la souris -> PITCH va de -12 a +12 ("
               + juce::String (pk != nullptr ? pk->getMaximum() : 0.0) + ")");
    }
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
        vol->setValue (1.0, juce::sendNotificationSync);
        pan->setValue (0.0, juce::sendNotificationSync);
        pump();
    }
    else check (false, "sampler : potards VOL / PAN / PITCH trouves");
    if (auto* on = childNamed<juce::Button> (vc, "ON"))
    {
        on->triggerClick();
        pump();
        check (s.isMuted (track), "sampler : la LED ON eteint le channel");
        on->triggerClick();
        pump();
        check (! s.isMuted (track), "sampler : la LED ON le rallume");
    }
    else check (false, "sampler : LED ON trouvee");
    const int ins = p.mixAddInsert();
    pump();
    view->setInsert (ins);
    pump();
    check (s.getTrack (track) != nullptr && s.getTrack (track)->insert == ins, "sampler : TRACK envoie le channel dans l'insert " + juce::String (ins));
    if (auto* tl = childNamed<juce::Component> (vc, "TRACK"))
    {
        const auto c = tl->getLocalBounds().getCentre();
        gesture (*tl, { c, c.translated (0, 10), c.translated (0, 20) });          // glisser vers le bas : l'insert d'avant (Master)
        pump();
        check (s.getTrack (track)->insert != ins, "sampler : TRACK glisse a la souris -> change d'insert");
        view->setInsert (ins);
        pump();
    }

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
    setToggle (u8s ("Échanger G / D"), true);
    waitReady();
    check (std::abs (smp->ready()->audio.getSample (0, 100) - trimmed->audio.getSample (1, 100)) < 1.0e-6f, "sampler : Echanger G / D");
    setToggle (u8s ("Échanger G / D"), false);
    setToggle (u8s ("Fondu stéréo"), true);
    waitReady();
    {
        const auto& a = smp->ready()->audio;
        const int n = a.getNumSamples();
        check (a.getMagnitude (1, 0, 400) < 0.05f && a.getMagnitude (0, n - 400, 400) < 0.05f && a.getMagnitude (0, 0, 400) > 0.2f
               && a.getMagnitude (1, n - 400, 400) > 0.2f,
               "sampler : Fondu stereo (de gauche a droite)");
    }
    setToggle (u8s ("Fondu stéréo"), false);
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

    // Points de boucle START / END (et le fondu enchaîné)
    setToggle ("Utiliser les points de boucle", true);
    setKnob (u8s ("BOUCLE DÉBUT"), 0.25);
    setKnob ("BOUCLE FIN", 0.5);
    waitReady();
    check (std::abs (smp->ready()->loopStart - (int) (0.25 * (NT - 1))) <= 2 && std::abs (smp->ready()->loopEnd - (int) (0.5 * (NT - 1))) <= 2,
           "sampler : boucle START 25 % / END 50 % (" + juce::String (smp->ready()->loopStart) + " -> " + juce::String (smp->ready()->loopEnd) + ")");
    setKnob ("CROSSFADE", 0.5);
    waitReady();
    check (smp->ready()->loopStart > (int) (0.25 * NT) + 500 && smp->ready()->loopEnd <= (int) (0.5 * NT) + 2,
           "sampler : CROSSFADE de boucle (la boucle repart apres le fondu : " + juce::String (smp->ready()->loopStart) + ")");
    setKnob ("CROSSFADE", 0.0);

    // Forme d'onde : les marqueurs se déplacent à la souris
    if (auto* wv = childNamed<juce::Component> (vc, juce::String::fromUTF8 ("Forme d'onde")))
    {
        const int w = wv->getWidth(), y = 30;
        gesture (*wv, { { (int) (0.5 * w), y }, { (int) (0.62 * w), y }, { (int) (0.75 * w), y } });      // FIN : 50 % -> 75 %
        pump();
        auto* le = childNamed<juce::Slider> (vc, "BOUCLE FIN");
        check (le != nullptr && std::abs (le->getValue() - 0.75) < 0.02, "sampler : marqueur FIN de boucle glisse a la souris ("
               + juce::String (le != nullptr ? le->getValue() : 0.0, 3) + ")");
        gesture (*wv, { { 1, y }, { (int) (0.2 * w), y }, { (int) (0.4 * w), y } });                       // START : 0 -> 40 %
        pump();
        auto* sk = childNamed<juce::Slider> (vc, u8s ("DÉBUT"));
        check (sk != nullptr && std::abs (sk->getValue() - 0.4) < 0.02, "sampler : marqueur START glisse a la souris ("
               + juce::String (sk != nullptr ? sk->getValue() : 0.0, 3) + ")");
        setKnob (u8s ("DÉBUT"), 0.0);
        setKnob ("BOUCLE FIN", 0.5);
    }
    else check (false, "sampler : forme d'onde trouvee");
    setToggle ("Utiliser les points de boucle", false);
    setKnob (u8s ("BOUCLE DÉBUT"), 0.0);
    setKnob ("BOUCLE FIN", 1.0);
    waitReady();

    // Lecture : un sampler à part, réglé comme celui de la fenêtre (même état), pour écouter
    auto solo = lh::builtin::create ("sampler");
    mixtest::Head head;
    head.playing = false;
    solo->setPlayHead (&head);
    auto copyState = [&]
    {
        juce::MemoryBlock mb;
        inst->getStateInformation (mb);
        solo->setStateInformation (mb.getData(), (int) mb.getSize());
        auto* sa = lh::builtin::asSampler (solo.get());
        sa->prepareNow();
        for (int k = 0; k < 400 && (sa->ready() == nullptr || sa->isPreparing()); ++k) { pump(); juce::Thread::sleep (5); }
    };
    auto rmsAt = [] (const juce::AudioBuffer<float>& a, int ch, double t0, double t1) { return a.getRMSLevel (ch, (int) (t0 * 48000), (int) ((t1 - t0) * 48000)); };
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
    setKnob (u8s ("DÉBUT"), 0.5);
    copyState();
    check (std::abs (soundingFor (playNote (*solo, 60, 1.0f, 2.0, 2.0)) - 0.25) < 0.02, "sampler : START OFFSET a 50 % -> joue la 2e moitie");
    setKnob (u8s ("DÉBUT"), 0.0);
    setToggle ("Utiliser les points de boucle", true);
    setKnob (u8s ("BOUCLE DÉBUT"), 0.25);
    setKnob ("BOUCLE FIN", 0.5);
    copyState();
    {
        auto* sa = lh::builtin::asSampler (solo.get());
        const auto a = playNote (*solo, 60, 1.0f, 1.8, 1.6);
        const float posNow = sa->playPosition();
        check (a.getMagnitude (1, (int) (1.5 * 48000), 2000) > 0.2f && posNow >= 0.24f && posNow <= 0.51f,
               "sampler : boucle START / END -> ca sonne tant que la note est tenue, entre les 2 points (" + juce::String (posNow, 3) + ")");
    }
    setToggle ("Boucle aller-retour", true);
    copyState();
    check (playNote (*solo, 60, 1.0f, 1.8, 2.2).getMagnitude (1, (int) (1.5 * 48000), 2000) > 0.2f, "sampler : boucle aller-retour");
    setToggle ("Boucle aller-retour", false);
    setToggle ("Utiliser les points de boucle", false);
    setKnob (u8s ("BOUCLE DÉBUT"), 0.0);
    setKnob ("BOUCLE FIN", 1.0);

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
    setCombo ("Anti-clic", 5);
    copyState();
    const float clickSoft = endClick();
    check (clickNone > 0.05f && clickSoft < 0.01f, "sampler : anti-clic Doux -> pas de claquement a la fin du sample ("
           + juce::String (clickNone, 3) + " -> " + juce::String (clickSoft, 4) + ")");
    // « sans débord » : rejouer la même note coupe la précédente ; « débord » : elles s'ajoutent
    {
        setCombo ("Anti-clic", 4);
        copyState();
        const float bleed = playNote (*solo, 60, 1.0f, 0.4, 0.4, { { 109, 60 } }).getMagnitude (1, 4000, 4000);
        setCombo ("Anti-clic", 2);
        copyState();
        const float noBleed = playNote (*solo, 60, 1.0f, 0.4, 0.4, { { 109, 60 } }).getMagnitude (1, 4000, 4000);
        check (bleed > 0.4f && noBleed < 0.27f, "sampler : anti-clic « debord » / « sans debord » sur la meme note (" + juce::String (bleed, 3) + " / " + juce::String (noBleed, 3) + ")");
    }

    //== INSTRUMENT : enveloppes, LFO, filtre, note de base ==
    view->setTab (1);
    view->setTarget (1);           // Volume
    pump();
    check (view->getTab() == 1 && view->getTarget() == 1, "sampler : onglet INSTRUMENT, cible Volume");
    setKnob ("SUS", 0.0);
    setKnob ("DEC", 30.0);
    copyState();
    {
        const auto a = playNote (*solo, 60, 1.0f, 0.45, 0.5);
        check (a.getMagnitude (0, (int) (0.3 * 48000), 2000) < 0.01f, "sampler : volume DEC 30 ms + SUS 0 -> s'eteint meme note tenue");
    }
    setToggle ("Enveloppe", false);
    copyState();
    check (playNote (*solo, 60, 1.0f, 0.45, 0.5).getMagnitude (0, (int) (0.3 * 48000), 2000) > 0.2f, "sampler : enveloppe de volume eteinte -> plein volume tant que la note est tenue");
    setToggle ("Enveloppe", true);
    setKnob ("SUS", 1.0);
    setKnob ("DEC", 300.0);
    // DELAY
    setKnob ("DELAY", 200.0);
    copyState();
    {
        const auto a = playNote (*solo, 60, 1.0f, 0.45, 0.5);
        check (rmsAt (a, 1, 0.0, 0.19) < 0.003f && rmsAt (a, 1, 0.25, 0.35) > 0.1f, "sampler : DELAY 200 ms -> silence puis le son");
    }
    setKnob ("DELAY", 0.0);
    // ATT + TENSION
    setKnob ("ATT", 400.0);
    copyState();
    const float linear = rmsAt (playNote (*solo, 60, 1.0f, 0.45, 0.45), 1, 0.09, 0.11);
    setKnob ("TENSION ATT", 1.0);
    copyState();
    const float curved = rmsAt (playNote (*solo, 60, 1.0f, 0.45, 0.45), 1, 0.09, 0.11);
    check (curved > linear * 2.0f, "sampler : TENSION de l'attaque -> la courbe monte plus vite (" + juce::String (linear, 3) + " -> " + juce::String (curved, 3) + ")");
    setKnob ("TENSION ATT", 0.0);
    // Au tempo : l'attaque de 400 ms (à 120 BPM) dure 800 ms à 60 BPM
    setToggle ("Au tempo", true);
    head.bpm = 60.0;
    copyState();
    {
        const auto a = playNote (*solo, 60, 1.0f, 1.0, 1.0);
        const float mid = rmsAt (a, 1, 0.38, 0.42), full = rmsAt (a, 1, 0.42, 0.46);
        check (mid < 0.65f * rmsAt (base, 1, 0.38, 0.42), "sampler : enveloppe « Au tempo » -> a 60 BPM l'attaque dure 2 fois plus longtemps");
        juce::ignoreUnused (full);
    }
    head.bpm = 120.0;
    setToggle ("Au tempo", false);
    setKnob ("ATT", 1.0);
    // Point du sustain déplacé à la souris dans le graphe
    if (auto* eg = childNamed<juce::Component> (vc, "Graphe enveloppe"))
    {
        auto rr = eg->getLocalBounds().toFloat().reduced (8.0f, 8.0f);
        const float sum = 1.0f + std::sqrt (300.0f) + std::sqrt (120.0f);
        const float k = (rr.getWidth() * 0.84f) / sum;
        const juce::Point<int> from ((int) std::round (rr.getX() + (1.0f + std::sqrt (300.0f)) * k), (int) rr.getY());
        gesture (*eg, { from, from.translated (0, (int) (rr.getHeight() * 0.25f)), from.translated (0, (int) (rr.getHeight() * 0.5f)) });
        pump();
        auto* sk = childNamed<juce::Slider> (vc, "SUS");
        check (sk != nullptr && std::abs (sk->getValue() - 0.5) < 0.05, "sampler : point du sustain glisse a la souris dans l'enveloppe ("
               + juce::String (sk != nullptr ? sk->getValue() : 0.0, 2) + ")");
        setKnob ("SUS", 1.0);
        setKnob ("DEC", 300.0);
    }
    else check (false, "sampler : graphe de l'enveloppe trouve");

    // LFO du volume (trémolo) : au tempo 1/4 à 120 BPM = 2 creux par seconde
    auto dips = [] (const juce::AudioBuffer<float>& a, double from, double to)
    {
        std::vector<float> fr;
        for (double t = from; t < to; t += 0.005) fr.push_back (a.getRMSLevel (1, (int) (t * 48000), 240));
        const float mx = *std::max_element (fr.begin(), fr.end());
        int n = 0;
        bool low = false;
        for (float v : fr) { if (! low && v < mx * 0.3f) { low = true; ++n; } else if (low && v > mx * 0.6f) low = false; }
        return n;
    };
    setToggle ("Utiliser les points de boucle", true);              // un son tenu, pour entendre le LFO
    setKnob ("LFO AMT", 1.0);
    setKnob ("SPEED", 4.0);
    copyState();
    {
        const auto a = playNote (*solo, 60, 1.0f, 2.0, 2.0);
        const int n = dips (a, 0.1, 1.1);
        check (n >= 3 && n <= 5, "sampler : LFO de volume a 4 Hz -> le son bat 4 fois par seconde (" + juce::String (n) + ")");
    }
    setToggle ("Tempo", true);
    if (auto* sp = childNamed<juce::Slider> (vc, "SPEED")) sp->setValue (sp->proportionOfLengthToValue (5.0 / 8.0), juce::sendNotificationSync);   // 1/4
    copyState();
    {
        const auto a = playNote (*solo, 60, 1.0f, 2.0, 2.0);
        const int n = dips (a, 0.1, 1.1);
        auto* sp = childNamed<juce::Slider> (vc, "SPEED");
        check (n == 2 && sp != nullptr && sp->getTextFromValue (sp->getValue()) == "1/4",
               "sampler : LFO au tempo 1/4 a 120 BPM -> 2 battements par seconde (" + juce::String (n) + ", " + (sp != nullptr ? sp->getTextFromValue (sp->getValue()) : juce::String()) + ")");
    }
    setToggle ("Tempo", false);
    setKnob ("SPEED", 4.0);
    // Global : le LFO ne repart pas à chaque note (note jouée 1/4 de cycle plus tard)
    auto lateNote = [&] (int at)
    {
        solo->prepareToPlay (48000.0, 512);
        juce::AudioBuffer<float> out (2, 48000), buf (2, 512);
        for (int p0 = 0; p0 < 48000; p0 += 512)
        {
            juce::MidiBuffer m;
            if (at >= p0 && at < p0 + 512) m.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), at - p0);
            solo->processBlock (buf, m);
            for (int c = 0; c < 2; ++c) out.copyFrom (c, p0, buf, c, 0, juce::jmin (512, 48000 - p0));
        }
        return out.getRMSLevel (1, at + 50, 400);
    };
    copyState();
    const float local = lateNote (3000);
    setToggle ("Global", true);
    copyState();
    const float global = lateNote (3000);
    check (global > local * 1.6f, "sampler : LFO « Global » -> la note prend le LFO en cours au lieu de le recommencer (" + juce::String (local, 3) + " -> " + juce::String (global, 3) + ")");
    setToggle ("Global", false);
    setKnob ("LFO AMT", 0.0);
    setToggle ("Utiliser les points de boucle", false);

    // Pan : enveloppe AMT -100 % -> tout à gauche
    view->setTarget (0);
    pump();
    setToggle ("Enveloppe", true);
    setKnob ("AMT", -1.0);
    setKnob ("SUS", 1.0);
    setKnob ("ATT", 0.5);
    copyState();
    {
        const auto a = playNote (*solo, 60, 1.0f, 0.4, 0.4);
        check (rmsAt (a, 1, 0.1, 0.3) < 0.01f && rmsAt (a, 0, 0.1, 0.3) > 0.2f, "sampler : enveloppe de Pan, AMT -100 % -> le son part a gauche");
    }
    setToggle ("Enveloppe", false);

    // Pitch : enveloppe AMT 50 % = +6 demi-tons
    view->setTarget (4);
    pump();
    setToggle ("Enveloppe", true);
    setKnob ("AMT", 0.5);
    setKnob ("SUS", 1.0);
    setKnob ("ATT", 0.5);
    copyState();
    {
        const double hz = hzOf (playNote (*solo, 60, 1.0f, 0.4, 0.4), 1, 2000, 14000, 48000.0);
        check (std::abs (hz - 440.0 * std::pow (2.0, 0.5)) < 12.0, "sampler : enveloppe de Pitch AMT 50 % -> +6 demi-tons (" + juce::String (hz, 1) + " Hz)");
    }
    setToggle ("Enveloppe", false);

    // Filtre : MOD X (coupure) et MOD Y (résonance), et leurs enveloppes
    setCombo ("Filtre", 2);                  // Fast LP
    setKnob ("MOD X", 150.0);
    copyState();
    const float lowCut = playNote (*solo, 60, 1.0f, 0.4, 0.4).getRMSLevel (1, 2000, 10000), open = base.getRMSLevel (1, 2000, 10000);
    check (lowCut < open * 0.4f, "sampler : filtre Fast LP, MOD X 150 Hz sur un 440 Hz (" + juce::String (lowCut / open, 3) + ")");
    view->setTarget (2);                     // Mod X : l'enveloppe ouvre le filtre
    pump();
    setToggle ("Enveloppe", true);
    setKnob ("AMT", 1.0);
    setKnob ("SUS", 1.0);
    setKnob ("ATT", 0.5);
    copyState();
    {
        const float opened = playNote (*solo, 60, 1.0f, 0.4, 0.4).getRMSLevel (1, 2000, 10000);
        check (opened > open * 0.8f, "sampler : enveloppe Mod X -> ouvre le filtre (" + juce::String (opened / open, 3) + ")");
    }
    setToggle ("Enveloppe", false);
    setKnob ("MOD X", 440.0);
    copyState();
    const float flat = playNote (*solo, 60, 1.0f, 0.4, 0.4).getRMSLevel (1, 2000, 10000);
    view->setTarget (3);                     // Mod Y : l'enveloppe monte la résonance
    pump();
    setToggle ("Enveloppe", true);
    setKnob ("AMT", 1.0);
    setKnob ("SUS", 1.0);
    setKnob ("ATT", 0.5);
    copyState();
    {
        const float reso = playNote (*solo, 60, 1.0f, 0.4, 0.4).getRMSLevel (1, 2000, 10000);
        check (reso > flat * 2.5f, "sampler : enveloppe Mod Y -> la resonance fait ressortir la coupure (" + juce::String (reso / flat, 2) + "x)");
    }
    setToggle ("Enveloppe", false);
    setCombo ("Filtre", 5);                  // HP à 2 kHz : le 440 Hz disparaît
    setKnob ("MOD X", 2000.0);
    copyState();
    check (playNote (*solo, 60, 1.0f, 0.4, 0.4).getRMSLevel (1, 2000, 10000) < open * 0.15f, "sampler : filtre HP 2 kHz sur un 440 Hz");
    setCombo ("Filtre", 7);                  // BS (coupe-bande) centré sur 440 Hz
    setKnob ("MOD X", 440.0);
    copyState();
    check (playNote (*solo, 60, 1.0f, 0.4, 0.4).getRMSLevel (1, 2000, 10000) < open * 0.2f, "sampler : filtre BS centre sur 440 Hz");
    setCombo ("Filtre", 2);
    setKnob ("MOD X", 20000.0);
    copyState();
    check (playNote (*solo, 60, 1.0f, 0.4, 0.4).getRMSLevel (1, 2000, 10000) > open * 0.95f, "sampler : MOD X au maximum -> le filtre laisse tout passer");

    // Note de base : clic sur le clavier (une octave au-dessus de Do5 = Do6)
    if (auto* kv = childNamed<juce::Component> (vc, "Clavier"))
    {
        gesture (*kv, { { kv->getWidth() / 2 + 7 + 105, kv->getHeight() - 20 } });
        pump();
        copyState();
        const double hz = hzOf (playNote (*solo, 60, 1.0f, 0.4, 0.4), 1, 2000, 14000, 48000.0);
        check (std::abs (hz - 220.0) < 4.0, "sampler : clic sur Do6 dans le clavier -> note de base Do6, Do5 joue une octave plus bas (" + juce::String (hz, 1) + " Hz)");
        if (auto* rb = childNamed<juce::Button> (vc, "Reset")) rb->triggerClick();
        pump();
        copyState();
        check (std::abs (hzOf (playNote (*solo, 60, 1.0f, 0.4, 0.4), 1, 2000, 14000, 48000.0) - 440.0) < 4.0, "sampler : Reset -> note de base Do5");
    }
    else check (false, "sampler : clavier trouve");
    // Accord fin +100 cents = un demi-ton
    setKnob ("Accord fin", 100.0);
    copyState();
    {
        const double hz = hzOf (playNote (*solo, 60, 1.0f, 0.4, 0.4), 1, 2000, 14000, 48000.0);
        check (std::abs (hz - 466.2) < 5.0, "sampler : accord fin +100 cents (" + juce::String (hz, 1) + " Hz)");
    }
    setKnob ("Accord fin", 0.0);

    // Pitch du channel (en-tête) : appliqué par le sampler de la piste
    {
        auto* live = p.open().getInstance (slot);
        auto playLive = [&] (std::function<void()> midway)
        {
            live->prepareToPlay (48000.0, 512);
            juce::AudioBuffer<float> out (2, 24000), buf (2, 512);
            for (int p0 = 0; p0 < 24000; p0 += 512)
            {
                juce::MidiBuffer m;
                if (p0 == 0) m.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0);
                if (p0 == 512 * 23 && midway) midway();
                live->processBlock (buf, m);
                for (int c = 0; c < 2; ++c) out.copyFrom (c, p0, buf, c, 0, juce::jmin (512, 24000 - p0));
            }
            return out;
        };
        auto setPitch = [&] (double st) { pitch->setValue (st, juce::sendNotificationSync); pump(); smp->prepareNow(); };
        setPitch (12.0);
        auto a = playLive ({});
        check (std::abs (hzOf (a, 1, 1000, 11000, 48000.0) - 880.0) < 10.0, "sampler : PITCH du channel +12 -> une octave plus haut (" + juce::String (hzOf (a, 1, 1000, 11000, 48000.0), 1) + " Hz)");
        setToggle ("Pitch du channel", false);
        a = playLive ({});
        check (std::abs (hzOf (a, 1, 1000, 11000, 48000.0) - 440.0) < 5.0, "sampler : « Pitch du channel » decoche -> le PITCH ne change plus la hauteur");
        setToggle ("Pitch du channel", true);
        // en continu : changer le PITCH pendant la note la fait glisser ; « Ajouter à la note » : la note garde sa hauteur
        setPitch (0.0);
        a = playLive ([&] { setPitch (12.0); });
        const double glide = hzOf (a, 1, 12500, 16500, 48000.0);
        setPitch (0.0);
        setToggle (u8s ("Ajouter à la note"), true);
        a = playLive ([&] { setPitch (12.0); });
        const double fixedHz = hzOf (a, 1, 12500, 16500, 48000.0);
        check (std::abs (glide - 880.0) < 12.0 && std::abs (fixedHz - 440.0) < 6.0,
               "sampler : PITCH pendant la note -> la suit (" + juce::String (glide, 0) + " Hz) ; avec « Ajouter a la note » elle garde sa hauteur (" + juce::String (fixedHz, 0) + " Hz)");
        setToggle (u8s ("Ajouter à la note"), false);
        setPitch (0.0);
    }

    //== DIVERS : vélocité, polyphonie, one-shot ==
    view->setTab (2);
    pump();
    setCombo ("Anti-clic", 4);               // « débord » : la même note rejouée s'ajoute
    setKnob (u8s ("VÉLOCITÉ"), 1.0);
    copyState();
    {
        const float soft = playNote (*solo, 60, 0.5f, 0.4, 0.4).getRMSLevel (1, 2000, 10000), loud = base.getRMSLevel (1, 2000, 10000);
        check (std::abs (soft / loud - 0.5f) < 0.06f, "sampler : velocite 0,5 -> moitie du volume (" + juce::String (soft / loud, 3) + ")");
    }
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
    setCombo ("Anti-clic", 2);
    setToggle (u8s ("One-shot : joue tout le sample, même sur une note courte"), true);
    copyState();
    check (std::abs (soundingFor (playNote (*solo, 60, 1.0f, 0.05, 1.0)) - 0.5) < 0.02, "sampler : one-shot -> joue tout malgre une note courte");
    setToggle (u8s ("One-shot : joue tout le sample, même sur une note courte"), false);
    view->setTab (1);
    view->setTarget (1);
    setKnob ("REL", 5.0);
    copyState();
    check (soundingFor (playNote (*solo, 60, 1.0f, 0.05, 1.0)) < 0.3, "sampler : sans one-shot -> s'arrete au relachement");
    setKnob ("REL", 120.0);
    snapshot (vc, "LH_SAMPLER_INST_SNAPSHOT");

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
    // Ancien état (anti-clic et filtre d'avant) : relu correctement
    {
        juce::XmlElement old ("LH");
        old.setAttribute ("declick", 1.0);           // « Doux » (4 choix)
        old.setAttribute ("ftype", 1.0);             // « Passe-haut »
        juce::MemoryBlock mb;
        juce::AudioProcessor::copyXmlToBinary (old, mb);
        auto fresh = lh::builtin::create ("sampler");
        fresh->setStateInformation (mb.getData(), (int) mb.getSize());
        juce::String dm, fm;
        for (auto* prm : fresh->getParameters())
            if (auto* r2 = dynamic_cast<juce::RangedAudioParameter*> (prm))
            {
                if (r2->getParameterID() == "dmode") dm = r2->getCurrentValueAsText();
                if (r2->getParameterID() == "fmode") fm = r2->getCurrentValueAsText();
            }
        check (dm.startsWith ("Doux") && fm == "HP", "sampler : un ancien projet garde son anti-clic et son filtre (" + dm + ", " + fm + ")");
    }
    win->closeButtonPressed();
    pump();
}
}
