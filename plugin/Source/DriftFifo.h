#pragma once
// Passage de l'entrée de la carte son (son horloge, ses blocs) au thread audio de FL (une autre fréquence,
// des blocs de taille variable). Garde le moins d'avance possible, sans trou ni saut : la vitesse de lecture
// est ajustée de quelques millièmes pour suivre l'autre horloge.
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>

namespace lh
{
class DriftFifo
{
public:
    static constexpr int size = 1 << 15;

    /** Thread de la carte son : nouveau départ (carte rouverte) */
    void restart()                                   { epoch.fetch_add (1, std::memory_order_release); }

    /** Thread de la carte son */
    void write (const float* l, const float* r, int n)
    {
        auto w = written.load (std::memory_order_relaxed);
        for (int i = 0; i < n; ++i, ++w)
        {
            const auto k = (size_t) (w & (size - 1));
            data[0][k] = l[i];
            data[1][k] = r[i];
        }
        written.store (w, std::memory_order_release);
    }

    /** Thread de FL : ajoute n échantillons à (l, r). ratio = fréquence de la carte / celle de FL.
        devBlock, hostBlock : taille des blocs de chacun. Rien n'est ajouté tant que l'avance n'est pas faite.
        ending : dernier bloc (l'écoute est coupée), en fondu. */
    void addTo (float* l, float* r, int n, double ratio, int devBlock, int hostBlock, bool ending = false)
    {
        if (n <= 0) return;
        if (ending && ! primed) { started = false; return; }
        const auto w = written.load (std::memory_order_acquire);
        if (const auto e = epoch.load (std::memory_order_acquire); e != seenEpoch || ! started)
        {
            seenEpoch = e;
            started = true;
            primed = false;
            from = w;
            extra = 0;
        }
        const double margin = 48.0 + extra;
        const double want = devBlock + juce::jmax (hostBlock, n) * ratio + margin + 4.0;
        double avail = (double) w - pos;
        if (! ending && primed && avail > juce::jmin (want * 3.0 + 2048.0, (double) size - devBlock - 64.0)) primed = false;   // FL s'est arrêté un moment
        if (! primed)
        {
            if ((double) (w - from) < want) return;
            pos = (double) w - want;
            avail = want;
            primed = true;
            fade = 0.0f;
            speed = 1.0;
            low = 1.0e9;
            count = 0;
        }

        const double step = ratio * speed;
        // Pas assez d'avance pour ce bloc : on finit en fondu, et on gardera un peu plus de marge
        const bool dry = ending || avail < n * step + 3.0;
        const int m = dry ? juce::jlimit (0, n, (int) ((avail - 3.0) / step)) : n;
        for (int i = 0; i < m; ++i)
        {
            const auto i0 = (juce::int64) pos;
            const float t = (float) (pos - (double) i0);
            fade = juce::jmin (1.0f, fade + 1.0f / 96.0f);
            const float g = dry ? fade * (float) (m - i) / (float) m : fade;
            lastL = g * at (0, i0, t);
            lastR = g * at (1, i0, t);
            l[i] += lastL;
            r[i] += lastR;
            pos += step;
        }
        for (int i = m; i < n; ++i) { lastL *= 0.96f; lastR *= 0.96f; l[i] += lastL; r[i] += lastR; }   // plus rien : on s'éteint sans clic
        if (ending) { primed = started = false; return; }
        if (dry)
        {
            primed = false;
            from = w;
            extra = juce::jmin (2048, extra + juce::jmax (32, devBlock / 4));
            ++dryRuns;
            return;
        }

        // Le plus petit niveau vu pendant une demi-seconde doit rester à « margin »
        const double left = (double) w - pos;
        low = juce::jmin (low, left);
        filled.store ((float) (left + n * step), std::memory_order_relaxed);
        count += n;
        const double hostRate = 48000.0;
        if (count > hostRate * 0.5)
        {
            speed = 1.0 + juce::jlimit (-0.004, 0.004, (low - margin) / (hostRate * ratio * 2.0));
            low = 1.0e9;
            count = 0;
        }
    }

    /** Avance actuelle, en échantillons de la carte */
    float latency() const                            { return filled.load (std::memory_order_relaxed); }
    /** Nombre de trous depuis le début (tests, diagnostic) */
    int gaps() const                                 { return dryRuns.load(); }

private:
    float at (int c, juce::int64 i, float t) const
    {
        auto v = [&] (juce::int64 k) { return data[(size_t) c][(size_t) (k & (size - 1))]; };
        const float a = v (i - 1), b = v (i), d = v (i + 1), e = v (i + 2);
        const float c1 = 0.5f * (d - a), c2 = a - 2.5f * b + 2.0f * d - 0.5f * e, c3 = 0.5f * (e - a) + 1.5f * (b - d);
        return ((c3 * t + c2) * t + c1) * t + b;
    }

    std::array<std::array<float, size>, 2> data {};
    std::atomic<juce::int64> written { 8 };
    std::atomic<juce::uint32> epoch { 0 };
    std::atomic<float> filled { 0.0f };
    std::atomic<int> dryRuns { 0 };

    // Thread de FL seulement
    double pos = 0.0, speed = 1.0, low = 1.0e9;
    juce::int64 from = 0;
    juce::uint32 seenEpoch = 0;
    int extra = 0, count = 0;
    float fade = 0.0f, lastL = 0.0f, lastR = 0.0f;
    bool started = false, primed = false;
};
}
