// LH Sampler : joue un sample partagé avec la room. Réglages comme la fenêtre « Channel settings » de FL :
// début de lecture, boucle (aller-retour, fondu enchaîné), anti-clic, PITCH / MUL / TIME (resample, ou étiré en
// gardant la hauteur), effets calculés à l'avance (DC, normaliser, inverser, phase, fondu stéréo, échanger G/D,
// début, longueur, fondus, silence coupé), enveloppe de volume, filtre, polyphonie.
#include "BuiltinBase.h"
#include "Sampler.h"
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
      << "|" << timeFactor << "|" << pitch;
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
    r->loopStart = juce::jlimit (0, juce::jmax (0, N - 2), (int) (p.start * N));
    if (p.loop && p.xfade > 0.0f)
    {
        // Fondu enchaîné de la boucle : la fin se fond dans le début, la boucle repart juste après
        const int ls = r->loopStart, X = juce::jmin ((int) ((N - 1 - ls) * 0.5f * p.xfade), N - 1 - ls - 1);
        if (X > 1)
        {
            for (int ch = 0; ch < 2; ++ch)
            {
                auto* d = o.getWritePointer (ch);
                for (int k = 0; k < X; ++k)
                {
                    const float w = (float) k / (float) X;
                    const int e = N - 1 - X + k;
                    d[e] = d[e] * std::cos (w * juce::MathConstants<float>::halfPi) + d[ls + k] * std::sin (w * juce::MathConstants<float>::halfPi);
                }
            }
            r->loopStart = ls + X;
        }
    }
    return r;
}
} // namespace prep

//==============================================================================
namespace
{
    struct PrepPool { juce::ThreadPool pool { 1 }; };

    class Sampler final : public Base, public SamplerAccess, private juce::Timer
    {
    public:
        explicit Sampler (const Info& i)
            : Base (i, BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true))
        {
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
            declick = addChoice ("declick", "Anti-clic", { "Aucun", "Transitoire", u ("Générique"), "Doux" }, 2);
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
            ftype = addChoice ("ftype", "Filtre", { "Aucun", "Passe-bas", "Passe-bande", "Passe-haut" }, 0);
            cut = addFloat ("cut", "Coupure", logRange (20.0f, 20000.0f), 20000.0f, "Hz");
            res = addFloat ("res", u ("Résonance"), { 0.0f, 1.0f }, 0.0f, "");
            poly = new juce::AudioParameterInt (juce::ParameterID { "poly", 1 }, "Polyphonie", 1, 24, 24);
            addHostedParameter (std::unique_ptr<HostedParameter> (poly));
            velVol = addFloat ("velvol", u ("Vélocité → volume"), { 0.0f, 1.0f }, 1.0f, "");
            // un sample qui arrive (téléchargé ou décodé) : on le prend
            watchToken = session->getSamples().watch ([this] { if (getSampleId().isNotEmpty() && sourceSample() == nullptr) refresh(); });
            startTimerHz (10);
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
        void setTrackName (const juce::String& t) override { const juce::ScopedLock sl (idLock); owner = t; }
        float playPosition() const override               { return lastPos.load(); }

        void prepareToPlay (double sr, int) override { rate = sr; for (auto& v : voices) v.active = false; }
        void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer& midi) override
        {
            b.clear();
            const prep::Ready* s = audioReady.load();
            if (s != lastReady) { for (auto& v : voices) v.active = false; lastReady = s; }
            hostBpm = bpm();
            int at = 0;
            for (const auto m : midi)
            {
                render (b, at, m.samplePosition, s);
                at = m.samplePosition;
                const auto msg = m.getMessage();
                if (msg.isNoteOn())
                    startVoice (msg.getNoteNumber(), msg.getFloatVelocity(), s);
                else if (msg.isNoteOff())
                {
                    if (! oneShot->get() || loop->get())
                        for (auto& v : voices)
                            if (v.active && v.note == msg.getNoteNumber()) v.releasing = true;
                }
                else if (msg.isAllNotesOff() || msg.isAllSoundOff())
                    for (auto& v : voices) v.releasing = true;
            }
            render (b, at, b.getNumSamples(), s);
            float pos = -1.0f;
            if (s != nullptr && s->audio.getNumSamples() > 0)
                for (auto& v : voices) if (v.active) { pos = (float) (v.pos / s->audio.getNumSamples()); break; }
            lastPos = pos;
        }

    private:
        struct Voice
        {
            bool active = false, releasing = false;
            int note = 60, stage = 0, holdLeft = 0, fadeIn = 0, dir = 1;
            juce::uint32 age = 0;
            double pos = 0.0, step = 1.0;
            float vel = 1.0f, env = 0.0f;
            float ic1[2] {}, ic2[2] {};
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

