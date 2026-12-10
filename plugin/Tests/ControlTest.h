#pragma once
// Test de la piste Control : souris simulée sur chaque contrôle, puis mesure du son.
//   lhtest --control-test [--control-snapshot image.png]
#include <iostream>
#include <typeinfo>
#include "../Source/PluginEditor.h"
#include "../Source/BuiltinSynth.h"
#include "../Source/Modular.h"

namespace controltest
{
inline int failures = 0;
inline void check (bool ok, const juce::String& what)
{
    std::cout << (ok ? "OK    " : "ECHEC ") << what << std::endl;
    if (! ok) ++failures;
}

// Un geste complet : appui, déplacements, relâchement (coordonnées du composant au moment de l'appui)
inline void gesture (juce::Component& c, std::vector<juce::Point<int>> pts, int clicks = 1)
{
    auto src = juce::Desktop::getInstance().getMainMouseSource();
    const auto now = juce::Time::getCurrentTime();
    const auto origin = c.getPosition();
    auto ev = [&] (juce::Point<int> p, bool dragged)
    {
        // le composant peut bouger pendant le geste (redimensionnement) : la souris, elle, reste à l'écran
        auto local = (p + origin - c.getPosition()).toFloat();
        return juce::MouseEvent (src, local, juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                 &c, &c, now, pts.front().toFloat(), now, clicks, dragged);
    };
    c.mouseMove (ev (pts.front(), false));
    c.mouseDown (ev (pts.front(), false));
    if (clicks == 2) c.mouseDoubleClick (ev (pts.front(), false));
    for (size_t i = 1; i < pts.size(); ++i) c.mouseDrag (ev (pts[i], true));
    c.mouseUp (ev (pts.back(), pts.size() > 1));
}

template <class T> T* findChild (juce::Component& c)
{
    for (auto* k : c.getChildren())
    {
        if (auto* t = dynamic_cast<T*> (k)) return t;
        if (auto* t = findChild<T> (*k)) return t;
    }
    return nullptr;
}

struct Sound { float left = 0, right = 0, tail = 0; double freq = 0; };

// Joue une note de 1 temps (120 BPM) dans un son intégré et mesure niveau, pan, traîne et hauteur
inline Sound play (bool modular, const lh::mod::Patch& patch, int vel, float pan, float rel, float fine)
{
    const double sr = 48000.0;
    lh::NoteSnapshot snap;
    snap.loopBeats = 16.0;
    snap.notes.push_back ({ 60, 0.0, 1.0, vel, pan, rel, fine });
    lh::NoteSequencer seq;
    lh::BuiltinSynth keys; keys.prepare (sr);
    lh::mod::Engine eng; eng.prepare (sr); eng.setPatch (patch);
    const int total = (int) sr * 2, bs = 256;
    juce::AudioBuffer<float> all (2, total); all.clear();
    for (int pos = 0; pos + bs <= total; pos += bs)
    {
        juce::MidiBuffer midi;
        seq.process (&snap, true, pos * 2.0 / sr, 120.0, sr, bs, midi);
        juce::AudioBuffer<float> b (2, bs); b.clear();
        if (modular) { eng.setTransport (true, pos * 2.0 / sr, 120.0); eng.render (b.getWritePointer (0), b.getWritePointer (1), bs, midi); }
        else keys.render (b, midi, bs);
        for (int ch = 0; ch < 2; ++ch) all.copyFrom (ch, pos, b, ch, 0, bs);
    }
    Sound s;
    s.left = all.getRMSLevel (0, 4800, 14400);
    s.right = all.getRMSLevel (1, 4800, 14400);
    s.tail = all.getRMSLevel (0, 31200, 9600);          // 150 à 350 ms après la fin de la note
    int first = -1, last = -1, n = 0;                    // hauteur : passages par zéro en montant
    auto* d = all.getReadPointer (0);
    for (int i = 9600; i < 23000; ++i) if (d[i - 1] < 0 && d[i] >= 0) { if (first < 0) first = i; else ++n; last = i; }
    s.freq = n > 0 ? n * sr / (last - first) : 0.0;
    return s;
}

inline void soundTests()
{
    auto simple = [] (int preset)    // sans écho ni réverbe, pour mesurer la note seule
    {
        auto p = lh::mod::Patch::makePreset (preset);
        for (auto& m : p.modules)
            if (m.type == lh::mod::Type::delay || m.type == lh::mod::Type::reverb) m.params[2] = 0.0f;
        return p;
    };
    for (int k = -1; k < 6; ++k)
    {
        const bool mod = k >= 0;
        const auto patch = mod ? simple (k) : lh::mod::Patch();
        const juce::String name = mod ? "synthe " + lh::mod::Patch::presetNames()[k] : juce::String ("piano integre");
        const auto ref = play (mod, patch, 100, 0, 0.5f, 0);
        const auto soft = play (mod, patch, 30, 0, 0.5f, 0), loud = play (mod, patch, 127, 0, 0.5f, 0);
        check (soft.left < ref.left * 0.75f && loud.left > ref.left * 1.02f,
               name + " : velocite 30/100/127 -> " + juce::String (soft.left, 4) + " / " + juce::String (ref.left, 4) + " / " + juce::String (loud.left, 4));
        const auto l = play (mod, patch, 100, -1, 0.5f, 0), r = play (mod, patch, 100, 1, 0.5f, 0);
        check (l.left > 10 * l.right && r.right > 10 * r.left && (k == 5 || std::abs (ref.left - ref.right) < 0.2f * ref.left),   // la console du preset Studio n'est pas centrée
               name + " : pan gauche / droite -> G " + juce::String (l.left, 4) + "/" + juce::String (l.right, 4) + "  D " + juce::String (r.left, 4) + "/" + juce::String (r.right, 4)
                   + "  centre " + juce::String (ref.left, 4) + "/" + juce::String (ref.right, 4));
        const auto shortR = play (mod, patch, 100, 0, 0.0f, 0), longR = play (mod, patch, 100, 0, 1.0f, 0);
        check (shortR.tail < longR.tail * 0.7f, name + " : release 0 % / 100 % -> traine " + juce::String (shortR.tail, 5) + " / " + juce::String (longR.tail, 5));
    }
    const auto a = play (false, {}, 100, 0, 0.5f, 0), b = play (false, {}, 100, 0, 0.5f, 100);
    check (std::abs (1200.0 * std::log2 (b.freq / a.freq) - 100.0) < 15.0, "piano integre : pitch fin +100 ct -> " + juce::String (1200.0 * std::log2 (b.freq / a.freq), 1) + " ct");
    lh::mod::Patch raw;     // synthé nu (clavier -> VCO sinus -> sortie) : on mesure la hauteur seule
    const auto k1 = raw.add (lh::mod::Type::keys, 0, 0).id, v1 = raw.add (lh::mod::Type::vco, 0, 0).id, o1 = raw.add (lh::mod::Type::output, 0, 0).id;
    raw.find (v1)->params[2] = 0.0f;
    raw.cables.push_back ({ k1, 0, v1, 0, 0 });
    raw.cables.push_back ({ v1, 0, o1, 0, 0 });
    const auto c = play (true, raw, 100, 0, 0.5f, 0), d = play (true, raw, 100, 0, 0.5f, -50);
    check (std::abs (1200.0 * std::log2 (d.freq / c.freq) + 50.0) < 15.0, "synthe : pitch fin -50 ct -> " + juce::String (1200.0 * std::log2 (d.freq / c.freq), 1) + " ct");
}

// Captures rapprochées des notes à plusieurs zooms  (--notes-snapshot prefixe)
inline void notesSnapshot (LocalHeartProcessor& proc, const juce::String& prefix, const std::function<void()>& pump)
{
    std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditorIfNeeded());
    for (int i = 0; i < 12; ++i) pump();
    auto* roll = findChild<SharedPianoRoll> (*ed);
    struct N { int pitch; double start, len; int rep; };
    for (auto x : { N { 79, 0, 1, 0 }, N { 78, 1, 0.25, 0 }, N { 77, 1.25, 0.5, 0 }, N { 76, 2, 2, 3 }, N { 75, 1, 1, 0 }, N { 74, 0, 0.5, 0 }, N { 73, 2, 1.5, 0 } })
    {
        lh::Note n;
        n.id = proc.getSession().newId(); n.pitch = x.pitch; n.start = x.start; n.len = x.len; n.rep = x.rep; n.by = proc.getSession().getMyId();
        proc.setNote (n);
    }
    for (int row : { 12, 18, 26 })
    {
        roll->rowH = row;
        roll->updateSize();
        gesture (*roll, { { (int) roll->beatToX (0.0) + 8, roll->pitchToY (79) + row / 2 } });      // clic : sélectionne la première
        auto img = roll->createComponentSnapshot ({ 0, roll->pitchToY (80), 340, row * 9 }, true, 2.0f);
        juce::File f (prefix + juce::String (row) + ".png");
        f.deleteFile();
        juce::FileOutputStream os (f);
        juce::PNGImageFormat().writeImageToStream (img, os);
    }
}

