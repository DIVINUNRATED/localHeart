#pragma once
// Mixer partagé : Master (insert 0) + inserts, envois entre inserts, sidechain, effets.
#include <juce_core/juce_core.h>
#include <array>
#include <cmath>
#include <map>
#include <vector>

namespace lh
{
constexpr int kMaxInserts = 100;    // 0 = Master, 1..99 = inserts
constexpr int kFxSlots = 16;        // emplacements d'effets par insert (10 affichés au départ)
constexpr int kFxShown = 10;

/** Position d'un fader (0..1, 0.8 = 0 dB) -> gain linéaire (max ≈ +5 dB) */
inline float faderGain (float pos)
{
    if (pos <= 0.0f) return 0.0f;
    return std::pow (pos / 0.8f, 2.6f);
}
inline float faderDb (float pos)
{
    const float g = faderGain (pos);
    return g <= 1.0e-6f ? -120.0f : 20.0f * std::log10 (g);
}

struct FxSlot
{
    bool used = false;
    juce::var plugin;               // même description que dans le rack d'une piste
    juce::String state;             // état complet du plugin (base64)
    std::map<int, float> params;    // paramètres modifiés depuis le dernier état complet
    bool on = true;                 // effet actif (sinon contourné)
    float mix = 1.0f;               // wet / dry
    juce::String by;

    juce::String pluginName() const { return used ? plugin.getProperty ("name", "?").toString() : juce::String(); }

    juce::var toVar() const
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("plugin", plugin);
        if (state.isNotEmpty()) o->setProperty ("state", state);
        if (! params.empty())
        {
            auto* p = new juce::DynamicObject();
            for (auto& [k, v] : params) p->setProperty (juce::String (k), v);
            o->setProperty ("params", juce::var (p));
        }
        if (! on) o->setProperty ("on", false);
        if (mix < 0.999f) o->setProperty ("mix", mix);
        if (by.isNotEmpty()) o->setProperty ("by", by);
        return juce::var (o);
    }

    static FxSlot fromVar (const juce::var& v)
    {
        FxSlot s;
        if (! v.isObject() || ! v.getProperty ("plugin", juce::var()).isObject()) return s;
        s.used = true;
        s.plugin = v.getProperty ("plugin", juce::var());
        s.state = v.getProperty ("state", "").toString();
        if (auto* p = v.getProperty ("params", juce::var()).getDynamicObject())
            for (auto& prop : p->getProperties())
                s.params[prop.name.toString().getIntValue()] = (float) (double) prop.value;
        s.on = (bool) v.getProperty ("on", true);
        s.mix = juce::jlimit (0.0f, 1.0f, (float) (double) v.getProperty ("mix", 1.0));
        s.by = v.getProperty ("by", "").toString();
        return s;
    }
};

struct Send
{
    float level = 0.8f;             // même échelle qu'un fader
    bool sidechain = false;         // vers l'entrée sidechain des effets de l'insert visé
};

/** Une bande de l'EQ de l'insert (comme celle des inserts de FL) */
struct EqBand
{
    float gain = 0.0f;              // dB, -18..+18
    float freq = 1000.0f;           // Hz
    float q = 0.7f;                 // largeur (0.2..6)
    bool operator== (const EqBand& o) const { return gain == o.gain && freq == o.freq && q == o.q; }
};
constexpr float kEqMaxDb = 18.0f;
inline std::array<EqBand, 3> defaultEq()   { return { EqBand { 0.0f, 90.0f, 0.7f }, EqBand { 0.0f, 1500.0f, 1.0f }, EqBand { 0.0f, 8000.0f, 0.7f } }; }

struct Insert
{
    juce::String name;
    juce::uint32 colour = 0;        // 0 = couleur par défaut
    float vol = 0.8f;               // fader (0.8 = 0 dB)
    float pan = 0.0f;
    bool muted = false;
    float sep = 0.0f;               // séparation stéréo : -1 = mono, 0 = telle quelle, +1 = deux fois plus large
    bool swapLR = false;            // inverser gauche / droite
    bool phase = false;             // inverser la polarité
    std::array<EqBand, 3> eq = defaultEq();   // grave (plateau), médium (cloche), aigu (plateau)
    int order = 0;                  // place dans le mixer
    std::map<int, Send> sends;      // vers d'autres inserts ; 0 = Master
    std::array<int, kFxSlots> chain {};   // ordre de traitement des emplacements d'effets
    std::array<FxSlot, kFxSlots> fx;

    Insert()
    {
        for (int i = 0; i < kFxSlots; ++i) chain[(size_t) i] = i;
    }

    static Insert makeDefault (int index)
    {
        Insert in;
        in.name = index == 0 ? juce::String ("Master") : "Insert " + juce::String (index);
        in.order = index;
        if (index != 0) in.sends[0] = {};   // vers le Master
        return in;
    }

    int usedFx() const              { int n = 0; for (auto& f : fx) if (f.used) ++n; return n; }
    bool eqActive() const           { for (auto& b : eq) if (std::abs (b.gain) > 0.01f) return true; return false; }
    /** Position (0..kFxSlots-1) d'un emplacement dans la chaîne */
    int positionOf (int slot) const { for (int i = 0; i < kFxSlots; ++i) if (chain[(size_t) i] == slot) return i; return -1; }

