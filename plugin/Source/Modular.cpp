#include "Modular.h"
#include <cmath>
#include <map>

namespace lh::mod
{
//==============================================================================
// Catalogue des modules
const std::vector<ModuleDef>& allDefs()
{
    static const std::vector<ModuleDef> d = {
        { Type::keys,   "keys",   "KEYS",   "notes -> CV", 130,
          { { "GLIDE", 0.0f, 1.0f, 0.0f, false, "s" }, { "OCTAVE", -3.0f, 3.0f, 0.0f, false, "", 7 } },
          {}, { "PITCH", "GATE", "VEL" } },
        { Type::vco,    "vco",    "VCO",    "oscillateur", 180,
          { { "TUNE", -24.0f, 24.0f, 0.0f, false, "st", 49 }, { "FINE", -100.0f, 100.0f, 0.0f, false, "ct" },
            { "WAVE", 0.0f, 3.0f, 2.0f, false, "" }, { "FM", 0.0f, 1.0f, 0.0f, false, "" }, { "LEVEL", 0.0f, 1.0f, 0.8f, false, "" } },
          { "PITCH", "FM" }, { "OUT" } },
        { Type::noise,  "noise",  "NOISE",  "bruit", 120,
          { { "COLOR", 0.0f, 1.0f, 0.0f, false, "" }, { "LEVEL", 0.0f, 1.0f, 0.5f, false, "" } },
          {}, { "OUT" } },
        { Type::lfo,    "lfo",    "LFO",    "modulation lente", 150,
          { { "RATE", 0.02f, 20.0f, 0.5f, true, "Hz" }, { "SHAPE", 0.0f, 3.0f, 0.0f, false, "" }, { "DEPTH", 0.0f, 1.0f, 0.5f, false, "" } },
          {}, { "BI", "UNI" } },
        { Type::env,    "env",    "ENV",    "ADSR", 190,
          { { "A", 0.001f, 4.0f, 0.005f, true, "s" }, { "D", 0.005f, 4.0f, 0.35f, true, "s" },
            { "S", 0.0f, 1.0f, 0.4f, false, "" }, { "R", 0.005f, 6.0f, 0.4f, true, "s" } },
          { "GATE" }, { "ENV", "INV" } },
        { Type::vcf,    "vcf",    "VCF",    "filtre", 180,
          { { "CUTOFF", 20.0f, 18000.0f, 1200.0f, true, "Hz" }, { "RES", 0.0f, 1.0f, 0.3f, false, "" },
            { "MODE", 0.0f, 2.0f, 0.0f, false, "", 3 }, { "CV AMT", -1.0f, 1.0f, 0.5f, false, "" } },
          { "IN", "CV" }, { "OUT" } },
        { Type::vca,    "vca",    "VCA",    "volume", 120,
          { { "GAIN", 0.0f, 1.0f, 0.8f, false, "" } },
          { "IN", "CV" }, { "OUT" } },
        { Type::mixer,  "mixer",  "MIXER",  "4 voies", 170,
          { { "1", 0.0f, 1.0f, 0.8f, false, "" }, { "2", 0.0f, 1.0f, 0.8f, false, "" },
            { "3", 0.0f, 1.0f, 0.8f, false, "" }, { "4", 0.0f, 1.0f, 0.8f, false, "" } },
          { "1", "2", "3", "4" }, { "OUT" } },
        { Type::drive,  "drive",  "TAPE",   "saturation", 150,
          { { "DRIVE", 1.0f, 20.0f, 2.5f, true, "x" }, { "TONE", 0.0f, 1.0f, 0.6f, false, "" }, { "LEVEL", 0.0f, 1.0f, 0.7f, false, "" } },
          { "IN" }, { "OUT" } },
        { Type::delay,  "delay",  "DELAY",  "echo", 170,
          { { "TIME", 0.01f, 1.5f, 0.375f, true, "s" }, { "FDBK", 0.0f, 0.95f, 0.35f, false, "" }, { "MIX", 0.0f, 1.0f, 0.3f, false, "" } },
          { "IN", "TIME" }, { "OUT" } },
        { Type::reverb, "reverb", "REVERB", "espace", 170,
          { { "SIZE", 0.0f, 1.0f, 0.6f, false, "" }, { "DAMP", 0.0f, 1.0f, 0.4f, false, "" }, { "MIX", 0.0f, 1.0f, 0.3f, false, "" } },
          { "IN" }, { "L", "R" } },
        { Type::scope,  "scope",  "SCOPE",  "oscilloscope", 230,
          { { "ZOOM", 0.25f, 4.0f, 1.0f, true, "x" } },
          { "IN" }, { "THRU" } },
        { Type::output, "output", "OUTPUT", "vers FL", 130,
          { { "VOLUME", 0.0f, 1.0f, 0.7f, false, "" } },
          { "L", "R" }, {} },
    };
    return d;
}

const ModuleDef& defOf (Type t) { return allDefs()[(size_t) juce::jlimit (0, (int) Type::count - 1, (int) t)]; }

Type typeFromId (const juce::String& s)
{
    for (auto& d : allDefs())
        if (s == d.id) return d.type;
    return Type::vco;
}

//==============================================================================
ModuleState& Patch::add (Type t, float x, float y)
{
    ModuleState m;
    m.type = t;
    m.x = x;
    m.y = y;
    for (auto& p : defOf (t).params) m.params.push_back (p.def);
    int n = 1;
    juce::String base (defOf (t).id);
    while (find (base + juce::String (n)) != nullptr) ++n;
    m.id = base + juce::String (n);
    modules.push_back (m);
    return modules.back();
}

ModuleState* Patch::find (const juce::String& id)
{
    for (auto& m : modules) if (m.id == id) return &m;
    return nullptr;
}

const ModuleState* Patch::find (const juce::String& id) const
{
    for (auto& m : modules) if (m.id == id) return &m;
    return nullptr;
}

juce::String Patch::structureKey() const
{
    juce::String k (active ? "A" : "a");
    for (auto& m : modules) k << m.id << ":" << (int) m.type << ";";
    k << "|";
    for (auto& c : cables) k << c.from << c.fromPort << ">" << c.to << c.toPort << ";";
    return k;
}

juce::String Patch::toJson() const
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("active", active);
    if (presetName.isNotEmpty()) o->setProperty ("preset", presetName);
    juce::Array<juce::var> mods;
    for (auto& m : modules)
    {
        auto* mo = new juce::DynamicObject();
        mo->setProperty ("id", m.id);
        mo->setProperty ("type", defOf (m.type).id);
        mo->setProperty ("x", m.x);
        mo->setProperty ("y", m.y);
        juce::Array<juce::var> ps;
        for (auto v : m.params) ps.add (v);
        mo->setProperty ("p", ps);
        mods.add (juce::var (mo));
    }
    o->setProperty ("modules", mods);
    juce::Array<juce::var> cs;
    for (auto& c : cables)
    {
        auto* co = new juce::DynamicObject();
        co->setProperty ("f", c.from);
        co->setProperty ("fp", c.fromPort);
        co->setProperty ("t", c.to);
        co->setProperty ("tp", c.toPort);
        co->setProperty ("c", c.colour);
        cs.add (juce::var (co));
    }
    o->setProperty ("cables", cs);
    return juce::JSON::toString (juce::var (o), true);
}

