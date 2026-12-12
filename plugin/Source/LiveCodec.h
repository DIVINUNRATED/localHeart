#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>
#include <vector>

namespace lh
{
// Son en direct (notes essayées à la souris ou au clavier) envoyé à ceux qui n'ont pas le plugin.
// IMA ADPCM : 4 bits par échantillon, 4 fois plus léger que du PCM 16 bits.
namespace adpcm
{
    inline const int* steps()
    {
        static const int t[89] = { 7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,10442,11487,12635,13899,15289,16818,18500,20350,22385,24623,27086,29794,32767 };
        return t;
    }

    struct Channel
    {
        int pred = 0, index = 0;

        void apply (int code)
        {
            static const int idx[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };
            const int step = steps()[index];
            int d = step >> 3;
            if (code & 4) d += step;
            if (code & 2) d += step >> 1;
            if (code & 1) d += step >> 2;
            pred = juce::jlimit (-32768, 32767, (code & 8) ? pred - d : pred + d);
            index = juce::jlimit (0, 88, index + idx[code & 7]);
        }

        int encode (int s)
        {
            int step = steps()[index], diff = s - pred, code = 0;
            if (diff < 0) { code = 8; diff = -diff; }
            if (diff >= step) { code |= 4; diff -= step; }
            if (diff >= (step >> 1)) { code |= 2; diff -= step >> 1; }
            if (diff >= (step >> 2)) code |= 1;
            apply (code);
            return code;
        }
    };

    /** Un paquet = état des 2 canaux (8 octets), puis 1 octet par échantillon stéréo. */
    inline void encode (Channel (&ch)[2], const float* l, const float* r, int n, juce::MemoryBlock& out)
    {
        out.setSize ((size_t) (8 + n));
        auto* d = static_cast<juce::uint8*> (out.getData());
        for (int c = 0; c < 2; ++c)
        {
            const auto p = (juce::uint16) (juce::int16) ch[c].pred;
            d[c * 4] = (juce::uint8) (p & 255);
            d[c * 4 + 1] = (juce::uint8) (p >> 8);
            d[c * 4 + 2] = (juce::uint8) ch[c].index;
            d[c * 4 + 3] = 0;
        }
        auto toInt = [] (float v) { return juce::jlimit (-32767, 32767, juce::roundToInt (v * 32767.0f)); };
        for (int i = 0; i < n; ++i)
            d[8 + i] = (juce::uint8) (ch[0].encode (toInt (l[i])) | (ch[1].encode (toInt (r[i])) << 4));
    }

    inline int decode (const void* data, size_t bytes, std::vector<float>& l, std::vector<float>& r)
    {
        if (bytes <= 8) return 0;
        auto* d = static_cast<const juce::uint8*> (data);
        Channel ch[2];
        for (int c = 0; c < 2; ++c)
        {
            ch[c].pred = (juce::int16) (juce::uint16) (d[c * 4] | (d[c * 4 + 1] << 8));
            ch[c].index = juce::jlimit (0, 88, (int) d[c * 4 + 2]);
        }
        const int n = (int) bytes - 8;
        l.resize ((size_t) n);
        r.resize ((size_t) n);
        for (int i = 0; i < n; ++i)
        {
            ch[0].apply (d[8 + i] & 15);
            ch[1].apply (d[8 + i] >> 4);
            l[(size_t) i] = ch[0].pred / 32768.0f;
            r[(size_t) i] = ch[1].pred / 32768.0f;
        }
        return n;
    }
}

// File stéréo entre deux threads (un qui écrit, un qui lit)
class StereoFifo
{
public:
    explicit StereoFifo (int size) : fifo (size), buf (2, size) { buf.clear(); }

    int ready() const { return fifo.getNumReady(); }

    void write (const float* l, const float* r, int n)
    {
        const auto s = fifo.write (juce::jmin (n, fifo.getFreeSpace()));
        if (s.blockSize1 > 0) { buf.copyFrom (0, s.startIndex1, l, s.blockSize1); buf.copyFrom (1, s.startIndex1, r, s.blockSize1); }
        if (s.blockSize2 > 0) { buf.copyFrom (0, s.startIndex2, l + s.blockSize1, s.blockSize2); buf.copyFrom (1, s.startIndex2, r + s.blockSize1, s.blockSize2); }
    }

