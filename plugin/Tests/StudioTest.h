#pragma once
#include "../Source/HostWindow.h"
// Plein écran, lien avec FL, palette, sampler, mixer façon FL, audio.   lhtest --studio-test
#include <iostream>
#include <cstdlib>
#include "MixTest.h"
#include "ControlTest.h"
#include "../Source/PluginEditor.h"
#include "../Source/ColourPalette.h"

namespace studiotest
{
inline int failures = 0;
inline void check (bool ok, const juce::String& what)
{
    std::cout << (ok ? "OK    " : "ECHEC ") << what << std::endl;
    if (! ok) ++failures;
}

inline void fullScreen (LocalHeartEditor& ed, const std::function<void()>& pump)
{
    auto& root = ed.getRoot();
    auto& rack = ed.getChannelRack();
    check (root.getParentComponent() == &ed && root.getBounds() == ed.getLocalBounds(), "contenu dans la fenetre du plugin");
    check (juce::DragAndDropContainer::findParentDragContainerFor (&rack) == &root, "glisser-deposer : porte par le contenu");

    // Le bouton de la barre du haut (vrai clic)
    auto& top = *dynamic_cast<TopBar*> (root.getChildComponent (0));
    const auto btn = top.fullScreenButton().getCentre();
    check (! top.fullScreenButton().isEmpty() && top.getLocalBounds().contains (btn), "bouton plein ecran dans la barre du haut");
    controltest::gesture (top, { btn });
    pump();
    const auto* d = juce::Desktop::getInstance().getDisplays().getDisplayForRect (ed.getScreenBounds());
    auto* win = root.getParentComponent();
    check (ed.isFullScreen() && win != nullptr && win != &ed && win->isOnDesktop(), "plein ecran : le contenu a sa propre fenetre");
    check (win != nullptr && d != nullptr && win->getScreenBounds().contains (d->userArea) && root.getWidth() == win->getWidth(),
           "plein ecran : tout l ecran (" + (win != nullptr ? win->getScreenBounds().toString() : juce::String()) + ")");
    check (juce::DragAndDropContainer::findParentDragContainerFor (&rack) == &root, "plein ecran : glisser-deposer toujours la");
    check (root.getLookAndFeel().findColour (juce::PopupMenu::backgroundColourId) == ed.getLookAndFeel().findColour (juce::PopupMenu::backgroundColourId),
           "plein ecran : le style suit");
    check (ed.getWorkspace().isOpen ("rack") && rack.isShowing(), "plein ecran : les fenetres restent ouvertes et visibles");

    // Les raccourcis marchent depuis la fenêtre plein écran : F9 ouvre le mixer, Échap revient
    // (touche envoyée à la fenêtre comme le ferait le système : elle part du composant qui a le focus)
    const bool mixerBefore = ed.getWorkspace().isOpen ("mixer");
    root.grabKeyboardFocus();
    if (win != nullptr && win->getPeer() != nullptr) win->getPeer()->handleKeyPress (juce::KeyPress (juce::KeyPress::F9Key));
    check (ed.getWorkspace().isOpen ("mixer") != mixerBefore, "plein ecran : F9 (envoye a la fenetre) ouvre / ferme le mixer");
    if (win != nullptr && win->getPeer() != nullptr) win->getPeer()->handleKeyPress (juce::KeyPress (juce::KeyPress::escapeKey));
    pump();
    check (! ed.isFullScreen() && root.getParentComponent() == &ed && root.getBounds() == ed.getLocalBounds(), "Echap : retour dans la fenetre du plugin");
    ed.keyPressed (juce::KeyPress (juce::KeyPress::F11Key));
    pump();
    check (ed.isFullScreen(), "F11 : plein ecran");
    ed.getRoot().keyPressed (juce::KeyPress (juce::KeyPress::F11Key));
    pump();
    check (! ed.isFullScreen() && root.getParentComponent() == &ed, "F11 encore : retour");
}

// Les fenêtres de FL pendant le plein écran, reproduites comme sur Mac : une grande fenêtre principale,
// une fenêtre-cadre flottante (barre « localHeart (Master) ») et, devant, une fenêtre intérieure flottante
// où l'interface est posée comme une vue (wrapper VST3). Puis FL ferme le tout pendant le plein écran :
// la vue est détruite AVANT l'interface (avant, l'interface rendait sa visibilité à la fenêtre via cette
// vue détruite : FL plantait).
inline void hostClosesWhileFullScreen (mixtest::Rig& r, const std::function<void()>& pump)
{
    struct FlWindows { std::unique_ptr<juce::Component> main, frame, inner, view; LocalHeartEditor* ed = nullptr; };
    auto open = [&] (FlWindows& fl)
    {
        fl.ed = dynamic_cast<LocalHeartEditor*> (r.lh.createEditorIfNeeded());
        fl.ed->setResizeLimits (400, 300, 3200, 2000);          // tout doit tenir sur un petit écran (CI : 1024 x 768)
        fl.ed->setSize (640, 400);
        const int w = fl.ed->getWidth(), h = fl.ed->getHeight();
        auto onDesktop = [] (std::unique_ptr<juce::Component>& c, juce::Rectangle<int> area, int flags)
        {
            c = std::make_unique<juce::Component>();
            c->setBounds (area);
            c->addToDesktop (flags);
            c->setVisible (true);
        };
        onDesktop (fl.main, { 0, 40, w + 300, h + 250 }, juce::ComponentPeer::windowHasTitleBar);        // FL
        onDesktop (fl.frame, { 60, 100, w + 14, h + 40 }, juce::ComponentPeer::windowHasTitleBar);      // cadre « localHeart (Master) »
        onDesktop (fl.inner, { 67, 128, w, h }, 0);                                                      // fenêtre intérieure
        fl.view = std::make_unique<juce::Component>();                                                   // la vue du plugin
        fl.view->setBounds (0, 0, w, h);
        fl.view->addAndMakeVisible (fl.ed);
        fl.view->setVisible (true);
        fl.view->addToDesktop (0, fl.inner->getPeer()->getNativeHandle());
        pump();
    };
    auto hidden = [] (std::unique_ptr<juce::Component>& c) { return lh::host::isHidden (c->getPeer()->getNativeHandle()); };
    auto closeEditor = [&] (LocalHeartEditor* ed)
    {
        r.lh.editorBeingDeleted (ed);
        delete ed;
    };

    // Chaque étape dans son propre « autorelease pool », comme dans la boucle d'événements de FL :
    // ce qui est libéré l'est vraiment avant l'étape suivante
    FlWindows fl;
    {
        JUCE_AUTORELEASEPOOL
        {
            open (fl);
            fl.ed->setFullScreen (true);
            pump();
        }
    }
    check (fl.ed->isFullScreen(), "plein ecran depuis la fenetre de FL");
   #if JUCE_MAC
    check (hidden (fl.inner) && hidden (fl.frame), "plein ecran : la fenetre-cadre de FL et sa fenetre interieure sont cachees (plus de carre noir)");
    check (! hidden (fl.main), "plein ecran : la fenetre principale de FL n'est pas touchee");
    auto* full = fl.ed->getRoot().getPeer();
    check (full != nullptr && lh::host::windowLevel (full->getNativeHandle()) >= 3 && lh::host::hidesWhenAppInactive (full->getNativeHandle()),
           "plein ecran : au-dessus des fenetres flottantes de FL (Browser...), s'efface quand on passe a une autre app");
   #endif
    {
        JUCE_AUTORELEASEPOOL
        {
            fl.view->removeFromDesktop();                       // FL ferme : la vue du plugin disparaît...
            fl.inner->removeFromDesktop();                      // ... et ses fenêtres
            fl.frame->removeFromDesktop();
        }
    }
    {
        JUCE_AUTORELEASEPOOL
        {
            closeEditor (fl.ed);                                // ... puis l'interface est détruite
        }
    }
    pump();
    check (true, "FL ferme la fenetre du plugin en plein ecran : pas de plantage");
    fl = {};

    // Sortie normale : les fenêtres de FL reviennent
    open (fl);
    fl.ed->setFullScreen (true);
    pump();
    fl.ed->setFullScreen (false);
    pump();
    check (! fl.ed->isFullScreen() && ! hidden (fl.inner) && ! hidden (fl.frame) && ! hidden (fl.main), "sortie du plein ecran : les fenetres de FL reviennent");
    fl.view->removeFromDesktop();
    closeEditor (fl.ed);
    fl = {};
}

// Lien avec FL : le vrai script, chargé par un faux FL (Tests/fakefl.py), reçoit tempo, patterns et pas
inline void snapshot (juce::Component& c, const char* env)
{
    const auto path = juce::SystemStats::getEnvironmentVariable (env, {});
    if (path.isEmpty()) return;
    auto img = c.createComponentSnapshot (c.getLocalBounds(), true, 1.0f);
    juce::File f (path);
    f.deleteFile();
    juce::FileOutputStream os (f);
    juce::PNGImageFormat().writeImageToStream (img, os);
}

inline void flBridge (mixtest::Rig& r, LocalHeartEditor& ed, const std::function<void()>& pump)
{
    auto& p = r.lh;
    auto& s = p.getSession();
    auto& br = p.getFlBridge();
    const auto dir = juce::File (juce::SystemStats::getEnvironmentVariable ("LOCALHEART_FL_DIR", {}));
    dir.getChildFile ("from-fl.json").deleteFile();
    dir.getChildFile ("to-fl.json").deleteFile();

    // Sans rien régler : pas de script posé dans FL, et l'écart de tempo se voit et se règle d'un clic
    {
        juce::SharedResourcePointer<UiSettings> st;
        juce::AudioBuffer<float> b (2, 512);
        juce::MidiBuffer m;
        p.processBlock (b, m);                      // FL donne son tempo
        s.setSharedBpm (p.getHostBpm() + 17.0);
        pump();
        br.syncNow();
        ed.getTopBar().animate();
        auto& bar = ed.getTopBar();
        check (! dir.getChildFile ("device_localHeart.py").existsAsFile() && ! dir.getChildFile ("to-fl.json").existsAsFile(), "FL : sans demande, aucun script MIDI installe");
        const auto badge = bar.flTempoButton();
        check (! badge.isEmpty() && badge.getY() >= bar.bpmField().getBottom(), "FL : tempo different -> rappel sous le BPM");
        snapshot (bar, "LH_BAR_SNAPSHOT");
        controltest::gesture (bar, { badge.getCentre() });
        pump();
        bar.animate();
        check (std::abs (p.getTempo() - p.getHostBpm()) < 1.0e-6 && bar.flTempoButton().isEmpty(), "FL : un clic -> localHeart prend le tempo de FL, le rappel part");
        st->setQuiet ("flLink", true);              // la suite teste le lien avancé
    }

    // Le morceau : tempo 130, un hi-hat dans le pattern 1, un 2e pattern « Refrain » avec une note
    s.setSharedBpm (130.0);
    p.openTrack ("Hat");
    s.setCurrentPattern (lh::defaultPattern);
    for (double b : { 0.0, 0.5, 1.0 }) r.note (60, b, 0.25);
    const auto p2 = s.addPattern();
    auto pat = *s.findPattern (p2);
    pat.name = "Refrain";
    s.setPattern (pat);
    s.setCurrentPattern (p2);
    r.note (62, 2.0, 0.25);
    p.openTrack ("Lead");
    s.setCurrentPattern (lh::defaultPattern);
    r.note (67, 0.0, 1.0);                          // pas de channel « Lead » dans FL : pas lié
    s.setCurrentPattern (p2);
    pump();
    br.syncNow();
    const auto script = dir.getChildFile ("device_localHeart.py");
    check (script.existsAsFile() && script.loadFileAsString().contains (dir.getFullPathName().replaceCharacter ('\\', '/'))
           && script.loadFileAsString().contains ("supportedDevices=localHeart"), "script installe dans les reglages de FL (avec son dossier)");
    check (dir.getChildFile ("to-fl.json").existsAsFile(), "etat envoye a FL (to-fl.json)");

    // Le faux FL tourne 4 s ; à 2,5 s « l'utilisateur » met FL à 125 BPM
    const auto out = dir.getChildFile ("fakefl-result.json");
    out.deleteFile();
    const auto fake = juce::File (juce::SystemStats::getEnvironmentVariable ("LOCALHEART_TESTS", {})).getChildFile ("fakefl.py");
    juce::ChildProcess py;
    bool started = false;
    for (auto exe : { "python3", "python" })
        if (! started)
            started = py.start (juce::StringArray { exe, fake.getFullPathName(), dir.getFullPathName(), out.getFullPathName(), "4",
                                                    "localHeart|Hat|Kick", "125@2.5" });
    check (started, "faux FL lance (" + fake.getFullPathName() + ")");
    if (! started) return;
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    bool sawAlive = false, changed = false;
    while (py.isRunning() && juce::Time::getMillisecondCounterHiRes() - t0 < 15000.0)
    {
        pump();
        br.syncNow();
        sawAlive = sawAlive || br.getStatus().alive;
        if (! changed && juce::Time::getMillisecondCounterHiRes() - t0 > 1200.0)
        {
            changed = true;                         // pendant que FL tourne : nouveau pas sur le hi-hat
            p.openTrack ("Hat");
            s.setCurrentPattern (lh::defaultPattern);
            r.note (60, 3.0, 0.25);
            br.syncNow();
        }
        juce::Thread::sleep (30);
    }
    for (int i = 0; i < 4; ++i) { br.syncNow(); pump(); }
    const auto res = juce::JSON::parse (out.loadFileAsString());
    std::cout << "      " << py.readAllProcessOutput().trim() << std::endl;
    check (res.isObject(), "faux FL : resultat ecrit");
    if (! res.isObject()) return;
    const auto st = br.getStatus();
    check (sawAlive && st.channels.contains ("Hat") && st.linked.contains ("Hat") && ! st.linked.contains ("Lead"),
           "FL repond : channels vus, \"Hat\" lie, \"Lead\" non (" + st.linked.joinIntoString (",") + ")");
    check (res["errors"].size() == 0, "script : aucune erreur dans FL " + juce::JSON::toString (res["errors"], true));
    auto pats = res["patterns"];
    check (pats["1"]["name"].toString() == "Pattern 1" && pats["2"]["name"].toString() == "Refrain", "patterns crees et nommes dans FL : Pattern 1, Refrain");
    check ((int) pats["2"]["color"] == (int) (s.patternColour (p2).getARGB() & 0xffffff), "couleur du pattern passee a FL");
    auto hat1 = res["grid"]["Hat|1"], hat2 = res["grid"]["Hat|2"];
    juce::StringArray steps1;
    if (auto* a = hat1.getArray()) for (auto& x : *a) steps1.add (x[0].toString());
    check (steps1.joinIntoString (",") == "0,2,4,12", "hi-hat du pattern 1 en pas dans FL : " + steps1.joinIntoString (",") + " (dont la note ajoutee pendant)");
    check (hat2.size() == 1 && (int) hat2[0][0] == 8 && (int) hat2[0][1] == 62 && (int) hat2[0][2] == 100, "pattern 2 : pas 8, hauteur 62, velocite 100");
    check (! res["grid"].hasProperty ("Lead|1"), "rien d ecrit pour une piste sans channel FL");
    check ((int) res["current"] == 1, "FL suit le pattern choisi dans localHeart (2, puis 1)");
    // Paramètres > FL STUDIO : ce qu'on voit
    {
        ed.showWindow ("settings");
        auto& sp = ed.getSettings();
        sp.showTab (5);
        pump();
        const auto lines = sp.getFlPage().statusLines().joinIntoString ("\n");
        check (sp.getFlPage().isVisible() && lines.contains (juce::String::fromUTF8 ("✓ FL répond")) && lines.contains ("Hat")
               && lines.contains (juce::String::fromUTF8 ("✓ Script")), "Parametres > FL STUDIO : etat du lien affiche");
        std::cout << lines << std::endl;
        snapshot (ed.getWorkspace(), "LH_FL_SNAPSHOT");
        ed.getWorkspace().show ("settings", false);
    }
    check (std::abs ((double) res["tempo"] - 125.0) < 1.0e-6 && std::abs (p.getTempo() - 125.0) < 1.0e-6,
           "tempo : 130 envoye a FL, puis 125 regle dans FL revient dans localHeart (" + juce::String (p.getTempo()) + ")");

    // Le son : quand FL joue, la piste liée se tait dans localHeart (FL la joue), les autres non
    s.setCurrentPattern (lh::defaultPattern);
    p.timerCallbackForTests();
    const auto both = r.play (8.0, pump);
    check (mixtest::level (both, mixtest::hz (67)) > 0.01, "lecture FL : la piste non liee (Lead) joue dans localHeart");
    check (mixtest::level (both, mixtest::hz (60)) < 0.002, "lecture FL : la piste liee (Hat) ne joue pas en double ("
           + juce::String (mixtest::level (both, mixtest::hz (60)), 4) + ")");
    juce::SharedResourcePointer<UiSettings> ui;
    ui->setQuiet ("flPlays", false);                // réglage « FL joue les pistes liées » coupé
    p.timerCallbackForTests();
    const auto again = r.play (8.0, pump);
    check (mixtest::level (again, mixtest::hz (60)) > 0.01, "reglage coupe : localHeart rejoue la piste liee");
    ui->setQuiet ("flPlays", true);
}

inline void palette (LocalHeartEditor& ed, const std::function<void()>& pump)
{
    juce::SharedResourcePointer<UiSettings> ui;
    ui->setQuiet ("recentColours", juce::String());
    std::vector<juce::Colour> got;
    {
        ColourPalette pal (juce::Colours::red, [&] (juce::Colour c) { got.push_back (c); }, true);
        pal.setBounds (pal.getLocalBounds());
        const auto& sw = ColourPalette::swatches();
        check (sw.size() == 96, "palette : nuancier de 96 couleurs (12 teintes x 7 tons + 12 gris)");
        controltest::gesture (pal, { pal.swatchBounds (17).getCentre() });
        check (got.size() == 1 && got.back() == sw[17], "palette : un clic sur une case choisit sa couleur");
        check (ui->getString ("recentColours").startsWith (sw[17].toString()), "palette : la couleur va dans les recentes");
        controltest::gesture (pal, { pal.swatchBounds (90).getCentre() });
        controltest::gesture (pal, { pal.recentBounds (1).getCentre() });
        check (got.back() == sw[17], "palette : un clic sur une recente la reprend");
        const auto sq = pal.squareBounds();
        got.clear();
        controltest::gesture (pal, { pal.hueBounds().getRelativePoint (0.5f, 0.66f) });
        controltest::gesture (pal, { sq.getTopLeft() + juce::Point<int> (2, 2), sq.getCentre(), sq.getRelativePoint (0.95f, 0.1f) });
        const auto c = got.back();
        check (got.size() >= 4 && std::abs (c.getHue() - 0.66f) < 0.03f && c.getSaturation() > 0.85f && c.getBrightness() > 0.85f,
               "palette : carre + bande de teinte donnent une couleur sur mesure (" + c.toDisplayString (false) + ")");
        pal.hexEditor().setText ("#123456", false);
        pal.hexEditor().onReturnKey();
        check (got.back().getARGB() == 0xff123456u, "palette : code #RRGGBB");
        controltest::gesture (pal, { pal.autoBounds().getCentre() });
        check (got.back().isTransparent(), "palette : couleur automatique");
    }
    {
        // Couleur partagée avec la room : en glissant, un seul envoi, au lâcher
        got.clear();
        ColourPalette pal (juce::Colours::red, [&] (juce::Colour c) { got.push_back (c); }, true, false);
        pal.setBounds (pal.getLocalBounds());
        const auto sq = pal.squareBounds();
        controltest::gesture (pal, { sq.getCentre(), sq.getRelativePoint (0.3f, 0.3f), sq.getRelativePoint (0.8f, 0.2f) });
        check (got.size() == 1, "palette partagee : un seul envoi par glisser (" + juce::String ((int) got.size()) + ")");
    }
    // Paramètres > Apparence : la palette s'ouvre sur une couleur de l'interface et l'applique
    {
        ed.showWindow ("settings");
        auto& sp = ed.getSettings();
        sp.showTab (0);
        pump();
        ui->remove ("c.gridBar");
        const auto at = sp.swatchRect (4).getCentre();
        controltest::gesture (sp, { at });
        pump();
        auto* pal = controltest::findChild<ColourPalette> (*ed.getTopLevelComponent());
        check (pal != nullptr && pal->isShowing(), "Apparence : clic sur un carre -> la palette s'ouvre");
        if (pal != nullptr)
        {
            snapshot (*pal->getParentComponent(), "LH_PALETTE_SNAPSHOT");
            controltest::gesture (*pal, { pal->swatchBounds (40).getCentre() });
            pump();
            check (juce::Colour::fromString (ui->getString ("c.gridBar")) == ColourPalette::swatches()[40]
                   && theme::gridBar == ColourPalette::swatches()[40], "Apparence : la couleur choisie s'applique a l'interface");
            if (auto* box = pal->findParentComponentOfClass<juce::CallOutBox>()) box->dismiss();
            pump();
        }
        ui->remove ("c.gridBar");
        ed.getWorkspace().show ("settings", false);
    }
}

// Carte son de test : 2 entrées en temps réel, 440 Hz à 0.5 à gauche, 220 Hz à 0.25 à droite (pas de vrai micro dans les tests)
// Ce que fait la carte son de test (réglable entre deux ouvertures)
struct FakeCard
{
    bool outputs = false, oneMic = false, silent = false, howl = false;
    int block = 256;
    double rate = 48000.0;
    std::atomic<float> outRms { 0.0f };
    std::atomic<int> opens { 0 };
};
inline FakeCard fakeCard;

struct FakeInputDevice final : juce::AudioIODevice, juce::Thread
{
    FakeInputDevice() : juce::AudioIODevice ("Micro de test", "Test"), juce::Thread ("entree de test") {}
    ~FakeInputDevice() override { stop(); }
    juce::StringArray getOutputChannelNames() override        { return fakeCard.outputs ? juce::StringArray { "Sortie 1", "Sortie 2" } : juce::StringArray(); }
    juce::StringArray getInputChannelNames() override         { return { "Entree 1", "Entree 2" }; }
    juce::Array<double> getAvailableSampleRates() override    { return { 44100.0, 48000.0 }; }
    juce::Array<int> getAvailableBufferSizes() override       { return { 128, 256, 512 }; }
    int getDefaultBufferSize() override                       { return 256; }
    juce::String open (const juce::BigInteger& ins, const juce::BigInteger& outs, double sr, int bs) override
    {
        active = ins;
        active.setRange (2, 62, false);
        activeOut = fakeCard.outputs ? outs : juce::BigInteger();
        activeOut.setRange (2, 62, false);
        ++fakeCard.opens;
        rate = sr > 0.0 ? sr : 48000.0;
        block = bs > 0 ? bs : 256;
        opened = true;
        return {};
    }
    void close() override                                     { stop(); opened = false; }
    bool isOpen() override                                    { return opened; }
    void start (juce::AudioIODeviceCallback* cb) override
    {
        stop();
        callback = cb;
        if (cb != nullptr) { cb->audioDeviceAboutToStart (this); startThread(); }
    }
    void stop() override
    {
        stopThread (2000);
        if (auto* cb = std::exchange (callback, nullptr)) cb->audioDeviceStopped();
    }
    bool isPlaying() override                                 { return isThreadRunning(); }
    juce::String getLastError() override                      { return {}; }
    int getCurrentBufferSizeSamples() override                { return block; }
    double getCurrentSampleRate() override                    { return rate; }
    int getCurrentBitDepth() override                         { return 24; }
    juce::BigInteger getActiveOutputChannels() const override { return activeOut; }
    juce::BigInteger getActiveInputChannels() const override  { return active; }
    int getOutputLatencyInSamples() override                  { return block + 32; }
    int getInputLatencyInSamples() override                   { return block + 64; }
    void run() override
    {
        juce::AudioBuffer<float> b (2, block), o (2, block);
        double next = juce::Time::getMillisecondCounterHiRes();
        while (! threadShouldExit())
        {
            for (int i = 0; i < block; ++i, ++pos)
            {
                b.setSample (0, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * (double) pos / rate));
                b.setSample (1, i, 0.25f * (float) std::sin (juce::MathConstants<double>::twoPi * 220.0 * (double) pos / rate));
            }
            if (fakeCard.oneMic) b.clear (1, 0, block);
            if (fakeCard.silent) b.clear();
            if (fakeCard.howl) for (int i = 0; i < block; ++i) b.setSample (0, i, (i & 16) != 0 ? 1.0f : -1.0f);
            float* outs[2] { o.getWritePointer (0), o.getWritePointer (1) };
            const float* ins[2] {};
            int k = 0;
            for (int c = 0; c < 2; ++c) if (active[c]) ins[k++] = b.getReadPointer (c);
            callback->audioDeviceIOCallbackWithContext (ins, k, outs, activeOut.countNumberOfSetBits(), block, {});
            fakeCard.outRms = activeOut.isZero() ? 0.0f : juce::jmin (o.getRMSLevel (0, 0, block), o.getRMSLevel (1, 0, block));
            next += block * 1000.0 / rate;
            const double wait = next - juce::Time::getMillisecondCounterHiRes();
            if (wait > 1.0) juce::Thread::sleep ((int) wait);
        }
    }
    juce::BigInteger active, activeOut;
    double rate = fakeCard.rate;
    int block = fakeCard.block;
    juce::int64 pos = 0;
    bool opened = false;
    juce::AudioIODeviceCallback* callback = nullptr;
};