Patch Patch::fromJson (const juce::String& json)
{
    Patch p;
    auto v = juce::JSON::parse (json);
    if (! v.isObject()) return p;
    p.active = (bool) v.getProperty ("active", true);
    p.presetName = v.getProperty ("preset", "").toString();
    if (auto* mods = v.getProperty ("modules", juce::var()).getArray())
        for (auto& mv : *mods)
        {
            ModuleState m;
            m.id = mv.getProperty ("id", "").toString();
            m.type = typeFromId (mv.getProperty ("type", "vco").toString());
            m.x = (float) (double) mv.getProperty ("x", 0.0);
            m.y = (float) (double) mv.getProperty ("y", 0.0);
            auto& d = defOf (m.type);
            for (auto& pd : d.params) m.params.push_back (pd.def);
            if (auto* ps = mv.getProperty ("p", juce::var()).getArray())
                for (int i = 0; i < juce::jmin (ps->size(), (int) m.params.size()); ++i)
                    m.params[(size_t) i] = juce::jlimit (d.params[(size_t) i].min, d.params[(size_t) i].max, (float) (double) (*ps)[i]);
            if (m.id.isNotEmpty()) p.modules.push_back (m);
        }
    if (auto* cs = v.getProperty ("cables", juce::var()).getArray())
        for (auto& cv : *cs)
        {
            Cable c;
            c.from = cv.getProperty ("f", "").toString();
            c.fromPort = (int) cv.getProperty ("fp", 0);
            c.to = cv.getProperty ("t", "").toString();
            c.toPort = (int) cv.getProperty ("tp", 0);
            c.colour = (int) cv.getProperty ("c", 0);
            if (p.find (c.from) && p.find (c.to)) p.cables.push_back (c);
        }
    return p;
}

