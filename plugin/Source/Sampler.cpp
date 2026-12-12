// LH Sampler : joue un sample partagé avec la room. Réglages comme les fenêtres « Channel settings » de FL :
//  SAMPLE      début de lecture, points de boucle START / END (aller-retour, fondu enchaîné), anti-clic,
//              PITCH / MUL / TIME (resample, ou étiré en gardant la hauteur), effets calculés à l'avance
//              (DC, normaliser, inverser, phase, fondu stéréo, échanger G/D, début, longueur, fondus, silence coupé)
//  INSTRUMENT  pour Pan, Volume, Mod X (coupure), Mod Y (résonance) et Pitch : une enveloppe DELAY ATT HOLD DEC SUS REL
//              (3 tensions, AMT, au tempo) et un LFO (sinus / triangle / carré, DELAY ATT AMT SPEED, au tempo, global) ;
//              filtre (Fast LP, Double LP, BP, HP, Double HP, BS) ; note de base au clavier, accord fin,
//              pitch du channel (RANGE, « Ajouter à la note » ou en continu)
//  DIVERS      polyphonie, one-shot, gain, vélocité
#include "BuiltinBase.h"
#include "Sampler.h"
#include "NoteSequencer.h"
#include "Session.h"
#include "SampleStore.h"
#include "Theme.h"
#include "Icons.h"
#include "Knobs.h"

namespace lh::builtin
{
using Sample = SampleStore::Sample;

//==============================================================================
// Traitements faits à l'avance, sur une copie du sample
namespace prep
{
juce::String Settings::key() const
{
    juce::String k;
    k << (int) dc << (int) norm << (int) rev << (int) pol << (int) fadeStereo << (int) swap << (int) loop << (int) stretch
      << "|" << sstart << "|" << slen << "|" << fin << "|" << fout << "|" << xfade << "|" << trim << "|" << start
      << "|" << timeFactor << "|" << pitch << "|" << lstart << "|" << lend;
    return k;
}

bool Settings::needed() const
{
    return dc || norm || rev || pol || fadeStereo || swap || sstart > 0.0f || slen < 1.0f || fin > 0.0f || fout > 0.0f
        || trim > 0.0f || (loop && xfade > 0.0f) || (stretch && (std::abs (timeFactor - 1.0) > 1.0e-3 || std::abs (pitch) > 1.0e-3));
}

/** Étire sans changer la hauteur (WSOLA : morceaux fenêtrés recollés là où ils se ressemblent le plus). factor > 1 : plus long */
juce::AudioBuffer<float> stretchTime (const juce::AudioBuffer<float>& in, double factor)
{
    const int N = in.getNumSamples(), W = 2048, Hs = W / 2, tol = 512;
    const int outLen = juce::jmax (1, (int) std::round (N * factor));
    juce::AudioBuffer<float> out (2, outLen + W);
    out.clear();
    std::vector<float> win ((size_t) W), norm ((size_t) (outLen + W), 0.0f);
    for (int i = 0; i < W; ++i) win[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) W);
    auto mono = [&] (int i) { return i >= 0 && i < N ? in.getSample (0, i) + in.getSample (1, i) : 0.0f; };
    const double Ha = Hs / factor;
    int prev = 0;
    for (int k = 0; k * Hs < outLen; ++k)
    {
        int best = (int) std::round (k * Ha);
        if (k > 0)
        {
            // La suite naturelle du morceau précédent : on cherche autour de la position voulue ce qui lui ressemble le plus
            const int natural = prev + Hs;
            auto score = [&] (int cand, int stride)
            {
                float s = 0.0f;
                for (int i = 0; i < W / 2; i += stride) s += mono (cand + i) * mono (natural + i);
                return s;
            };
            const int lo = juce::jmax (0, best - tol), hi = juce::jmin (N - 1, best + tol);
            int coarse = best;
            float bs = -1.0e30f;
            for (int c = lo; c <= hi; c += 8) if (const float s = score (c, 4); s > bs) { bs = s; coarse = c; }
            bs = -1.0e30f;
            for (int c = juce::jmax (0, coarse - 8); c <= juce::jmin (N - 1, coarse + 8); ++c) if (const float s = score (c, 2); s > bs) { bs = s; best = c; }
        }
        best = juce::jlimit (0, juce::jmax (0, N - 1), best);
        const int o = k * Hs;
        for (int ch = 0; ch < 2; ++ch)
        {
            auto* dst = out.getWritePointer (ch);
            const auto* src = in.getReadPointer (ch);
            for (int i = 0; i < W && best + i < N; ++i) dst[o + i] += src[best + i] * win[(size_t) i];
        }
        for (int i = 0; i < W; ++i) norm[(size_t) (o + i)] += win[(size_t) i];
        prev = best;
    }
    for (int ch = 0; ch < 2; ++ch)
    {
        auto* d = out.getWritePointer (ch);
        for (int i = 0; i < outLen; ++i) d[i] = norm[(size_t) i] > 1.0e-3f ? d[i] / norm[(size_t) i] : d[i];
    }
    out.setSize (2, outLen, true);
    return out;
}

/** Change la vitesse (et donc la hauteur) : ratio > 1 = plus aigu, plus court */
static juce::AudioBuffer<float> resample (const juce::AudioBuffer<float>& in, double ratio)
{
    const int outLen = juce::jmax (1, (int) std::floor (in.getNumSamples() / ratio) - 4);
    juce::AudioBuffer<float> out (2, outLen);
    for (int ch = 0; ch < 2; ++ch)
    {
        juce::LagrangeInterpolator li;
        li.process (ratio, in.getReadPointer (ch), out.getWritePointer (ch), outLen);
    }
    return out;
}

std::shared_ptr<Ready> make (const Sample& src, const Settings& p)
{
    auto r = std::make_shared<Ready>();
    r->rate = src.sampleRate;
    r->name = src.name;
    const auto& a = src.audio;
    const int n = a.getNumSamples();
    const int rc = juce::jmin (1, a.getNumChannels() - 1);
    auto peakAt = [&] (int i) { return juce::jmax (std::abs (a.getSample (0, i)), std::abs (a.getSample (rc, i))); };
    int b0 = 0, b1 = n;
    if (p.trim > 0.0f && n > 0)
    {
        const float thr = juce::Decibels::decibelsToGain (-100.0f + 88.0f * p.trim);
        while (b0 < b1 - 1 && peakAt (b0) < thr) ++b0;
        while (b1 > b0 + 1 && peakAt (b1 - 1) < thr) --b1;
    }
    b0 += (int) ((b1 - b0) * juce::jlimit (0.0f, 0.999f, p.sstart));
    const int len = juce::jmax (1, (int) std::round ((b1 - b0) * juce::jlimit (0.001f, 1.0f, p.slen)));
    auto& o = r->audio;
    o.setSize (2, len);
    for (int ch = 0; ch < 2; ++ch) o.copyFrom (ch, 0, a, juce::jmin (ch, a.getNumChannels() - 1), b0, len);
    auto* L = o.getWritePointer (0);
    auto* R = o.getWritePointer (1);
    if (p.dc)
        for (int ch = 0; ch < 2; ++ch)
        {
            auto* d = o.getWritePointer (ch);
            double m = 0.0;
            for (int i = 0; i < len; ++i) m += d[i];
            const float mean = (float) (m / len);
            for (int i = 0; i < len; ++i) d[i] -= mean;
        }
    if (p.pol) o.applyGain (-1.0f);
    if (p.swap) for (int i = 0; i < len; ++i) std::swap (L[i], R[i]);
    if (p.fadeStereo)
        for (int i = 0; i < len; ++i)
        {
            // de la gauche vers la droite, puissance constante
            const float t = len > 1 ? (float) i / (float) (len - 1) : 0.5f, m = 0.5f * (L[i] + R[i]);
            L[i] = m * std::cos (t * juce::MathConstants<float>::halfPi) * juce::MathConstants<float>::sqrt2;
            R[i] = m * std::sin (t * juce::MathConstants<float>::halfPi) * juce::MathConstants<float>::sqrt2;
        }
    if (p.rev) o.reverse (0, len);
    if (p.norm) if (const float pk = o.getMagnitude (0, len); pk > 1.0e-6f) o.applyGain (1.0f / pk);
    if (p.fin > 0.0f) { const int f = juce::jmax (1, (int) (len * p.fin)); for (int ch = 0; ch < 2; ++ch) o.applyGainRamp (ch, 0, juce::jmin (f, len), 0.0f, 1.0f); }
    if (p.fout > 0.0f) { const int f = juce::jmin (len, juce::jmax (1, (int) (len * p.fout))); for (int ch = 0; ch < 2; ++ch) o.applyGainRamp (ch, len - f, f, 1.0f, 0.0f); }
    if (p.stretch && (std::abs (p.timeFactor - 1.0) > 1.0e-3 || std::abs (p.pitch) > 1.0e-3))
    {
        // Hauteur sans changer la durée : on étire de 2^(st/12), puis on accélère d'autant
        const double ps = std::pow (2.0, p.pitch / 12.0);
        auto st = stretchTime (o, juce::jlimit (0.05, 20.0, p.timeFactor * ps));
        o = std::abs (ps - 1.0) > 1.0e-4 ? resample (st, ps) : st;
    }
    const int N = o.getNumSamples();
    int ls = 0, le = 0;
    loopBounds (N, p.lstart, p.lend, ls, le);
    r->loopStart = ls;
    r->loopEnd = le;
    if (p.loop && p.xfade > 0.0f)
    {
        // Fondu enchaîné de la boucle : la fin de la boucle se fond dans son début, la boucle repart juste après
        const int X = juce::jmin ((int) ((le - ls) * 0.5f * p.xfade), le - ls - 1);
        if (X > 1)
        {
            for (int ch = 0; ch < 2; ++ch)
            {
                auto* d = o.getWritePointer (ch);
                for (int k = 0; k < X; ++k)
                {
                    const float w = (float) k / (float) X;
                    const int e = le - X + k;
                    d[e] = d[e] * std::cos (w * juce::MathConstants<float>::halfPi) + d[ls + k] * std::sin (w * juce::MathConstants<float>::halfPi);
                }
            }
            r->loopStart = ls + X;
        }
    }
    return r;
}

void loopBounds (int N, float lstart, float lend, int& ls, int& le)
{
    if (N < 3) { ls = 0; le = juce::jmax (0, N - 1); return; }
    ls = juce::jlimit (0, N - 3, (int) std::round (juce::jlimit (0.0f, 1.0f, lstart) * (N - 1)));
    le = juce::jlimit (ls + 2, N - 1, (int) std::round (juce::jlimit (0.0f, 1.0f, lend) * (N - 1)));
}
} // namespace prep

//==============================================================================
namespace
{
    struct PrepPool { juce::ThreadPool pool { 1 }; };

    // Cibles des enveloppes / LFO, dans l'ordre des onglets de FL
    enum Target { tPan = 0, tVol, tModX, tModY, tPitch, numTargets };
    const char* const targetIds[numTargets] = { "pan", "v", "mx", "my", "pit" };
    const char* const targetNames[numTargets] = { "Pan", "Volume", "Mod X", "Mod Y", "Pitch" };

    /** Courbe d'un segment (0..1 -> 0..1). tension > 0 : part vite puis ralentit ; < 0 : l'inverse ; 0 : droite */
    inline float curve (float x, float tension)
    {
        x = juce::jlimit (0.0f, 1.0f, x);
        if (std::abs (tension) < 1.0e-3f) return x;
        return std::pow (x, std::exp2 (-3.0f * tension));
    }

    /** Une enveloppe DELAY ATT HOLD DEC SUS REL (temps en échantillons) */
    struct EnvSpec
    {
        bool on = false;
        float del = 0, atk = 0, hold = 0, dec = 0, sus = 1, rel = 0, ta = 0, td = 0, tr = 0, amt = 0;
    };
    struct EnvState
    {
        int stage = 0;          // 0 delay, 1 att, 2 hold, 3 dec, 4 sus, 5 rel, 6 fini
        double t = 0.0;
        float level = 0.0f, from = 0.0f;
        void release()          { if (stage < 5) { from = level; stage = 5; t = 0.0; } }
        float next (const EnvSpec& p, double n)
        {
            t += n;
            for (;;)
            {
                switch (stage)
                {
                    case 0: if (t < p.del) return level = 0.0f; t -= p.del; stage = 1; continue;
                    case 1: if (t < p.atk) return level = curve ((float) (t / p.atk), p.ta); t -= p.atk; stage = 2; continue;
                    case 2: if (t < p.hold) return level = 1.0f; t -= p.hold; stage = 3; continue;
                    case 3: if (t < p.dec) return level = 1.0f + (p.sus - 1.0f) * curve ((float) (t / p.dec), p.td); t -= p.dec; stage = 4; continue;
                    case 4: return level = p.sus;
                    case 5: if (t < p.rel) return level = from * (1.0f - curve ((float) (t / p.rel), p.tr)); stage = 6; return level = 0.0f;
                    default: return level = 0.0f;
                }
            }
        }
    };

    /** Un LFO */
    struct LfoSpec
    {
        int shape = 0;
        float del = 0, atk = 0, amt = 0;     // temps en échantillons
        double hz = 4.0;
        bool global = false;
        bool active() const { return std::abs (amt) > 1.0e-4f; }
    };
    inline float lfoWave (int shape, double phase)
    {
        const double f = phase - std::floor (phase);
        if (shape == 1) return (float) (1.0 - 4.0 * std::abs (f - 0.5));                      // triangle
        if (shape == 2) return f < 0.5 ? 1.0f : -1.0f;                                          // carré
        return (float) std::sin (juce::MathConstants<double>::twoPi * f);                      // sinus
    }

    // Divisions du LFO au tempo : temps par cycle
    const double lfoBeats[] = { 32.0, 16.0, 8.0, 4.0, 2.0, 1.0, 0.5, 0.25, 0.125 };
    const char* const lfoBeatNames[] = { "8 mesures", "4 mesures", "2 mesures", "1 mesure", "1/2", "1/4", "1/8", "1/16", "1/32" };
    constexpr int numLfoBeats = 9;

    class Sampler final : public Base, public SamplerAccess, private juce::Timer
    {
    public:
        // Réglages d'une cible (enveloppe + LFO)
        struct TargetParams
        {
            juce::AudioParameterBool* on = nullptr;
            juce::AudioParameterFloat *del = nullptr, *atk = nullptr, *hold = nullptr, *dec = nullptr, *sus = nullptr, *rel = nullptr,
                                      *amt = nullptr, *ta = nullptr, *td = nullptr, *tr = nullptr;
            juce::AudioParameterBool* tempo = nullptr;
            juce::AudioParameterChoice* lshape = nullptr;
            juce::AudioParameterFloat *ldel = nullptr, *latk = nullptr, *lamt = nullptr, *lspd = nullptr;
            juce::AudioParameterBool *ltempo = nullptr, *lglob = nullptr;
        };

