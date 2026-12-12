// Retard du réseau (--net-test, lancé par ci/net-room.sh avec deux vrais serveurs) : message traité dès son arrivée,
// serveur de cette machine reconnu et joint en direct, son reçu avec une réserve qui suit le réseau.
#pragma once
#include "MixTest.h"
#include "../Source/LiveCodec.h"
#include "../Source/LocalServer.h"

namespace nettest
{
inline int failures = 0;
inline void check (bool ok, const juce::String& what)
{
    std::cout << (ok ? "OK    " : "ECHEC ") << what << std::endl;
    if (! ok) ++failures;
}

// Un son de 440 Hz envoyé par paquets de 10 ms ; chaque paquet met 18 ms plus un à-coup au hasard (en ordre, comme en TCP)
struct Wire { int holes = 0, late = 0; double reserve = 0.0, clicks = 0.0; };
inline Wire stream (double jitterMs, double secs)
{
    lh::StreamPlayer pl;
    lh::adpcm::Channel enc[2];
    juce::Random rnd (11);
    const double sr = 48000.0;
    std::vector<std::pair<double, juce::MemoryBlock>> air;
    double last = 0.0;
    std::vector<float> a (480);
    for (int k = 0; k < (int) (secs * 100.0); ++k)
    {
        for (int i = 0; i < 480; ++i) a[(size_t) i] = 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * (k * 480 + i) / sr);
        juce::MemoryBlock mb;
        lh::adpcm::encode (enc, a.data(), a.data(), 480, mb);
        last = juce::jmax (last, (k + 1) * 10.0 + 18.0 + rnd.nextDouble() * jitterMs);
        air.push_back ({ last, mb });
    }
    Wire w;
    size_t next = 0;
    float l[512], r[512], prev = 0.0f;
    const double blockMs = 512.0 * 1000.0 / sr;
    int holesMid = 0;
    for (double t = 0.0; t < secs * 1000.0; t += blockMs)
    {
        while (next < air.size() && air[next].first <= t) { pl.push (air[next].second.getData(), air[next].second.getSize(), sr); ++next; }
        juce::zeromem (l, sizeof (l));
        juce::zeromem (r, sizeof (r));
        pl.read (l, r, 512, sr);
        for (float v : l) { w.clicks = juce::jmax (w.clicks, (double) std::abs (v - prev)); prev = v; }
        if (t < secs * 500.0) holesMid = pl.getHoles();
    }
    w.holes = pl.getHoles();
    w.late = w.holes - holesMid;
    w.reserve = pl.getReserve() * 1000.0;
    return w;
}

inline int run (LocalHeartProcessor& p, const juce::String& here, const juce::String& other, const std::function<void()>& pump)
{
    auto waitFor = [&] (const std::function<bool()>& ok, int ms)
    {
        const auto t0 = juce::Time::getMillisecondCounter();
        while (! ok()) { if (juce::Time::getMillisecondCounter() - t0 > (juce::uint32) ms) return false; pump(); }
        return true;
    };
    for (double j : { 5.0, 30.0, 80.0 })
    {
        const auto w = stream (j, 30.0);
        check (w.late <= 1 && w.clicks < 0.12, "SON RECU : a-coups de " + juce::String (j, 0) + " ms -> reserve " + juce::String (w.reserve, 0)
               + " ms, " + juce::String (w.holes) + " trou(s) au debut, " + juce::String (w.late) + " ensuite (avant : 160 ms pour tout le monde)");
    }

    // Le serveur de cette machine
    const int port = here.fromLastOccurrenceOf (":", false, false).getIntValue();
    auto find = [&] (const juce::String& remote, int localPort, double& ms)
    {
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        lh::LocalServerCheck c (remote, localPort, {});
        waitFor ([&] { return c.isDone(); }, 8000);
        ms = juce::Time::getMillisecondCounterHiRes() - t0;
        return c.getUrl();
    };
    double ms = 0.0;
    const auto direct = "ws://127.0.0.1:" + juce::String (port);
    check (find (here, port, ms) == direct, "SERVEUR : le meme tourne ici -> en direct, trouve en " + juce::String (juce::roundToInt (ms)) + " ms");
    check (find (other, port, ms) == other, "SERVEUR : un autre serveur tourne ici -> on garde l'adresse demandee");
    check (find (other, 8761, ms) == other && ms < 700.0, "SERVEUR : rien ici -> l'adresse demandee, " + juce::String (juce::roundToInt (ms)) + " ms perdues");

    // Une vraie room : connexion en direct, et aller-retour sans attente dans le plugin
    auto& s = p.getSession();
    s.createRoom ("A");
    check (waitFor ([&] { return s.getStatus() == lh::Session::Status::online; }, 8000), "ROOM : connecte");
    check (s.isDirect(), "ROOM : en direct avec le serveur de cette machine");
    check (waitFor ([&] { return s.getPingMs() >= 0.0; }, 6000), "ROOM : aller-retour mesure");
    const auto t0 = juce::Time::getMillisecondCounter();
    while (juce::Time::getMillisecondCounter() - t0 < 7000) pump();
    check (s.getPingMs() >= 0.0 && s.getPingMs() < 12.0, "ROOM : aller-retour " + juce::String (s.getPingMs(), 2) + " ms, traitement compris (avant : jusqu'a 17 ms d'attente a l'arrivee)");
    s.disconnect();
    std::cout << "RESEAU : " << failures << " echec(s)" << std::endl;
    return failures > 0 ? 1 : 0;
}
}