Patch Patch::makeDefault()
{
    Patch p;
    p.modules.reserve (16);
    const float r1 = 24.0f, r2 = 372.0f;
    // On garde les identifiants (pas des références : la liste s'agrandit)
    const auto keys  = p.add (Type::keys, 24, r1).id;
    const auto vco1  = p.add (Type::vco, 170, r1).id;
    const auto vco2  = p.add (Type::vco, 366, r1).id;
    const auto lfo   = p.add (Type::lfo, 562, r1).id;
    const auto env   = p.add (Type::env, 728, r1).id;
    const auto scope = p.add (Type::scope, 934, r1).id;
    const auto mix   = p.add (Type::mixer, 24, r2).id;
    const auto vcf   = p.add (Type::vcf, 210, r2).id;
    const auto vca   = p.add (Type::vca, 406, r2).id;
    const auto dly   = p.add (Type::delay, 542, r2).id;
    const auto rev   = p.add (Type::reverb, 728, r2).id;
    const auto out   = p.add (Type::output, 914, r2).id;

    auto set = [&] (const juce::String& id, int i, float v) { if (auto* m = p.find (id)) m->params[(size_t) i] = v; };
    set (vco2, 0, -12.0f); set (vco2, 2, 3.0f); set (vco2, 4, 0.45f);
    set (lfo, 0, 0.25f);   set (lfo, 2, 0.25f);
    set (vcf, 0, 900.0f);  set (vcf, 1, 0.45f); set (vcf, 3, 0.55f);

    auto link = [&] (const juce::String& a, int ap, const juce::String& b, int bp, int col) { p.cables.push_back ({ a, ap, b, bp, col }); };
    link (keys, 0, vco1, 0, 0);
    link (keys, 0, vco2, 0, 0);
    link (vco1, 0, mix, 0, 1);
    link (vco2, 0, mix, 1, 1);
    link (keys, 1, env, 0, 2);
    link (mix, 0, vcf, 0, 3);
    link (env, 0, vcf, 1, 4);
    link (lfo, 0, vcf, 1, 5);
    link (vcf, 0, vca, 0, 3);
    link (env, 0, vca, 1, 4);
    link (vca, 0, dly, 0, 6);
    link (dly, 0, rev, 0, 6);
    link (rev, 0, out, 0, 1);
    link (rev, 1, out, 1, 1);
    link (vca, 0, scope, 0, 2);
    return p;
}

juce::StringArray Patch::presetNames()
{
    return { juce::String::fromUTF8 ("D\xc3\xa9part"), "Basse", "Pad", "Lead", "Pluck" };
}