struct FakeInputType final : juce::AudioIODeviceType
{
    FakeInputType() : juce::AudioIODeviceType ("Test") {}
    void scanForDevices() override {}
    juce::StringArray getDeviceNames (bool inputs) const override { return inputs || fakeCard.outputs ? juce::StringArray { "Micro de test" } : juce::StringArray(); }
    int getDefaultDeviceIndex (bool) const override               { return 0; }
    int getIndexOfDevice (juce::AudioIODevice* d, bool asInput) const override { return d != nullptr && asInput ? 0 : -1; }
    bool hasSeparateInputsAndOutputs() const override             { return true; }
    juce::AudioIODevice* createDevice (const juce::String&, const juce::String& in) override
    {
        return in == "Micro de test" ? new FakeInputDevice() : nullptr;
    }
};

inline void waitReal (double ms, const std::function<void()>& pump)
{
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    while (juce::Time::getMillisecondCounterHiRes() - t0 < ms) { pump(); juce::Thread::sleep (5); }
}

inline void audioInput (mixtest::Rig& r, LocalHeartEditor& ed, const std::function<void()>& pump)
{
    auto& p = r.lh;
    auto& s = p.getSession();
    auto& ai = p.getAudioInput();
    ai.getDeviceManager().addAudioDeviceType (std::make_unique<FakeInputType>());

    ed.showWindow ("settings");
    auto& sp = ed.getSettings();
    sp.showTab (6);
    pump();
    auto& page = sp.getAudioPage();
    check (page.isShowing() && page.statusText().contains ("ferm"), "Parametres > AUDIO : page visible, entree fermee");

    page.inputButton().triggerClick();
    pump();
    check (ai.isOpen() && page.deviceSelector() != nullptr && page.deviceSelector()->isShowing(),
           "AUDIO : le bouton ouvre l'entree, avec le choix carte / entrees / frequence / buffer");
    check (ai.describe().contains ("Micro de test") && ai.describe().contains ("1 + 2") && std::abs (ai.deviceRate() - 48000.0) < 1.0,
           "AUDIO : entrees analogiques 1 + 2 ouvertes a la frequence de FL : " + ai.describe());
    snapshot (sp, "LH_AUDIO_SNAPSHOT");

    waitReal (300, pump);
    check (ai.level (0) > 0.42f && ai.level (0) < 0.55f && ai.level (1) > 0.2f && ai.level (1) < 0.3f,
           "AUDIO : vumetres (" + juce::String (ai.level (0), 3) + " / " + juce::String (ai.level (1), 3) + ")");
    page.gainSlider().setValue (-6.0, juce::sendNotificationSync);
    waitReal (400, pump);
    check (ai.level (0) > 0.2f && ai.level (0) < 0.28f, "AUDIO : gain -6 dB (" + juce::String (ai.level (0), 3) + ")");

    // Écoute : l'entrée sort par localHeart
    juce::AudioBuffer<float> buf (2, 512);
    juce::MidiBuffer midi;
    auto renderReal = [&] (int blocks, const std::function<void (int)>& each)
    {
        double next = juce::Time::getMillisecondCounterHiRes();
        for (int i = 0; i < blocks; ++i)
        {
            p.processBlock (buf, midi);
            if (each) each (i);
            if (i % 4 == 0) pump();
            next += 512.0 * 1000.0 / 48000.0;
            const double w = next - juce::Time::getMillisecondCounterHiRes();
            if (w > 1.0) juce::Thread::sleep ((int) w);
        }
    };
    float rms = 0.0f;
    renderReal (40, [&] (int i) { if (i >= 30) rms = juce::jmax (rms, buf.getRMSLevel (0, 0, 512)); });
    check (ai.monitor.load() && ! ai.isDirect() && rms > 0.12f && rms < 0.2f, "AUDIO : on s'entend des l'ouverture, par FL (carte sans sortie) (rms " + juce::String (rms, 3) + ")");
    page.monitorButton().triggerClick();
    pump();
    renderReal (10, {});
    check (buf.getRMSLevel (0, 0, 512) < 1.0e-4f, "AUDIO : ecoute coupee -> silence");

    // Entrée branchée sur un insert du mixer (« Input » de FL) : elle passe par l'insert, même sans l'écoute
    {
        auto& mv = ed.getMixerView();
        ed.showWindow ("mixer");
        pump();
        const int k = mv.createUpTo ((int) s.insertOrder().size());
        check (k > 0, "MIXER : un insert pour l'entree audio (" + juce::String (k) + ")");
        mv.setInput (k, 1);                                 // entrée 1 seule, des deux côtés
        pump();
        float l = 0.0f, rr = 0.0f;
        renderReal (40, [&] (int i) { if (i >= 30) { l = juce::jmax (l, buf.getRMSLevel (0, 0, 512)); rr = juce::jmax (rr, buf.getRMSLevel (1, 0, 512)); } });
        check (ai.routeInsert.load() == k && l > 0.12f && l < 0.2f && rr > 0.12f && rr < 0.2f,
               "MIXER : entree 1 dans l'insert -> elle sort, des deux cotes (" + juce::String (l, 3) + " / " + juce::String (rr, 3) + ")");
        mv.setInput (k, 2);
        pump();
        l = 0.0f;
        renderReal (30, [&] (int i) { if (i >= 20) l = juce::jmax (l, buf.getRMSLevel (0, 0, 512)); });
        check (l > 0.06f && l < 0.11f, "MIXER : entree 2 (plus faible) dans l'insert (" + juce::String (l, 3) + ")");
        {
            auto in = *s.findInsert (k);
            in.muted = true;
            p.mixSetInsert (k, in);
        }
        pump();
        renderReal (12, {});
        check (buf.getRMSLevel (0, 0, 512) < 1.0e-4f, "MIXER : insert coupe -> l'entree ne sort plus (elle passe bien par lui)");
        {
            auto in = *s.findInsert (k);
            in.muted = false;
            p.mixSetInsert (k, in);
        }
        mv.setInput (k, -1);
        pump();
        renderReal (12, {});
        check (ai.routeInsert.load() < 0 && buf.getRMSLevel (0, 0, 512) < 1.0e-4f, "MIXER : entree (aucune) -> silence");
        ed.showWindow ("settings");
        pump();
    }

    // Enregistrement : armé, REC, FL joue depuis le temps 8 pendant ~1,2 s -> une piste Micro et son clip
    page.armButton().triggerClick();
    waitReal (150, pump);
    s.setSongMode (true);
    {
        lh::Clip far;                                   // un morceau assez long pour que le temps 8 existe
        far.id = s.newId();
        far.pat = s.getCurrentPattern();
        far.lane = 3;
        far.start = 32.0;
        far.len = 4.0;
        p.setClip (far);
    }
    s.setRecording (true);
    r.head.playing = true;
    r.head.ppq = 8.0;
    bool sawRec = false;
    renderReal (112, [&] (int) { r.head.ppq += 512.0 / 24000.0; sawRec = sawRec || ai.isRecording(); });
    r.head.playing = false;
    renderReal (4, {});
    s.setRecording (false);
    check (sawRec, "AUDIO : REC + lecture -> enregistre");
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    while (p.getLastTake().isEmpty() && juce::Time::getMillisecondCounterHiRes() - t0 < 3000.0) { pump(); juce::Thread::sleep (10); }
    std::cout << p.getLastTake() << std::endl;
    const lh::Track* micro = nullptr;
    for (auto& [id, t] : s.getTracks()) if (id.startsWith ("Micro")) micro = &t;
    check (micro != nullptr, "AUDIO : la prise devient une piste Micro (sampler)");
    const lh::Clip* clip = nullptr;
    for (auto& [id, c] : s.getClips()) if (s.patternName (c.pat).startsWith ("Micro")) clip = &c;
    check (clip != nullptr && std::abs (clip->start - 8.0) < 0.02 && clip->lane == 0,
           "AUDIO : clip pose au temps ou l'enregistrement a commence (" + juce::String (clip != nullptr ? clip->start : -1.0, 3) + ")");
    if (micro != nullptr)
    {
        juce::String sid;
        for (auto& sl : micro->slots) if (sl.used) sid = lh::builtin::sampleOfState (sl.state);
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (s.getSamples().fileFor (sid)));
        check (rd != nullptr && rd->numChannels == 2 && std::abs (rd->sampleRate - 48000.0) < 1.0, "AUDIO : prise en WAV stereo 48 kHz (partagee)");
        if (rd != nullptr)
        {
            juce::AudioBuffer<float> a ((int) rd->numChannels, (int) rd->lengthInSamples);
            rd->read (&a, 0, (int) rd->lengthInSamples, 0, true, true);
            int crossings = 0;
            for (int i = 1; i < a.getNumSamples(); ++i) if ((a.getSample (0, i - 1) < 0.0f) != (a.getSample (0, i) < 0.0f)) ++crossings;
            const double hz = crossings / 2.0 / (a.getNumSamples() / 48000.0);
            const float pk = a.getMagnitude (0, 0, a.getNumSamples());
            check (std::abs (hz - 440.0) < 5.0 && pk > 0.2f && pk < 0.28f,
                   "AUDIO : le son enregistre est celui de l'entree (" + juce::String (hz, 1) + " Hz, crete " + juce::String (pk, 3) + ")");
            // La note du pattern dure ce que dure la prise
            double noteLen = 0.0;
            if (clip != nullptr)
                for (auto& [nid, n] : micro->notes) if (n.pat == clip->pat) noteLen = n.len;
            const double fileBeats = (double) rd->lengthInSamples / 48000.0 * p.getTempo() / 60.0;
            check (std::abs (noteLen - fileBeats) < 0.02 && fileBeats > 1.5, "AUDIO : le clip joue toute la prise ("
                   + juce::String (noteLen, 2) + " temps)");
        }
    }
    // « Enregistrer maintenant » : sans FL, localHeart lance sa lecture et enregistre ; un 2e clic arrête et pose la prise
    {
        const auto before = p.getLastTake();
        page.recordButton().triggerClick();
        pump();
        bool rec = false;
        renderReal (70, [&] (int) { rec = rec || ai.isRecording(); });
        check (rec && s.isRecording() && p.isPlaying(), "AUDIO : Enregistrer maintenant -> lecture + enregistrement");
        page.recordButton().triggerClick();
        pump();
        renderReal (6, {});
        const auto t1 = juce::Time::getMillisecondCounterHiRes();
        while (p.getLastTake() == before && juce::Time::getMillisecondCounterHiRes() - t1 < 3000.0) { pump(); juce::Thread::sleep (10); }
        check (! s.isRecording() && ! p.isPlaying() && p.getLastTake().contains ("Micro 2"), "AUDIO : 2e clic -> arret, prise posee : " + p.getLastTake());
    }
    page.inputButton().triggerClick();
    pump();
    check (! ai.isOpen() && page.deviceSelector() == nullptr, "AUDIO : le bouton referme l'entree");
    s.setSongMode (false);
    ed.getWorkspace().show ("settings", false);
}

}
#include "SamplerTest.h"
#include "RecTest.h"
namespace studiotest
{
inline int run (const std::function<void()>& pumpOnce)
{
    auto pump = [&] { for (int i = 0; i < 12; ++i) pumpOnce(); };
    auto r = std::make_unique<mixtest::Rig>();
    if (juce::SystemStats::getEnvironmentVariable ("LH_ONLY_HOSTCLOSE", {}).isNotEmpty())   // mise au point
    {
        hostClosesWhileFullScreen (*r, pump);
        return failures == 0 ? 0 : 1;
    }
    auto& p = r->lh;
    std::unique_ptr<juce::AudioProcessorEditor> edp (p.createEditorIfNeeded());
    auto* ed = dynamic_cast<LocalHeartEditor*> (edp.get());
    ed->setSize (1500, 920);
    ed->addToDesktop (0);
    ed->setVisible (true);
    pump();

    snapshot (*ed, "LH_EDITOR_SNAPSHOT");
    std::cout << "--- plein ecran" << std::endl;
    fullScreen (*ed, pump);

    std::cout << "--- palette de couleurs" << std::endl;
    palette (*ed, pump);

    std::cout << "--- lien avec FL" << std::endl;
    flBridge (*r, *ed, pump);

    std::cout << "--- entree audio" << std::endl;
    audioInput (*r, *ed, pump);

    std::cout << "--- REC" << std::endl;
    rectest::run (*r, *ed, pump);

    std::cout << "--- sampler" << std::endl;
    sampler (*r, *ed, pump);

    p.editorBeingDeleted (edp.get());
    edp.reset();
    pump();
    std::cout << "--- FL ferme la fenetre en plein ecran" << std::endl;
    hostClosesWhileFullScreen (*r, pump);
    r.reset();
    std::cout << "STUDIO : " << failures << " echec(s)" << std::endl;
    return failures == 0 ? 0 : 1;
}
}
