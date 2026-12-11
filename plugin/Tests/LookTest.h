#pragma once
// Logo aux ailes, boutons lumineux et vumètre du Sound Design : vérifiés sur le rendu réel.
// LH_LOOK_DIR=dossier : enregistre les captures (logo image par image, boutons, page).
#include "../Source/SoundDesign.h"
#include "../Source/PluginEditor.h"
#include "MixTest.h"

namespace looktest
{
inline int failures = 0;
inline void check (bool ok, const juce::String& what)
{
    std::cout << (ok ? "OK    " : "ECHEC ") << what << std::endl;
    if (! ok) ++failures;
}

inline juce::File outDir()
{
    const auto d = juce::SystemStats::getEnvironmentVariable ("LH_LOOK_DIR", {});
    return d.isEmpty() ? juce::File() : juce::File (d);
}

inline void save (const juce::Image& img, const juce::String& name)
{
    if (outDir() == juce::File()) return;
    outDir().createDirectory();
    auto f = outDir().getChildFile (name);
    f.deleteFile();
    juce::FileOutputStream os (f);
    juce::PNGImageFormat().writeImageToStream (img, os);
}

inline juce::Image render (juce::Component& c, float scale = 1.0f)
{
    return c.createComponentSnapshot (c.getLocalBounds(), true, scale);
}

/** Luminosité moyenne d'une zone (0..1) */
inline float brightness (const juce::Image& img, juce::Rectangle<int> r)
{
    double sum = 0.0;
    int n = 0;
    for (int y = r.getY(); y < r.getBottom(); ++y)
        for (int x = r.getX(); x < r.getRight(); ++x) { sum += img.getPixelAt (x, y).getPerceivedBrightness(); ++n; }
    return n > 0 ? (float) (sum / n) : 0.0f;
}

inline juce::MouseEvent mouseAt (juce::Component& c, juce::Point<int> p)
{
    const auto now = juce::Time::getCurrentTime();
    return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), p.toFloat(), juce::ModifierKeys::leftButtonModifier,
                             1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, p.toFloat(), now, 1, false);
}