    int read (float* l, float* r, int n)
    {
        const auto s = fifo.read (juce::jmin (n, fifo.getNumReady()));
        const int a = s.blockSize1, b = s.blockSize2;
        if (a > 0) { juce::FloatVectorOperations::copy (l, buf.getReadPointer (0, s.startIndex1), a); juce::FloatVectorOperations::copy (r, buf.getReadPointer (1, s.startIndex1), a); }
        if (b > 0) { juce::FloatVectorOperations::copy (l + a, buf.getReadPointer (0, s.startIndex2), b); juce::FloatVectorOperations::copy (r + a, buf.getReadPointer (1, s.startIndex2), b); }
        return a + b;
    }

private:
    juce::AbstractFifo fifo;
    juce::AudioBuffer<float> buf;
};

// Lecture du son en direct reçu. La réserve suit le réseau : courte au départ (45 ms), allongée seulement si le son
// a manqué, puis reprise peu à peu en lisant un rien plus vite.
class StreamPlayer
{
public:
    /** Thread message */
    void push (const void* data, size_t bytes, double srcRate)
    {
        const int n = adpcm::decode (data, bytes, tl, tr);
        if (n <= 0 || srcRate < 8000.0) return;
        rate = srcRate;
        ended = false;
        fifo.write (tl.data(), tr.data(), n);
    }
    /** Le paquet reçu était le dernier : on joue ce qui reste sans attendre la réserve. */
    void end() { ended = true; }

    /** Thread audio : ajoute le son reçu dans l/r. */
    void read (float* l, float* r, int n, double outRate)
    {
        const double src = rate.load();
        int i = 0;
        if (! running)
        {
            const int have = fifo.ready();
            if (have > 0 && (have >= (int) (src * reserve.load()) || ended.load()))
            {
                running = true;
                frac = 1.0;
                pl = pr = cl = cr = fade = 0.0f;
                speed = 1.0;
                low = 1 << 30;
                counted = 0;
            }
        }
        if (running)
        {
            const double step = src / outRate * speed;
            for (; i < n && running; ++i)
            {
                while (frac >= 1.0)
                {
                    pl = cl; pr = cr;
                    if (fifo.read (&cl, &cr, 1) == 0)
                    {
                        running = false;
                        if (! ended.load()) { reserve = juce::jmin (0.25, reserve.load() * 1.5 + 0.01); ++holes; }     // le réseau a du retard
                        break;
                    }
                    frac -= 1.0;
                }
                if (! running) break;
                fade = juce::jmin (1.0f, fade + 1.0f / 64.0f);
                outL = fade * (pl + (float) frac * (cl - pl));
                outR = fade * (pr + (float) frac * (cr - pr));
                l[i] += outL;
                r[i] += outR;
                frac += step;
            }
            low = juce::jmin (low, fifo.ready());
            counted += n;
            if (counted > (int) outRate)
            {
                const double spare = low / src - 0.015;           // toujours resté en réserve depuis une seconde : de trop
                speed = 1.0 + juce::jlimit (0.0, 0.004, spare * 0.5);
                if (spare > 0.0) reserve = juce::jmax (0.03, reserve.load() - spare * 0.1);
                low = 1 << 30;
                counted = 0;
            }
        }
        for (; i < n && std::abs (outL) + std::abs (outR) > 1.0e-5f; ++i) { outL *= 0.96f; outR *= 0.96f; l[i] += outL; r[i] += outR; }   // sans clic
    }

    /** Réserve actuelle (s) et nombre de trous (tests) */
    double getReserve() const { return reserve.load(); }
    int getHoles() const      { return holes.load(); }

private:
    StereoFifo fifo { 1 << 18 };
    std::vector<float> tl, tr;
    std::atomic<double> rate { 48000.0 }, reserve { 0.045 };
    std::atomic<bool> ended { false };
    std::atomic<int> holes { 0 };
    bool running = false;
    double frac = 1.0, speed = 1.0;
    int low = 1 << 30, counted = 0;
    float pl = 0, pr = 0, cl = 0, cr = 0, fade = 0, outL = 0, outR = 0;
};
} // namespace lh