Patch Patch::makePreset (int index)
{
    auto p = makeDefault();
    auto set = [&] (const char* id, int i, float v) { if (auto* m = p.find (id)) m->params[(size_t) i] = v; };
    switch (index)
    {
        case 1: // Basse : grave, filtre fermé, sec
            set ("vco1", 0, -12.0f); set ("vco2", 0, -24.0f); set ("vco2", 4, 0.6f);
            set ("vcf1", 0, 320.0f); set ("vcf1", 1, 0.55f); set ("vcf1", 3, 0.6f);
            set ("env1", 0, 0.002f); set ("env1", 1, 0.3f); set ("env1", 2, 0.25f); set ("env1", 3, 0.12f);
            set ("lfo1", 2, 0.0f); set ("delay1", 2, 0.0f); set ("reverb1", 2, 0.08f);
            set ("drive1", 0, 4.0f);
            break;
        case 2: // Pad : lent, large, plein d'espace
            set ("vco1", 2, 2.0f); set ("vco2", 0, 0.0f); set ("vco2", 1, 9.0f); set ("vco2", 2, 2.0f); set ("vco2", 4, 0.7f);
            set ("vcf1", 0, 2400.0f); set ("vcf1", 1, 0.2f); set ("vcf1", 3, 0.25f);
            set ("env1", 0, 0.9f); set ("env1", 1, 1.5f); set ("env1", 2, 0.8f); set ("env1", 3, 2.8f);
            set ("lfo1", 0, 0.15f); set ("lfo1", 2, 0.35f);
            set ("delay1", 0, 0.5f); set ("delay1", 2, 0.3f); set ("reverb1", 0, 0.85f); set ("reverb1", 2, 0.6f);
            break;
        case 3: // Lead : glide, brillant
            set ("keys1", 0, 0.06f); set ("vco1", 2, 2.0f); set ("vco2", 0, 0.0f); set ("vco2", 1, 7.0f); set ("vco2", 2, 2.0f);
            set ("vcf1", 0, 3200.0f); set ("vcf1", 1, 0.35f); set ("vcf1", 3, 0.35f);
            set ("env1", 0, 0.004f); set ("env1", 1, 0.4f); set ("env1", 2, 0.7f); set ("env1", 3, 0.3f);
            set ("lfo1", 2, 0.05f); set ("delay1", 0, 0.28f); set ("delay1", 2, 0.25f); set ("reverb1", 2, 0.25f);
            break;
        case 4: // Pluck : court, percussif
            set ("vco1", 2, 2.4f); set ("vco2", 0, 12.0f); set ("vco2", 2, 1.0f); set ("vco2", 4, 0.3f);
            set ("vcf1", 0, 700.0f); set ("vcf1", 1, 0.4f); set ("vcf1", 3, 0.9f);
            set ("env1", 0, 0.001f); set ("env1", 1, 0.22f); set ("env1", 2, 0.0f); set ("env1", 3, 0.25f);
            set ("lfo1", 2, 0.0f); set ("delay1", 0, 0.19f); set ("delay1", 2, 0.22f); set ("reverb1", 2, 0.35f);
            break;
        default: break;
    }
    p.presetName = presetNames()[juce::jlimit (0, 4, index)];
    return p;
}

//==============================================================================
// Graphe exécuté par le thread audio
struct Engine::Graph
{
    static constexpr int maxIn = 4, maxOut = 3, maxSrc = 6;

    struct Node
    {
        Type type = Type::vco;
        juce::String id;
        std::array<std::atomic<float>, 8> param {};
        std::array<float, 8> p {};
        std::array<std::array<int, maxSrc>, maxIn> src {};
        std::array<int, maxIn> nsrc {};
        int outBase = 0;