        explicit Sampler (const Info& i)
            : Base (i, BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true))
        {
            // L'ordre des réglages ne change jamais (les modifs partagées les désignent par leur numéro) : les nouveaux vont à la fin
            root = new juce::AudioParameterInt (juce::ParameterID { "root", 1 }, u ("Note de base"), 0, 127, 60);
            addHostedParameter (std::unique_ptr<HostedParameter> (root));
            gain = addFloat ("gain", "Volume", { -36.0f, 12.0f }, 0.0f, "dB");
            atk = addFloat ("atk", "Attaque", logRange (0.5f, 2000.0f), 1.0f, "ms");
            rel = addFloat ("rel", "Release", logRange (5.0f, 5000.0f), 120.0f, "ms");
            oneShot = addBool ("one", u ("One-shot (joue tout le sample)"), false);
            tune = addFloat ("tune", "PITCH", { -24.0f, 24.0f, 0.01f }, 0.0f, "demi-tons");
            start = addFloat ("start", u ("Début de lecture"), { 0.0f, 1.0f }, 0.0f, "");
            loop = addBool ("loop", "Boucle", false);
            ping = addBool ("ping", "Boucle aller-retour", false);
            legacyDeclick = addChoice ("declick", "Anti-clic (ancien)", { "Aucun", "Transitoire", u ("Générique"), "Doux" }, 2);
            smode = addChoice ("smode", "Mode", { "Resample", u ("Étirer (garde la hauteur)") }, 0);
            mul = addFloat ("mul", "MUL", logRange (0.25f, 4.0f), 1.0f, "x");
            time = addFloat ("time", "TIME", { 0.0f, 32.0f, 0.25f }, 0.0f, "temps");
            dc = addBool ("dc", "Retirer le DC", false);
            norm = addBool ("norm", "Normaliser", false);
            rev = addBool ("rev", "Inverser (à l'envers)", false);
            pol = addBool ("pol", "Inverser la phase", false);
            fadeSt = addBool ("fadest", u ("Fondu stéréo"), false);
            swap = addBool ("swap", u ("Échanger gauche / droite"), false);
            sstart = addFloat ("sstart", "SMP START", { 0.0f, 1.0f }, 0.0f, "");
            slen = addFloat ("slen", "LENGTH", { 0.0f, 1.0f }, 1.0f, "");
            fin = addFloat ("fin", "IN", { 0.0f, 1.0f }, 0.0f, "");
            fout = addFloat ("fout", "OUT", { 0.0f, 1.0f }, 0.0f, "");
            xfade = addFloat ("xfade", "CROSSFADE", { 0.0f, 1.0f }, 0.0f, "");
            trim = addFloat ("trim", "TRIM", { 0.0f, 1.0f }, 0.0f, "");
            hold = addFloat ("hold", "Hold", { 0.0f, 2000.0f, 0.0f, 0.35f }, 0.0f, "ms");
            dec = addFloat ("dec", "Decay", logRange (1.0f, 5000.0f), 300.0f, "ms");
            sus = addFloat ("sus", "Sustain", { 0.0f, 1.0f }, 1.0f, "");
            legacyFtype = addChoice ("ftype", "Filtre (ancien)", { "Aucun", "Passe-bas", "Passe-bande", "Passe-haut" }, 0);
            cut = addFloat ("cut", "MOD X (coupure)", logRange (20.0f, 20000.0f), 20000.0f, "Hz");
            res = addFloat ("res", u ("MOD Y (résonance)"), { 0.0f, 1.0f }, 0.0f, "");
            poly = new juce::AudioParameterInt (juce::ParameterID { "poly", 1 }, "Polyphonie", 1, 24, 24);
            addHostedParameter (std::unique_ptr<HostedParameter> (poly));
            velVol = addFloat ("velvol", u ("Vélocité → volume"), { 0.0f, 1.0f }, 1.0f, "");

            // --- Ajouts (façon FL) ---
            lstart = addFloat ("lstart", u ("Boucle : début"), { 0.0f, 1.0f }, 0.0f, "");
            lend = addFloat ("lend", "Boucle : fin", { 0.0f, 1.0f }, 1.0f, "");
            mainPitch = addBool ("mainp", u ("Pitch du channel actif"), true);
            addKey = addBool ("addkey", u ("Ajouter à la note"), false);
            fine = addFloat ("fine", "Accord fin", { -100.0f, 100.0f, 0.1f }, 0.0f, "cents");
            prange = new juce::AudioParameterInt (juce::ParameterID { "prange", 1 }, u ("Pitch : étendue (RANGE)"), 1, 48, 2);
            addHostedParameter (std::unique_ptr<HostedParameter> (prange));
            dmode = addChoice ("dmode", "Anti-clic", { "Aucun", u ("Fin seulement (sans débord)"), u ("Transitoire (sans débord)"),
                                                       u ("Générique (débord)"), u ("Doux (débord)") }, 1);
            fmode = addChoice ("fmode", "Filtre", { "Aucun", "Fast LP", "Double LP", "BP", "HP", "Double HP", "BS" }, 1);

            for (int t = 0; t < numTargets; ++t)
            {
                auto& p = tp[(size_t) t];
                const juce::String id = targetIds[t], nm = u (targetNames[t]) + " : ";
                auto f = [&] (const char* suffix, const juce::String& name, juce::NormalisableRange<float> r, float def, const char* unit)
                {
                    auto* x = new juce::AudioParameterFloat (juce::ParameterID { id + suffix, 1 }, nm + name, r, def,
                                                             juce::AudioParameterFloatAttributes().withLabel (u (unit)));
                    addHostedParameter (std::unique_ptr<HostedParameter> (x));
                    return x;
                };
                auto b = [&] (const char* suffix, const juce::String& name, bool def)
                {
                    auto* x = new juce::AudioParameterBool (juce::ParameterID { id + suffix, 1 }, nm + name, def);
                    addHostedParameter (std::unique_ptr<HostedParameter> (x));
                    return x;
                };
                const juce::NormalisableRange<float> times (0.0f, 5000.0f, 0.0f, 0.35f);
                if (t == tVol)
                {
                    // Volume : ses temps sont les réglages d'origine (atk, hold, dec, sus, rel)
                    p.on = b ("env", "enveloppe", true);
                    p.del = f ("del", "delay", times, 0.0f, "ms");
                    p.atk = atk; p.hold = hold; p.dec = dec; p.sus = sus; p.rel = rel;
                }
                else
                {
                    p.on = b ("env", "enveloppe", false);
                    p.del = f ("del", "delay", times, 0.0f, "ms");
                    p.atk = f ("atk", "attaque", logRange (0.5f, 5000.0f), 20.0f, "ms");
                    p.hold = f ("hold", "hold", times, 0.0f, "ms");
                    p.dec = f ("dec", "decay", logRange (1.0f, 10000.0f), 300.0f, "ms");
                    p.sus = f ("sus", "sustain", { 0.0f, 1.0f }, 0.5f, "");
                    p.rel = f ("rel", "release", logRange (5.0f, 10000.0f), 200.0f, "ms");
                    p.amt = f ("amt", "AMT", { -1.0f, 1.0f }, 0.5f, "");
                }
                p.ta = f ("ta", "tension attaque", { -1.0f, 1.0f }, 0.0f, "");
                p.td = f ("td", "tension decay", { -1.0f, 1.0f }, 0.5f, "");
                p.tr = f ("tr", "tension release", { -1.0f, 1.0f }, 0.5f, "");
                p.tempo = b ("tempo", "enveloppe au tempo", false);
                auto* sh = new juce::AudioParameterChoice (juce::ParameterID { id + "lshape", 1 }, nm + "LFO forme", { "Sinus", "Triangle", u ("Carré") }, 0);
                addHostedParameter (std::unique_ptr<HostedParameter> (sh));
                p.lshape = sh;
                p.ldel = f ("ldel", "LFO delay", times, 0.0f, "ms");
                p.latk = f ("latk", "LFO attaque", times, 0.0f, "ms");
                p.lamt = f ("lamt", "LFO AMT", { -1.0f, 1.0f }, 0.0f, "");
                p.lspd = f ("lspd", "LFO SPEED", logRange (0.05f, 30.0f), 4.0f, "Hz");
                p.ltempo = b ("ltempo", "LFO au tempo", false);
                p.lglob = b ("lglob", "LFO global", false);
            }
            // un sample qui arrive (téléchargé ou décodé) : on le prend
            watchToken = session->getSamples().watch ([this] { if (getSampleId().isNotEmpty() && sourceSample() == nullptr) refresh(); });
            startTimerHz (30);
        }
        ~Sampler() override
        {
            stopTimer();
            alive->store (false);
            session->getSamples().unwatch (watchToken);
        }

        juce::AudioProcessorEditor* createEditor() override;

        //== SamplerAccess =======================================================
        juce::String getSampleId() const override         { const juce::ScopedLock sl (idLock); return sampleId; }
        void setSample (const juce::String& id) override
        {
            {
                const juce::ScopedLock sl (idLock);
                if (id == sampleId) return;
                sampleId = id;
            }
            refresh();
            updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
        }
        std::shared_ptr<const prep::Ready> ready() const override { const juce::ScopedLock sl (idLock); return current; }
        std::shared_ptr<const Sample> sourceSample() const override { const juce::ScopedLock sl (idLock); return source; }
        bool isPreparing() const override                 { return pending.load() > 0 || dirty; }
        void prepareNow() override                        { timerCallback(); }
        juce::String getTrackName() const override        { const juce::ScopedLock sl (idLock); return owner; }
        void setTrackName (const juce::String& t) override { { const juce::ScopedLock sl (idLock); owner = t; } syncMainPitch(); }
        float playPosition() const override               { return lastPos.load(); }
        float mainPitchNow() const override               { return channelPitch.load(); }