inline int run (LocalHeartProcessor& proc, const juce::String& snapshot, const std::function<void()>& pump)
{
    using Prop = EventLane::Prop;
    juce::SharedResourcePointer<UiSettings> ui;
    const int savedH = ui->laneHeight();
    const auto savedLayout = ui->getString ("layout"), savedW = ui->getString ("editorW"), savedEH = ui->getString ("editorH");
    ui->setQuiet ("layout", juce::String());     // fenêtres à leur place par défaut
    ui->set ("laneH", 0);                        // hauteur automatique, quels que soient les réglages de la machine
    std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditorIfNeeded());
    auto settle = [&] { for (int i = 0; i < 12; ++i) pump(); };
    settle();
    auto* roll = findChild<SharedPianoRoll> (*ed);
    auto* lane = findChild<EventLane> (*ed);
    check (roll != nullptr && lane != nullptr, "piano roll et piste Control trouves");
    if (roll == nullptr || lane == nullptr) return 1;

    auto& notes = proc.getTrack().notes;
    const auto before = notes;
    for (auto& [id, n] : before) proc.deleteNote (id);

    // Dessine 4 notes à la souris, comme l'utilisateur : la dernière reste sélectionnée
    for (double b : { 0.0, 4.0, 8.0, 12.0 })
        gesture (*roll, { { (int) roll->beatToX (b) + 3, roll->pitchToY (60 + (int) b) + 5 } });
    std::vector<juce::String> ids;
    std::map<double, juce::String> byStart;
    for (auto& [id, n] : notes) byStart[n.start] = id;
    for (auto& [s, id] : byStart) ids.push_back (id);
    check (ids.size() == 4 && roll->hasSelection() && ! roll->isSelected (ids[0]), "4 notes dessinees, seule la derniere est selectionnee");
    if (ids.size() != 4) return 1;

    auto mid = ed->getLocalPoint (lane->getParentComponent(), lane->getBounds().getCentre());   // la piste est dans une fenêtre
    ed->setVisible (true);       // getComponentAt ignore les composants cachés, et l'éditeur n'est pas dans une fenêtre ici
    auto* above = ed->getComponentAt (mid);
    check (above == lane, "rien ne recouvre la piste Control" + (above == lane ? juce::String() : " : " + juce::String (above != nullptr ? typeid (*above).name() : "rien")));

    auto N = [&] (int i) -> const lh::Note& { return notes.at (ids[(size_t) i]); };
    auto head = [&] (int i) { return juce::Point<int> (lane->noteX (N (i)), lane->noteY (N (i))); };
    struct Case { Prop p; const char* name; std::function<float (const lh::Note&)> get; float lo, hi; };
    const Case cases[] = {
        { Prop::vel,  "velocite",   [] (auto& n) { return (float) n.vel; }, 1, 127 },
        { Prop::pan,  "pan",        [] (auto& n) { return n.pan; }, -1, 1 },
        { Prop::rel,  "release",    [] (auto& n) { return n.rel; }, 0, 1 },
        { Prop::fine, "pitch fin",  [] (auto& n) { return n.fine; }, -100, 100 },
        { Prop::rep,  "repetition", [] (auto& n) { return (float) n.rep; }, 0, 8 } };
    for (auto& c : cases)
    {
        lane->prop = c.p;
        const juce::String name (c.name);
        auto at = [&] (int i) { return c.get (N (i)); };
        const int top = lane->normToY (1.0f), bottom = lane->normToY (0.0f);
        const float other = at (1);
        // poignée d'une note NON sélectionnée, tirée vers le haut puis le bas
        gesture (*lane, { head (0), head (0).withY (top) });
        check (std::abs (at (0) - c.hi) < 0.01f && at (1) == other, name + " : note non selectionnee tiree au maximum");
        gesture (*lane, { head (0), head (0).withY (bottom + 30) });
        check (std::abs (at (0) - c.lo) < 0.01f, name + " : tiree au minimum");
        // clic au milieu de la note (loin de la tige) : la valeur vient sous la souris
        const int midX = lane->noteX (N (0)) + (int) (N (0).len * roll->pxPerBeat() * 0.5);
        gesture (*lane, { { midX, lane->normToY (0.75f) } });
        check (std::abs (at (0) - (c.lo + 0.75f * (c.hi - c.lo))) < 0.03f * (c.hi - c.lo), name + " : clic sur la longueur de la note");
        // balayage : rampe sur les 4 notes
        gesture (*lane, { { lane->noteX (N (0)), bottom }, { lane->noteX (N (1)) - 5, lane->normToY (0.33f) }, { lane->noteX (N (3)), top } });
        check (at (0) < at (1) && at (1) < at (2) && at (2) < at (3), name + " : rampe dessinee en balayant");
        // double-clic : valeur par défaut
        gesture (*lane, { head (3) }, 2);
        const lh::Note def;
        check (std::abs (at (3) - (c.p == Prop::vel ? 100.0f : c.get (def))) < 0.02f * (c.hi - c.lo), name + " : double-clic = valeur par defaut");
    }

    // Toute la sélection bouge ensemble
    lane->prop = Prop::vel;
    roll->selectAll();
    const int v0 = N (0).vel, v1 = N (1).vel;
    gesture (*lane, { head (1), head (1).translated (0, -10) });
    check (N (1).vel > v1 && N (0).vel > v0 && std::abs ((N (1).vel - v1) - (N (0).vel - v0)) <= 1, "Ctrl+A puis tirer une note : toutes bougent");
    roll->clearSelection();

    // Contrôles de la piste
    const juce::Point<int> cx { lane->getWidth() / 2, 0 };
    auto& t = proc.getTrack();
    lane->prop = Prop::chVol;   gesture (*lane, { cx.withY (lane->normToY (0.5f)), cx.withY (lane->normToY (1.0f)) });
    check (std::abs (t.chVol - 1.5f) < 0.02f, "volume de la piste");
    lane->prop = Prop::chPan;   gesture (*lane, { cx.withY (lane->normToY (0.5f)), cx.withY (lane->normToY (0.0f)) });
    check (t.chPan < -0.98f, "pan de la piste");
    lane->prop = Prop::chPitch; gesture (*lane, { cx.withY (lane->normToY (0.5f)), cx.withY (lane->normToY (1.0f)) });
    check (t.chPitch == 24.0f, "pitch de la piste");
    for (auto p : { Prop::chVol, Prop::chPan, Prop::chPitch }) { lane->prop = p; gesture (*lane, { cx.withY (lane->normToY (0.2f)) }, 2); }
    check (std::abs (t.chVol - 1.0f) < 0.01f && t.chPan == 0.0f && t.chPitch == 0.0f, "controles de la piste : double-clic = defaut");

    // Hauteur de la piste
    const int h0 = lane->getHeight();
    gesture (*lane, { { 300, 4 }, { 300, -20 }, { 300, -56 } });      // +60 px (la piste peut prendre jusqu'aux 2/3 de la fenêtre)
    settle();
    check (std::abs (lane->getHeight() - (h0 + 60)) <= 2, "piste agrandie en tirant le bord du haut : " + juce::String (h0) + " -> " + juce::String (lane->getHeight()));
    lane->prop = Prop::vel;
    if (snapshot.isNotEmpty())
    {
        lane->mouseMove (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), head (1).toFloat(), {}, 0, 0, 0, 0, 0, lane, lane,
                                           juce::Time::getCurrentTime(), head (1).toFloat(), juce::Time::getCurrentTime(), 1, false));
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        juce::File f (snapshot);
        f.deleteFile();
        juce::FileOutputStream os (f);
        juce::PNGImageFormat().writeImageToStream (img, os);
    }
    gesture (*lane, { { 300, 4 } }, 2);
    settle();
    check (lane->getHeight() == h0, "double-clic sur le bord : hauteur d'origine");
    ui->set ("laneH", savedH);
    ui->setQuiet ("layout", savedLayout);
    ui->setQuiet ("editorW", savedW);
    ui->setQuiet ("editorH", savedEH);

    soundTests();
    std::cout << (failures == 0 ? "CONTROL : tout est OK" : "CONTROL : " + std::to_string (failures) + " echec(s)") << std::endl;
    return failures == 0 ? 0 : 1;
}
} // namespace controltest