inline void wingsLogo()
{
    WingsButton w;
    w.setTint (juce::Colour (0xff3dff7f), juce::Colour (0xff081a0d), true);
    w.setBounds (0, 0, 100, 64);
    const auto box = w.getLocalBounds().toFloat().expanded (0.5f);

    // Au repos : les ailes respirent à peine, le dessin reste entier
    float restMin = 1.0f, restMax = -1.0f, worstJump = 0.0f, prev = w.getLift();
    bool inside = true;
    for (int i = 0; i < 90; ++i)
    {
        w.step (1.0 / 30.0);
        const float l = w.getLift();
        restMin = juce::jmin (restMin, l);
        restMax = juce::jmax (restMax, l);
        worstJump = juce::jmax (worstJump, std::abs (l - prev));
        prev = l;
        inside = inside && box.contains (w.getDrawnBounds());
    }
    check (restMax - restMin > 0.03f && restMax < 0.07f && restMin > -0.07f,
           "logo : au repos les ailes respirent doucement (de " + juce::String (restMin, 3) + " a " + juce::String (restMax, 3) + " rad)");

    // Survol : vrai battement, chaque image proche de la précédente (pas d'à-coup), rien n'est coupé
    w.mouseEnter (mouseAt (w, { 50, 30 }));
    float hovMin = 1.0f, hovMax = -1.0f;
    juce::Image strip (juce::Image::ARGB, 8 * 300, 192, true);
    for (int i = 0; i < 180; ++i)
    {
        w.step (1.0 / 60.0);
        const float l = w.getLift();
        if (i > 60) { hovMin = juce::jmin (hovMin, l); hovMax = juce::jmax (hovMax, l); }
        worstJump = juce::jmax (worstJump, std::abs (l - prev));
        prev = l;
        inside = inside && box.contains (w.getDrawnBounds());
        if (i >= 120 && (i - 120) % 3 == 0 && (i - 120) / 3 < 8)
        {
            juce::Graphics sg (strip);
            sg.setColour (juce::Colour (0xff081a0d));
            sg.fillRect ((i - 120) / 3 * 300, 0, 300, 192);
            sg.drawImageAt (render (w, 3.0f), (i - 120) / 3 * 300, 0);
        }
    }
    save (strip, "logo-battement.png");
    check (hovMax > 0.25f && hovMin < -0.12f, "logo : au survol les ailes battent (de " + juce::String (hovMin, 2) + " a " + juce::String (hovMax, 2) + " rad)");

    w.mouseExit (mouseAt (w, { 200, 30 }));
    for (int i = 0; i < 150; ++i)
    {
        w.step (1.0 / 60.0);
        worstJump = juce::jmax (worstJump, std::abs (w.getLift() - prev));
        prev = w.getLift();
        inside = inside && box.contains (w.getDrawnBounds());
    }
    check (std::abs (w.getLift()) < 0.06f && w.getEnergy() < 0.05f, "logo : la souris partie, les ailes reviennent au repos en douceur");
    check (worstJump < 0.10f, "logo : mouvement continu, aucun saut d'une image a l'autre (max " + juce::String (worstJump, 3) + " rad)");
    check (inside, "logo : les ailes ne sont jamais coupees par le bord, meme au plus haut du battement");

    // Dessin : symétrique, d'un seul tenant au milieu (le cœur relie les ailes), net
    auto img = render (w, 2.0f);
    save (img, "logo-repos.png");
    double diff = 0.0, ink = 0.0;
    const int W = img.getWidth(), H = img.getHeight();
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W / 2; ++x)
        {
            const float a = img.getPixelAt (x, y).getFloatAlpha(), b = img.getPixelAt (W - 1 - x, y).getFloatAlpha();
            diff += std::abs (a - b);
            ink += a + b;
        }
    check (ink > 0.0 && diff / ink < 0.03, "logo : les deux ailes sont symetriques (ecart " + juce::String (100.0 * diff / juce::jmax (1.0, ink), 2) + " %)");
    int run = 0, best = 0;
    for (int y = 0; y < H; ++y)
    {
        run = img.getPixelAt (W / 2, y).getFloatAlpha() > 0.9f ? run + 1 : 0;
        best = juce::jmax (best, run);
    }
    check (best >= 10, "logo : pas de fente au milieu, le coeur joint les deux ailes (" + juce::String (best) + " px pleins)");
    int opaque = 0;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) opaque += img.getPixelAt (x, y).getFloatAlpha() > 0.9f ? 1 : 0;
    check (opaque > W * H / 8, "logo : les ailes sont bien dessinees (" + juce::String (opaque) + " px)");

    // Le cœur bat même au repos
    auto a = render (w);
    bool beats = false;
    for (int i = 0; i < 30 && ! beats; ++i)
    {
        w.step (1.0 / 30.0);
        auto b = render (w);
        beats = std::abs (brightness (a, { 45, 31, 10, 8 }) - brightness (b, { 45, 31, 10, 8 })) > 0.004f;
    }
    check (beats, "logo : le coeur bat");

    // Clic : ouvre la page, gros battement
    bool clicked = false;
    w.onClick = [&] { clicked = true; };
    w.mouseDown (mouseAt (w, { 50, 30 }));
    w.mouseUp (mouseAt (w, { 50, 30 }));
    check (clicked && w.getEnergy() > 0.9f, "logo : un clic declenche l'action et un grand battement");

    // Version claire (panneau instrument, thème clair) : dessin entier aussi
    WingsButton flat;
    flat.setTint (juce::Colour (0xff222222), juce::Colour (0xffeeeeee));
    flat.setBounds (0, 0, 86, 42);
    auto fi = render (flat, 2.0f);
    save (fi, "logo-clair.png");
    check (flat.getLocalBounds().toFloat().expanded (0.5f).contains (flat.getDrawnBounds()), "logo : version panneau instrument, dessin entier");
}

inline void amberButtons()
{
    AmberButton b ("MODULE", "test");
    b.setBounds (0, 0, 86, 100);
    const auto lens = juce::Rectangle<int> (33, 50, 20, 20);
    auto on = render (b);
    b.lit = false;
    auto off = render (b);
    b.lit = true;
    b.setState (juce::Button::buttonDown);
    auto down = render (b);
    b.setState (juce::Button::buttonNormal);
    check (brightness (on, lens) > brightness (off, lens) * 1.6f, "bouton : allume, la lentille eclaire (" + juce::String (brightness (on, lens), 2)
           + " / eteint " + juce::String (brightness (off, lens), 2) + ")");
    double moved = 0.0;
    for (int y = 30; y < 100; ++y)
        for (int x = 0; x < 86; ++x) moved += std::abs (on.getPixelAt (x, y).getPerceivedBrightness() - down.getPixelAt (x, y).getPerceivedBrightness());
    check (moved > 30.0, "bouton : enfonce, la lentille descend dans sa bague");
    juce::Image trio (juce::Image::ARGB, 86 * 3 * 2, 200, true);
    {
        juce::Graphics g (trio);
        g.fillAll (juce::Colour (0xff57533f));
        g.drawImage (on, 0, 0, 172, 200, 0, 0, 86, 100);
        g.drawImage (down, 172, 0, 172, 200, 0, 0, 86, 100);
        g.drawImage (off, 344, 0, 172, 200, 0, 0, 86, 100);
    }
    save (trio, "boutons.png");
}

