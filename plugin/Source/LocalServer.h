#pragma once
// Le serveur de la room tourne souvent sur l'ordinateur d'un des deux. Passer alors par Internet (tunnel) pour
// parler à sa propre machine coûte des dizaines de ms à chaque message, et envoie deux fois les samples.
// Ici : on regarde si ce même serveur répond sur cette machine ; si oui, on s'y connecte en direct.
#include <juce_core/juce_core.h>

namespace lh
{
class LocalServerCheck : private juce::Thread
{
public:
    static constexpr int defaultPort = 8787;

    /** done : appelé sur le thread de recherche, une fois le résultat connu. */
    LocalServerCheck (juce::String remoteUrl, int localPort, std::function<void()> done)
        : juce::Thread ("localHeart : serveur local"), remote (std::move (remoteUrl)), port (localPort), onDone (std::move (done))
    {
        startThread();
    }
    ~LocalServerCheck() override { stopThread (5000); }

    bool isDone() const         { return finished.load (std::memory_order_acquire); }
    /** L'adresse à utiliser (après isDone) : celle de cette machine si c'est le même serveur, sinon la même */
    juce::String getUrl() const { return result; }

    static int portToTry()      { const int p = juce::SystemStats::getEnvironmentVariable ("LOCALHEART_LOCAL_PORT", {}).getIntValue(); return p > 0 ? p : defaultPort; }
    static bool forTests()      { return juce::SystemStats::getEnvironmentVariable ("LOCALHEART_LOCAL_PORT", {}).isNotEmpty(); }
    static bool isThisMachine (const juce::String& url)
    {
        return url.containsIgnoreCase ("//127.0.0.1") || url.containsIgnoreCase ("//localhost") || url.containsIgnoreCase ("//[::1]");
    }

    /** L'identité du serveur localHeart qui répond ici (vide : rien, ou autre chose) */
    static juce::String idOnThisMachine (int port)
    {
        juce::StreamingSocket s;
        if (! s.connect ("127.0.0.1", port, 150)) return {};
        const juce::String ask = "GET / HTTP/1.0\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n";
        if (s.write (ask.toRawUTF8(), (int) ask.getNumBytesAsUTF8()) <= 0) return {};
        juce::MemoryOutputStream out;
        char buf[2048];
        while (out.getDataSize() < 1 << 18 && s.waitUntilReady (true, 400) == 1)
        {
            const int n = s.read (buf, sizeof (buf), false);
            if (n <= 0) break;
            out.write (buf, (size_t) n);
        }
        const auto all = out.toUTF8();
        return idFrom (all.fromFirstOccurrenceOf ("\r\n\r\n", false, false));
    }

    static juce::String idAt (const juce::String& wsUrl)
    {
        auto u = wsUrl.startsWithIgnoreCase ("wss://") ? "https://" + wsUrl.substring (6)
               : wsUrl.startsWithIgnoreCase ("ws://")  ? "http://" + wsUrl.substring (5) : wsUrl;
        if (auto in = juce::URL (u).createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                                           .withConnectionTimeoutMs (2500)
                                                           .withExtraHeaders ("ngrok-skip-browser-warning: 1")))
            return idFrom (in->readEntireStreamAsString());
        return {};
    }

private:
    static juce::String idFrom (const juce::String& body)
    {
        const auto j = juce::JSON::parse (body);
        return j["app"].toString() == "localHeart" ? j["id"].toString() : juce::String();
    }

    void run() override
    {
        result = remote;
        if (const auto here = idOnThisMachine (port); here.isNotEmpty() && ! threadShouldExit() && idAt (remote) == here)
            result = "ws://127.0.0.1:" + juce::String (port);
        finished.store (true, std::memory_order_release);
        if (! threadShouldExit() && onDone != nullptr) onDone();
    }

    const juce::String remote;
    const int port;
    std::function<void()> onDone;
    juce::String result;
    std::atomic<bool> finished { false };
};
}