    /** Réglages de l'insert, sans les effets (op « mix_set ») */
    juce::var propsToVar() const
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("name", name);
        o->setProperty ("col", (juce::int64) colour);
        o->setProperty ("vol", vol);
        o->setProperty ("pan", pan);
        if (muted) o->setProperty ("mute", true);
        if (sep != 0.0f) o->setProperty ("sep", sep);
        if (swapLR) o->setProperty ("swap", true);
        if (phase) o->setProperty ("phase", true);
        if (eq != defaultEq())
        {
            juce::Array<juce::var> e;
            for (auto& b : eq) e.add (juce::var (juce::Array<juce::var> { b.gain, b.freq, b.q }));
            o->setProperty ("eq", juce::var (e));
        }
        o->setProperty ("ord", order);
        juce::Array<juce::var> s;
        for (auto& [to, snd] : sends)
        {
            juce::Array<juce::var> e { to, snd.level, snd.sidechain };
            s.add (juce::var (e));
        }
        o->setProperty ("sends", juce::var (s));
        juce::Array<juce::var> c;
        for (int x : chain) c.add (x);
        o->setProperty ("chain", juce::var (c));
        return juce::var (o);
    }

    void propsFromVar (const juce::var& v)
    {
        name = v.getProperty ("name", name).toString().substring (0, 40);
        colour = (juce::uint32) (juce::int64) v.getProperty ("col", (juce::int64) colour);
        vol = juce::jlimit (0.0f, 1.0f, (float) (double) v.getProperty ("vol", vol));
        pan = juce::jlimit (-1.0f, 1.0f, (float) (double) v.getProperty ("pan", pan));
        muted = (bool) v.getProperty ("mute", false);
        sep = juce::jlimit (-1.0f, 1.0f, (float) (double) v.getProperty ("sep", 0.0));
        swapLR = (bool) v.getProperty ("swap", false);
        phase = (bool) v.getProperty ("phase", false);
        eq = defaultEq();
        if (auto* e = v.getProperty ("eq", juce::var()).getArray(); e != nullptr && e->size() == 3)
            for (int k = 0; k < 3; ++k)
                if (auto* b = (*e)[k].getArray(); b != nullptr && b->size() >= 3)
                    eq[(size_t) k] = { juce::jlimit (-kEqMaxDb, kEqMaxDb, (float) (double) (*b)[0]),
                                       juce::jlimit (20.0f, 20000.0f, (float) (double) (*b)[1]),
                                       juce::jlimit (0.2f, 6.0f, (float) (double) (*b)[2]) };
        order = (int) v.getProperty ("ord", order);
        if (auto* s = v.getProperty ("sends", juce::var()).getArray())
        {
            sends.clear();
            for (auto& e : *s)
                if (auto* a = e.getArray(); a != nullptr && a->size() >= 2)
                {
                    const int to = (int) (*a)[0];
                    if (! juce::isPositiveAndBelow (to, kMaxInserts)) continue;
                    sends[to] = { juce::jlimit (0.0f, 1.0f, (float) (double) (*a)[1]), a->size() > 2 && (bool) (*a)[2] };
                }
        }
        if (auto* c = v.getProperty ("chain", juce::var()).getArray(); c != nullptr && c->size() == kFxSlots)
        {
            std::array<int, kFxSlots> next {};
            std::array<bool, kFxSlots> seen {};
            bool ok = true;
            for (int i = 0; i < kFxSlots && ok; ++i)
            {
                const int x = (int) (*c)[i];
                ok = juce::isPositiveAndBelow (x, kFxSlots) && ! seen[(size_t) x];
                if (ok) { seen[(size_t) x] = true; next[(size_t) i] = x; }
            }
            if (ok) chain = next;
        }
    }

    /** Insert complet avec ses effets (état de la room, projet) */
    juce::var toVar() const
    {
        auto v = propsToVar();
        auto* f = new juce::DynamicObject();
        for (int i = 0; i < kFxSlots; ++i)
            if (fx[(size_t) i].used) f->setProperty (juce::String (i), fx[(size_t) i].toVar());
        v.getDynamicObject()->setProperty ("fx", juce::var (f));
        return v;
    }

    static Insert fromVar (int index, const juce::var& v)
    {
        auto in = makeDefault (index);
        in.sends.clear();
        in.propsFromVar (v);
        if (auto* f = v.getProperty ("fx", juce::var()).getDynamicObject())
            for (auto& prop : f->getProperties())
            {
                const int i = prop.name.toString().getIntValue();
                if (juce::isPositiveAndBelow (i, kFxSlots)) in.fx[(size_t) i] = FxSlot::fromVar (prop.value);
            }
        return in;
    }
};

/** Ce qui a changé dans le mixer */
struct MixChange
{
    enum Kind { props, fx, fxState, fxParam, reset } kind = reset;
    int idx = -1, slot = -1, param = -1;
    float value = 0.0f;
    bool local = false;
};

class MixListener
{
public:
    virtual ~MixListener() = default;
    virtual void mixChanged (const MixChange&) = 0;
};
} // namespace lh