        void timerCallback() override
        {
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
                // Rien à calculer : le sample tel quel (la boucle repart du début de lecture)
                auto r = std::make_shared<prep::Ready>();
                r->rate = src->sampleRate;
                r->name = src->name;
                r->audio.makeCopyOf (src->audio);
                r->loopStart = juce::jlimit (0, juce::jmax (0, r->audio.getNumSamples() - 2), (int) (p.start * r->audio.getNumSamples()));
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

        void startVoice (int note, float vel, const prep::Ready* s)
        {
            if (s == nullptr || s->audio.getNumSamples() < 2) return;
            int count = 0;
            for (auto& x : voices) if (x.active) ++count;
            Voice* v = nullptr;
            if (count >= poly->get())
            {
                // Polyphonie atteinte : on reprend la voix la plus ancienne (mono = coupe la précédente)
                for (auto& x : voices) if (x.active && (v == nullptr || x.age < v->age)) v = &x;
            }
            if (v == nullptr) for (auto& x : voices) if (! x.active) { v = &x; break; }
            if (v == nullptr) v = &voices[0];
            const int N = s->audio.getNumSamples();
            *v = Voice();
            v->active = true;
            v->note = note;
            v->age = ++ageCounter;
            v->pos = juce::jlimit (0.0, (double) (N - 2), (double) start->get() * N);
            double semis = note - root->get();
            if (smode->getIndex() == 0) semis += tune->get();
            v->step = std::pow (2.0, semis / 12.0) * s->rate / rate;
            if (smode->getIndex() == 0)
            {
                v->step /= mul->get();
                if (const float t = time->get(); t > 0.0f)
                {
                    // TIME : la partie jouée dure exactement ce nombre de temps (au tempo de FL / de la room)
                    const double secs = (N - v->pos) / s->rate, want = t * 60.0 / hostBpm.load();
                    v->step = std::pow (2.0, (note - root->get()) / 12.0) * s->rate / rate * secs / juce::jmax (0.001, want);
                }
            }
            v->vel = vel;
            v->fadeIn = declickIn();
        }

        int declickIn() const  { const int m = declick->getIndex(); return (int) (rate * (m == 2 ? 0.001 : m == 3 ? 0.008 : 0.0)); }
        int declickOut() const { const int m = declick->getIndex(); return (int) (rate * (m == 1 ? 0.002 : m == 2 ? 0.004 : m == 3 ? 0.02 : 0.0)); }

        void render (juce::AudioBuffer<float>& b, int from, int to, const prep::Ready* s)
        {
            if (s == nullptr || to <= from) return;
            const int N = s->audio.getNumSamples();
            if (N < 2) return;
            const auto* sl = s->audio.getReadPointer (0);
            const auto* sr = s->audio.getReadPointer (1);
            const float g = dbToGain (gain->get());
            const float up = 1.0f / juce::jmax (1.0f, (float) (rate * atk->get() * 0.001));
            const float down = std::exp (-1.0f / juce::jmax (1.0f, (float) (rate * rel->get() * 0.001)));
            const float decC = std::exp (-1.0f / juce::jmax (1.0f, (float) (rate * dec->get() * 0.001)));
            const int holdN = (int) (rate * hold->get() * 0.001);
            const float susL = sus->get(), vv = velVol->get();
            const bool looping = loop->get(), pp = ping->get();
            const double ls = juce::jlimit (0.0, (double) (N - 2), pp ? (double) start->get() * N : (double) s->loopStart), le = N - 1;
            const int outN = declickOut(), inN = juce::jmax (1, declickIn());
            // Filtre (state variable, par voix)
            const int ft = ftype->getIndex();
            const double fc = juce::jmin ((double) cut->get(), rate * 0.45);
            const float fg = (float) std::tan (juce::MathConstants<double>::pi * fc / rate), fk = 2.0f - 1.96f * res->get();
            const float a1 = 1.0f / (1.0f + fg * (fg + fk)), a2 = fg * a1, a3 = fg * a2;
            auto* L = b.getWritePointer (0);
            auto* R = b.getWritePointer (1);
            for (auto& v : voices)
            {
                if (! v.active) continue;
                for (int i = from; i < to; ++i)
                {
                    // Enveloppe : attaque, maintien, decay vers le sustain, release
                    if (v.releasing) { v.env *= down; if (v.env < 1.0e-4f) { v.active = false; break; } }
                    else if (v.stage == 0) { v.env += up; if (v.env >= 1.0f) { v.env = 1.0f; v.stage = 1; v.holdLeft = holdN; } }
                    else if (v.stage == 1) { if (--v.holdLeft <= 0) v.stage = 2; }
                    else if (v.stage == 2) { v.env = susL + (v.env - susL) * decC; if (std::abs (v.env - susL) < 1.0e-4f) { v.env = susL; v.stage = 3; } }
                    if (v.stage >= 2 && v.env < 1.0e-4f && susL < 1.0e-4f) { v.active = false; break; }

                    const int i0 = juce::jlimit (0, N - 2, (int) v.pos);
                    const float f = (float) (v.pos - i0);
                    float x0 = sl[i0] + f * (sl[i0 + 1] - sl[i0]);
                    float x1 = sr[i0] + f * (sr[i0 + 1] - sr[i0]);
                    float dg = 1.0f;
                    if (v.fadeIn > 0) { dg = 1.0f - (float) v.fadeIn / (float) inN; --v.fadeIn; }
                    if (! looping && outN > 0)
                        if (const double left = (le - v.pos) / v.step; left < outN) dg *= (float) juce::jmax (0.0, left / outN);
                    if (ft > 0)
                    {
                        float* xs[2] = { &x0, &x1 };
                        for (int c = 0; c < 2; ++c)
                        {
                            const float x = *xs[c], v3 = x - v.ic2[c], v1 = a1 * v.ic1[c] + a2 * v3, v2 = v.ic2[c] + a2 * v.ic1[c] + a3 * v3;
                            v.ic1[c] = 2.0f * v1 - v.ic1[c];
                            v.ic2[c] = 2.0f * v2 - v.ic2[c];
                            *xs[c] = ft == 1 ? v2 : ft == 2 ? v1 : x - fk * v1 - v2;
                        }
                    }
                    const float a = g * ((1.0f - vv) + vv * v.vel) * v.env * dg;
                    L[i] += a * x0;
                    R[i] += a * x1;

                    v.pos += v.step * v.dir;
                    if (looping)
                    {
                        if (v.dir > 0 && v.pos >= le) { if (pp) { v.pos = le - (v.pos - le); v.dir = -1; } else v.pos = ls + (v.pos - le); }
                        else if (v.dir < 0 && v.pos <= ls) { v.pos = ls + (ls - v.pos); v.dir = 1; }
                    }
                    else if (v.pos >= le) { v.active = false; break; }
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
            {
                const juce::ScopedLock sl (idLock);
                sampleId = SampleStore::validId (x.getStringAttribute ("sample"));
            }
            refresh();
        }

    public:
        juce::SharedResourcePointer<Session> session;
        juce::AudioParameterInt *root, *poly;
        juce::AudioParameterFloat *gain, *atk, *rel, *tune, *start, *mul, *time, *sstart, *slen, *fin, *fout, *xfade, *trim, *hold, *dec, *sus, *cut, *res, *velVol;
        juce::AudioParameterBool *oneShot, *loop, *ping, *dc, *norm, *rev, *pol, *fadeSt, *swap;
        juce::AudioParameterChoice *declick, *smode, *ftype;

    private:
        mutable juce::CriticalSection idLock;
        juce::String sampleId, owner;
        std::shared_ptr<const Sample> source;
        std::shared_ptr<const prep::Ready> current;
        std::vector<std::shared_ptr<const prep::Ready>> keep;
        std::atomic<const prep::Ready*> audioReady { nullptr };
        const prep::Ready* lastReady = nullptr;
        std::array<Voice, 24> voices;
        juce::uint32 ageCounter = 0;
        double rate = 48000.0;
        std::atomic<double> hostBpm { 120.0 };
        std::atomic<float> lastPos { -1.0f };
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
// Fenêtre du sampler : comme les réglages d'un channel dans FL
namespace
{
    juce::String noteName (int n) { return juce::MidiMessage::getMidiNoteName (n, true, true, 4); }

    class SamplerView final : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget, public SamplerViewAccess, private juce::Timer
    {
    public:
        explicit SamplerView (Sampler& s) : AudioProcessorEditor (s), sampler (s)
        {
            setLookAndFeel (&look);
            // En-tête : le channel (partagé : volume, pan, pitch, insert du mixer, allumé)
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
            pitchK.setRange (-24.0, 24.0, 1.0);
            pitchK.getProperties().set ("bipolar", true);
            pitchK.setDoubleClickReturnValue (true, 0.0);
            pitchK.setTextValueSuffix (" st");
            panK.setTooltip ("Pan du channel");
            volK.setTooltip ("Volume du channel");
            pitchK.setTooltip (u ("Pitch du channel (demi-tons)"));
            for (auto* k : { &panK, &volK, &pitchK }) k->onValueChange = [this] { sendChannel(); };
            panK.setName ("PAN");
            volK.setName ("VOL");
            pitchK.setName ("PITCH");
            onBtn.setName ("ON");
            trackBtn.setName ("TRACK");
            declickBox.setName ("Anti-clic");
            modeBox.setName ("Mode");
            filterBox.setName ("Filtre");
            rootS.setName ("Note de base");
            polyS.setName ("Polyphonie");
            onBtn.setClickingTogglesState (true);
            onBtn.setTooltip (u ("Channel allumé / coupé"));
            onBtn.onClick = [this] { sampler.session->setMuted (sampler.getTrackName(), ! onBtn.getToggleState()); };
            addAndMakeVisible (onBtn);
            trackBtn.setTooltip (u ("Insert du mixer qui reçoit ce channel"));
            trackBtn.onClick = [this] { insertMenu(); };
            addAndMakeVisible (trackBtn);

            // Onglets
            const char* tabNames[] = { "SAMPLE", "ENVELOPPE", "DIVERS" };
            for (int i = 0; i < 3; ++i)
            {
                auto& t = tabs[(size_t) i];
                t.setButtonText (u (tabNames[i]));
                t.setClickingTogglesState (true);
                t.setRadioGroupId (77);
                t.onClick = [this, i] { setTab (i); };
                addAndMakeVisible (t);
            }

            // SAMPLE
            loadBtn.setButtonText (u ("Charger…"));
            loadBtn.onClick = [this] { choose(); };
            showBtn.setButtonText ("Montrer le fichier");
            showBtn.onClick = [this]
            {
                const auto id = sampler.getSampleId();
                if (id.isNotEmpty()) sampler.session->getSamples().fileFor (id).revealToUser();
            };
            clearBtn.setButtonText ("Enlever");
            clearBtn.onClick = [this] { sampler.setSample ({}); repaint(); };
            sampleCtl = { &loadBtn, &showBtn, &clearBtn };
            combo (declickBox, *sampler.declick, sampleCtl);
            knob (startK, *sampler.start, u ("DÉBUT"), sampleCtl, false, true);
            toggle (loopT, *sampler.loop, "Boucle", sampleCtl);
            toggle (pingT, *sampler.ping, "Aller-retour", sampleCtl);
            knob (tuneK, *sampler.tune, "PITCH", sampleCtl, true);
            knob (mulK, *sampler.mul, "MUL", sampleCtl);
            knob (timeK, *sampler.time, "TIME", sampleCtl);
            tuneK.setName ("STRETCH PITCH");          // « PITCH » du time stretching (l'autre est celui du channel)
            tuneK.textFromValueFunction = [] (double v) { if (std::abs (v) < 0.005) v = 0.0; return (v > 0.0 ? "+" : "") + juce::String (v, 2) + " st"; };
            mulK.textFromValueFunction = [] (double v) { return "x" + juce::String (v, 2); };
            timeK.textFromValueFunction = [] (double v) { return v <= 0.0 ? juce::String ("off") : juce::String (v, 2) + " temps"; };
            for (auto* k : { &tuneK, &mulK, &timeK }) k->updateText();
            combo (modeBox, *sampler.smode, sampleCtl);
            toggle (dcT, *sampler.dc, "Retirer le DC", sampleCtl);
            toggle (normT, *sampler.norm, "Normaliser", sampleCtl);
            toggle (revT, *sampler.rev, "Inverser", sampleCtl);
            toggle (polT, *sampler.pol, "Inverser la phase", sampleCtl);
            toggle (fadeT, *sampler.fadeSt, u ("Fondu stéréo"), sampleCtl);
            toggle (swapT, *sampler.swap, u ("Échanger G / D"), sampleCtl);
            knob (sstartK, *sampler.sstart, "SMP START", sampleCtl, false, true);
            knob (slenK, *sampler.slen, "LENGTH", sampleCtl, false, true);
            knob (finK, *sampler.fin, "IN", sampleCtl, false, true);
            knob (foutK, *sampler.fout, "OUT", sampleCtl, false, true);
            knob (xfadeK, *sampler.xfade, "CROSSFADE", sampleCtl, false, true);
            knob (trimK, *sampler.trim, "TRIM", sampleCtl, false, true);
            for (auto* c : { &loadBtn, &showBtn, &clearBtn }) addAndMakeVisible (*c);

            // ENVELOPPE
            knob (atkK, *sampler.atk, "ATT", envCtl);
            knob (holdK, *sampler.hold, "HOLD", envCtl);
            knob (decK, *sampler.dec, "DEC", envCtl);
            knob (susK, *sampler.sus, "SUS", envCtl, false, true);
            knob (relK, *sampler.rel, "REL", envCtl);
            combo (filterBox, *sampler.ftype, envCtl);
            knob (cutK, *sampler.cut, "COUPURE", envCtl);
            knob (resK, *sampler.res, "RES", envCtl, false, true);
            knob (velK, *sampler.velVol, u ("VÉLOCITÉ"), envCtl, false, true);
            for (auto* k : { &atkK, &holdK, &decK, &relK })
                k->textFromValueFunction = [] (double v) { return v < 10.0 ? juce::String (v, 1) + " ms" : v < 1000.0 ? juce::String (juce::roundToInt (v)) + " ms" : juce::String (v / 1000.0, 2) + " s"; };
            cutK.textFromValueFunction = [] (double v) { return v < 1000.0 ? juce::String (juce::roundToInt (v)) + " Hz" : juce::String (v / 1000.0, 1) + " kHz"; };
            for (auto* k : { &atkK, &holdK, &decK, &relK, &cutK }) k->updateText();

            // DIVERS
            knob (gainK, *sampler.gain, "GAIN", miscCtl, true);
            gainK.textFromValueFunction = [] (double v) { return juce::String (v, 1) + " dB"; };
            gainK.updateText();
            rootS.setSliderStyle (juce::Slider::IncDecButtons);
            rootS.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 70, 26);
            rootS.textFromValueFunction = [] (double v) { return noteName ((int) v); };
            rootS.valueFromTextFunction = [] (const juce::String& t)
            {
                for (int n = 0; n < 128; ++n) if (noteName (n).equalsIgnoreCase (t.trim())) return (double) n;
                return t.getDoubleValue();
            };
            atts.push_back (std::make_unique<juce::SliderParameterAttachment> (*sampler.root, rootS));
            addAndMakeVisible (rootS);
            miscCtl.push_back (&rootS);
            polyS.setSliderStyle (juce::Slider::IncDecButtons);
            polyS.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 70, 26);
            atts.push_back (std::make_unique<juce::SliderParameterAttachment> (*sampler.poly, polyS));
            addAndMakeVisible (polyS);
            miscCtl.push_back (&polyS);
            toggle (oneT, *sampler.oneShot, u ("One-shot : joue tout le sample, même sur une note courte"), miscCtl);

            setTab (0);
            setSize (680, 600);
            syncHeader();
            startTimerHz (20);
        }
        ~SamplerView() override { setLookAndFeel (nullptr); }

        //== tests ====
        int getTab() const override { return tab; }

        void setTab (int t) override
        {
            tab = juce::jlimit (0, 2, t);
            for (int i = 0; i < 3; ++i) tabs[(size_t) i].setToggleState (i == tab, juce::dontSendNotification);
            for (auto* c : sampleCtl) c->setVisible (tab == 0);
            for (auto* c : envCtl) c->setVisible (tab == 1);
            for (auto* c : miscCtl) c->setVisible (tab == 2);
            resized();
            repaint();
        }

        void paint (juce::Graphics& g) override
        {
            using namespace theme;
            g.fillAll (bg);
            // En-tête façon façade
            auto head = juce::Rectangle<int> (0, 0, getWidth(), headH);
            g.setGradientFill (juce::ColourGradient::vertical (panel2, 0.0f, moduleCol.darker (0.3f), (float) headH));
            g.fillRect (head);
            g.setColour (line);
            g.drawHorizontalLine (headH - 1, 0.0f, (float) getWidth());
            g.setFont (caps (10.5f));
            g.setColour (dim);
            for (auto* k : { &panK, &volK, &pitchK })
                g.drawText (k == &panK ? "PAN" : k == &volK ? "VOL" : "PITCH", k->getBounds().translated (0, k->getHeight() - 2).withHeight (12),
                            juce::Justification::centred);
            g.drawText ("TRACK", trackBtn.getBounds().translated (0, trackBtn.getHeight()).withHeight (12), juce::Justification::centred);
            g.setColour (text);
            g.setFont (caps (16.0f));
            const auto name = sampler.getTrackName();
            g.drawFittedText (name.isNotEmpty() ? name : u ("LH Sampler"), titleArea, juce::Justification::centredRight, 1, 0.7f);
            g.setColour (dim);
            g.setFont (font (11.0f));
            g.drawText ("LH SAMPLER", titleArea.translated (0, 16), juce::Justification::centredRight);

            if (tab == 0) paintSampleTab (g);
            if (tab == 1) paintEnvTab (g);
            if (tab == 2) paintMiscTab (g);
        }

        void resized() override
        {
            auto h = juce::Rectangle<int> (0, 0, getWidth(), headH).reduced (10, 6);
            onBtn.setBounds (h.removeFromLeft (34).withSizeKeepingCentre (30, 22));
            h.removeFromLeft (10);
            for (auto* k : { &panK, &volK, &pitchK }) { k->setBounds (h.removeFromLeft (44).withTrimmedBottom (12)); h.removeFromLeft (4); }
            h.removeFromLeft (8);
            trackBtn.setBounds (h.removeFromLeft (46).withTrimmedBottom (14).withSizeKeepingCentre (46, 24));
            titleArea = h.withTrimmedLeft (10).withHeight (20);
            auto tr = juce::Rectangle<int> (10, headH + 6, getWidth() - 20, 26);
            for (auto& t : tabs) { t.setBounds (tr.removeFromLeft (120)); tr.removeFromLeft (4); }
            body = juce::Rectangle<int> (10, headH + 40, getWidth() - 20, getHeight() - headH - 50);
            if (tab == 0) layoutSample();
            if (tab == 1) layoutEnv();
            if (tab == 2) layoutMisc();
        }

        bool isInterestedInFileDrag (const juce::StringArray& f) override { return f.size() == 1 && SampleStore::isAudioFile (juce::File (f[0])); }
        void filesDropped (const juce::StringArray& f, int, int) override { use (juce::File (f[0])); }

        juce::Rectangle<int> waveArea() const { return wave; }

    private:
        static constexpr int headH = 62;

        //== Construction des contrôles ==
        void knob (juce::Slider& k, juce::RangedAudioParameter& p, const juce::String& label, std::vector<juce::Component*>& group,
                   bool bipolar = false, bool percent = false)
        {
            k.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            k.setTextBoxStyle (juce::Slider::TextBoxBelow, true, 70, 14);
            k.setName (label);
            if (bipolar) k.getProperties().set ("bipolar", true);
            atts.push_back (std::make_unique<juce::SliderParameterAttachment> (p, k));
            if (percent) k.textFromValueFunction = [] (double v) { return juce::String (juce::roundToInt (v * 100.0)) + " %"; };
            k.setDoubleClickReturnValue (true, p.convertFrom0to1 (p.getDefaultValue()));
            k.updateText();
            addAndMakeVisible (k);
            group.push_back (&k);
            labels[&k] = label;
        }
        void toggle (juce::ToggleButton& t, juce::AudioParameterBool& p, const juce::String& label, std::vector<juce::Component*>& group)
        {
            t.setButtonText (label);
            atts.push_back (std::make_unique<juce::ButtonParameterAttachment> (p, t));
            addAndMakeVisible (t);
            group.push_back (&t);
        }
        void combo (juce::ComboBox& c, juce::AudioParameterChoice& p, std::vector<juce::Component*>& group)
        {
            c.addItemList (p.choices, 1);
            atts.push_back (std::make_unique<juce::ComboBoxParameterAttachment> (p, c));
            addAndMakeVisible (c);
            group.push_back (&c);
        }

        //== Mise en page ==
        static void row (std::initializer_list<juce::Component*> cs, juce::Rectangle<int> r, int w)
        {
            for (auto* c : cs) { c->setBounds (r.removeFromLeft (w)); r.removeFromLeft (2); }
        }
        void layoutSample()
        {
            auto r = body;
            fileRow = r.removeFromTop (28);
            {
                auto f = fileRow;
                clearBtn.setBounds (f.removeFromRight (80));
                f.removeFromRight (4);
                showBtn.setBounds (f.removeFromRight (130));
                f.removeFromRight (4);
                loadBtn.setBounds (f.removeFromRight (90));
                fileName = f.withTrimmedLeft (64).withTrimmedRight (6);
            }
            r.removeFromTop (8);
            auto top = r.removeFromTop (120);
            playBox = top.removeFromLeft (top.getWidth() / 2 - 4);
            top.removeFromLeft (8);
            stretchBox = top;
            {
                auto p = playBox.reduced (8).withTrimmedTop (30);
                auto left = p.removeFromLeft (100);
                startK.setBounds (left.removeFromTop (76));
                p.removeFromLeft (6);
                declickBox.setBounds (p.removeFromTop (24).withTrimmedLeft (64));
                p.removeFromTop (8);
                loopT.setBounds (p.removeFromTop (24));
                pingT.setBounds (p.removeFromTop (24));
            }
            {
                auto s = stretchBox.reduced (8).withTrimmedTop (30);
                modeBox.setBounds (s.removeFromBottom (24).withTrimmedLeft (50));
                s.removeFromBottom (4);
                row ({ &tuneK, &mulK, &timeK }, s, s.getWidth() / 3 - 2);
            }
            r.removeFromTop (8);
            fxBox = r.removeFromTop (124);
            {
                auto f = fxBox.reduced (8).withTrimmedTop (18);
                auto toggles = f.removeFromLeft (290);
                auto c1 = toggles.removeFromLeft (145), c2 = toggles;
                for (auto* t : { &dcT, &normT, &revT }) t->setBounds (c1.removeFromTop (26));
                for (auto* t : { &polT, &fadeT, &swapT }) t->setBounds (c2.removeFromTop (26));
                row ({ &sstartK, &slenK, &finK, &foutK, &xfadeK, &trimK }, f.withTrimmedLeft (4).withTrimmedTop (12), (f.getWidth() - 4) / 6 - 2);
            }
            r.removeFromTop (8);
            wave = r;
        }
        void layoutEnv()
        {
            auto r = body;
            envBox = r.removeFromTop (190);
            {
                auto e = envBox.reduced (8).withTrimmedTop (20);
                envGraph = e.removeFromLeft (250).reduced (0, 4);
                e.removeFromLeft (10);
                row ({ &atkK, &holdK, &decK, &susK, &relK }, e.withTrimmedTop (14).withHeight (90), e.getWidth() / 5 - 2);
            }
            r.removeFromTop (8);
            filtBox = r.removeFromTop (130);
            {
                auto f = filtBox.reduced (8).withTrimmedTop (20);
                filterBox.setBounds (f.removeFromLeft (180).withHeight (26).translated (0, 34));
                f.removeFromLeft (16);
                f = f.withTrimmedTop (14);
                velK.setBounds (f.removeFromRight (90).withHeight (90));
                row ({ &cutK, &resK }, f.withHeight (90), 80);
            }
        }
        void layoutMisc()
        {
            auto r = body.reduced (8).withTrimmedTop (20);
            auto a = r.removeFromTop (30);
            rootS.setBounds (a.withTrimmedLeft (170).withWidth (150));
            r.removeFromTop (10);
            auto b = r.removeFromTop (30);
            polyS.setBounds (b.withTrimmedLeft (170).withWidth (150));
            r.removeFromTop (10);
            oneT.setBounds (r.removeFromTop (28));
            r.removeFromTop (10);
            r.removeFromTop (14);
            gainK.setBounds (r.removeFromTop (90).withWidth (80));
            miscLabels = body.reduced (8).withTrimmedTop (20);
        }

        //== Dessin ==
        void box (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& title) const
        {
            using namespace theme;
            g.setColour (moduleCol);
            g.fillRect (r);
            g.setColour (lineSoft);
            g.drawRect (r, 1);
            g.setColour (dim);
            g.setFont (caps (11.0f));
            g.drawText (title, r.reduced (8, 4).withHeight (14), juce::Justification::centredLeft);
        }
        void knobLabels (juce::Graphics& g, std::initializer_list<juce::Slider*> ks) const
        {
            g.setColour (theme::dim);
            g.setFont (theme::caps (10.5f));
            for (auto* k : ks)
                if (auto it = labels.find (k); it != labels.end())
                    g.drawText (it->second, k->getBounds().withHeight (12).translated (0, -12), juce::Justification::centred);
        }
        void paintSampleTab (juce::Graphics& g)
        {
            using namespace theme;
            g.setColour (dim);
            g.setFont (caps (11.0f));
            g.drawText ("FICHIER", fileRow.withWidth (60), juce::Justification::centredLeft);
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
            box (g, playBox, "LECTURE");
            g.setColour (dim);
            g.setFont (font (11.5f));
            g.drawText ("Anti-clic", declickBox.getBounds().withX (declickBox.getX() - 64).withWidth (62), juce::Justification::centredLeft);
            box (g, stretchBox, "TIME STRETCHING");
            g.setColour (dim);
            g.setFont (font (11.5f));
            g.drawText ("Mode", modeBox.getBounds().withX (modeBox.getX() - 50).withWidth (48), juce::Justification::centredLeft);
            box (g, fxBox, u ("EFFETS CALCULÉS"));
            knobLabels (g, { &startK, &tuneK, &mulK, &timeK, &sstartK, &slenK, &finK, &foutK, &xfadeK, &trimK });
            paintWave (g);
        }
        void paintWave (juce::Graphics& g)
        {
            using namespace theme;
            g.setColour (lcdBg);
            g.fillRect (wave);
            g.setColour (lineSoft);
            g.drawRect (wave, 1);
            auto r = sampler.ready();
            if (r == nullptr || r->audio.getNumSamples() < 2)
            {
                g.setColour (dim);
                g.setFont (font (13.0f));
                g.drawText (u ("Glisse un fichier audio ici, ou « Charger… »"), wave, juce::Justification::centred);
                return;
            }
            const int N = r->audio.getNumSamples();
            auto w = wave.reduced (2);
            auto xOf = [&] (double s) { return (float) w.getX() + (float) (s / N) * (float) w.getWidth(); };
            // Boucle
            if (sampler.loop->get())
            {
                const double ls = sampler.ping->get() ? sampler.start->get() * N : r->loopStart;
                g.setColour (text.withAlpha (0.08f));
                g.fillRect (juce::Rectangle<float> (xOf (ls), (float) w.getY(), xOf (N) - xOf (ls), (float) w.getHeight()));
            }
            // Deux voies : gauche en haut, droite en bas
            for (int ch = 0; ch < 2; ++ch)
            {
                auto lane = w.withHeight (w.getHeight() / 2).translated (0, ch * w.getHeight() / 2);
                const float mid = (float) lane.getCentreY(), hh = lane.getHeight() * 0.46f;
                g.setColour (lineSoft);
                g.drawHorizontalLine ((int) mid, (float) lane.getX(), (float) lane.getRight());
                g.setColour (text.withAlpha (0.9f));
                for (int x = 0; x < lane.getWidth(); ++x)
                {
                    const int a = (int) ((juce::int64) x * N / lane.getWidth()), e = juce::jmax (a + 1, (int) ((juce::int64) (x + 1) * N / lane.getWidth()));
                    auto range = r->audio.findMinMax (ch, a, juce::jmin (e, N) - a);
                    g.drawVerticalLine (lane.getX() + x, mid - range.getEnd() * hh, mid - range.getStart() * hh + 1.0f);
                }
            }
            // Début de lecture, tête de lecture
            g.setColour (warn);
            const float sx = xOf (sampler.start->get() * N);
            g.drawVerticalLine ((int) sx, (float) w.getY(), (float) w.getBottom());
            g.fillRect (juce::Rectangle<float> (sx, (float) w.getY(), 6.0f, 6.0f));
            if (const float p = sampler.playPosition(); p >= 0.0f)
            {
                g.setColour (ivory);
                g.drawVerticalLine ((int) (w.getX() + p * w.getWidth()), (float) w.getY(), (float) w.getBottom());
            }
            g.setColour (dim);
            g.setFont (font (11.0f));
            g.drawText (juce::String (N / r->rate, 3).replaceCharacter ('.', ',') + " s  ·  " + juce::String ((int) r->rate) + " Hz"
                            + (sampler.isPreparing() ? u ("  ·  calcul…") : juce::String()),
                        wave.reduced (6, 3), juce::Justification::bottomRight);
        }
        void paintEnvTab (juce::Graphics& g)
        {
            using namespace theme;
            box (g, envBox, "ENVELOPPE DE VOLUME");
            box (g, filtBox, "FILTRE");
            knobLabels (g, { &atkK, &holdK, &decK, &susK, &relK, &cutK, &resK, &velK });
            // Forme de l'enveloppe (temps sur une échelle racine pour que tout se voie)
            g.setColour (lcdBg);
            g.fillRect (envGraph);
            g.setColour (lineSoft);
            g.drawRect (envGraph, 1);
            auto e = envGraph.reduced (6).toFloat();
            auto t = [] (float ms) { return std::sqrt (juce::jmax (0.0f, ms)); };
            const float a = t (sampler.atk->get()), h = t (sampler.hold->get()), d = t (sampler.dec->get()), rl = t (sampler.rel->get()), sl = 30.0f;
            const float total = a + h + d + sl + rl, k = e.getWidth() / juce::jmax (1.0f, total), s = sampler.sus->get();
            juce::Path p;
            float x = e.getX();
            p.startNewSubPath (x, e.getBottom());
            x += a * k; p.lineTo (x, e.getY());
            x += h * k; p.lineTo (x, e.getY());
            x += d * k; p.lineTo (x, e.getBottom() - s * e.getHeight());
            x += sl * k; p.lineTo (x, e.getBottom() - s * e.getHeight());
            x += rl * k; p.lineTo (x, e.getBottom());
            g.setColour (text.withAlpha (0.12f));
            auto fill = p;
            fill.closeSubPath();
            g.fillPath (fill);
            g.setColour (text);
            g.strokePath (p, juce::PathStrokeType (1.6f));
            g.setColour (dim);
            g.setFont (font (11.0f));
            g.drawText ("Type", filterBox.getBounds().translated (0, -16).withHeight (14), juce::Justification::centredLeft);
        }
        void paintMiscTab (juce::Graphics& g)
        {
            using namespace theme;
            box (g, body, "DIVERS");
            g.setColour (text);
            g.setFont (font (13.0f));
            g.drawText ("Note de base (joue le sample tel quel)", rootS.getBounds().withX (miscLabels.getX()).withWidth (165), juce::Justification::centredLeft);
            g.drawText ("Polyphonie (1 = mono)", polyS.getBounds().withX (miscLabels.getX()).withWidth (165), juce::Justification::centredLeft);
            knobLabels (g, { &gainK });
        }

        //== Channel (en-tête) ==
        void syncHeader()
        {
            const auto name = sampler.getTrackName();
            auto* t = sampler.session->getTrack (name);
            const bool has = t != nullptr;
            for (auto* c : std::initializer_list<juce::Component*> { &panK, &volK, &pitchK, &onBtn, &trackBtn }) c->setEnabled (has);
            if (! has) return;
            if (! panK.isMouseButtonDown()) panK.setValue (t->chPan, juce::dontSendNotification);
            if (! volK.isMouseButtonDown()) volK.setValue (t->chVol, juce::dontSendNotification);
            if (! pitchK.isMouseButtonDown()) pitchK.setValue (t->chPitch, juce::dontSendNotification);
            const bool on = ! sampler.session->isMuted (name);
            onBtn.setToggleState (on, juce::dontSendNotification);
            onBtn.setButtonText ("ON");
            const int ins = sampler.session->findInsert (t->insert) != nullptr ? t->insert : 0;
            trackBtn.setButtonText (ins == 0 ? juce::String ("M") : juce::String (sampler.session->insertNumber (ins)));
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
        juce::Slider& volKnob()   { return volK; }
        juce::Slider& panKnob()   { return panK; }
        juce::Slider& pitchKnob() { return pitchK; }
        juce::Button& onButton()  { return onBtn; }
    private:
        void insertMenu()
        {
            juce::PopupMenu m;
            for (int i : sampler.session->insertOrder())
                if (auto* in = sampler.session->findInsert (i))
                    m.addItem (1000 + i, i == 0 ? juce::String ("Master") : juce::String (i) + "  " + in->name, true,
                               trackBtn.getButtonText() == (i == 0 ? juce::String ("M") : juce::String (i)));
            juce::Component::SafePointer<SamplerView> safe (this);
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&trackBtn), [safe] (int r)
            {
                if (safe != nullptr && r >= 1000) safe->setInsert (r - 1000);
            });
        }

        void timerCallback() override
        {
            syncHeader();
            const auto sig = juce::String (sampler.playPosition(), 3) + (sampler.isPreparing() ? "p" : "") + sampler.getSampleId()
                             + juce::String ((juce::pointer_sized_int) sampler.ready().get());
            if (sig != lastSig) { lastSig = sig; repaint(); }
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
            repaint();
        }
    private:
        Sampler& sampler;
        knobs::Look look;
        juce::Slider panK, volK, pitchK;
        juce::TextButton onBtn, trackBtn;
        std::array<juce::TextButton, 3> tabs;
        int tab = 0;
        juce::TextButton loadBtn, showBtn, clearBtn;
        juce::ComboBox declickBox, modeBox, filterBox;
        juce::Slider startK, tuneK, mulK, timeK, sstartK, slenK, finK, foutK, xfadeK, trimK;
        juce::ToggleButton loopT, pingT, dcT, normT, revT, polT, fadeT, swapT, oneT;
        juce::Slider atkK, holdK, decK, susK, relK, cutK, resK, velK, gainK, rootS, polyS;
        std::vector<juce::Component*> sampleCtl, envCtl, miscCtl;
        std::vector<std::shared_ptr<void>> atts;
        std::map<juce::Slider*, juce::String> labels;
        juce::Rectangle<int> titleArea, body, fileRow, fileName, playBox, stretchBox, fxBox, wave, envBox, envGraph, filtBox, miscLabels;
        std::unique_ptr<juce::FileChooser> chooser;
        juce::String lastSig;
    };

    juce::AudioProcessorEditor* Sampler::createEditor() { return new SamplerView (*this); }
}

} // namespace lh::builtin
