#include "MixerEngine.h"
#include "PluginWindow.h"

namespace lh
{
struct MixerEngine::ParamWatcher final : public juce::AudioProcessorParameter::Listener
{
    ParamWatcher (MixerEngine& o, int i, int s) : owner (o), idx (i), slot (s) {}
    void parameterValueChanged (int index, float value) override { owner.hostedParamChanged (idx, slot, index, value); }
    void parameterGestureChanged (int, bool) override {}
    MixerEngine& owner;
    int idx, slot;
};

MixerEngine::MixerEngine (Session& s, PluginLibrary& lib) : session (s), library (lib)
{
    for (auto& g : lastGate) g = 1.0f;
    lastL.fill (1.0f);
    lastR.fill (1.0f);
    noMidi.ensureSize (16);
    plan = std::make_unique<Plan>();
    session.addMixListener (this);
    syncAll();
}

MixerEngine::~MixerEngine()
{
    session.removeMixListener (this);
    {
        const juce::ScopedLock sl (audioLock);
        plan = std::make_unique<Plan>();
    }
    for (auto& [idx, strip] : strips)
        for (int s = 0; s < kFxSlots; ++s) clearSlot (idx, s);
}

//==============================================================================
void MixerEngine::prepare (double sampleRate, int blockSize)
{
    const juce::ScopedLock sl (audioLock);
    sr = sampleRate;
    block = juce::jmax (blockSize, 64);
    fxBuf.setSize (32, juce::jmax (block, 4096));
    dryBuf.setSize (2, juce::jmax (block, 4096));
    for (auto& b : buses) b.setSize (4, juce::jmax (block, 4096));
    for (auto& [idx, strip] : strips)
        for (auto& f : strip)
            if (f.instance != nullptr) f.instance->prepareToPlay (sr, block);
}

void MixerEngine::release()
{
    const juce::ScopedLock sl (audioLock);
    for (auto& [idx, strip] : strips)
        for (auto& f : strip)
            if (f.instance != nullptr) f.instance->releaseResources();
}

void MixerEngine::begin (int n)
{
    for (size_t i = 0; i < plan->nodes.size() && i < buses.size(); ++i)
    {
        auto& b = buses[i];
        if (b.getNumSamples() < n) b.setSize (4, n, false, false, true);
        b.clear (0, n);
    }
}

juce::AudioBuffer<float>& MixerEngine::input (int idx)
{
    int bus = juce::isPositiveAndBelow (idx, kMaxInserts) ? plan->busOf[(size_t) idx] : -1;
    if (bus < 0 || bus >= (int) buses.size()) bus = plan->busOf[0];
    if (bus < 0 || bus >= (int) buses.size()) { fxBuf.clear(); return fxBuf; }
    return buses[(size_t) bus];
}

void MixerEngine::finish (juce::AudioBuffer<float>& out, int n, juce::AudioPlayHead* head)
{
    out.clear (0, n);
    if (fxBuf.getNumSamples() < n) fxBuf.setSize (fxBuf.getNumChannels(), n, false, false, true);
    if (dryBuf.getNumSamples() < n) dryBuf.setSize (2, n, false, false, true);

    for (auto& node : plan->nodes)
    {
        if (node.bus >= (int) buses.size()) continue;
        auto& b = buses[(size_t) node.bus];

        // 1) Effets, dans l'ordre de la chaîne
        for (auto& f : node.fx)
        {
            if (! f.on || f.inst == nullptr) continue;
            const bool wetDry = f.mix < 0.999f;
            if (wetDry) { dryBuf.copyFrom (0, 0, b, 0, 0, n); dryBuf.copyFrom (1, 0, b, 1, 0, n); }
            const int ch = juce::jlimit (2, fxBuf.getNumChannels(), f.chans);
            for (int c = 0; c < ch; ++c)
            {
                if (c < 2) fxBuf.copyFrom (c, 0, b, c, 0, n);
                else if (c < 4 && f.sidechain) fxBuf.copyFrom (c, 0, b, c, 0, n);   // entrée sidechain
                else fxBuf.clear (c, 0, n);
            }
            juce::AudioBuffer<float> view (fxBuf.getArrayOfWritePointers(), ch, n);
            f.inst->setPlayHead (head);
            noMidi.clear();
            f.inst->processBlock (view, noMidi);
            for (int c = 0; c < 2; ++c)
            {
                if (wetDry)
                {
                    b.copyFrom (c, 0, dryBuf, c, 0, n);
                    b.applyGain (c, 0, n, 1.0f - f.mix);
                    b.addFrom (c, 0, fxBuf, c, 0, n, f.mix);
                }
                else b.copyFrom (c, 0, fxBuf, c, 0, n);
            }
        }

        const auto i = (size_t) node.idx;
        // 2) Polarité, gauche / droite, séparation stéréo, EQ de l'insert
        if (node.phase) { b.applyGain (0, 0, n, -1.0f); b.applyGain (1, 0, n, -1.0f); }
        if (node.swapLR)
        {
            dryBuf.copyFrom (0, 0, b, 0, 0, n);
            b.copyFrom (0, 0, b, 1, 0, n);
            b.copyFrom (1, 0, dryBuf, 0, 0, n);
        }
        if (std::abs (node.sep) > 1.0e-3f)
        {
            auto* L = b.getWritePointer (0);
            auto* R = b.getWritePointer (1);
            const float w = 1.0f + node.sep;
            for (int k = 0; k < n; ++k)
            {
                const float m = (L[k] + R[k]) * 0.5f, sd = (L[k] - R[k]) * 0.5f * w;
                L[k] = m + sd;
                R[k] = m - sd;
            }
        }
        auto& z = eqState[i];
        if (node.eqOn)
        {
            if (node.coefRate != sr)
            {
                for (int band = 0; band < 3; ++band)
                {
                    const auto& e = node.eq[(size_t) band];
                    const double f = juce::jlimit (20.0, sr * 0.45, (double) e.freq);
                    const float gf = juce::Decibels::decibelsToGain (e.gain);
                    const auto c = band == 0 ? juce::IIRCoefficients::makeLowShelf (sr, f, e.q, gf)
                                 : band == 1 ? juce::IIRCoefficients::makePeakFilter (sr, f, e.q, gf)
                                             : juce::IIRCoefficients::makeHighShelf (sr, f, e.q, gf);
                    for (int k = 0; k < 5; ++k) node.coef[(size_t) band][(size_t) k] = c.coefficients[k];
                }
                node.coefRate = sr;
            }
            for (int band = 0; band < 3; ++band)
            {
                if (std::abs (node.eq[(size_t) band].gain) <= 0.01f) continue;
                const auto& c = node.coef[(size_t) band];
                for (int ch = 0; ch < 2; ++ch)
                {
                    float& z1 = z[(size_t) (band * 4 + ch * 2)];
                    float& z2 = z[(size_t) (band * 4 + ch * 2 + 1)];
                    auto* d = b.getWritePointer (ch);
                    for (int k = 0; k < n; ++k)
                    {
                        const float x = d[k], y = c[0] * x + z1;
                        z1 = c[1] * x - c[3] * y + z2;
                        z2 = c[2] * x - c[4] * y;
                        d[k] = y;
                    }
                    if (! std::isfinite (z1) || ! std::isfinite (z2)) z1 = z2 = 0.0f;
                }
            }
        }
        else z.fill (0.0f);

        // 3) Fader, pan, mute / solo (lissés)
        const float gate = node.audible ? 1.0f : 0.0f;
        const float tl = node.gainL * gate, tr = node.gainR * gate;
        b.applyGainRamp (0, 0, n, lastL[i], tl);
        b.applyGainRamp (1, 0, n, lastR[i], tr);
        lastL[i] = tl;
        lastR[i] = tr;

        // 4) Crêtes
        const float pl = b.getMagnitude (0, 0, n), pr = b.getMagnitude (1, 0, n);
        if (pl > peakL[i].load()) peakL[i] = pl;
        if (pr > peakR[i].load()) peakR[i] = pr;
        if (pl > 1.0f || pr > 1.0f) clip[i] = true;

        // 5) Envois (le Master, lui, sort)
        if (node.idx == 0)
        {
            out.copyFrom (0, 0, b, 0, 0, n);
            out.copyFrom (1, 0, b, 1, 0, n);
            continue;
        }
        for (auto& s : node.sends)
        {
            if (s.toBus < 0 || s.toBus >= (int) buses.size()) continue;
            auto& dst = buses[(size_t) s.toBus];
            const int off = s.sidechain ? 2 : 0;
            dst.addFrom (off, 0, b, 0, 0, n, s.gain);
            dst.addFrom (off + 1, 0, b, 1, 0, n, s.gain);
        }
    }
}

float MixerEngine::takePeak (int idx, int ch)
{
    if (! juce::isPositiveAndBelow (idx, kMaxInserts)) return 0.0f;
    return (ch == 0 ? peakL : peakR)[(size_t) idx].exchange (0.0f);
}

//==============================================================================
void MixerEngine::rebuildPlan()
{
    auto next = std::make_unique<Plan>();
    const auto& ins = session.getInserts();

    // Ordre de traitement : chaque insert avant ceux qui reçoivent son signal ; le Master à la fin
    std::map<int, int> indeg;
    for (auto& [i, in] : ins) indeg[i] += 0;
    for (auto& [i, in] : ins)
        for (auto& [t, s] : in.sends)
            if (t != i && ins.count (t) > 0) ++indeg[t];
    std::vector<int> order, ready;
    for (auto& [i, d] : indeg) if (d == 0 && i != 0) ready.push_back (i);
    std::set<int> placed;
    while (! ready.empty())
    {
        std::sort (ready.begin(), ready.end(), std::greater<int>());
        const int x = ready.back();
        ready.pop_back();
        order.push_back (x);
        placed.insert (x);
        for (auto& [t, s] : ins.at (x).sends)
            if (t != 0 && t != x && ins.count (t) > 0 && --indeg[t] == 0) ready.push_back (t);
    }
    for (auto& [i, in] : ins) if (i != 0 && placed.count (i) == 0) order.push_back (i);   // boucle (ne devrait pas arriver)
    order.push_back (0);
    for (size_t p = 0; p < order.size(); ++p) next->busOf[(size_t) order[p]] = (int) p;

    // Solo : l'insert, ce qui l'alimente et le chemin jusqu'au Master
    std::set<int> audible;
    const auto& solo = session.getSoloInserts();
    if (! solo.empty())
    {
        std::vector<int> stack (solo.begin(), solo.end());
        while (! stack.empty())                           // en aval
        {
            const int x = stack.back(); stack.pop_back();
            if (! audible.insert (x).second) continue;
            if (auto* in = session.findInsert (x)) for (auto& [t, s] : in->sends) stack.push_back (t);
        }
        bool grew = true;
        std::set<int> up (solo.begin(), solo.end());
        while (grew)                                      // en amont
        {
            grew = false;
            for (auto& [i, in] : ins)
                if (up.count (i) == 0)
                    for (auto& [t, s] : in.sends)
                        if (up.count (t) > 0) { up.insert (i); grew = true; break; }
        }
        audible.insert (up.begin(), up.end());
        audible.insert (0);
    }

    for (size_t p = 0; p < order.size(); ++p)
    {
        const int i = order[p];
        auto& in = ins.at (i);
        Node node;
        node.idx = i;
        node.bus = (int) p;
        const float g = faderGain (in.vol);
        node.gainL = g * std::cos ((in.pan + 1.0f) * juce::MathConstants<float>::pi * 0.25f) * 1.41421356f;
        node.gainR = g * std::sin ((in.pan + 1.0f) * juce::MathConstants<float>::pi * 0.25f) * 1.41421356f;
        node.audible = ! in.muted && (solo.empty() || audible.count (i) > 0);
        node.sep = in.sep;
        node.swapLR = in.swapLR;
        node.phase = in.phase;
        node.eq = in.eq;
        node.eqOn = in.eqActive();
        if (auto it = strips.find (i); it != strips.end())
            for (int pos = 0; pos < kFxSlots; ++pos)
            {
                const int s = in.chain[(size_t) pos];
                auto& live = it->second[(size_t) s];
                auto& fx = in.fx[(size_t) s];
                if (! fx.used || live.instance == nullptr) continue;
                FxRef r;
                r.inst = live.instance.get();
                r.on = fx.on;
                r.mix = fx.mix;
                r.chans = juce::jmax (2, juce::jmax (r.inst->getTotalNumInputChannels(), r.inst->getTotalNumOutputChannels()));
                r.sidechain = r.inst->getTotalNumInputChannels() > 2;
                node.fx.push_back (r);
            }
        if (i != 0)
            for (auto& [t, s] : in.sends)
            {
                const int bus = next->busOf[(size_t) t];
                if (bus <= (int) p) continue;            // jamais en arrière (pas de boucle)
                node.sends.push_back ({ bus, faderGain (s.level), s.sidechain });
            }
        next->nodes.push_back (std::move (node));
    }

    std::unique_ptr<Plan> old;
    {
        const juce::ScopedLock sl (audioLock);
        while (buses.size() < next->nodes.size())
        {
            buses.emplace_back (4, juce::jmax (block, 4096));
            buses.back().clear();
        }
        old = std::exchange (plan, std::move (next));
    }
}

//==============================================================================
MixerEngine::LiveFx* MixerEngine::liveAt (int idx, int slot)
{
    if (! juce::isPositiveAndBelow (slot, kFxSlots)) return nullptr;
    auto it = strips.find (idx);
    return it != strips.end() ? &it->second[(size_t) slot] : nullptr;
}

const MixerEngine::LiveFx* MixerEngine::liveAt (int idx, int slot) const
{
    if (! juce::isPositiveAndBelow (slot, kFxSlots)) return nullptr;
    auto it = strips.find (idx);
    return it != strips.end() ? &it->second[(size_t) slot] : nullptr;
}

void MixerEngine::clearSlot (int idx, int slot)
{
    auto* f = liveAt (idx, slot);
    if (f == nullptr) return;
    f->window.reset();
    std::unique_ptr<juce::AudioPluginInstance> old;
    {
        const juce::ScopedLock sl (audioLock);
        for (auto& n : plan->nodes)                       // le thread audio ne doit plus le voir
            n.fx.erase (std::remove_if (n.fx.begin(), n.fx.end(), [&] (const FxRef& r) { return r.inst == f->instance.get(); }), n.fx.end());
        old = std::move (f->instance);
    }
    if (old != nullptr)
    {
        if (f->watcher != nullptr) for (auto* p : old->getParameters()) p->removeListener (f->watcher.get());
        if (f->stateWatch != nullptr) old->removeListener (f->stateWatch.get());
    }
    f->watcher.reset();
    f->stateWatch.reset();
    f->missing = f->pending = false;
    old.reset();
}

void MixerEngine::installInstance (int idx, int slot, std::unique_ptr<juce::AudioPluginInstance> inst)
{
    clearSlot (idx, slot);
    auto& f = strips[idx][(size_t) slot];
    inst->enableAllBuses();
    inst->prepareToPlay (sr, block);
    f.watcher = std::make_unique<ParamWatcher> (*this, idx, slot);
    for (auto* p : inst->getParameters()) p->addListener (f.watcher.get());
    f.stateWatch = std::make_unique<StateWatcher>();
    inst->addListener (f.stateWatch.get());
    f.quietUntil = juce::Time::getMillisecondCounter() + 2000;
    const juce::ScopedLock sl (audioLock);
    f.instance = std::move (inst);
}

void MixerEngine::rebuildSlot (int idx, int slot)
{
    auto* in = session.findInsert (idx);
    if (in == nullptr || ! in->fx[(size_t) slot].used) { clearSlot (idx, slot); return; }
    auto& fx = in->fx[(size_t) slot];
    juce::PluginDescription desc;
    juce::String err;
    std::unique_ptr<juce::AudioPluginInstance> inst;
    if (library.findMatch (fx.plugin, desc)) inst = library.create (desc, sr, block, err);
    if (inst == nullptr)
    {
        clearSlot (idx, slot);
        strips[idx][(size_t) slot].missing = true;
        return;
    }
    juce::MemoryBlock mb;
    if (fx.state.isNotEmpty() && mb.fromBase64Encoding (fx.state))
        inst->setStateInformation (mb.getData(), (int) mb.getSize());
    auto params = inst->getParameters();
    for (auto& [p, v] : fx.params)
        if (juce::isPositiveAndBelow (p, params.size())) params[p]->setValue (v);
    installInstance (idx, slot, std::move (inst));
}

void MixerEngine::syncAll()
{
    // Effets à charger / à retirer pour coller au mixer de la room
    toLoad.clear();
    std::vector<int> gone;
    for (auto& [idx, strip] : strips)
        if (session.findInsert (idx) == nullptr) gone.push_back (idx);
    for (int idx : gone)
    {
        for (int s = 0; s < kFxSlots; ++s) clearSlot (idx, s);
        strips.erase (idx);
    }
    for (auto& [idx, in] : session.getInserts())
        for (int s = 0; s < kFxSlots; ++s)
        {
            auto& f = strips[idx][(size_t) s];
            if (! in.fx[(size_t) s].used) { if (f.instance != nullptr || f.missing) clearSlot (idx, s); continue; }
            if (f.instance == nullptr && ! f.missing) { f.pending = true; toLoad.push_back ({ idx, s }); }
        }
    rebuildPlan();
}

void MixerEngine::mixChanged (const MixChange& c)
{
    if (selfOrigin && c.kind != MixChange::props && c.kind != MixChange::reset)
    {
        if (c.kind == MixChange::fx) rebuildPlan();
        return;                                          // déjà appliqué ici
    }
    switch (c.kind)
    {
        case MixChange::reset:
            syncAll();
            return;
        case MixChange::props:
            rebuildPlan();
            return;
        case MixChange::fx:
        {
            auto* in = session.findInsert (c.idx);
            if (in == nullptr || ! in->fx[(size_t) c.slot].used) clearSlot (c.idx, c.slot);
            else
            {
                auto& f = strips[c.idx][(size_t) c.slot];
                clearSlot (c.idx, c.slot);
                f.pending = true;
                toLoad.push_back ({ c.idx, c.slot });
            }
            rebuildPlan();
            return;
        }
        case MixChange::fxState:
            if (auto* f = liveAt (c.idx, c.slot); f != nullptr && f->instance != nullptr)
                if (auto* in = session.findInsert (c.idx))
                {
                    juce::MemoryBlock mb;
                    if (mb.fromBase64Encoding (in->fx[(size_t) c.slot].state))
                    {
                        const juce::ScopedValueSetter<bool> g (applyingRemote, true);
                        f->instance->setStateInformation (mb.getData(), (int) mb.getSize());
                        f->quietUntil = juce::Time::getMillisecondCounter() + 2000;
                    }
                }
            return;
        case MixChange::fxParam:
            applyRemoteParam (c.idx, c.slot, c.param, c.value);
            return;
    }
}

void MixerEngine::applyRemoteParam (int idx, int slot, int param, float value)
{
    auto* f = liveAt (idx, slot);
    if (f == nullptr || f->instance == nullptr) return;
    auto params = f->instance->getParameters();
    if (! juce::isPositiveAndBelow (param, params.size())) return;
    const juce::ScopedValueSetter<bool> g (applyingRemote, true);
    params[param]->setValueNotifyingHost (value);
}

void MixerEngine::hostedParamChanged (int idx, int slot, int param, float value)
{
    if (applyingRemote && juce::MessageManager::existsAndIsCurrentThread()) return;
    const juce::ScopedLock sl (paramLock);
    paramOut[{ idx, slot, param }] = value;
}

juce::String MixerEngine::stateOf (const juce::AudioPluginInstance& inst) const
{
    juce::MemoryBlock mb;
    const_cast<juce::AudioPluginInstance&> (inst).getStateInformation (mb);
    return mb.toBase64Encoding();
}

void MixerEngine::tick()
{
    // Un effet à la fois : charger un gros plugin ne fige pas FL trop longtemps
    if (! toLoad.empty())
    {
        const auto [idx, slot] = toLoad.front();
        toLoad.erase (toLoad.begin());
        rebuildSlot (idx, slot);
        rebuildPlan();
        session.sendChangeMessage();
    }

    // Boutons tournés dans la fenêtre d'un effet -> la room
    std::map<std::tuple<int, int, int>, float> out;
    {
        const juce::ScopedLock sl (paramLock);
        out.swap (paramOut);
    }
    for (auto& kv : out)
    {
        const auto& k = kv.first;
        const float v = kv.second;
        fromHere ([&] { session.setFxParam (std::get<0> (k), std::get<1> (k), std::get<2> (k), v); });
    }

    // Preset chargé dans un effet : état complet
    const auto now = juce::Time::getMillisecondCounter();
    for (auto& [idx, strip] : strips)
        for (int s = 0; s < kFxSlots; ++s)
        {
            auto& f = strip[(size_t) s];
            if (f.stateWatch == nullptr || ! f.stateWatch->dirty.load() || now - f.lastPush < 500) continue;
            f.stateWatch->dirty = false;
            if (now < f.quietUntil) continue;
            f.lastPush = now;
            pushState (idx, s);
        }
}

bool MixerEngine::loadFx (int idx, int slot, const juce::PluginDescription& desc, juce::String& error)
{
    if (session.findInsert (idx) == nullptr || ! juce::isPositiveAndBelow (slot, kFxSlots)) { error = "Insert introuvable"; return false; }
    auto inst = library.create (desc, sr, block, error);
    if (inst == nullptr) return false;
    installInstance (idx, slot, std::move (inst));
    auto* f = liveAt (idx, slot);
    FxSlot fx;
    fx.used = true;
    fx.plugin = PluginLibrary::describe (desc);
    fx.state = stateOf (*f->instance);
    fromHere ([&] { session.setFx (idx, slot, &fx); });
    rebuildPlan();
    return true;
}

void MixerEngine::removeFx (int idx, int slot)
{
    clearSlot (idx, slot);
    fromHere ([&] { session.setFx (idx, slot, nullptr); });
    rebuildPlan();
}

void MixerEngine::moveFx (int idx, int fromPos, int toPos)
{
    auto* in = session.findInsert (idx);
    if (in == nullptr || ! juce::isPositiveAndBelow (fromPos, kFxSlots) || ! juce::isPositiveAndBelow (toPos, kFxSlots) || fromPos == toPos) return;
    auto next = *in;
    std::vector<int> c (next.chain.begin(), next.chain.end());
    const int x = c[(size_t) fromPos];
    c.erase (c.begin() + fromPos);
    c.insert (c.begin() + toPos, x);
    for (int i = 0; i < kFxSlots; ++i) next.chain[(size_t) i] = c[(size_t) i];
    session.setInsert (idx, next);
}

void MixerEngine::openFx (int idx, int slot)
{
    auto* f = liveAt (idx, slot);
    if (f == nullptr || f->instance == nullptr) return;
    if (f->window != nullptr) { f->window->toFront (true); return; }
    const auto* in = session.findInsert (idx);
    const auto title = (in != nullptr ? in->name : juce::String ("Insert")) + juce::String::fromUTF8 (" · ") + f->instance->getName();
    f->window = std::make_unique<HostedPluginWindow> (*f->instance, title, [this, idx, slot]
    {
        if (auto* x = liveAt (idx, slot)) x->window.reset();
        pushState (idx, slot);                            // à la fermeture : état complet (presets…)
    });
    session.setPresence ("Mixer " + title, {}, false, 0, 0);
}

void MixerEngine::pushState (int idx, int slot)
{
    auto* f = liveAt (idx, slot);
    if (f == nullptr || f->instance == nullptr) return;
    const auto st = stateOf (*f->instance);
    fromHere ([&] { session.setFxState (idx, slot, st); });
}

MixerEngine::FxStatus MixerEngine::status (int idx, int slot) const
{
    auto* in = session.findInsert (idx);
    if (in == nullptr || ! juce::isPositiveAndBelow (slot, kFxSlots) || ! in->fx[(size_t) slot].used) return FxStatus::empty;
    auto* f = liveAt (idx, slot);
    if (f == nullptr) return FxStatus::loading;
    if (f->instance != nullptr) return FxStatus::local;
    if (f->missing) return FxStatus::missing;
    return FxStatus::loading;
}

juce::AudioPluginInstance* MixerEngine::instance (int idx, int slot) const
{
    auto* f = liveAt (idx, slot);
    return f != nullptr ? f->instance.get() : nullptr;
}

void MixerEngine::captureStates (juce::var& mixerVar) const
{
    auto* o = mixerVar.getDynamicObject();
    if (o == nullptr) return;
    for (auto& [idx, strip] : strips)
    {
        auto insVar = o->getProperty (juce::String (idx));
        auto* fxObj = insVar.getProperty ("fx", juce::var()).getDynamicObject();
        if (fxObj == nullptr) continue;
        for (int s = 0; s < kFxSlots; ++s)
            if (strip[(size_t) s].instance != nullptr)
            {
                auto f = fxObj->getProperty (juce::String (s));
                if (auto* fo = f.getDynamicObject())
                {
                    fo->setProperty ("state", stateOf (*strip[(size_t) s].instance));
                    fo->removeProperty ("params");
                }
            }
    }
}
} // namespace lh