        void prepareToPlay (double sr, int) override { rate = sr; globalSamples = 0.0; for (auto& v : voices) v.active = false; }
        void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer& midi) override
        {
            juce::ScopedNoDenormals noDenormals;
            b.clear();
            const prep::Ready* s = audioReady.load();
            if (s != lastReady) { for (auto& v : voices) v.active = false; lastReady = s; }
            hostBpm = bpm();
            buildSpecs();
            int at = 0;
            for (const auto m : midi)
            {
                render (b, at, m.samplePosition, s);
                at = m.samplePosition;
                const auto msg = m.getMessage();
                if (msg.isNoteOn())
                {
                    startVoice (msg.getNoteNumber(), msg.getFloatVelocity(), s, (double) skipBits / 8000.0);
                    skipBits = 0;
                }
                else if (msg.isController() && msg.getControllerNumber() >= skipController && msg.getControllerNumber() < skipController + 4)
                {
                    // Départ au milieu du son (lecture lancée pendant la note, clip coupé à gauche)
                    const int i = msg.getControllerNumber() - skipController;
                    if (i == 0) skipBits = 0;
                    skipBits |= (juce::int64) msg.getControllerValue() << (7 * i);
                }
                else if (msg.isNoteOff())
                {
                    if (! oneShot->get() || loop->get())
                        for (auto& v : voices)
                            if (v.active && v.note == msg.getNoteNumber() && ! v.releasing) releaseVoice (v);
                }
                else if (msg.isAllNotesOff() || msg.isAllSoundOff())
                    for (auto& v : voices) if (v.active) releaseVoice (v);
            }
            render (b, at, b.getNumSamples(), s);
            globalSamples += b.getNumSamples();
            float pos = -1.0f;
            if (s != nullptr && s->audio.getNumSamples() > 0)
                for (auto& v : voices) if (v.active) { pos = (float) (v.pos / s->audio.getNumSamples()); break; }
            lastPos = pos;
        }

    private:
        juce::int64 skipBits = 0;
        struct Voice
        {
            bool active = false, releasing = false;
            int note = 60, fadeIn = 0, fadeInTotal = 1, dir = 1, ctl = 0, kill = -1, killTotal = 1;
            juce::uint32 age = 0;
            double pos = 0.0, baseStep = 1.0, step = 1.0, lfoT = 0.0;
            float vel = 1.0f;
            std::array<EnvState, numTargets> env;
            std::array<float, numTargets> envVal {}, lfoVal {};
            // valeurs de contrôle (recalculées tous les 16 échantillons)
            float gl = 1.0f, gr = 1.0f, trem = 1.0f, fa1 = 0, fa2 = 0, fa3 = 0, fk = 1.414f;
            float ic1[2][2] {}, ic2[2][2] {};
        };

        prep::Settings settingsNow() const
        {
            prep::Settings p;
            p.dc = dc->get(); p.norm = norm->get(); p.rev = rev->get(); p.pol = pol->get();
            p.fadeStereo = fadeSt->get(); p.swap = swap->get();
            p.sstart = sstart->get(); p.slen = slen->get(); p.fin = fin->get(); p.fout = fout->get();
            p.xfade = xfade->get(); p.trim = trim->get();
            p.loop = loop->get() && ! ping->get();
            p.start = start->get();
            p.lstart = lstart->get();
            p.lend = lend->get();
            p.stretch = smode->getIndex() == 1;
            if (p.stretch)
            {
                p.pitch = juce::roundToInt (tune->get() * 100.0f) / 100.0;
                p.timeFactor = juce::roundToInt (mul->get() * 1000.0f) / 1000.0;
                if (const float t = time->get(); t > 0.0f)
                    if (auto src = sourceSample(); src != nullptr && src->seconds() > 0.0)
                    {
                        // TIME : la durée voulue, en temps au tempo en cours (le reste du réglage est ignoré)
                        const double len = src->seconds() * juce::jlimit (0.001f, 1.0f, slen->get()) * (1.0 - sstart->get());
                        p.timeFactor = juce::roundToInt (t * 60.0 / hostBpm.load() / juce::jmax (0.001, len) * 1000.0) / 1000.0;
                    }
            }
            return p;
        }

        void syncMainPitch()
        {
            // Pitch du channel (en-tête de la fenêtre, piano roll « Pitch piste ») : c'est le sampler qui l'applique
            float p = 0.0f;
            const auto name = getTrackName();
            if (name.isNotEmpty() && juce::MessageManager::existsAndIsCurrentThread())
                if (auto* t = session->getTrack (name)) p = t->chPitch;
            channelPitch = p;
        }

        void timerCallback() override
        {
            syncMainPitch();
            // Un réglage « calculé » a changé : on refait le sample préparé (sur un autre thread)
            auto src = sourceSample();
            const auto p = settingsNow();
            const auto key = p.key() + "#" + (src != nullptr ? src->id + juce::String (src->audio.getNumSamples()) : juce::String());
            if (key == lastKey && ! dirty) return;
            lastKey = key;
            dirty = false;
            const int gen = ++generation;
            if (src == nullptr) { install (nullptr, gen); return; }
            if (! p.needed())
            {
                // Rien à calculer : le sample tel quel
                auto r = std::make_shared<prep::Ready>();
                r->rate = src->sampleRate;
                r->name = src->name;
                r->audio.makeCopyOf (src->audio);
                if (r->audio.getNumChannels() < 2)
                {
                    r->audio.setSize (2, r->audio.getNumSamples(), true);
                    r->audio.copyFrom (1, 0, src->audio, 0, 0, src->audio.getNumSamples());
                }
                prep::loopBounds (r->audio.getNumSamples(), p.lstart, p.lend, r->loopStart, r->loopEnd);
                install (r, gen);
                return;
            }
            ++pending;
            auto flag = alive;
            pool->pool.addJob ([this, flag, src, p, gen]
            {
                auto r = prep::make (*src, p);
                juce::MessageManager::callAsync ([this, flag, r, gen]
                {
                    if (! flag->load()) return;
                    --pending;
                    install (r, gen);
                });
            });
        }

        void install (std::shared_ptr<prep::Ready> r, int gen)
        {
            if (gen != generation) return;                 // un calcul plus récent arrive
            const juce::ScopedLock sl (idLock);
            current = r;
            if (r != nullptr) keep.push_back (r);
            while (keep.size() > 6) keep.erase (keep.begin());
            audioReady = r.get();
        }

        //== Enveloppes et LFO : réglages en échantillons, pour ce bloc ==========
        void buildSpecs()
        {
            const double bpmNow = juce::jlimit (20.0, 999.0, hostBpm.load());
            for (int t = 0; t < numTargets; ++t)
            {
                auto& p = tp[(size_t) t];
                auto& e = envSpec[(size_t) t];
                // « Tempo » : les temps sont ceux d'un morceau à 120 BPM, ils suivent le tempo
                const double ms = rate * 0.001 * (p.tempo->get() ? 120.0 / bpmNow : 1.0);
                e.on = p.on->get();
                e.del = (float) (p.del->get() * ms);
                e.atk = (float) (p.atk->get() * ms);
                e.hold = (float) (p.hold->get() * ms);
                e.dec = (float) (p.dec->get() * ms);
                e.sus = p.sus->get();
                e.rel = (float) (p.rel->get() * ms);
                e.ta = p.ta->get(); e.td = p.td->get(); e.tr = p.tr->get();
                e.amt = p.amt != nullptr ? p.amt->get() : 1.0f;
                auto& l = lfoSpec[(size_t) t];
                l.shape = p.lshape->getIndex();
                l.del = (float) (p.ldel->get() * rate * 0.001);
                l.atk = (float) (p.latk->get() * rate * 0.001);
                l.amt = p.lamt->get();
                l.global = p.lglob->get();
                if (p.ltempo->get())
                {
                    const int k = juce::jlimit (0, numLfoBeats - 1, juce::roundToInt (p.lspd->convertTo0to1 (p.lspd->get()) * (numLfoBeats - 1)));
                    l.hz = bpmNow / 60.0 / lfoBeats[k];
                }
                else l.hz = p.lspd->get();
            }
            // Volume sans enveloppe : plein volume tant que la note est tenue, puis un fondu très court
            if (! envSpec[tVol].on)
            {
                auto& e = envSpec[tVol];
                e = EnvSpec();
                e.on = true;
                e.rel = (float) juce::jmax (64, declickOut());
            }
        }

        void releaseVoice (Voice& v)
        {
            v.releasing = true;
            for (auto& e : v.env) e.release();
        }

        void startVoice (int note, float vel, const prep::Ready* s, double skipSeconds = 0.0)
        {
            if (s == nullptr || s->audio.getNumSamples() < 2) return;
            // Anti-clic « sans débord » : la même note en cours s'arrête (très vite) quand on la rejoue
            const int dm = dmode->getIndex();
            if (dm <= 2)
                for (auto& x : voices)
                    if (x.active && x.note == note && x.kill < 0) { x.killTotal = dm == 0 ? 1 : (int) (rate * 0.002); x.kill = x.killTotal; }
            int count = 0;
            for (auto& x : voices) if (x.active && x.kill < 0) ++count;
            if (count >= poly->get())
            {
                // Polyphonie atteinte : la voix la plus ancienne s'efface en 2 ms (mono = coupe la précédente)
                Voice* old = nullptr;
                for (auto& x : voices) if (x.active && x.kill < 0 && (old == nullptr || x.age < old->age)) old = &x;
                if (old != nullptr) { old->killTotal = (int) (rate * 0.002); old->kill = old->killTotal; }
            }
            Voice* v = nullptr;
            for (auto& x : voices) if (! x.active) { v = &x; break; }
            if (v == nullptr) for (auto& x : voices) if (v == nullptr || x.age < v->age) v = &x;
            const int N = s->audio.getNumSamples();
            *v = Voice();
            v->active = true;
            v->note = note;
            v->age = ++ageCounter;
            v->pos = juce::jlimit (0.0, (double) (N - 2), (double) start->get() * N);
            const bool resampleMode = smode->getIndex() == 0;
            // « Ajouter à la note » : le pitch du channel s'ajoute à la note jouée (il ne bouge plus pendant la note)
            const float keyAdd = mainPitch->get() && addKey->get() ? (float) juce::roundToInt (channelPitch.load()) : 0.0f;
            double semis = note + keyAdd - root->get() + fine->get() / 100.0;
            if (resampleMode) semis += tune->get();
            v->baseStep = std::pow (2.0, semis / 12.0) * s->rate / rate;
            if (resampleMode)
            {
                v->baseStep /= mul->get();
                if (const float t = time->get(); t > 0.0f)
                {
                    // TIME : la partie jouée dure exactement ce nombre de temps (au tempo de FL / de la room)
                    const double secs = (N - v->pos) / s->rate, want = t * 60.0 / hostBpm.load();
                    v->baseStep = std::pow (2.0, (note + keyAdd - root->get() + fine->get() / 100.0) / 12.0) * s->rate / rate * secs / juce::jmax (0.001, want);
                }
            }
            v->step = v->baseStep;
            v->vel = vel;
            v->fadeIn = declickIn();
            v->fadeInTotal = juce::jmax (1, v->fadeIn);
            if (skipSeconds > 0.0)
            {
                v->pos += skipSeconds * rate * v->baseStep;
                v->fadeIn = v->fadeInTotal = juce::jmax (v->fadeIn, (int) (rate * 0.003));       // on entre au milieu de l'onde : pas de clic
                if (const double ls = s->loopStart, le = s->loopEnd; loop->get() && le > ls + 1.0 && v->pos >= le)
                    v->pos = ls + std::fmod (v->pos - ls, le - ls);
                else if (v->pos >= N - 2) { v->active = false; return; }
            }
            v->ctl = 0;
        }

        int declickIn() const  { const int m = dmode->getIndex(); return (int) (rate * (m == 3 ? 0.001 : m == 4 ? 0.008 : 0.0)); }
        int declickOut() const { const int m = dmode->getIndex(); return (int) (rate * (m == 1 ? 0.004 : m == 2 ? 0.002 : m == 3 ? 0.004 : m == 4 ? 0.02 : 0.0)); }

        /** Modulations (pan, filtre, pitch, trémolo), tous les 16 échantillons */
        void control (Voice& v, int n, double globalAt)
        {
            for (int t = 0; t < numTargets; ++t)
            {
                if (t != tVol) v.envVal[(size_t) t] = envSpec[(size_t) t].on ? v.env[(size_t) t].next (envSpec[(size_t) t], n) : 0.0f;
                const auto& l = lfoSpec[(size_t) t];
                if (! l.active()) { v.lfoVal[(size_t) t] = 0.0f; continue; }
                const double since = v.lfoT - l.del;
                float fade = since <= 0.0 ? 0.0f : l.atk > 1.0f ? (float) juce::jmin (1.0, since / l.atk) : 1.0f;
                const double phase = l.global ? globalAt * l.hz / rate : juce::jmax (0.0, since) * l.hz / rate;
                v.lfoVal[(size_t) t] = fade * lfoWave (l.shape, phase);
            }
            v.lfoT += n;
            const auto amt = [this] (int t) { return envSpec[(size_t) t].amt; };
            const auto lamt = [this] (int t) { return lfoSpec[(size_t) t].amt; };

            // Pitch : pitch du channel en continu, enveloppe et LFO (AMT 100 % = une octave)
            double semis = (mainPitch->get() && ! addKey->get()) ? channelPitch.load() : 0.0;
            semis += 12.0 * (amt (tPitch) * v.envVal[tPitch] + lamt (tPitch) * v.lfoVal[tPitch]);
            v.step = v.baseStep * std::pow (2.0, semis / 12.0);

            // Pan (balance)
            const float pan = juce::jlimit (-1.0f, 1.0f, amt (tPan) * v.envVal[tPan] + lamt (tPan) * v.lfoVal[tPan]);
            v.gl = juce::jmin (1.0f, 1.0f - pan);
            v.gr = juce::jmin (1.0f, 1.0f + pan);

            // Trémolo (LFO du volume) : entre 1 - AMT et 1
            const float la = lamt (tVol);
            v.trem = 1.0f - std::abs (la) * 0.5f * (1.0f - (la >= 0.0f ? 1.0f : -1.0f) * v.lfoVal[tVol]);

            // Filtre : MOD X = coupure (échelle log 20 Hz..20 kHz), MOD Y = résonance
            if (fmode->getIndex() > 0)
            {
                float x = std::log (cut->get() / 20.0f) / std::log (1000.0f);
                x += amt (tModX) * v.envVal[tModX] + 0.5f * lamt (tModX) * v.lfoVal[tModX];
                float r = res->get() + amt (tModY) * v.envVal[tModY] + 0.5f * lamt (tModY) * v.lfoVal[tModY];
                const double fc = juce::jmin (20.0 * std::pow (1000.0, (double) juce::jlimit (0.0f, 1.0f, x)), rate * 0.49);
                r = juce::jlimit (0.0f, 1.0f, r);
                const int fm = fmode->getIndex();
                if (fm == 2 || fm == 5) r *= 0.8f;                  // deux étages : moins de résonance chacun
                const float g = (float) std::tan (juce::MathConstants<double>::pi * fc / rate);
                v.fk = juce::MathConstants<float>::sqrt2 * (1.0f - 0.97f * r);
                v.fa1 = 1.0f / (1.0f + g * (g + v.fk));
                v.fa2 = g * v.fa1;
                v.fa3 = g * v.fa2;
            }
        }

        inline float svf (Voice& v, int stage, int c, float x, int mode) const
        {
            float& i1 = v.ic1[stage][c];
            float& i2 = v.ic2[stage][c];
            const float v3 = x - i2, v1 = v.fa1 * i1 + v.fa2 * v3, v2 = i2 + v.fa2 * i1 + v.fa3 * v3;
            i1 = 2.0f * v1 - i1;
            i2 = 2.0f * v2 - i2;
            switch (mode)
            {
                case 0:  return v2;                          // passe-bas
                case 1:  return v.fk * v1;                   // passe-bande
                case 2:  return x - v.fk * v1 - v2;          // passe-haut
                default: return x - v.fk * v1;               // coupe-bande
            }
        }

        void render (juce::AudioBuffer<float>& b, int from, int to, const prep::Ready* s)
        {
            if (s == nullptr || to <= from) return;
            const int N = s->audio.getNumSamples();
            if (N < 3) return;
            const auto* sl = s->audio.getReadPointer (0);
            const auto* sr = s->audio.getReadPointer (1);
            const float g = dbToGain (gain->get());
            const float susL = envSpec[tVol].sus, vv = velVol->get();
            const bool looping = loop->get(), pp = ping->get();
            const double end = N - 1;
            const double ls = juce::jlimit (0, N - 3, s->loopStart);
            const double le = juce::jlimit (ls + 1.0, end, (double) (s->loopEnd > 0 ? s->loopEnd : N - 1));
            const int outN = declickOut();
            const int fm = fmode->getIndex();
            const int stages = (fm == 2 || fm == 5) ? 2 : fm > 0 ? 1 : 0;
            const int mode = fm == 1 || fm == 2 ? 0 : fm == 3 ? 1 : fm == 4 || fm == 5 ? 2 : 3;
            auto* L = b.getWritePointer (0);
            auto* R = b.getWritePointer (1);
            for (auto& v : voices)
            {
                if (! v.active) continue;
                for (int i = from; i < to; ++i)
                {
                    if (v.ctl <= 0) { control (v, 16, globalSamples + i); v.ctl = 16; }
                    --v.ctl;
                    const float env = v.env[tVol].next (envSpec[tVol], 1.0);
                    if (v.env[tVol].stage >= 6 || (v.env[tVol].stage == 4 && susL < 1.0e-4f)) { v.active = false; break; }
                    float kg = 1.0f;
                    if (v.kill >= 0)
                    {
                        if (v.kill == 0) { v.active = false; break; }
                        kg = (float) v.kill / (float) v.killTotal;
                        --v.kill;
                    }

                    const int i0 = juce::jlimit (0, N - 2, (int) v.pos);
                    const float f = (float) (v.pos - i0);
                    float x0 = sl[i0] + f * (sl[i0 + 1] - sl[i0]);
                    float x1 = sr[i0] + f * (sr[i0 + 1] - sr[i0]);
                    float dg = 1.0f;
                    if (v.fadeIn > 0) { dg = 1.0f - (float) v.fadeIn / (float) v.fadeInTotal; --v.fadeIn; }
                    if (! looping && outN > 0)
                        if (const double left = (end - v.pos) / v.step; left < outN) dg *= (float) juce::jmax (0.0, left / outN);
                    for (int st = 0; st < stages; ++st)
                    {
                        x0 = svf (v, st, 0, x0, mode);
                        x1 = svf (v, st, 1, x1, mode);
                    }
                    const float a = g * ((1.0f - vv) + vv * v.vel) * env * dg * kg * v.trem;
                    L[i] += a * v.gl * x0;
                    R[i] += a * v.gr * x1;

                    v.pos += v.step * v.dir;
                    if (looping)
                    {
                        if (v.dir > 0 && v.pos >= le) { if (pp) { v.pos = le - (v.pos - le); v.dir = -1; } else v.pos = ls + (v.pos - le); }
                        else if (v.dir < 0 && v.pos <= ls) { v.pos = ls + (ls - v.pos); v.dir = 1; }
                        v.pos = juce::jlimit (0.0, end - 1.0e-6, v.pos);
                    }
                    else if (v.pos >= end) { v.active = false; break; }
                }
            }
        }

        void refresh()
        {
            auto s = session->getSamples().get (getSampleId());
            {
                const juce::ScopedLock sl (idLock);
                source = s;
            }
            dirty = true;
            if (juce::MessageManager::existsAndIsCurrentThread()) timerCallback();
        }
        void writeExtra (juce::XmlElement& x) const override { x.setAttribute ("sample", getSampleId()); }
        void readExtra (const juce::XmlElement& x) override
        {
            // Anciens réglages : l'anti-clic et le filtre avaient moins de choix
            auto setChoice = [] (juce::AudioParameterChoice* p, int idx) { p->setValueNotifyingHost (p->convertTo0to1 ((float) idx)); };
            if (x.hasAttribute ("declick") && ! x.hasAttribute ("dmode"))
            {
                static const int map[] = { 0, 2, 3, 4 };
                setChoice (dmode, map[juce::jlimit (0, 3, juce::roundToInt (x.getDoubleAttribute ("declick") * 3.0))]);
            }
            if (x.hasAttribute ("ftype") && ! x.hasAttribute ("fmode"))
            {
                static const int map[] = { 0, 1, 3, 4 };
                setChoice (fmode, map[juce::jlimit (0, 3, juce::roundToInt (x.getDoubleAttribute ("ftype") * 3.0))]);
            }
            {
                const juce::ScopedLock sl (idLock);
                sampleId = SampleStore::validId (x.getStringAttribute ("sample"));
            }
            refresh();
        }

    public:
        juce::SharedResourcePointer<Session> session;
        juce::AudioParameterInt *root, *poly, *prange;
        juce::AudioParameterFloat *gain, *atk, *rel, *tune, *start, *mul, *time, *sstart, *slen, *fin, *fout, *xfade, *trim, *hold, *dec, *sus, *cut, *res, *velVol,
                                  *lstart, *lend, *fine;
        juce::AudioParameterBool *oneShot, *loop, *ping, *dc, *norm, *rev, *pol, *fadeSt, *swap, *mainPitch, *addKey;
        juce::AudioParameterChoice *legacyDeclick, *smode, *legacyFtype, *dmode, *fmode;
        std::array<TargetParams, numTargets> tp;
        double tempoNow() const { return hostBpm.load(); }

    private:
        mutable juce::CriticalSection idLock;
        juce::String sampleId, owner;
        std::shared_ptr<const Sample> source;
        std::shared_ptr<const prep::Ready> current;
        std::vector<std::shared_ptr<const prep::Ready>> keep;
        std::atomic<const prep::Ready*> audioReady { nullptr };
        const prep::Ready* lastReady = nullptr;
        std::array<Voice, 24> voices;
        std::array<EnvSpec, numTargets> envSpec;
        std::array<LfoSpec, numTargets> lfoSpec;
        juce::uint32 ageCounter = 0;
        double rate = 48000.0, globalSamples = 0.0;
        std::atomic<double> hostBpm { 120.0 };
        std::atomic<float> lastPos { -1.0f }, channelPitch { 0.0f };
        int watchToken = 0, generation = 0;
        std::atomic<int> pending { 0 };
        bool dirty = true;
        juce::String lastKey;
        juce::SharedResourcePointer<PrepPool> pool;       // un seul fil de calcul pour tous les samplers
        std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
    };
}

std::unique_ptr<juce::AudioPluginInstance> makeSampler (const Info& i) { return std::make_unique<Sampler> (i); }