inline void gauge()
{
    OutputGauge vu;
    vu.setBounds (0, 0, 168, 94);
    for (int i = 0; i < 60; ++i) vu.setLevel (0.0f);
    auto zero = render (vu);
    check (std::abs (vu.getNeedle()) < 0.01f, "vumetre : aiguille a 0 sans son");
    for (int i = 0; i < 60; ++i) vu.setLevel (0.5f);
    auto half = render (vu);
    check (std::abs (vu.getNeedle() - 0.5f) < 0.01f && ! vu.isPeakLit(), "vumetre : a 50 % l'aiguille est au milieu, voyant eteint");
    double moved = 0.0;
    for (int y = 0; y < 94; ++y)
        for (int x = 0; x < 168; ++x) moved += std::abs (zero.getPixelAt (x, y).getPerceivedBrightness() - half.getPixelAt (x, y).getPerceivedBrightness());
    check (moved > 20.0, "vumetre : l'aiguille bouge a l'ecran");
    vu.setLevel (1.0f);
    check (vu.isPeakLit(), "vumetre : le voyant rouge s'allume quand ca sature");
    save (render (vu, 2.0f), "vumetre.png");
    juce::Thread::sleep (950);
    vu.setLevel (0.2f);
    check (! vu.isPeakLit(), "vumetre : le voyant s'eteint ensuite");
}

inline void soundPage (const std::function<void()>& pump)
{
    auto r = std::make_unique<mixtest::Rig>();
    std::unique_ptr<juce::AudioProcessorEditor> edp (r->lh.createEditorIfNeeded());
    auto* ed = dynamic_cast<LocalHeartEditor*> (edp.get());
    ed->setSize (1500, 920);
    ed->showWindow ("sound");
    for (int i = 0; i < 20; ++i) pump();
    auto& page = ed->getSoundPage();
    std::vector<AmberButton*> btns;
    for (auto* c : page.getChildren()) if (auto* b = dynamic_cast<AmberButton*> (c)) btns.push_back (b);
    bool apart = btns.size() == 6;
    auto taken = [&] (juce::Rectangle<int> a, juce::Rectangle<int> b) { return a.intersects (b); };
    for (size_t i = 0; i < btns.size(); ++i)
    {
        apart = apart && ! taken (btns[i]->getBounds(), page.getGauge().getBounds()) && ! taken (btns[i]->getBounds(), page.getGrilleArea());
        if (i > 0) apart = apart && btns[i]->getX() > btns[i - 1]->getRight();
    }
    check (apart, "facade : vumetre, 6 boutons et haut-parleur cote a cote, sans chevauchement");
    check (page.getLocalBounds().contains (page.getGauge().getBounds()) && page.getLocalBounds().contains (page.getGrilleArea())
           && (btns.empty() || page.getLocalBounds().contains (btns.back()->getBounds())),
           "facade : tout tient dans la page");
    check (page.getWings().getY() >= 0 && page.getWings().getWidth() >= 90, "facade : le logo est en haut a gauche de l'ecran");
    save (page.createComponentSnapshot (page.getLocalBounds()), "sound-design.png");
    edp.reset();
    r.reset();
}

inline int run (const std::function<void()>& pumpOnce)
{
    auto pump = [&] { for (int i = 0; i < 12; ++i) pumpOnce(); };
    std::cout << "--- logo" << std::endl;
    wingsLogo();
    std::cout << "--- boutons" << std::endl;
    amberButtons();
    std::cout << "--- vumetre" << std::endl;
    gauge();
    std::cout << "--- page Sound Design" << std::endl;
    soundPage (pump);
    std::cout << "LOOK : " << failures << " echec(s)" << std::endl;
    return failures == 0 ? 0 : 1;
}
}