        // état DSP
        double phase = 0.0, phase2 = 0.0;
        float z1 = 0.0f, z2 = 0.0f, lp = 0.0f, glide = 0.0f;
        int envStage = 0; float envLevel = 0.0f; bool lastGate = false;
        std::vector<float> delayBuf; int delayPos = 0;
        std::unique_ptr<juce::Reverb> reverb;
        juce::Random rng;
        std::array<float, 1024> scope {}; std::atomic<int> scopePos { 0 }; int scopeDecim = 0;
    };

    std::vector<std::unique_ptr<Node>> nodes;
    std::vector<float> cur, next;
    juce::String structure;
    bool active = true;
    int outputNode = -1;

    // clavier (mono, dernière note jouée)
    std::array<int, 16> held {}; int nHeld = 0;
    float pitch = 0.0f, vel = 0.0f, bend = 0.0f; bool gate = false;

    float in (const Node& n, int i) const
    {
        float s = 0.0f;
        for (int k = 0; k < n.nsrc[(size_t) i]; ++k) s += cur[(size_t) n.src[(size_t) i][(size_t) k]];
        return s;
    }
    bool connected (const Node& n, int i) const { return n.nsrc[(size_t) i] > 0; }
};

Engine::Engine() = default;
Engine::~Engine() = default;

void Engine::prepare (double sr)
{
    sampleRate = sr;
}

bool Engine::isActive() const
{
    auto* g = current.load();
    return g != nullptr && g->active && ! g->nodes.empty();
}

void Engine::allNotesOff()
{
    if (auto* g = current.load()) { g->nHeld = 0; g->gate = false; }
}

void Engine::setPatch (const Patch& p)
{
    auto* g = current.load();
    const auto key = p.structureKey();

    // Même structure : on met juste à jour les boutons (sans couper le son)
    if (g != nullptr && g->structure == key)
    {
        for (size_t i = 0; i < g->nodes.size() && i < p.modules.size(); ++i)
            for (size_t k = 0; k < p.modules[i].params.size() && k < 8; ++k)
                g->nodes[i]->param[k].store (p.modules[i].params[k]);
        return;
    }

    auto ng = std::make_unique<Graph>();
    ng->structure = key;
    ng->active = p.active;
    std::map<juce::String, int> index;
    for (size_t i = 0; i < p.modules.size(); ++i)
    {
        auto node = std::make_unique<Graph::Node>();
        node->type = p.modules[i].type;
        node->id = p.modules[i].id;
        node->outBase = (int) i * Graph::maxOut;
        for (size_t k = 0; k < p.modules[i].params.size() && k < 8; ++k)
            node->param[k].store (p.modules[i].params[k]);
        if (node->type == Type::delay) node->delayBuf.assign ((size_t) (sampleRate * 2.0) + 4, 0.0f);
        if (node->type == Type::reverb)
        {
            node->reverb = std::make_unique<juce::Reverb>();
            node->reverb->setSampleRate (sampleRate);
        }
        if (node->type == Type::output) ng->outputNode = (int) i;
        index[node->id] = (int) i;
        ng->nodes.push_back (std::move (node));
    }
    for (auto& c : p.cables)
    {
        auto f = index.find (c.from), t = index.find (c.to);
        if (f == index.end() || t == index.end()) continue;
        if (c.toPort < 0 || c.toPort >= Graph::maxIn || c.fromPort < 0 || c.fromPort >= Graph::maxOut) continue;
        auto& dst = *ng->nodes[(size_t) t->second];
        auto& n = dst.nsrc[(size_t) c.toPort];
        if (n < Graph::maxSrc) dst.src[(size_t) c.toPort][(size_t) n++] = f->second * Graph::maxOut + c.fromPort;
    }
    ng->cur.assign (ng->nodes.size() * Graph::maxOut + 1, 0.0f);
    ng->next = ng->cur;

    // On garde l'état du clavier
    if (g != nullptr) { ng->held = g->held; ng->nHeld = g->nHeld; ng->pitch = g->pitch; ng->gate = g->gate; ng->vel = g->vel; }

    current.store (ng.get());
    keep.push_back (std::move (ng));
    while (keep.size() > 4) keep.erase (keep.begin());   // les anciens graphes vivent encore un peu
}