SamplerAccess* asSampler (juce::AudioProcessor* p) { return dynamic_cast<SamplerAccess*> (p); }

//==============================================================================
// Fenêtre du sampler : comme les réglages d'un channel dans FL (onglets Sample / Instrument / Divers)
namespace
{
    /** Nom de note comme FL en français : 60 = Do5 */
    juce::String noteName (int n)
    {
        static const char* names[] = { "Do", "Do#", u8"Ré", u8"Ré#", "Mi", "Fa", "Fa#", "Sol", "Sol#", "La", "La#", "Si" };
        n = juce::jlimit (0, 127, n);
        return juce::String::fromUTF8 (names[n % 12]) + juce::String (n / 12);
    }
    juce::String fmtMs (double v)
    {
        if (v < 0.05) return "0 ms";
        return v < 10.0 ? juce::String (v, 1) + " ms" : v < 1000.0 ? juce::String (juce::roundToInt (v)) + " ms" : juce::String (v / 1000.0, 2) + " s";
    }
    void setParam (juce::RangedAudioParameter& p, float plain)
    {
        p.beginChangeGesture();
        p.setValueNotifyingHost (p.convertTo0to1 (plain));
        p.endChangeGesture();
    }

    //== Petites pièces ========================================================
    /** LED ON (allumée = channel actif) */
    class Led final : public juce::ToggleButton
    {
    public:
        void paintButton (juce::Graphics& g, bool over, bool) override
        {
            using namespace theme;
            auto r = getLocalBounds().toFloat();
            auto led = r.withSizeKeepingCentre (16.0f, 16.0f).translated (0.0f, -6.0f);
            const bool on = getToggleState();
            const auto c = on ? ledRed : juce::Colour (0xff3a1416);
            if (on)
            {
                g.setColour (c.withAlpha (0.25f));
                g.fillEllipse (led.expanded (5.0f));
            }
            g.setGradientFill (juce::ColourGradient (c.brighter (on ? 0.6f : 0.1f), led.getCentreX(), led.getY(), c.darker (0.5f), led.getCentreX(), led.getBottom(), false));
            g.fillEllipse (led);
            g.setColour (juce::Colours::white.withAlpha (on ? 0.55f : 0.12f));
            g.fillEllipse (led.reduced (4.5f).translated (-1.5f, -2.0f).withHeight (4.0f));
            g.setColour (juce::Colours::black.withAlpha (0.7f));
            g.drawEllipse (led, 1.2f);
            g.setColour (over ? theme::text : dim);
            g.setFont (caps (10.5f));
            g.drawText ("ON", r.withTop (led.getBottom() + 2.0f), juce::Justification::centredTop);
        }
    };

    /** Afficheur rouge à chiffres (RANGE, TRACK) : glisser haut / bas ou molette pour changer, clic pour le menu */
    class Lcd final : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        std::function<int()> get;
        std::function<void (int)> set;
        std::function<void()> onClick;
        std::function<juce::String (int)> fmt = [] (int v) { return juce::String (v); };
        int lo = 1, hi = 48;
        juce::String caption;

