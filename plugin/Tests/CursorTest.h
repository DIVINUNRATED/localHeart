// Les souris des autres, dans toutes les fenêtres (--cursor-test, lancé par ci/cursors-room.sh).
// En face, un « miroir » (ci/mirror-peer.js) connecté au vrai serveur renvoie ma souris telle quelle :
// elle doit s'afficher là où je l'ai mise.
#pragma once
#include "MixTest.h"

namespace cursortest
{
inline int failures = 0;
inline void check (bool ok, const juce::String& what)
{
    std::cout << (ok ? "OK    " : "ECHEC ") << what << std::endl;
    if (! ok) ++failures;
}

inline int run (const std::function<void()>& pump)
{
    auto r = std::make_unique<mixtest::Rig>();
    auto& p = r->lh;
    auto& s = p.getSession();
    std::unique_ptr<juce::AudioProcessorEditor> edp (p.createEditorIfNeeded());
    auto* ed = dynamic_cast<LocalHeartEditor*> (edp.get());
    ed->setSize (1500, 920);
    // Loin du vrai pointeur : sur les machines de la CI, il est au milieu de l'écran et passerait sur la fenêtre
    ed->setTopLeftPosition (6000, 0);
    ed->addToDesktop (0);
    ed->setVisible (true);
    auto& root = ed->getRoot();
    auto& ws = ed->getWorkspace();
    auto& cursors = ed->getCursors();

    auto waitFor = [&] (const std::function<bool()>& ok, int ms = 4000)
    {
        const auto t0 = juce::Time::getMillisecondCounter();
        while (! ok()) { if (juce::Time::getMillisecondCounter() - t0 > (juce::uint32) ms) return false; pump(); }
        return true;
    };
    auto order = [&] (const juce::String& text)
    {
        auto* m = new juce::DynamicObject();
        m->setProperty ("t", "chat");
        m->setProperty ("text", text);
        s.sendMessage (juce::var (m));
        for (int i = 0; i < 30; ++i) pump();
    };
    // Vrai chemin : l'événement passe par le composant sous la souris, l'interface l'écoute
    auto moveTo = [&] (juce::Point<float> at)
    {
        auto* c = root.getComponentAt (at.toInt());
        if (c == nullptr) return;
        auto src = juce::Desktop::getInstance().getMainMouseSource();
        const auto now = juce::Time::getCurrentTime();
        const auto local = c->getLocalPoint (&root, at);
        cursors.mouseMove (juce::MouseEvent (src, local, {}, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, c, c, now, local, now, 0, false));
    };
    auto seen = [&] () -> const RemoteCursors::Shown* { return cursors.getShown().empty() ? nullptr : &cursors.getShown().begin()->second; };
    auto arrives = [&] (juce::Point<float> at, float tol = 2.0f)
    {
        return waitFor ([&] { return seen() != nullptr && seen()->pos.getDistanceFrom (at) <= tol; });
    };
    auto info = [&] { return seen() == nullptr ? juce::String (" (rien)") : " (" + seen()->pos.toString() + ", " + seen()->label + ")"; };

    check (waitFor ([&] { return s.getStatus() == lh::Session::Status::online && s.getUsers().size() == 2; }, 20000), "deux personnes dans la room");
    check (root.getComponentAt (root.getLocalBounds().getCentre()) != &cursors, "les souris des autres ne prennent pas les clics");

    for (auto* id : { "browser", "playlist", "rack", "piano", "instrument", "mixer", "settings" })
    {
        ed->showWindow (id);
        auto* w = ws.find (id);
        for (int i = 0; i < 5; ++i) pump();
        const auto at = root.getLocalPoint (w, w->getLocalBounds().toFloat().getRelativePoint (0.6f, 0.5f));
        moveTo (at);
        check (arrives (at), "souris visible dans la fenetre " + juce::String (id) + " au bon endroit" + info());
        if (juce::String (id) == "mixer")
            if (const auto f = juce::SystemStats::getEnvironmentVariable ("LH_CURSOR_SNAPSHOT", {}); f.isNotEmpty())
            {
                juce::File file (f);
                file.deleteFile();
                juce::FileOutputStream os (file);
                juce::PNGImageFormat().writeImageToStream (root.createComponentSnapshot (root.getLocalBounds()), os);
            }
        if (juce::String (id) != "piano" && juce::String (id) != "playlist" && juce::String (id) != "browser" && juce::String (id) != "rack") ws.show (id, false);
    }
    moveTo ({ 400.0f, 10.0f });
    check (arrives ({ 400.0f, 10.0f }), "souris visible dans la barre du haut" + info());

    // Piano roll : même note visée malgré un autre défilement ; hors de la vue, au bord
    ed->showWindow ("piano");
    auto& rp = ed->getRollPanel();
    const auto inRoll = root.getLocalPoint (&rp.viewport, juce::Point<float> (300.0f, 100.0f));
    moveTo (inRoll);
    check (arrives (inRoll), "piano roll : au bon endroit" + info());
    const int y0 = rp.viewport.getViewPositionY();
    rp.viewport.setViewPosition (rp.viewport.getViewPositionX(), y0 + 36);
    check (arrives (inRoll.translated (0.0f, -36.0f)), "piano roll : reste sur la meme note quand je defile" + info());
    rp.viewport.setViewPosition (rp.viewport.getViewPositionX(), y0 >= 900 ? y0 - 900 : y0 + 900);
    const auto view = root.getLocalArea (&rp.viewport, rp.viewport.getLocalBounds()).toFloat();
    for (int i = 0; i < 40; ++i) pump();
    check (seen() != nullptr && view.contains (seen()->pos), "piano roll : note hors de ma vue, la souris reste au bord" + info());
    rp.viewport.setViewPosition (rp.viewport.getViewPositionX(), y0);

    // Pas sur la même piste : avant, elle disparaissait
    moveTo (inRoll);
    arrives (inRoll);
    const auto track = p.getTrackId();
    p.openTrack ("Autre piste");
    for (int i = 0; i < 40; ++i) pump();
    check (seen() != nullptr && seen()->pos.getDistanceFrom (inRoll) < 4.0f && seen()->label.contains (track),
           "autre piste ouverte : souris toujours visible, avec le nom de sa piste" + info());
    p.openTrack (track);

    // Fenêtre fermée chez moi
    ws.show ("piano", false);
    for (int i = 0; i < 40; ++i) pump();
    check (seen() != nullptr && seen()->faded && seen()->label.contains ("PIANO ROLL"), "fenetre fermee chez moi : souris visible avec le nom de la fenetre" + info());
    ed->showWindow ("piano");

    // Plein écran
    ed->setFullScreen (true);
    for (int i = 0; i < 10; ++i) pump();
    const auto full = root.getLocalPoint (&rp.viewport, juce::Point<float> (200.0f, 60.0f));
    moveTo (full);
    check (arrives (full), "plein ecran : souris visible au bon endroit" + info());
    ed->setFullScreen (false);
    for (int i = 0; i < 10; ++i) pump();

    // Lock in : chacun de son côté, puis elle revient
    s.lockIn();
    check (waitFor ([&] { return seen() == nullptr; }), "Lock in : plus de souris");
    s.unlock (true);
    moveTo (inRoll.translated (30.0f, 0.0f));
    check (arrives (inRoll.translated (30.0f, 0.0f)), "fin du Lock in : la souris revient" + info());

    // L'autre a encore une ancienne version (seulement temps et hauteur dans le piano roll)
    order ("ancien");
    moveTo (inRoll);
    check (arrives (inRoll), "ancienne version en face : souris visible dans le piano roll" + info());

    // Il s'en va
    order ("pars");
    check (waitFor ([&] { return seen() == nullptr; }), "il quitte la room : plus de souris");

    p.editorBeingDeleted (edp.get());
    edp.reset();
    r.reset();
    std::cout << "SOURIS : " << failures << " echec(s)" << std::endl;
    return failures == 0 ? 0 : 1;
}
}