void Engine::readScope (const juce::String& id, float* dest, int count) const
{
    auto* g = current.load();
    if (g == nullptr) { std::fill (dest, dest + count, 0.0f); return; }
    for (auto& n : g->nodes)
        if (n->id == id)
        {
            const int pos = n->scopePos.load();
            for (int i = 0; i < count; ++i)
                dest[i] = n->scope[(size_t) ((pos - count + i + 2048) & 1023)];
            return;
        }
    std::fill (dest, dest + count, 0.0f);
}

namespace
{
    inline float polyBlep (double t, double dt)
    {
        if (t < dt) { t /= dt; return (float) (t + t - t * t - 1.0); }
        if (t > 1.0 - dt) { t = (t - 1.0) / dt; return (float) (t * t + t + t + 1.0); }
        return 0.0f;
    }
    inline float softClip (float x) { return std::tanh (x); }
}

void Engine::render (float* L, float* R, int numSamples, const juce::MidiBuffer& midi)
{
    auto* g = current.load();
    if (g == nullptr || ! g->active || g->nodes.empty()) return;

    const float sr = (float) sampleRate;
    const float invSr = 1.0f / sr;

    for (auto& n : g->nodes)
        for (size_t k = 0; k < 8; ++k)
            n->p[k] = n->param[k].load (std::memory_order_relaxed);

    auto midiIt = midi.begin();
    float peak = 0.0f;

    for (int s = 0; s < numSamples; ++s)
    {
        // Notes MIDI de cet échantillon
        while (midiIt != midi.end() && (*midiIt).samplePosition <= s)
        {
            const auto m = (*midiIt).getMessage();
            if (m.isNoteOn())
            {
                if (g->nHeld < 16) g->held[(size_t) g->nHeld++] = m.getNoteNumber();
                g->vel = m.getFloatVelocity();
                g->gate = true;
            }
            else if (m.isNoteOff())
            {
                for (int i = 0; i < g->nHeld; ++i)
                    if (g->held[(size_t) i] == m.getNoteNumber())
                    {
                        for (int k = i; k < g->nHeld - 1; ++k) g->held[(size_t) k] = g->held[(size_t) k + 1];
                        --g->nHeld;
                        break;
                    }
                g->gate = g->nHeld > 0;
            }
            else if (m.isPitchWheel())
                g->bend = (m.getPitchWheelValue() - 8192) / 8192.0f * 2.0f / 12.0f;
            else if (m.isAllNotesOff() || m.isAllSoundOff())
            {
                g->nHeld = 0;
                g->gate = false;
            }
            ++midiIt;
        }
        if (g->nHeld > 0) g->pitch = (g->held[(size_t) g->nHeld - 1] - 60) / 12.0f + g->bend;

        float outL = 0.0f, outR = 0.0f;

        for (auto& np : g->nodes)
        {
            auto& n = *np;
            float* o = &g->next[(size_t) n.outBase];
            const auto& p = n.p;

            switch (n.type)
            {
                case Type::keys:
                {
                    const float target = g->pitch + std::round (p[1]);
                    const float coeff = p[0] <= 0.0001f ? 1.0f : 1.0f - std::exp (-invSr / (p[0] * 0.25f));
                    n.glide += (target - n.glide) * coeff;
                    o[0] = n.glide;
                    o[1] = g->gate ? 1.0f : 0.0f;
                    o[2] = g->vel;
                    break;
                }
                case Type::vco:
                {
                    const float pitchCv = g->in (n, 0);
                    const float fm = g->in (n, 1);
                    double freq = 261.6256 * std::pow (2.0, pitchCv + (std::round (p[0]) + p[1] / 100.0f) / 12.0f + fm * p[3] * 2.0f);
                    freq = juce::jlimit (0.5, 20000.0, freq);
                    const double dt = freq * invSr;
                    const double t = n.phase;
                    const float sine = (float) std::sin (t * juce::MathConstants<double>::twoPi);
                    const float tri = (float) (t < 0.5 ? 4.0 * t - 1.0 : 3.0 - 4.0 * t);
                    float saw = (float) (2.0 * t - 1.0) - polyBlep (t, dt);
                    float sq = (t < 0.5 ? 1.0f : -1.0f) + polyBlep (t, dt) - polyBlep (std::fmod (t + 0.5, 1.0), dt);
                    const float w = juce::jlimit (0.0f, 3.0f, p[2]);
                    float v;
                    if (w < 1.0f)      v = sine + (tri - sine) * w;
                    else if (w < 2.0f) v = tri + (saw - tri) * (w - 1.0f);
                    else               v = saw + (sq - saw) * (w - 2.0f);
                    o[0] = v * p[4];
                    n.phase += dt;
                    if (n.phase >= 1.0) n.phase -= 1.0;
                    break;
                }
                case Type::noise:
                {
                    const float white = n.rng.nextFloat() * 2.0f - 1.0f;
                    const float a = 1.0f - p[0] * 0.97f;
                    n.lp += (white - n.lp) * a;
                    o[0] = n.lp * p[1] * (1.0f + p[0] * 2.0f);
                    break;
                }
                case Type::lfo:
                {
                    const double t = n.phase;
                    const float sine = (float) std::sin (t * juce::MathConstants<double>::twoPi);
                    const float tri = (float) (t < 0.5 ? 4.0 * t - 1.0 : 3.0 - 4.0 * t);
                    const float saw = (float) (2.0 * t - 1.0);
                    const float sq = t < 0.5 ? 1.0f : -1.0f;
                    const float w = juce::jlimit (0.0f, 3.0f, p[1]);
                    float v = w < 1.0f ? sine + (tri - sine) * w : w < 2.0f ? tri + (saw - tri) * (w - 1.0f) : saw + (sq - saw) * (w - 2.0f);
                    o[0] = v * p[2];
                    o[1] = (v * 0.5f + 0.5f) * p[2];
                    n.phase += p[0] * invSr;
                    if (n.phase >= 1.0) n.phase -= 1.0;
                    break;
                }
                case Type::env:
                {
                    const bool gateOn = g->in (n, 0) > 0.5f;
                    if (gateOn && ! n.lastGate) n.envStage = 1;          // attaque
                    if (! gateOn && n.lastGate) n.envStage = 4;          // relâchement
                    n.lastGate = gateOn;
                    switch (n.envStage)
                    {
                        case 1: n.envLevel += invSr / juce::jmax (0.0005f, p[0]); if (n.envLevel >= 1.0f) { n.envLevel = 1.0f; n.envStage = 2; } break;
                        case 2: n.envLevel += (p[2] - n.envLevel) * (1.0f - std::exp (-invSr / (p[1] * 0.3f))); if (std::abs (n.envLevel - p[2]) < 1.0e-4f) n.envStage = 3; break;
                        case 3: n.envLevel = p[2]; break;
                        case 4: n.envLevel *= std::exp (-invSr / (p[3] * 0.3f)); if (n.envLevel < 1.0e-5f) { n.envLevel = 0.0f; n.envStage = 0; } break;
                        default: break;
                    }
                    o[0] = n.envLevel;
                    o[1] = 1.0f - n.envLevel;
                    break;
                }
                case Type::vcf:
                {
                    // Filtre à variables d'état (TPT), modulable en octaves par l'entrée CV
                    const float x = g->in (n, 0);
                    const float cv = g->in (n, 1);
                    const float fc = juce::jlimit (20.0f, sr * 0.45f, p[0] * std::exp2 (cv * p[3] * 6.0f));
                    const float gg = std::tan (juce::MathConstants<float>::pi * fc * invSr);
                    const float k = 2.0f - 1.95f * p[1];
                    const float a1 = 1.0f / (1.0f + gg * (gg + k));
                    const float v3 = x - n.z2;
                    const float v1 = a1 * n.z1 + gg * a1 * v3;
                    const float v2 = n.z2 + gg * v1;
                    n.z1 = 2.0f * v1 - n.z1;
                    n.z2 = 2.0f * v2 - n.z2;
                    const int mode = (int) std::round (p[2]);
                    o[0] = mode == 0 ? v2 : mode == 1 ? v1 : x - k * v1 - v2;
                    break;
                }
                case Type::vca:
                {
                    const float cv = g->connected (n, 1) ? juce::jlimit (0.0f, 1.5f, g->in (n, 1)) : 1.0f;
                    o[0] = g->in (n, 0) * cv * p[0];
                    break;
                }
                case Type::mixer:
                    o[0] = g->in (n, 0) * p[0] + g->in (n, 1) * p[1] + g->in (n, 2) * p[2] + g->in (n, 3) * p[3];
                    break;
                case Type::drive:
                {
                    const float x = softClip (g->in (n, 0) * p[0]) / softClip (juce::jmax (1.0f, p[0] * 0.5f));
                    const float a = 0.05f + p[1] * 0.9f;
                    n.lp += (x - n.lp) * a;
                    o[0] = n.lp * p[2];
                    break;
                }
                case Type::delay:
                {
                    const float x = g->in (n, 0);
                    const float time = juce::jlimit (0.005f, 1.9f, p[0] * (1.0f + g->in (n, 1)));
                    const int size = (int) n.delayBuf.size();
                    const float rd = (float) n.delayPos - time * sr;
                    float rp = rd < 0.0f ? rd + size : rd;
                    const int i0 = (int) rp; const float fr = rp - i0;
                    const float d = n.delayBuf[(size_t) (i0 % size)] * (1.0f - fr) + n.delayBuf[(size_t) ((i0 + 1) % size)] * fr;
                    n.delayBuf[(size_t) n.delayPos] = softClip (x + d * p[1]);
                    n.delayPos = (n.delayPos + 1) % size;
                    o[0] = x * (1.0f - p[2]) + d * p[2];
                    break;
                }
                case Type::reverb:
                {
                    juce::Reverb::Parameters rp;
                    rp.roomSize = p[0]; rp.damping = p[1]; rp.wetLevel = p[2]; rp.dryLevel = 1.0f - p[2] * 0.5f; rp.width = 1.0f;
                    if (n.scopeDecim++ % 256 == 0) n.reverb->setParameters (rp);
                    float l = g->in (n, 0), r = l;
                    n.reverb->processStereo (&l, &r, 1);
                    o[0] = l; o[1] = r;
                    break;
                }
                case Type::scope:
                {
                    const float x = g->in (n, 0);
                    o[0] = x;
                    const int decim = juce::jmax (1, (int) (4.0f / p[0]));
                    if (++n.scopeDecim >= decim)
                    {
                        n.scopeDecim = 0;
                        const int pos = n.scopePos.load (std::memory_order_relaxed);
                        n.scope[(size_t) (pos & 1023)] = x;
                        n.scopePos.store ((pos + 1) & 1023, std::memory_order_relaxed);
                    }
                    break;
                }
                case Type::output:
                {
                    const float l = g->in (n, 0);
                    const float r = g->connected (n, 1) ? g->in (n, 1) : l;
                    outL += l * p[0];
                    outR += r * p[0];
                    break;
                }
                case Type::count: break;
            }
        }

        std::swap (g->cur, g->next);

        outL = softClip (outL);
        outR = softClip (outR);
        L[s] += outL;
        R[s] += outR;
        peak = juce::jmax (peak, std::abs (outL));
    }

    outLevel.store (juce::jmax (peak, outLevel.load() * 0.9f));
}
} // namespace lh::mod