        void paint (juce::Graphics& g) override
        {
            using namespace theme;
            auto r = getLocalBounds().toFloat();
            auto face = r.withTrimmedBottom (14.0f).reduced (1.0f);
            g.setColour (juce::Colours::black.withAlpha (0.5f));
            g.fillRoundedRectangle (face.translated (0.0f, 1.5f), 6.0f);
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xff8a2a35), face.getX(), face.getY(), juce::Colour (0xff4a0f18), face.getX(), face.getBottom(), false));
            g.fillRoundedRectangle (face, 6.0f);
            g.setColour (juce::Colours::white.withAlpha (0.08f));
            g.fillRoundedRectangle (face.withHeight (face.getHeight() * 0.42f).reduced (3.0f, 2.0f), 4.0f);
            g.setColour (juce::Colours::black.withAlpha (0.6f));
            g.drawRoundedRectangle (face, 6.0f, 1.0f);
            const int v = get ? get() : 0;
            g.setColour (juce::Colour (0xffffd9dc).withAlpha (isEnabled() ? 0.95f : 0.4f));
            g.setFont (lcdFont (face.getHeight() * 0.95f));
            g.drawText (fmt (v), face.reduced (6.0f, 0.0f), juce::Justification::centredRight);
            // petites flèches (on peut glisser)
            g.setColour (juce::Colour (0xffffd9dc).withAlpha (0.35f));
            juce::Path a;
            const float ax = face.getX() + 7.0f, ay = face.getCentreY();
            a.addTriangle (ax - 3.0f, ay - 3.0f, ax + 3.0f, ay - 3.0f, ax, ay - 7.0f);
            a.addTriangle (ax - 3.0f, ay + 3.0f, ax + 3.0f, ay + 3.0f, ax, ay + 7.0f);
            g.fillPath (a);
            g.setColour (dim);
            g.setFont (caps (10.5f));
            g.drawText (caption, r.withTop (face.getBottom() + 2.0f), juce::Justification::centredTop);
        }
        void mouseDown (const juce::MouseEvent&) override { startVal = get ? get() : 0; moved = false; }
        void mouseDrag (const juce::MouseEvent& e) override
        {
            const int steps = -e.getDistanceFromDragStartY() / 6;
            if (steps != 0) moved = true;
            if (moved && set) set (juce::jlimit (lo, hi, startVal + steps));
            repaint();
        }
        void mouseUp (const juce::MouseEvent&) override { if (! moved && onClick) onClick(); }
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
        {
            if (! set || ! get) return;
            set (juce::jlimit (lo, hi, get() + (w.deltaY > 0 ? 1 : -1)));
            repaint();
        }
    private:
        int startVal = 0;
        bool moved = false;
    };

    /** Bouton à icône (onglets, fichier, formes du LFO) */
    class IconButton final : public juce::Button
    {
    public:
        IconButton (const juce::String& name, juce::Path p, bool tab = false) : juce::Button (name), icon (std::move (p)), isTab (tab) {}
        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            using namespace theme;
            auto r = getLocalBounds().toFloat();
            const bool on = getToggleState();
            if (isTab)
            {
                if (on) { g.setColour (moduleCol.brighter (0.15f)); g.fillRect (r); g.setColour (theme::text); g.fillRect (r.removeFromBottom (2.0f)); r = getLocalBounds().toFloat(); }
                else if (over) { g.setColour (moduleCol); g.fillRect (r); }
            }
            else
            {
                g.setColour (down ? recessCol : on ? theme::text.withAlpha (0.18f) : over ? panel2.brighter (0.1f) : panel2);
                g.fillRoundedRectangle (r.reduced (1.0f), 3.0f);
                g.setColour (on ? theme::text : lineSoft);
                g.drawRoundedRectangle (r.reduced (1.0f), 3.0f, 1.0f);
            }
            auto ir = r.reduced (r.getHeight() * (isTab ? 0.22f : 0.24f));
            auto p = icon;
            p.applyTransform (p.getTransformToScaleToFit (ir, true));
            g.setColour (on ? theme::text : over ? ivory.withAlpha (0.9f) : dim);
            g.strokePath (p, juce::PathStrokeType (isTab ? 1.8f : 1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    private:
        juce::Path icon;
        bool isTab;
    };

    namespace ico
    {
        inline juce::Path wave()
        {
            juce::Path p;
            p.startNewSubPath (0, 10);
            const float amp[] = { 2, 6, 9, 7, 9, 5, 7, 3, 4, 1 };
            for (int i = 0; i < 10; ++i) { p.lineTo (2.0f + i * 2.0f, 10.0f - amp[i]); p.lineTo (3.0f + i * 2.0f, 10.0f + amp[i]); }
            p.lineTo (24, 10);
            return p;
        }
        inline juce::Path env()
        {
            juce::Path p;
            p.startNewSubPath (1, 20); p.lineTo (8, 2); p.lineTo (14, 11); p.quadraticTo (17, 20, 22, 20);
            p.addEllipse (6.5f, 0.5f, 3, 3); p.addEllipse (12.5f, 9.5f, 3, 3); p.addEllipse (0, 18.5f, 3, 3); p.addEllipse (20, 18.5f, 3, 3);
            return p;
        }
        inline juce::Path wrench()
        {
            juce::Path p;
            p.startNewSubPath (3, 21); p.lineTo (13, 11);
            p.addCentredArc (16, 8, 5, 5, 0.0f, juce::MathConstants<float>::pi * 1.2f, juce::MathConstants<float>::pi * 2.8f, true);
            return p;
        }
        inline juce::Path folder()
        {
            juce::Path p;
            p.startNewSubPath (1, 5); p.lineTo (8, 5); p.lineTo (10, 7); p.lineTo (21, 7); p.lineTo (21, 19); p.lineTo (1, 19); p.closeSubPath();
            return p;
        }
        inline juce::Path reveal()
        {
            juce::Path p;
            p.addEllipse (2, 2, 12, 12);
            p.startNewSubPath (12, 12); p.lineTo (20, 20);
            return p;
        }
        inline juce::Path cross()
        {
            juce::Path p;
            p.startNewSubPath (3, 3); p.lineTo (17, 17); p.startNewSubPath (17, 3); p.lineTo (3, 17);
            return p;
        }
        inline juce::Path shape (int s)
        {
            juce::Path p;
            if (s == 0) { p.startNewSubPath (0, 8); for (int i = 1; i <= 24; ++i) p.lineTo ((float) i, 8.0f - 7.0f * std::sin (i / 24.0f * juce::MathConstants<float>::twoPi)); }
            else if (s == 1) { p.startNewSubPath (0, 8); p.lineTo (6, 1); p.lineTo (18, 15); p.lineTo (24, 8); }
            else { p.startNewSubPath (0, 15); p.lineTo (0, 1); p.lineTo (12, 1); p.lineTo (12, 15); p.lineTo (24, 15); p.lineTo (24, 1); }
            return p;
        }
    }

    //== Forme d'onde : zoom, défilement, marqueurs déplaçables ===============
    class WaveView final : public juce::Component, private juce::ScrollBar::Listener
    {
    public:
        explicit WaveView (Sampler& s) : sampler (s)
        {
            bar.setAutoHide (false);
            bar.setRangeLimits (0.0, 1.0);
            bar.setCurrentRange (0.0, 1.0);
            bar.addListener (this);
            addAndMakeVisible (bar);
            setName ("Forme d'onde");
        }
        void resized() override { bar.setBounds (getLocalBounds().removeFromBottom (12)); }
        juce::Rectangle<int> area() const { return getLocalBounds().withTrimmedBottom (13); }
        double viewStart() const { return v0; }
        double viewEnd() const   { return v1; }
        void setView (double a, double b)
        {
            const double len = juce::jlimit (0.002, 1.0, b - a);
            v0 = juce::jlimit (0.0, 1.0 - len, a);
            v1 = v0 + len;
            bar.setCurrentRange (v0, len, juce::dontSendNotification);
            repaint();
        }
        float xOf (double frac) const { auto w = area(); return (float) w.getX() + (float) ((frac - v0) / (v1 - v0)) * (float) w.getWidth(); }
        double fracOf (float x) const  { auto w = area(); return v0 + (x - (float) w.getX()) / (float) juce::jmax (1, w.getWidth()) * (v1 - v0); }

        /** Marqueurs : 0 début de lecture, 1 début de boucle, 2 fin de boucle */
        juce::AudioParameterFloat* marker (int m) const { return m == 0 ? sampler.start : m == 1 ? sampler.lstart : sampler.lend; }
        bool markerShown (int m) const                 { return m == 0 || sampler.loop->get(); }
        double markerFrac (int m) const                { return (double) marker (m)->get(); }

        void paint (juce::Graphics& g) override
        {
            using namespace theme;
            auto w = area();
            g.setColour (lcdBg);
            g.fillRect (w);
            auto r = sampler.ready();
            if (r == nullptr || r->audio.getNumSamples() < 3)
            {
                g.setColour (lineSoft);
                g.drawRect (w, 1);
                g.setColour (dim);
                g.setFont (font (13.0f));
                g.drawText (sampler.getSampleId().isEmpty() ? u ("Glisse un fichier audio ici, ou le dossier en haut")
                                                            : u ("sample en route depuis la room…"), w, juce::Justification::centred);
                return;
            }
            const int N = r->audio.getNumSamples();
            // Repères de temps (toutes les 100 ms, ou 1 s)
            {
                const double secs = N / r->rate, visible = secs * (v1 - v0);
                const double stepS = visible > 8.0 ? 1.0 : visible > 2.0 ? 0.5 : visible > 0.8 ? 0.1 : visible > 0.2 ? 0.05 : 0.01;
                g.setColour (lineSoft.withAlpha (0.6f));
                for (double t = std::ceil (secs * v0 / stepS) * stepS; t < secs * v1; t += stepS)
                    g.drawVerticalLine ((int) xOf (t / secs), (float) w.getY(), (float) w.getBottom());
            }
            // Boucle
            if (sampler.loop->get())
            {
                const float a = xOf ((double) r->loopStart / N), b = xOf ((double) r->loopEnd / N);
                g.setColour (text.withAlpha (0.08f));
                g.fillRect (juce::Rectangle<float> (a, (float) w.getY(), b - a, (float) w.getHeight()).getIntersection (w.toFloat()));
            }
            // Deux voies : gauche en haut, droite en bas
            g.saveState();
            g.reduceClipRegion (w);
            for (int ch = 0; ch < 2; ++ch)
            {
                auto lane = w.withHeight (w.getHeight() / 2).translated (0, ch * w.getHeight() / 2);
                const float mid = (float) lane.getCentreY(), hh = lane.getHeight() * 0.45f;
                g.setColour (lineSoft);
                g.drawHorizontalLine ((int) mid, (float) lane.getX(), (float) lane.getRight());
                g.setColour (text.withAlpha (0.85f));
                for (int x = 0; x < lane.getWidth(); ++x)
                {
                    const int a = juce::jlimit (0, N - 1, (int) (fracOf ((float) (lane.getX() + x)) * N));
                    const int e = juce::jlimit (a + 1, N, (int) (fracOf ((float) (lane.getX() + x + 1)) * N));
                    auto range = r->audio.findMinMax (ch, a, e - a);
                    g.drawVerticalLine (lane.getX() + x, mid - range.getEnd() * hh, mid - range.getStart() * hh + 1.0f);
                }
            }
            // Marqueurs
            for (int m = 2; m >= 0; --m)
            {
                if (! markerShown (m)) continue;
                const float x = xOf (markerFrac (m));
                if (x < (float) w.getX() - 1.0f || x > (float) w.getRight() + 1.0f) continue;
                const auto c = m == 0 ? warn : ivory;
                g.setColour (c.withAlpha (hot == m ? 1.0f : 0.85f));
                g.drawLine (x, (float) w.getY(), x, (float) w.getBottom(), hot == m ? 2.0f : 1.2f);
                juce::Path flag;
                if (m == 2) flag.addTriangle (x, (float) w.getY(), x - 9.0f, (float) w.getY(), x, (float) w.getY() + 9.0f);
                else flag.addTriangle (x, (float) w.getY(), x + 9.0f, (float) w.getY(), x, (float) w.getY() + 9.0f);
                g.fillPath (flag);
                g.setFont (caps (9.5f));
                g.drawText (m == 0 ? "START" : m == 1 ? u ("BOUCLE") : "FIN", juce::Rectangle<float> (m == 2 ? x - 52.0f : x + 11.0f, (float) w.getY() + 1.0f, 41.0f, 11.0f),
                            m == 2 ? juce::Justification::centredRight : juce::Justification::centredLeft);
            }
            if (const float p = sampler.playPosition(); p >= 0.0f)
            {
                g.setColour (ivory);
                g.drawVerticalLine ((int) xOf (p), (float) w.getY(), (float) w.getBottom());
            }
            g.restoreState();
            g.setColour (lineSoft);
            g.drawRect (w, 1);
            g.setColour (dim);
            g.setFont (font (11.0f));
            juce::String info = juce::String (N / r->rate, 3).replaceCharacter ('.', ',') + " s  ·  " + juce::String ((int) r->rate) + " Hz";
            if (v1 - v0 < 0.999) info << u ("  ·  zoom x") << juce::String (1.0 / (v1 - v0), 1);
            if (sampler.isPreparing()) info << u ("  ·  calcul…");
            g.drawText (info, w.reduced (6, 3), juce::Justification::bottomRight);
        }

        int markerAt (float x) const
        {
            auto r = sampler.ready();
            if (r == nullptr || r->audio.getNumSamples() < 3) return -1;
            int best = -1;
            float bd = 7.0f;
            for (int m = 0; m < 3; ++m)
            {
                if (! markerShown (m)) continue;
                const float mx = xOf (markerFrac (m));
                if (std::abs (mx - x) < bd) { bd = std::abs (mx - x); best = m; }
            }
            return best;
        }
        void mouseMove (const juce::MouseEvent& e) override
        {
            const int m = markerAt ((float) e.x);
            if (m != hot) { hot = m; repaint(); }
            setMouseCursor (m >= 0 ? juce::MouseCursor::LeftRightResizeCursor : (v1 - v0 < 0.999 ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor));
        }
        void mouseExit (const juce::MouseEvent&) override { if (hot >= 0) { hot = -1; repaint(); } }
        void mouseDown (const juce::MouseEvent& e) override
        {
            drag = markerAt ((float) e.x);
            if (drag < 0)
            {
                // clic ailleurs : le début de lecture vient ici (comme on pose la tête dans FL) ; glisser = faire défiler si zoomé
                if (v1 - v0 < 0.999) { drag = 3; panFrom = v0; }
                else { drag = 0; setMarker (0, fracOf ((float) e.x)); }
            }
            if (drag >= 0 && drag < 3) marker (drag)->beginChangeGesture();
        }
        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (drag == 3)
            {
                const double d = -(double) e.getDistanceFromDragStartX() / juce::jmax (1, area().getWidth()) * (v1 - v0);
                setView (panFrom + d, panFrom + d + (v1 - v0));
            }
            else if (drag >= 0) setMarker (drag, fracOf ((float) e.x));
        }
        void mouseUp (const juce::MouseEvent&) override
        {
            if (drag >= 0 && drag < 3) marker (drag)->endChangeGesture();
            drag = -1;
        }
        void mouseDoubleClick (const juce::MouseEvent&) override { setView (0.0, 1.0); }
        void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
        {
            if (std::abs (w.deltaX) > std::abs (w.deltaY) || e.mods.isShiftDown())
            {
                const double d = -(w.deltaX != 0.0f ? w.deltaX : w.deltaY) * (v1 - v0) * 0.5;
                setView (v0 + d, v1 + d);
                return;
            }
            // molette : zoom autour de la souris
            const double at = fracOf ((float) e.x), k = w.deltaY > 0 ? 0.8 : 1.25;
            const double len = juce::jlimit (0.002, 1.0, (v1 - v0) * k);
            const double a = at - (at - v0) * len / (v1 - v0);
            setView (a, a + len);
        }
        void setMarker (int m, double frac)
        {
            frac = juce::jlimit (0.0, 1.0, frac);
            if (m == 1) frac = juce::jmin (frac, (double) sampler.lend->get() - 0.002);
            if (m == 2) frac = juce::jmax (frac, (double) sampler.lstart->get() + 0.002);
            marker (m)->setValueNotifyingHost (marker (m)->convertTo0to1 ((float) frac));
            repaint();
        }
    private:
        void scrollBarMoved (juce::ScrollBar*, double start) override { setView (start, start + (v1 - v0)); }
        Sampler& sampler;
        juce::ScrollBar bar { false };
        double v0 = 0.0, v1 = 1.0, panFrom = 0.0;
        int drag = -1, hot = -1;
    };

    //== Enveloppe : la courbe, ses points se déplacent à la souris ===========
    class EnvGraph final : public juce::Component
    {
    public:
        explicit EnvGraph (Sampler& s) : sampler (s) { setName ("Graphe enveloppe"); }
        int target = tVol;

        struct Geo
        {
            float x[6] {};          // début, fin du delay, fin de l'attaque, fin du hold, fin du decay (sustain), fin du release
            float k = 1.0f, susX0 = 0, susX1 = 0, top = 0, bottom = 0;
        };
        Geo geo (bool frozen = false) const
        {
            Geo q;
            auto& p = sampler.tp[(size_t) target];
            auto r = getLocalBounds().toFloat().reduced (8.0f, 8.0f);
            q.top = r.getY();
            q.bottom = r.getBottom();
            const float t[] = { p.del->get(), p.atk->get(), p.hold->get(), p.dec->get(), p.rel->get() };
            float sum = 0.0f;
            for (float v : t) sum += std::sqrt (juce::jmax (0.0f, v));
            const float susW = r.getWidth() * 0.16f;
            q.k = frozen ? frozenK : (r.getWidth() - susW) / juce::jmax (8.0f, sum);
            float x = r.getX();
            q.x[0] = x;
            for (int i = 0; i < 4; ++i) { x += std::sqrt (juce::jmax (0.0f, t[i])) * q.k; q.x[i + 1] = x; }
            q.susX0 = x;
            x += susW;
            q.susX1 = x;
            x += std::sqrt (juce::jmax (0.0f, t[4])) * q.k;
            q.x[5] = x;
            return q;
        }
        float yOf (float level) const { auto r = getLocalBounds().toFloat().reduced (8.0f, 8.0f); return r.getBottom() - level * r.getHeight(); }

        /** Points : 0 fin du delay, 1 sommet de l'attaque, 2 fin du hold, 3 fin du decay (sustain), 4 fin du release, 5-7 tensions */
        std::array<juce::Point<float>, 8> handles (const Geo& q) const
        {
            auto& p = sampler.tp[(size_t) target];
            const float s = p.sus->get();
            std::array<juce::Point<float>, 8> h;
            h[0] = { q.x[1], yOf (0.0f) };
            h[1] = { q.x[2], yOf (1.0f) };
            h[2] = { q.x[3], yOf (1.0f) };
            h[3] = { q.x[4], yOf (s) };
            h[4] = { q.x[5], yOf (0.0f) };
            h[5] = { (q.x[1] + q.x[2]) * 0.5f, yOf (curve (0.5f, p.ta->get())) };
            h[6] = { (q.x[3] + q.x[4]) * 0.5f, yOf (1.0f + (s - 1.0f) * curve (0.5f, p.td->get())) };
            h[7] = { (q.susX1 + q.x[5]) * 0.5f, yOf (s * (1.0f - curve (0.5f, p.tr->get()))) };
            return h;
        }

        void paint (juce::Graphics& g) override
        {
            using namespace theme;
            auto b = getLocalBounds();
            g.setColour (lcdBg);
            g.fillRect (b);
            g.setColour (lineSoft.withAlpha (0.5f));
            for (int i = 1; i < 4; ++i) g.drawHorizontalLine (b.getY() + b.getHeight() * i / 4, (float) b.getX(), (float) b.getRight());
            auto& p = sampler.tp[(size_t) target];
            const bool on = p.on->get();
            const auto q = geo (dragging >= 0);
            const float s = p.sus->get();
            juce::Path path;
            path.startNewSubPath (q.x[0], yOf (0.0f));
            path.lineTo (q.x[1], yOf (0.0f));
            auto seg = [&] (float x0, float x1, float from, float to, float tension, bool rising)
            {
                for (int i = 1; i <= 24; ++i)
                {
                    const float u = i / 24.0f, c = curve (u, tension);
                    path.lineTo (x0 + (x1 - x0) * u, yOf (rising ? c : from + (to - from) * c));
                }
            };
            seg (q.x[1], q.x[2], 0.0f, 1.0f, p.ta->get(), true);
            path.lineTo (q.x[3], yOf (1.0f));
            seg (q.x[3], q.x[4], 1.0f, s, p.td->get(), false);
            path.lineTo (q.susX1, yOf (s));
            seg (q.susX1, q.x[5], s, 0.0f, p.tr->get(), false);
            auto fill = path;
            fill.lineTo (q.x[5], yOf (0.0f));
            fill.closeSubPath();
            const auto c = on ? text : dim.withAlpha (0.5f);
            g.setColour (c.withAlpha (0.12f));
            g.fillPath (fill);
            g.setColour (c);
            g.strokePath (path, juce::PathStrokeType (1.8f));
            // zone du sustain (la note est tenue)
            g.setColour (c.withAlpha (0.35f));
            const float dash[] = { 3.0f, 3.0f };
            g.drawDashedLine ({ q.susX0, (float) b.getY() + 4.0f, q.susX0, (float) b.getBottom() - 4.0f }, dash, 2);
            g.drawDashedLine ({ q.susX1, (float) b.getY() + 4.0f, q.susX1, (float) b.getBottom() - 4.0f }, dash, 2);
            const auto h = handles (q);
            for (int i = 0; i < 8; ++i)
            {
                const float rr = i < 5 ? 4.5f : 3.5f;
                g.setColour (lcdBg);
                g.fillEllipse (juce::Rectangle<float> (rr * 2, rr * 2).withCentre (h[(size_t) i]));
                g.setColour (i == hot || i == dragging ? ivory : c);
                if (i < 5) g.drawEllipse (juce::Rectangle<float> (rr * 2, rr * 2).withCentre (h[(size_t) i]), 1.6f);
                else g.fillEllipse (juce::Rectangle<float> (rr * 2, rr * 2).withCentre (h[(size_t) i]).reduced (1.0f));
            }
            if (! on)
            {
                g.setColour (dim);
                g.setFont (font (11.5f));
                g.drawText (target == tVol ? u ("Éteinte : plein volume tant que la note est tenue") : u ("Éteinte (allume « Enveloppe »)"),
                            b.reduced (6, 4), juce::Justification::topRight);
            }
            g.setColour (lineSoft);
            g.drawRect (b, 1);
        }
        int handleAt (juce::Point<float> pt) const
        {
            const auto h = handles (geo());
            int best = -1;
            float bd = 9.0f;
            for (int i = 7; i >= 0; --i)
                if (const float d = h[(size_t) i].getDistanceFrom (pt); d < bd) { bd = d; best = i; }
            return best;
        }
        void mouseMove (const juce::MouseEvent& e) override
        {
            const int hnd = handleAt (e.position);
            if (hnd != hot) { hot = hnd; repaint(); }
            setMouseCursor (hnd < 0 ? juce::MouseCursor::NormalCursor : hnd >= 5 ? juce::MouseCursor::UpDownResizeCursor
                                    : hnd == 3 ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::LeftRightResizeCursor);
        }
        void mouseExit (const juce::MouseEvent&) override { hot = -1; repaint(); }
        juce::RangedAudioParameter* paramFor (int hnd) const
        {
            auto& p = sampler.tp[(size_t) target];
            switch (hnd)
            {
                case 0: return p.del; case 1: return p.atk; case 2: return p.hold; case 3: return p.dec; case 4: return p.rel;
                case 5: return p.ta; case 6: return p.td; case 7: return p.tr; default: return nullptr;
            }
        }
        void mouseDown (const juce::MouseEvent& e) override
        {
            dragging = handleAt (e.position);
            if (dragging < 0) return;
            const auto q = geo();
            frozenK = q.k;
            segStart = dragging <= 3 ? q.x[dragging] : dragging == 4 ? q.susX1 : 0.0f;
            startVal = paramFor (dragging)->convertFrom0to1 (paramFor (dragging)->getValue());
            paramFor (dragging)->beginChangeGesture();
            if (dragging == 3) sampler.tp[(size_t) target].sus->beginChangeGesture();
        }
        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (dragging < 0) return;
            auto* prm = paramFor (dragging);
            if (dragging >= 5)
            {
                // tension : vers le haut = la courbe part plus vite
                // attaque (montante) : vers le haut = plus de tension ; decay / release (descendants) : l'inverse
                const float v = juce::jlimit (-1.0f, 1.0f, startVal - e.getDistanceFromDragStartY() / 60.0f * (dragging == 5 ? 1.0f : -1.0f));
                prm->setValueNotifyingHost (prm->convertTo0to1 (v));
            }
            else
            {
                const float w = juce::jmax (0.0f, e.position.x - segStart) / juce::jmax (0.001f, frozenK);
                prm->setValueNotifyingHost (prm->convertTo0to1 (juce::jlimit (prm->getNormalisableRange().start, prm->getNormalisableRange().end, w * w)));
                if (dragging == 3)
                {
                    auto r = getLocalBounds().toFloat().reduced (8.0f, 8.0f);
                    auto* s = sampler.tp[(size_t) target].sus;
                    s->setValueNotifyingHost (s->convertTo0to1 (juce::jlimit (0.0f, 1.0f, (r.getBottom() - e.position.y) / r.getHeight())));
                }
            }
            repaint();
        }
        void mouseUp (const juce::MouseEvent&) override
        {
            if (dragging >= 0)
            {
                paramFor (dragging)->endChangeGesture();
                if (dragging == 3) sampler.tp[(size_t) target].sus->endChangeGesture();
            }
            dragging = -1;
            repaint();
        }
        void mouseDoubleClick (const juce::MouseEvent& e) override
        {
            // double-clic sur un point : sa valeur par défaut
            if (const int hnd = handleAt (e.position); hnd >= 0)
                if (auto* prm = paramFor (hnd)) { prm->beginChangeGesture(); prm->setValueNotifyingHost (prm->getDefaultValue()); prm->endChangeGesture(); repaint(); }
        }
    private:
        Sampler& sampler;
        int hot = -1, dragging = -1;
        float frozenK = 1.0f, segStart = 0.0f, startVal = 0.0f;
    };

    //== LFO : ce qu'il fait (montée après le delay, forme, vitesse) ==========
    class LfoGraph final : public juce::Component
    {
    public:
        explicit LfoGraph (Sampler& s) : sampler (s) {}
        int target = tVol;
        void paint (juce::Graphics& g) override
        {
            using namespace theme;
            auto b = getLocalBounds().toFloat();
            g.setColour (lcdBg);
            g.fillRect (b);
            auto& p = sampler.tp[(size_t) target];
            const float amt = p.lamt->get(), mid = b.getCentreY(), hh = b.getHeight() * 0.42f;
            g.setColour (lineSoft);
            g.drawHorizontalLine ((int) mid, b.getX(), b.getRight());
            double hz = p.lspd->get();
            if (p.ltempo->get())
            {
                const int k = juce::jlimit (0, numLfoBeats - 1, juce::roundToInt (p.lspd->convertTo0to1 (p.lspd->get()) * (numLfoBeats - 1)));
                hz = sampler.tempoNow() / 60.0 / lfoBeats[k];
            }
            const double del = p.ldel->get() / 1000.0, atk = p.latk->get() / 1000.0;
            const double span = del + atk + juce::jlimit (0.2, 8.0, 3.0 / juce::jmax (0.01, hz));
            juce::Path path;
            const int W = (int) b.getWidth();
            for (int x = 0; x <= W; ++x)
            {
                const double t = span * x / W, since = t - del;
                const float fade = since <= 0.0 ? 0.0f : atk > 0.0 ? (float) juce::jmin (1.0, since / atk) : 1.0f;
                const float y = mid - amt * fade * lfoWave (p.lshape->getIndex(), juce::jmax (0.0, since) * hz) * hh;
                if (x == 0) path.startNewSubPath (b.getX(), y); else path.lineTo (b.getX() + (float) x, y);
            }
            g.setColour (std::abs (amt) > 1.0e-4f ? text : dim.withAlpha (0.5f));
            g.strokePath (path, juce::PathStrokeType (1.6f));
            if (std::abs (amt) <= 1.0e-4f)
            {
                g.setColour (dim);
                g.setFont (font (11.0f));
                g.drawText (u ("AMT à 0 : LFO éteint"), b.reduced (5.0f, 3.0f), juce::Justification::topRight);
            }
            g.setColour (lineSoft);
            g.drawRect (b, 1.0f);
        }
    private:
        Sampler& sampler;
    };

    //== Clavier : la note de base (clic sur une touche) ======================
    class KeyView final : public juce::Component, private juce::ScrollBar::Listener
    {
    public:
        explicit KeyView (Sampler& s) : sampler (s)
        {
            setName ("Clavier");
            bar.setAutoHide (false);
            bar.setRangeLimits (0.0, 75.0);              // 75 touches blanches (0..127)
            bar.addListener (this);
            addAndMakeVisible (bar);
        }
        static constexpr float whiteW = 15.0f;
        static bool isBlack (int n) { const int k = n % 12; return k == 1 || k == 3 || k == 6 || k == 8 || k == 10; }
        static int whiteIndex (int n) { static const int w[] = { 0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6 }; return (n / 12) * 7 + w[n % 12]; }
        juce::Rectangle<float> keys() const { return getLocalBounds().toFloat().withTrimmedBottom (12.0f).withTrimmedTop (16.0f); }
        juce::Rectangle<float> keyRect (int n) const
        {
            auto k = keys();
            const float x = k.getX() + (whiteIndex (n) - (float) offset) * whiteW;
            if (! isBlack (n)) return { x, k.getY(), whiteW, k.getHeight() };
            return { x + whiteW * 0.68f, k.getY(), whiteW * 0.64f, k.getHeight() * 0.6f };
        }
        int noteAt (juce::Point<float> p) const
        {
            for (int n = 0; n < 128; ++n) if (isBlack (n) && keyRect (n).contains (p)) return n;
            for (int n = 0; n < 128; ++n) if (! isBlack (n) && keyRect (n).contains (p)) return n;
            return -1;
        }
        void resized() override
        {
            bar.setBounds (getLocalBounds().removeFromBottom (11));
            const double vis = keys().getWidth() / whiteW;
            if (! placed && getWidth() > 0) { placed = true; offset = juce::jlimit (0.0, juce::jmax (0.0, 75.0 - vis), whiteIndex (sampler.root->get()) - vis / 2.0); }
            bar.setCurrentRange (offset, vis, juce::dontSendNotification);
        }
        void showNote (int n)
        {
            const double vis = keys().getWidth() / whiteW, w = whiteIndex (n);
            if (w < offset + 1.0 || w > offset + vis - 2.0) { offset = juce::jlimit (0.0, juce::jmax (0.0, 75.0 - vis), w - vis / 2.0); bar.setCurrentRange (offset, vis, juce::dontSendNotification); }
            repaint();
        }
        void paint (juce::Graphics& g) override
        {
            using namespace theme;
            auto k = keys();
            g.setColour (recessCol);
            g.fillRect (getLocalBounds().toFloat().withBottom (k.getBottom()));
            g.saveState();
            g.reduceClipRegion (getLocalBounds().withBottom ((int) k.getBottom()));
            const int rootN = sampler.root->get();
            for (int pass = 0; pass < 2; ++pass)
                for (int n = 0; n < 128; ++n)
                {
                    if (isBlack (n) != (pass == 1)) continue;
                    auto r = keyRect (n);
                    if (r.getRight() < k.getX() || r.getX() > k.getRight()) continue;
                    const bool isRoot = n == rootN, isHot = n == hot;
                    juce::Colour c = isBlack (n) ? keyBlack : keyWhite.withMultipliedSaturation (0.25f).withMultipliedBrightness (0.95f);
                    if (isRoot) c = text;
                    else if (isHot) c = c.interpolatedWith (text, 0.35f);
                    g.setColour (c);
                    g.fillRect (r.reduced (isBlack (n) ? 0.0f : 0.5f, 0.0f));
                    g.setColour (juce::Colours::black.withAlpha (0.55f));
                    g.drawRect (r, 0.8f);
                    if (n % 12 == 0)
                    {
                        g.setColour (n == rootN ? text : dim);
                        g.setFont (caps (10.5f));
                        g.drawText (noteName (n), juce::Rectangle<float> (r.getX() + 1.0f, 0.0f, 44.0f, 15.0f), juce::Justification::centredLeft);
                    }
                }
            g.restoreState();
        }
        void mouseMove (const juce::MouseEvent& e) override { const int n = noteAt (e.position); if (n != hot) { hot = n; repaint(); } }
        void mouseExit (const juce::MouseEvent&) override { hot = -1; repaint(); }
        void mouseDown (const juce::MouseEvent& e) override
        {
            const int n = noteAt (e.position);
            if (n >= 0) { setParam (*sampler.root, (float) n); repaint(); if (onChange) onChange(); }
        }
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
        {
            const double vis = keys().getWidth() / whiteW;
            offset = juce::jlimit (0.0, juce::jmax (0.0, 75.0 - vis), offset - (w.deltaX != 0.0f ? w.deltaX : w.deltaY) * 14.0);
            bar.setCurrentRange (offset, vis, juce::dontSendNotification);
            repaint();
        }
        std::function<void()> onChange;
    private:
        void scrollBarMoved (juce::ScrollBar*, double s) override { offset = s; repaint(); }
        Sampler& sampler;
        juce::ScrollBar bar { false };
        double offset = 30.0;
        int hot = -1;
        bool placed = false;
    };

    //==========================================================================
    class SamplerView final : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget, public SamplerViewAccess, private juce::Timer
    {
    public:
        explicit SamplerView (Sampler& s)
            : AudioProcessorEditor (s), sampler (s),
              loadBtn ("Charger", ico::folder()), showBtn ("Montrer le fichier", ico::reveal()), clearBtn ("Enlever", ico::cross()),
              wave (s), envGraph (s), lfoGraph (s), keys (s)
        {
            setLookAndFeel (&look);

            //== En-tête : onglets, puis le channel (ON, PAN, VOL, PITCH + RANGE, TRACK) ==
            const char* tabNames[] = { "SAMPLE", "INSTRUMENT", "DIVERS" };
            const char* tabTips[] = { "Sample : fichier, lecture, boucle, time stretching, effets calculés",
                                      u8"Instrument : enveloppes et LFO (pan, volume, filtre, pitch), filtre, note de base",
                                      "Divers : polyphonie, one-shot, gain, vélocité" };
            juce::Path tabIcons[] = { ico::wave(), ico::env(), ico::wrench() };
            for (int i = 0; i < 3; ++i)
            {
                tabs[(size_t) i] = std::make_unique<IconButton> (tabNames[i], tabIcons[i], true);
                auto& t = *tabs[(size_t) i];
                t.setClickingTogglesState (true);
                t.setRadioGroupId (77);
                t.setTooltip (u (tabTips[i]));
                t.onClick = [this, i] { setTab (i); };
                addAndMakeVisible (t);
            }
            onBtn.setName ("ON");
            onBtn.setClickingTogglesState (true);
            onBtn.setTooltip (u ("Channel allumé / coupé"));
            onBtn.onClick = [this] { sampler.session->setMuted (sampler.getTrackName(), ! onBtn.getToggleState()); };
            addAndMakeVisible (onBtn);
            for (auto* k : { &panK, &volK, &pitchK })
            {
                k->setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
                k->setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
                k->setPopupDisplayEnabled (true, true, this);
                addAndMakeVisible (*k);
            }
            panK.setRange (-1.0, 1.0, 0.01);
            panK.getProperties().set ("bipolar", true);
            panK.setDoubleClickReturnValue (true, 0.0);
            volK.setRange (0.0, 1.5, 0.01);
            volK.setDoubleClickReturnValue (true, 1.0);
            pitchK.setRange (-2.0, 2.0, 0.01);
            pitchK.getProperties().set ("bipolar", true);
            pitchK.setDoubleClickReturnValue (true, 0.0);
            pitchK.textFromValueFunction = [] (double v) { if (std::abs (v) < 0.005) v = 0.0; return (v > 0.0 ? "+" : "") + juce::String (v, 2) + " st"; };
            panK.setTooltip ("Pan du channel");
            volK.setTooltip ("Volume du channel");
            pitchK.setTooltip (u ("Pitch du channel (demi-tons, ± RANGE)"));
            for (auto* k : { &panK, &volK, &pitchK }) k->onValueChange = [this] { sendChannel(); };
            panK.setName ("PAN");
            volK.setName ("VOL");
            pitchK.setName ("PITCH");
            rangeLcd.setName ("RANGE");
            rangeLcd.caption = "RANGE";
            rangeLcd.lo = 1;
            rangeLcd.hi = 48;
            rangeLcd.get = [this] { return sampler.prange->get(); };
            rangeLcd.set = [this] (int v) { setParam (*sampler.prange, (float) v); syncHeader(); };
            rangeLcd.setTooltip (u ("Étendue du potard PITCH, en demi-tons (glisser ou molette)"));
            addAndMakeVisible (rangeLcd);
            trackLcd.setName ("TRACK");
            trackLcd.caption = "TRACK";
            trackLcd.lo = 0;
            trackLcd.hi = 999;
            trackLcd.get = [this] { auto* t = sampler.session->getTrack (sampler.getTrackName()); return t != nullptr && sampler.session->findInsert (t->insert) != nullptr ? sampler.session->insertNumber (t->insert) : 0; };
            trackLcd.fmt = [] (int v) { return v == 0 ? juce::String ("M") : juce::String (v); };
            trackLcd.set = [this] (int v)
            {
                // glisser : passe d'un insert à l'autre (dans l'ordre du mixer)
                const auto order = sampler.session->insertOrder();
                for (int i : order) if (sampler.session->insertNumber (i) == v || (v == 0 && i == 0)) { setInsert (i); return; }
            };
            trackLcd.onClick = [this] { insertMenu(); };
            trackLcd.setTooltip (u ("Insert du mixer qui reçoit ce channel (clic : la liste ; glisser : le suivant / précédent)"));
            addAndMakeVisible (trackLcd);

            //== SAMPLE ==
            loadBtn.setTooltip (u ("Charger un fichier audio…"));
            loadBtn.onClick = [this] { choose(); };
            showBtn.setTooltip ("Montrer le fichier dans le Finder / l'Explorateur");
            showBtn.onClick = [this]
            {
                const auto id = sampler.getSampleId();
                if (id.isNotEmpty()) sampler.session->getSamples().fileFor (id).revealToUser();
            };
            clearBtn.setTooltip (u ("Enlever le sample"));
            clearBtn.onClick = [this] { sampler.setSample ({}); repaint(); };
            for (auto* b : { &loadBtn, &showBtn, &clearBtn }) { addAndMakeVisible (*b); sampleCtl.push_back (b); }
            combo (declickBox, *sampler.dmode, "Anti-clic", sampleCtl);
            declickBox.setTooltip (u ("Anti-clic : fondus très courts au début / à la fin. « Sans débord » : rejouer la note coupe la précédente."));
            knob (startK, *sampler.start, u ("DÉBUT"), u ("START OFFSET"), sampleCtl, false, true);
            knob (lsK, *sampler.lstart, u ("BOUCLE DÉBUT"), "START", sampleCtl, false, true);
            knob (leK, *sampler.lend, "BOUCLE FIN", "END", sampleCtl, false, true);
            startK.setTooltip (u ("Où la lecture commence (aussi : clic dans la forme d'onde)"));
            lsK.setTooltip (u ("Début de la boucle (marqueur « BOUCLE » dans la forme d'onde)"));
            leK.setTooltip (u ("Fin de la boucle (marqueur « FIN » dans la forme d'onde)"));
            toggle (loopT, *sampler.loop, u ("Utiliser les points de boucle"), sampleCtl);
            toggle (pingT, *sampler.ping, u ("Boucle aller-retour"), sampleCtl);
            knob (tuneK, *sampler.tune, "STRETCH PITCH", "PITCH", sampleCtl, true);
            knob (mulK, *sampler.mul, "MUL", "MUL", sampleCtl);
            knob (timeK, *sampler.time, "TIME", "TIME", sampleCtl);
            tuneK.textFromValueFunction = [] (double v) { if (std::abs (v) < 0.005) v = 0.0; return (v > 0.0 ? "+" : "") + juce::String (v, 2) + " st"; };
            mulK.textFromValueFunction = [] (double v) { return "x" + juce::String (v, 2); };
            timeK.textFromValueFunction = [] (double v) { return v <= 0.0 ? juce::String ("off") : juce::String (v, 2) + " temps"; };
            for (auto* k : { &tuneK, &mulK, &timeK }) k->updateText();
            combo (modeBox, *sampler.smode, "Mode", sampleCtl);
            toggle (dcT, *sampler.dc, "Retirer le DC", sampleCtl);
            toggle (normT, *sampler.norm, "Normaliser", sampleCtl);
            toggle (revT, *sampler.rev, "Inverser", sampleCtl);
            toggle (polT, *sampler.pol, "Inverser la phase", sampleCtl);
            toggle (fadeT, *sampler.fadeSt, u ("Fondu stéréo"), sampleCtl);
            toggle (swapT, *sampler.swap, u ("Échanger G / D"), sampleCtl);
            knob (sstartK, *sampler.sstart, "SMP START", "SMP START", sampleCtl, false, true);
            knob (slenK, *sampler.slen, "LENGTH", "LENGTH", sampleCtl, false, true);
            knob (finK, *sampler.fin, "IN", "IN", sampleCtl, false, true);
            knob (foutK, *sampler.fout, "OUT", "OUT", sampleCtl, false, true);
            knob (xfadeK, *sampler.xfade, "CROSSFADE", "CROSSFADE", sampleCtl, false, true);
            knob (trimK, *sampler.trim, "TRIM", "TRIM", sampleCtl, false, true);
            addAndMakeVisible (wave);
            sampleCtl.push_back (&wave);

            //== INSTRUMENT ==
            for (int t = 0; t < numTargets; ++t)
            {
                auto& b = targetBtns[(size_t) t];
                b.setButtonText (u (targetNames[t]));
                b.setName (u (targetNames[t]));
                b.setClickingTogglesState (true);
                b.setRadioGroupId (78);
                b.onClick = [this, t] { setTarget (t); };
                addAndMakeVisible (b);
                instCtl.push_back (&b);
            }
            envOn.setButtonText ("Enveloppe");
            envTempo.setButtonText ("Au tempo");
            envTempo.setTooltip (u ("Les temps suivent le tempo (réglés pour 120 BPM)"));
            lfoTempo.setButtonText ("Tempo");
            lfoTempo.setTooltip (u ("SPEED en divisions du tempo (8 mesures … 1/32)"));
            lfoGlobal.setButtonText ("Global");
            lfoGlobal.setTooltip (u ("Un seul LFO pour toutes les notes (sinon il repart à chaque note)"));
            for (auto* b : { &envOn, &envTempo, &lfoTempo, &lfoGlobal }) { addAndMakeVisible (*b); instCtl.push_back (b); }
            for (auto* k : { &eDel, &eAtk, &eHold, &eDec, &eSus, &eRel, &eAmt, &tA, &tD, &tR, &lDel, &lAtk, &lAmt, &lSpd })
            {
                k->setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
                k->setTextBoxStyle (juce::Slider::TextBoxBelow, true, 64, 13);
                addAndMakeVisible (*k);
                instCtl.push_back (k);
            }
            for (auto* k : { &tA, &tD, &tR }) k->setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
            const std::pair<juce::Slider*, const char*> names[] = { { &eDel, "DELAY" }, { &eAtk, "ATT" }, { &eHold, "HOLD" }, { &eDec, "DEC" }, { &eSus, "SUS" },
                                                                    { &eRel, "REL" }, { &eAmt, "AMT" }, { &tA, "TENSION ATT" }, { &tD, "TENSION DEC" },
                                                                    { &tR, "TENSION REL" }, { &lDel, "LFO DELAY" }, { &lAtk, "LFO ATT" }, { &lAmt, "LFO AMT" }, { &lSpd, "SPEED" } };
            for (auto& [k, n] : names) k->setName (n);
            for (auto& [k, n] : names) labels[k] = juce::String (n).replace ("LFO ", "").replace ("TENSION ", "");
            for (auto* k : { &tA, &tD, &tR }) labels[k] = "TENSION";
            for (int i = 0; i < 3; ++i)
            {
                const char* sn[] = { "Sinus", "Triangle", u8"Carré" };
                shapeBtns[(size_t) i] = std::make_unique<IconButton> (juce::String::fromUTF8 (sn[i]), ico::shape (i));
                auto& b = *shapeBtns[(size_t) i];
                b.setTooltip ("Forme du LFO : " + juce::String::fromUTF8 (sn[i]));
                b.onClick = [this, i] { setParam (*sampler.tp[(size_t) target].lshape, (float) i); syncTargetButtons(); };
                addAndMakeVisible (b);
                instCtl.push_back (&b);
            }
            addAndMakeVisible (envGraph);
            addAndMakeVisible (lfoGraph);
            instCtl.push_back (&envGraph);
            instCtl.push_back (&lfoGraph);
            knob (modXK, *sampler.cut, "MOD X", "MOD X", instCtl);
            knob (modYK, *sampler.res, "MOD Y", "MOD Y", instCtl, false, true);
            modXK.textFromValueFunction = [] (double v) { return v < 1000.0 ? juce::String (juce::roundToInt (v)) + " Hz" : juce::String (v / 1000.0, 1) + " kHz"; };
            modXK.updateText();
            modXK.setTooltip (u ("MOD X : coupure du filtre (les enveloppes / LFO « Mod X » la font bouger)"));
            modYK.setTooltip (u ("MOD Y : résonance du filtre (enveloppes / LFO « Mod Y »)"));
            combo (filterBox, *sampler.fmode, "Filtre", instCtl);
            resetBtn.setButtonText ("Reset");
            resetBtn.setTooltip (u ("Note de base : Do5"));
            resetBtn.onClick = [this] { setParam (*sampler.root, 60.0f); keys.showNote (60); repaint(); };
            addAndMakeVisible (resetBtn);
            instCtl.push_back (&resetBtn);
            toggle (mainT, *sampler.mainPitch, "Pitch du channel", instCtl);
            mainT.setTooltip (u ("Le potard PITCH de l'en-tête (et la piste « Pitch » du piano roll) change la hauteur"));
            toggle (addKeyT, *sampler.addKey, u ("Ajouter à la note"), instCtl);
            addKeyT.setTooltip (u ("Le PITCH du channel s'ajoute à la note jouée (demi-tons entiers, fixé au début de la note) au lieu de glisser en continu"));
            fineS.setSliderStyle (juce::Slider::LinearHorizontal);
            fineS.setTextBoxStyle (juce::Slider::TextBoxRight, true, 64, 18);
            fineS.setName ("Accord fin");
            atts.push_back (std::make_shared<juce::SliderParameterAttachment> (*sampler.fine, fineS));
            fineS.textFromValueFunction = [] (double v) { const int c = juce::roundToInt (v); return (c > 0 ? "+" : "") + juce::String (c) + " ct"; };
            fineS.updateText();
            fineS.setTooltip (u ("Accord fin, en cents (double-clic : 0)"));
            addAndMakeVisible (fineS);
            instCtl.push_back (&fineS);
            keys.onChange = [this] { repaint(); };
            addAndMakeVisible (keys);
            instCtl.push_back (&keys);

            //== DIVERS ==
            polyS.setName ("Polyphonie");
            polyS.setSliderStyle (juce::Slider::IncDecButtons);
            polyS.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 70, 26);
            atts.push_back (std::make_shared<juce::SliderParameterAttachment> (*sampler.poly, polyS));
            addAndMakeVisible (polyS);
            miscCtl.push_back (&polyS);
            toggle (oneT, *sampler.oneShot, u ("One-shot : joue tout le sample, même sur une note courte"), miscCtl);
            knob (gainK, *sampler.gain, "GAIN", "GAIN", miscCtl, true);
            gainK.textFromValueFunction = [] (double v) { return juce::String (v, 1) + " dB"; };
            gainK.updateText();
            knob (velK, *sampler.velVol, u ("VÉLOCITÉ"), u ("VÉLOCITÉ → VOL"), miscCtl, false, true);

            setTarget (tVol);
            setTab (0);
            setSize (720, 690);
            syncHeader();
            startTimerHz (25);
        }
        ~SamplerView() override { setLookAndFeel (nullptr); }

        //== tests ====
        int getTab() const override { return tab; }
        int getTarget() const override { return target; }
        void setTab (int t) override
        {
            tab = juce::jlimit (0, 2, t);
            for (int i = 0; i < 3; ++i) tabs[(size_t) i]->setToggleState (i == tab, juce::dontSendNotification);
            for (auto* c : sampleCtl) c->setVisible (tab == 0);
            for (auto* c : instCtl) c->setVisible (tab == 1);
            for (auto* c : miscCtl) c->setVisible (tab == 2);
            if (tab == 1) syncTargetButtons();
            resized();
            repaint();
        }
        void setTarget (int t) override
        {
            target = juce::jlimit (0, numTargets - 1, t);
            for (int i = 0; i < numTargets; ++i) targetBtns[(size_t) i].setToggleState (i == target, juce::dontSendNotification);
            auto& p = sampler.tp[(size_t) target];
            targetAtts.clear();
            auto bindTime = [this] (juce::Slider& k, juce::AudioParameterFloat* prm)
            {
                targetAtts.push_back (std::make_shared<juce::SliderParameterAttachment> (*prm, k));
                k.textFromValueFunction = [this] (double v)
                {
                    if (sampler.tp[(size_t) target].tempo->get()) return juce::String (v / 500.0, 2) + " t";   // en temps (à 120 BPM, 500 ms = 1 temps)
                    return fmtMs (v);
                };
                k.updateText();
            };
            auto bindPlain = [this] (juce::Slider& k, juce::RangedAudioParameter* prm, std::function<juce::String (double)> txt)
            {
                targetAtts.push_back (std::make_shared<juce::SliderParameterAttachment> (*prm, k));
                if (txt) k.textFromValueFunction = std::move (txt);
                k.updateText();
            };
            auto pct = [] (double v) { return juce::String (juce::roundToInt (v * 100.0)) + " %"; };
            bindTime (eDel, p.del);
            bindTime (eAtk, p.atk);
            bindTime (eHold, p.hold);
            bindTime (eDec, p.dec);
            bindPlain (eSus, p.sus, pct);
            bindTime (eRel, p.rel);
            if (p.amt != nullptr) bindPlain (eAmt, p.amt, pct);
            for (auto* k : { &eAmt }) k->getProperties().set ("bipolar", true);
            for (auto* k : { &tA, &tD, &tR, &lAmt }) k->getProperties().set ("bipolar", true);
            bindPlain (tA, p.ta, pct);
            bindPlain (tD, p.td, pct);
            bindPlain (tR, p.tr, pct);
            bindPlain (lDel, p.ldel, [] (double v) { return fmtMs (v); });
            bindPlain (lAtk, p.latk, [] (double v) { return fmtMs (v); });
            bindPlain (lAmt, p.lamt, pct);
            bindPlain (lSpd, p.lspd, [this] (double v)
            {
                auto& q = sampler.tp[(size_t) target];
                if (q.ltempo->get())
                    return juce::String (lfoBeatNames[juce::jlimit (0, numLfoBeats - 1, juce::roundToInt (q.lspd->convertTo0to1 ((float) v) * (numLfoBeats - 1)))]);
                return juce::String (v, v < 1.0 ? 2 : 1) + " Hz";
            });
            targetAtts.push_back (std::make_shared<juce::ButtonParameterAttachment> (*p.on, envOn));
            targetAtts.push_back (std::make_shared<juce::ButtonParameterAttachment> (*p.tempo, envTempo));
            targetAtts.push_back (std::make_shared<juce::ButtonParameterAttachment> (*p.ltempo, lfoTempo));
            targetAtts.push_back (std::make_shared<juce::ButtonParameterAttachment> (*p.lglob, lfoGlobal));
            envOn.onStateChange = [this] { envGraph.repaint(); };
            lfoTempo.onClick = [this] { lSpd.updateText(); lfoGraph.repaint(); };
            envTempo.onClick = [this] { for (auto* k : { &eDel, &eAtk, &eHold, &eDec, &eRel }) k->updateText(); };
            eAmt.setVisible (tab == 1 && p.amt != nullptr);
            envGraph.target = target;
            lfoGraph.target = target;
            const char* amtTips[] = { u8"AMT : jusqu'où le pan part (+ droite, − gauche)", "", u8"AMT : de combien la coupure monte (+) ou descend (−)",
                                      u8"AMT : de combien la résonance monte (+) ou descend (−)", u8"AMT : 100 % = une octave" };
            eAmt.setTooltip (juce::String::fromUTF8 (amtTips[target]));
            lAmt.setTooltip (target == tVol ? u ("AMT : profondeur du trémolo") : target == tPitch ? u ("AMT : 100 % = une octave (vibrato)") : u ("AMT : profondeur"));
            syncTargetButtons();
            resized();
            repaint();
        }

        void paint (juce::Graphics& g) override
        {
            using namespace theme;
            g.fillAll (bg);
            auto head = juce::Rectangle<int> (0, 0, getWidth(), headH);
            g.setGradientFill (juce::ColourGradient::vertical (panel2, 0.0f, moduleCol.darker (0.3f), (float) headH));
            g.fillRect (head);
            g.setColour (line);
            g.drawHorizontalLine (headH - 1, 0.0f, (float) getWidth());
            g.setFont (caps (10.5f));
            g.setColour (dim);
            for (auto* k : { &panK, &volK, &pitchK })
                g.drawText (k->getName(), k->getBounds().translated (0, k->getHeight() - 1).withHeight (12), juce::Justification::centred);
            if (tab == 0) paintSampleTab (g);
            if (tab == 1) paintInstrumentTab (g);
            if (tab == 2) paintMiscTab (g);
        }

        void resized() override
        {
            auto h = juce::Rectangle<int> (0, 0, getWidth(), headH);
            for (auto& t : tabs) t->setBounds (h.removeFromLeft (64));
            h.reduce (10, 6);
            trackLcd.setBounds (h.removeFromRight (62));
            h.removeFromRight (14);
            rangeLcd.setBounds (h.removeFromRight (50).withTrimmedTop (2));
            h.removeFromRight (2);
            for (auto* k : { &pitchK, &volK, &panK }) { k->setBounds (h.removeFromRight (44).withTrimmedBottom (12)); h.removeFromRight (4); }
            h.removeFromRight (4);
            onBtn.setBounds (h.removeFromRight (34));
            body = getLocalBounds().withTrimmedTop (headH + 8).reduced (10, 0).withTrimmedBottom (10);
            if (tab == 0) layoutSample();
            if (tab == 1) layoutInstrument();
            if (tab == 2) layoutMisc();
        }

        bool isInterestedInFileDrag (const juce::StringArray& f) override { return f.size() == 1 && SampleStore::isAudioFile (juce::File (f[0])); }
        void filesDropped (const juce::StringArray& f, int, int) override { use (juce::File (f[0])); }

        WaveView& waveView() { return wave; }
        EnvGraph& envView()  { return envGraph; }
        KeyView& keyView()   { return keys; }

    private:
        static constexpr int headH = 64;

        //== Construction des contrôles ==
        void knob (juce::Slider& k, juce::RangedAudioParameter& p, const juce::String& name, const juce::String& label, std::vector<juce::Component*>& group,
                   bool bipolar = false, bool percent = false)
        {
            k.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            k.setTextBoxStyle (juce::Slider::TextBoxBelow, true, 70, 13);
            k.setName (name);
            if (bipolar) k.getProperties().set ("bipolar", true);
            atts.push_back (std::make_shared<juce::SliderParameterAttachment> (p, k));
            if (percent) k.textFromValueFunction = [] (double v) { return juce::String (juce::roundToInt (v * 100.0)) + " %"; };
            k.updateText();
            addAndMakeVisible (k);
            group.push_back (&k);
            labels[&k] = label;
        }
        void toggle (juce::ToggleButton& t, juce::AudioParameterBool& p, const juce::String& label, std::vector<juce::Component*>& group)
        {
            t.setButtonText (label);
            atts.push_back (std::make_shared<juce::ButtonParameterAttachment> (p, t));
            addAndMakeVisible (t);
            group.push_back (&t);
        }
        void combo (juce::ComboBox& c, juce::AudioParameterChoice& p, const juce::String& name, std::vector<juce::Component*>& group)
        {
            c.setName (name);
            c.addItemList (p.choices, 1);
            atts.push_back (std::make_shared<juce::ComboBoxParameterAttachment> (p, c));
            addAndMakeVisible (c);
            group.push_back (&c);
        }

        //== Mise en page ==
        static void row (std::initializer_list<juce::Component*> cs, juce::Rectangle<int> r, int w, int gap = 2)
        {
            for (auto* c : cs) { c->setBounds (r.removeFromLeft (w)); r.removeFromLeft (gap); }
        }
        void layoutSample()
        {
            auto r = body;
            auto top = r.removeFromTop (312);
            auto left = top.removeFromLeft (top.getWidth() / 2 - 4);
            top.removeFromLeft (8);
            auto right = top;
            fileBox = left.removeFromTop (54);
            {
                auto f = fileBox.reduced (8).withTrimmedLeft (44);
                clearBtn.setBounds (f.removeFromRight (34));
                f.removeFromRight (3);
                showBtn.setBounds (f.removeFromRight (34));
                f.removeFromRight (3);
                loadBtn.setBounds (f.removeFromRight (34));
                fileName = f.withTrimmedRight (6);
            }
            left.removeFromTop (8);
            contentBox = left.removeFromTop (72);
            declickBox.setBounds (contentBox.reduced (10).withTrimmedTop (24).withTrimmedLeft (78).withHeight (26));
            left.removeFromTop (8);
            playBox = left;
            {
                auto p = playBox.reduced (8).withTrimmedTop (34);
                auto knobsR = p.removeFromLeft (190);
                startK.setBounds (knobsR.removeFromLeft (62).withHeight (78));
                knobsR.removeFromLeft (10);
                row ({ &lsK, &leK }, knobsR.withHeight (78), 56, 4);
                p.removeFromLeft (4);
                loopT.setBounds (p.removeFromTop (44).withTrimmedTop (8));
                pingT.setBounds (p.removeFromTop (34));
            }
            stretchBox = right.removeFromTop (118);
            {
                auto s = stretchBox.reduced (8).withTrimmedTop (34);
                auto kn = s.removeFromLeft (180);
                row ({ &tuneK, &mulK, &timeK }, kn.withHeight (70), 58);
                s.removeFromLeft (6);
                modeBox.setBounds (s.withTrimmedTop (24).withHeight (26));
            }
            right.removeFromTop (8);
            fxBox = right;
            {
                auto f = fxBox.reduced (8).withTrimmedTop (22);
                auto toggles = f.removeFromTop (72);
                auto c1 = toggles.removeFromLeft (toggles.getWidth() / 2), c2 = toggles;
                for (auto* t : { &dcT, &normT, &revT }) t->setBounds (c1.removeFromTop (24));
                for (auto* t : { &polT, &fadeT, &swapT }) t->setBounds (c2.removeFromTop (24));
                f.removeFromTop (14);
                row ({ &sstartK, &slenK, &finK, &foutK, &xfadeK, &trimK }, f.withHeight (64), (f.getWidth() - 10) / 6, 2);
            }
            r.removeFromTop (8);
            wave.setBounds (r);
        }
        void layoutInstrument()
        {
            auto r = body;
            auto tr = r.removeFromTop (26);
            for (auto& b : targetBtns) { b.setBounds (tr.removeFromLeft (96)); tr.removeFromLeft (3); }
            r.removeFromTop (8);
            auto mid = r.removeFromTop (300);
            envBox = mid.removeFromLeft (382);
            mid.removeFromLeft (6);
            filtBox = mid.removeFromRight (128);
            mid.removeFromRight (6);
            lfoBox = mid;
            {
                auto e = envBox.reduced (8);
                auto head = e.removeFromTop (24);
                envOn.setBounds (head.removeFromLeft (130));
                envTempo.setBounds (head.removeFromRight (100));
                e.removeFromTop (4);
                envGraph.setBounds (e.removeFromTop (124));
                e.removeFromTop (16);
                auto kr = e.removeFromTop (64);
                const bool amt = sampler.tp[(size_t) target].amt != nullptr;
                const int n = amt ? 7 : 6, w = kr.getWidth() / n;
                row ({ &eDel, &eAtk, &eHold, &eDec, &eSus, &eRel }, kr, w - 2);
                eAmt.setBounds (kr.withTrimmedLeft (6 * w).withWidth (w - 2));
                e.removeFromTop (4);
                auto tens = e.removeFromTop (40);
                // tensions sous ATT, DEC, REL
                tA.setBounds (juce::Rectangle<int> (36, 36).withCentre ({ eAtk.getBounds().getCentreX(), tens.getCentreY() + 4 }));
                tD.setBounds (juce::Rectangle<int> (36, 36).withCentre ({ eDec.getBounds().getCentreX(), tens.getCentreY() + 4 }));
                tR.setBounds (juce::Rectangle<int> (36, 36).withCentre ({ eRel.getBounds().getCentreX(), tens.getCentreY() + 4 }));
            }
            {
                auto l = lfoBox.reduced (8);
                auto head = l.removeFromTop (24);
                for (auto& b : shapeBtns) { b->setBounds (head.removeFromLeft (34).reduced (1)); head.removeFromLeft (2); }
                l.removeFromTop (4);
                lfoGraph.setBounds (l.removeFromTop (90));
                l.removeFromTop (16);
                auto kr = l.removeFromTop (64);
                row ({ &lDel, &lAtk, &lAmt, &lSpd }, kr, kr.getWidth() / 4 - 1, 1);
                l.removeFromTop (8);
                auto tg = l.removeFromTop (26);
                lfoTempo.setBounds (tg.removeFromLeft (tg.getWidth() / 2));
                lfoGlobal.setBounds (tg);
            }
            {
                auto f = filtBox.reduced (8).withTrimmedTop (22);
                modXK.setBounds (f.removeFromTop (96).reduced (6, 0));
                f.removeFromTop (16);
                modYK.setBounds (f.removeFromTop (96).reduced (6, 0));
                f.removeFromTop (8);
                filterBox.setBounds (f.removeFromTop (26));
            }
            r.removeFromTop (8);
            rootBox = r;
            {
                auto k = rootBox.reduced (8).withTrimmedTop (24);
                auto line1 = k.removeFromTop (28);
                resetBtn.setBounds (line1.removeFromLeft (64));
                line1.removeFromLeft (10);
                mainT.setBounds (line1.removeFromLeft (150));
                addKeyT.setBounds (line1.removeFromLeft (160));
                line1.removeFromLeft (8);
                fineLabel = line1.removeFromLeft (70);
                fineS.setBounds (line1);
                k.removeFromTop (6);
                keys.setBounds (k);
            }
        }
        void layoutMisc()
        {
            auto r = body.reduced (8).withTrimmedTop (26);
            miscLabels = r;
            auto a = r.removeFromTop (30);
            polyS.setBounds (a.withTrimmedLeft (190).withWidth (150));
            r.removeFromTop (10);
            oneT.setBounds (r.removeFromTop (28));
            r.removeFromTop (34);
            auto kr = r.removeFromTop (80);
            gainK.setBounds (kr.removeFromLeft (90));
            kr.removeFromLeft (20);
            velK.setBounds (kr.removeFromLeft (110));
        }

        //== Dessin ==
        void box (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& title) const
        {
            using namespace theme;
            g.setColour (moduleCol);
            g.fillRect (r);
            g.setColour (lineSoft);
            g.drawRect (r, 1);
            if (title.isEmpty()) return;
            // titre dans un onglet en biais, comme FL
            g.setFont (caps (12.0f));
            const float tw = (float) juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), title) + 20.0f;
            juce::Path tab;
            const float x = (float) r.getX(), y = (float) r.getY();
            tab.startNewSubPath (x, y);
            tab.lineTo (x + tw + 10.0f, y);
            tab.lineTo (x + tw, y + 20.0f);
            tab.lineTo (x, y + 20.0f);
            tab.closeSubPath();
            g.setColour (panel2.brighter (0.08f));
            g.fillPath (tab);
            g.setColour (lineSoft);
            g.strokePath (tab, juce::PathStrokeType (1.0f));
            g.setColour (text);
            g.drawText (title, juce::Rectangle<float> (x + 8.0f, y, tw, 20.0f), juce::Justification::centredLeft);
        }
        void knobLabels (juce::Graphics& g, std::initializer_list<juce::Slider*> ks, bool below = false) const
        {
            g.setColour (theme::dim);
            g.setFont (theme::caps (10.5f));
            for (auto* k : ks)
                if (auto it = labels.find (k); it != labels.end() && k->isVisible())
                    g.drawText (it->second, k->getBounds().withHeight (12).translated (0, below ? k->getHeight() : -13).expanded (8, 0), juce::Justification::centred);
        }
        void paintSampleTab (juce::Graphics& g)
        {
            using namespace theme;
            box (g, fileBox, {});
            g.setColour (text);
            g.setFont (caps (13.0f));
            g.drawText ("Fichier", fileBox.withTrimmedLeft (10).withWidth (60), juce::Justification::centredLeft);
            g.setColour (recessCol);
            g.fillRect (fileName);
            g.setColour (faint);
            g.drawRect (fileName, 1);
            const auto id = sampler.getSampleId();
            auto src = sampler.sourceSample();
            g.setColour (id.isEmpty() ? dim : text);
            g.setFont (font (13.0f));
            g.drawFittedText (id.isEmpty() ? u ("(aucun sample : glisse un fichier ici)")
                                           : src != nullptr ? src->name : u ("sample en route depuis la room…"),
                              fileName.reduced (8, 0), juce::Justification::centredLeft, 1, 0.8f);
            box (g, contentBox, "Contenu");
            g.setColour (dim);
            g.setFont (font (12.0f));
            g.drawText ("Anti-clic", declickBox.getBounds().withX (contentBox.getX() + 10).withWidth (74), juce::Justification::centredLeft);
            box (g, playBox, "Lecture");
            {
                // petite flèche de boucle entre START et END
                g.setColour (dim);
                const auto c = juce::Point<float> ((float) (lsK.getRight() + leK.getX()) * 0.5f, (float) lsK.getY() - 7.0f);
                juce::Path a;
                a.addCentredArc (c.x, c.y, 5.0f, 5.0f, 0.0f, 0.6f, 5.6f, true);
                g.strokePath (a, juce::PathStrokeType (1.3f));
            }
            box (g, stretchBox, "Time stretching");
            g.setColour (dim);
            g.setFont (font (12.0f));
            g.drawText ("Mode", modeBox.getBounds().translated (0, -18).withHeight (16), juce::Justification::centredLeft);
            box (g, fxBox, u ("Effets calculés"));
            knobLabels (g, { &startK, &lsK, &leK, &tuneK, &mulK, &timeK }, false);
            knobLabels (g, { &sstartK, &slenK, &finK, &foutK, &xfadeK, &trimK }, false);
        }
        void paintInstrumentTab (juce::Graphics& g)
        {
            using namespace theme;
            box (g, envBox, {});
            box (g, lfoBox, {});
            box (g, filtBox, "Filtre");
            g.setColour (dim);
            g.setFont (caps (11.0f));
            g.drawText ("LFO", lfoBox.reduced (8).withHeight (24).withTrimmedLeft (110), juce::Justification::centredLeft);
            knobLabels (g, { &eDel, &eAtk, &eHold, &eDec, &eSus, &eRel, &eAmt, &lDel, &lAtk, &lAmt, &lSpd, &modXK, &modYK });
            knobLabels (g, { &tA, &tD, &tR }, true);
            box (g, rootBox, u ("Note de base : ") + noteName (sampler.root->get()));
            g.setColour (dim);
            g.setFont (font (12.0f));
            g.drawText ("Accord fin", fineLabel, juce::Justification::centredRight);
        }
        void paintMiscTab (juce::Graphics& g)
        {
            using namespace theme;
            box (g, body, "Divers");
            g.setColour (text);
            g.setFont (font (13.0f));
            g.drawText ("Polyphonie (1 = mono)", polyS.getBounds().withX (miscLabels.getX()).withWidth (185), juce::Justification::centredLeft);
            knobLabels (g, { &gainK, &velK });
        }

        //== Channel (en-tête) ==
        void syncHeader()
        {
            const auto name = sampler.getTrackName();
            auto* t = sampler.session->getTrack (name);
            const bool has = t != nullptr;
            for (auto* c : std::initializer_list<juce::Component*> { &panK, &volK, &pitchK, &onBtn, &trackLcd }) c->setEnabled (has);
            const double r = sampler.prange->get();
            if (std::abs (pitchK.getMaximum() - r) > 1.0e-6) pitchK.setRange (-r, r, 0.01);
            if (! has) return;
            if (! panK.isMouseButtonDown()) panK.setValue (t->chPan, juce::dontSendNotification);
            if (! volK.isMouseButtonDown()) volK.setValue (t->chVol, juce::dontSendNotification);
            if (! pitchK.isMouseButtonDown()) pitchK.setValue (t->chPitch, juce::dontSendNotification);
            onBtn.setToggleState (! sampler.session->isMuted (name), juce::dontSendNotification);
            trackLcd.repaint();
            rangeLcd.repaint();
        }
        void sendChannel()
        {
            auto* t = sampler.session->getTrack (sampler.getTrackName());
            if (t == nullptr) return;
            auto* o = new juce::DynamicObject();
            o->setProperty ("type", "chan_set");
            o->setProperty ("track", t->id);
            o->setProperty ("vol", (float) volK.getValue());
            o->setProperty ("pan", (float) panK.getValue());
            o->setProperty ("pitch", (float) pitchK.getValue());
            sampler.session->submit (juce::var (o));
            sampler.prepareNow();
        }
        void syncTargetButtons()
        {
            const int sh = sampler.tp[(size_t) target].lshape->getIndex();
            for (int i = 0; i < 3; ++i) shapeBtns[(size_t) i]->setToggleState (i == sh, juce::dontSendNotification);
            lfoGraph.repaint();
        }
    public:
        void setInsert (int ins) override
        {
            auto* t = sampler.session->getTrack (sampler.getTrackName());
            if (t == nullptr) return;
            auto* o = new juce::DynamicObject();
            o->setProperty ("type", "chan_set");
            o->setProperty ("track", t->id);
            o->setProperty ("vol", t->chVol);
            o->setProperty ("pan", t->chPan);
            o->setProperty ("pitch", t->chPitch);
            o->setProperty ("ins", ins);
            sampler.session->submit (juce::var (o));
            syncHeader();
        }
    private:
        void insertMenu()
        {
            juce::PopupMenu m;
            auto* tr = sampler.session->getTrack (sampler.getTrackName());
            const int cur = tr != nullptr ? tr->insert : 0;
            for (int i : sampler.session->insertOrder())
                if (auto* in = sampler.session->findInsert (i))
                    m.addItem (1000 + i, i == 0 ? juce::String ("Master") : juce::String (sampler.session->insertNumber (i)) + "  " + in->name, true, i == cur);
            juce::Component::SafePointer<SamplerView> safe (this);
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&trackLcd), [safe] (int r)
            {
                if (safe != nullptr && r >= 1000) safe->setInsert (r - 1000);
            });
        }

        void timerCallback() override
        {
            syncHeader();
            juce::String sig;
            sig << juce::String (sampler.playPosition(), 3) << (sampler.isPreparing() ? "p" : "") << sampler.getSampleId()
                << juce::String ((juce::pointer_sized_int) sampler.ready().get()) << sampler.start->get() << sampler.lstart->get()
                << sampler.lend->get() << (int) sampler.loop->get();
            if (sig != lastSig) { lastSig = sig; wave.repaint(); if (tab == 0) repaint (fileBox); }
            if (tab == 1)
            {
                juce::String s2;
                auto& p = sampler.tp[(size_t) target];
                for (auto* prm : std::initializer_list<juce::RangedAudioParameter*> { p.on, p.del, p.atk, p.hold, p.dec, p.sus, p.rel, p.ta, p.td, p.tr, p.lshape, p.ldel, p.latk, p.lamt, p.lspd, p.ltempo, sampler.root })
                    s2 << prm->getValue() << ",";
                if (s2 != lastSig2)
                {
                    lastSig2 = s2;
                    envGraph.repaint();
                    lfoGraph.repaint();
                    keys.repaint();
                    syncTargetButtons();
                    repaint (rootBox.withHeight (24));
                }
            }
        }

        void choose()
        {
            chooser = std::make_unique<juce::FileChooser> ("Sample", juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                  [this] (const juce::FileChooser& fc) { if (fc.getResult().existsAsFile()) use (fc.getResult()); });
        }
    public:
        void use (const juce::File& f) override
        {
            juce::String err;
            const auto id = sampler.session->getSamples().addFile (f, err);
            if (id.isEmpty()) { juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "localHeart", err); return; }
            sampler.setSample (id);
            wave.setView (0.0, 1.0);
            repaint();
        }
    private:
        Sampler& sampler;
        knobs::Look look;
        std::array<std::unique_ptr<IconButton>, 3> tabs;
        Led onBtn;
        juce::Slider panK, volK, pitchK;
        Lcd rangeLcd, trackLcd;
        int tab = 0, target = tVol;
        IconButton loadBtn, showBtn, clearBtn;
        juce::ComboBox declickBox, modeBox, filterBox;
        juce::Slider startK, lsK, leK, tuneK, mulK, timeK, sstartK, slenK, finK, foutK, xfadeK, trimK;
        juce::ToggleButton loopT, pingT, dcT, normT, revT, polT, fadeT, swapT, oneT, mainT, addKeyT;
        WaveView wave;
        std::array<juce::TextButton, numTargets> targetBtns;
        juce::ToggleButton envOn, envTempo, lfoTempo, lfoGlobal;
        juce::Slider eDel, eAtk, eHold, eDec, eSus, eRel, eAmt, tA, tD, tR, lDel, lAtk, lAmt, lSpd, modXK, modYK, fineS;
        std::array<std::unique_ptr<IconButton>, 3> shapeBtns;
        EnvGraph envGraph;
        LfoGraph lfoGraph;
        juce::TextButton resetBtn;
        KeyView keys;
        juce::Slider gainK, velK, polyS;
        std::vector<juce::Component*> sampleCtl, instCtl, miscCtl;
        std::vector<std::shared_ptr<void>> atts, targetAtts;
        std::map<juce::Slider*, juce::String> labels;
        juce::Rectangle<int> body, fileBox, fileName, contentBox, playBox, stretchBox, fxBox, envBox, lfoBox, filtBox, rootBox, fineLabel, miscLabels;
        std::unique_ptr<juce::FileChooser> chooser;
        juce::String lastSig, lastSig2;
    };

    juce::AudioProcessorEditor* Sampler::createEditor() { return new SamplerView (*this); }
}

} // namespace lh::builtin
