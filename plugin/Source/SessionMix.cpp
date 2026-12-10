// Mixer partagé : inserts, envois, effets (partie de Session)
#include "Session.h"

namespace lh
{
namespace
{
    juce::DynamicObject* mixOp (const char* type, int idx)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("type", type);
        o->setProperty ("idx", idx);
        return o;
    }
}

std::vector<int> Session::insertOrder() const
{
    std::vector<int> out;
    for (auto& [i, in] : inserts) if (i != 0) out.push_back (i);
    std::sort (out.begin(), out.end(), [this] (int a, int b)
    {
        const int oa = inserts.at (a).order, ob = inserts.at (b).order;
        return oa != ob ? oa < ob : a < b;
    });
    out.insert (out.begin(), 0);
    return out;
}

int Session::insertNumber (int idx) const
{
    const auto o = insertOrder();
    for (size_t k = 0; k < o.size(); ++k)
        if (o[k] == idx) return (int) k;
    return 0;
}

int Session::addInsert()
{
    for (int i = 1; i < kMaxInserts; ++i)
        if (inserts.count (i) == 0)
        {
            auto in = Insert::makeDefault (i);
            int ord = 0;
            for (auto& [k, x] : inserts) ord = juce::jmax (ord, x.order + 1);
            in.order = ord;
            setInsert (i, in);
            return i;
        }
    return -1;
}

void Session::setInsert (int idx, const Insert& props)
{
    if (! juce::isPositiveAndBelow (idx, kMaxInserts)) return;
    auto* o = mixOp ("mix_set", idx);
    o->setProperty ("ins", props.propsToVar());
    submit (juce::var (o));
}

void Session::deleteInsert (int idx)
{
    if (idx <= 0 || inserts.count (idx) == 0) return;
    submit (juce::var (mixOp ("mix_del", idx)));
}

void Session::setFx (int idx, int slot, const FxSlot* fx)
{
    if (! juce::isPositiveAndBelow (idx, kMaxInserts) || ! juce::isPositiveAndBelow (slot, kFxSlots)) return;
    auto* o = mixOp ("mfx_set", idx);
    o->setProperty ("slot", slot);
    if (fx != nullptr && fx->used)
    {
        auto f = *fx;
        f.params.clear();
        f.by = myId;
        o->setProperty ("fx", f.toVar());
    }
    submit (juce::var (o));
}

void Session::setFxState (int idx, int slot, const juce::String& state)
{
    auto* o = mixOp ("mfx_state", idx);
    o->setProperty ("slot", slot);
    o->setProperty ("state", state);
    submit (juce::var (o));
}

void Session::setFxParam (int idx, int slot, int param, float value)
{
    auto* o = mixOp ("mfx_param", idx);
    o->setProperty ("slot", slot);
    o->setProperty ("p", param);
    o->setProperty ("v", value);
    submit (juce::var (o));
}

void Session::setFxOpt (int idx, int slot, bool on, float mix)
{
    auto* o = mixOp ("mfx_opt", idx);
    o->setProperty ("slot", slot);
    o->setProperty ("on", on);
    o->setProperty ("mix", juce::jlimit (0.0f, 1.0f, mix));
    submit (juce::var (o));
}

bool Session::wouldLoop (int from, int to) const
{
    if (from == to) return true;
    if (from == 0) return true;                       // le Master ne renvoie nulle part
    // Le signal de 'to' revient-il à 'from' ?
    std::vector<int> stack { to };
    std::set<int> seen;
    while (! stack.empty())
    {
        const int x = stack.back();
        stack.pop_back();
        if (x == from) return true;
        if (! seen.insert (x).second) continue;
        if (auto* in = findInsert (x))
            for (auto& [t, s] : in->sends) stack.push_back (t);
    }
    return false;
}

void Session::toggleInsertSolo (int idx, bool exclusive)
{
    if (soloInserts.count (idx) > 0) soloInserts.erase (idx);
    else
    {
        if (exclusive) soloInserts.clear();
        soloInserts.insert (idx);
    }
    notifyMix ({});
}

bool Session::applyMix (const juce::var& op, bool local)
{
    const auto type = op.getProperty ("type", "").toString();
    if (! type.startsWith ("mix_") && ! type.startsWith ("mfx_")) return false;
    const int idx = (int) op.getProperty ("idx", -1);
    if (! juce::isPositiveAndBelow (idx, kMaxInserts)) return true;

    MixChange c;
    c.idx = idx;
    c.local = local;
    if (type == "mix_del")
    {
        if (idx == 0) return true;
        inserts.erase (idx);
        for (auto& [i, in] : inserts) in.sends.erase (idx);
        soloInserts.erase (idx);
        c.kind = MixChange::reset;
        notifyMix (c);
        return true;
    }

    auto it = inserts.find (idx);
    if (it == inserts.end()) it = inserts.emplace (idx, Insert::makeDefault (idx)).first;
    auto& in = it->second;
    const int slot = (int) op.getProperty ("slot", -1);
    c.slot = slot;
    const bool slotOk = juce::isPositiveAndBelow (slot, kFxSlots);

    if (type == "mix_set")
    {
        in.propsFromVar (op.getProperty ("ins", juce::var()));
        if (idx == 0) in.sends.clear();
        for (auto s = in.sends.begin(); s != in.sends.end();)            // pas de boucle, pas de lien vers un insert disparu
            s = (s->first == idx || (s->first != 0 && inserts.count (s->first) == 0)) ? in.sends.erase (s) : std::next (s);
        c.kind = MixChange::props;
    }
    else if (type == "mfx_set" && slotOk)
    {
        in.fx[(size_t) slot] = FxSlot::fromVar (op.getProperty ("fx", juce::var()));
        c.kind = MixChange::fx;
    }
    else if (type == "mfx_state" && slotOk)
    {
        auto& f = in.fx[(size_t) slot];
        if (! f.used) return true;
        f.state = op.getProperty ("state", "").toString();
        f.params.clear();
        c.kind = MixChange::fxState;
    }
    else if (type == "mfx_param" && slotOk)
    {
        auto& f = in.fx[(size_t) slot];
        if (! f.used) return true;
        c.param = (int) op.getProperty ("p", -1);
        c.value = (float) (double) op.getProperty ("v", 0.0);
        f.params[c.param] = c.value;
        c.kind = MixChange::fxParam;
    }
    else if (type == "mfx_opt" && slotOk)
    {
        auto& f = in.fx[(size_t) slot];
        if (! f.used) return true;
        f.on = (bool) op.getProperty ("on", true);
        f.mix = juce::jlimit (0.0f, 1.0f, (float) (double) op.getProperty ("mix", 1.0));
        c.kind = MixChange::props;
    }
    else
        return true;

    notifyMix (c);
    return true;
}

void Session::notifyMix (const MixChange& c)
{
    ++mixRev;
    for (auto* l : juce::Array<MixListener*> (mixListeners))
        if (mixListeners.contains (l))
            l->mixChanged (c);
    if (c.kind != MixChange::fxParam) sendChangeMessage();
}

juce::var Session::mixerToVar() const
{
    auto* o = new juce::DynamicObject();
    for (auto& [i, in] : inserts) o->setProperty (juce::String (i), in.toVar());
    return juce::var (o);
}

bool Session::isMixerEmpty() const
{
    if (inserts.size() != 1) return false;
    auto& m = inserts.begin()->second;
    return m.usedFx() == 0 && std::abs (m.vol - 0.8f) < 1.0e-4f && std::abs (m.pan) < 1.0e-4f && ! m.muted;
}

void Session::loadMixerFromVar (const juce::var& mixer)
{
    inserts.clear();
    if (auto* o = mixer.getDynamicObject())
        for (auto& prop : o->getProperties())
        {
            const int i = prop.name.toString().getIntValue();
            if (juce::isPositiveAndBelow (i, kMaxInserts)) inserts[i] = Insert::fromVar (i, prop.value);
        }
    if (inserts.count (0) == 0) inserts[0] = Insert::makeDefault (0);
    inserts[0].sends.clear();
    for (auto s = soloInserts.begin(); s != soloInserts.end();)
        s = inserts.count (*s) == 0 ? soloInserts.erase (s) : std::next (s);
}

void Session::publishMixer()
{
    for (auto& [i, in] : inserts)
    {
        auto* o = mixOp ("mix_set", i);
        o->setProperty ("ins", in.propsToVar());
        sendOp (juce::var (o));
        for (int s = 0; s < kFxSlots; ++s)
            if (in.fx[(size_t) s].used)
            {
                auto* f = mixOp ("mfx_set", i);
                f->setProperty ("slot", s);
                f->setProperty ("fx", in.fx[(size_t) s].toVar());
                sendOp (juce::var (f));
            }
    }
}

void Session::loadMixer (const juce::var& mixer)
{
    // Supprime ce qui n'est plus là, puis envoie le nouveau mixer à toute la room
    std::set<int> keep;
    if (auto* o = mixer.getDynamicObject())
        for (auto& prop : o->getProperties()) keep.insert (prop.name.toString().getIntValue());
    for (auto& [i, in] : std::map<int, Insert> (inserts))
        if (i != 0 && keep.count (i) == 0) deleteInsert (i);

    std::map<int, Insert> next;
    if (auto* o = mixer.getDynamicObject())
        for (auto& prop : o->getProperties())
        {
            const int i = prop.name.toString().getIntValue();
            if (juce::isPositiveAndBelow (i, kMaxInserts)) next[i] = Insert::fromVar (i, prop.value);
        }
    if (next.count (0) == 0) next[0] = Insert::makeDefault (0);
    // d'abord tous les inserts (les envois visent des inserts qui doivent exister), puis leurs effets
    for (auto& [i, in] : next)
    {
        auto bare = in;
        bare.sends.clear();
        setInsert (i, bare);
    }
    for (auto& [i, in] : next)
    {
        setInsert (i, in);
        for (int s = 0; s < kFxSlots; ++s)
        {
            auto& f = in.fx[(size_t) s];
            if (f.used || (findInsert (i) != nullptr && findInsert (i)->fx[(size_t) s].used))
            {
                auto* o = mixOp ("mfx_set", i);
                o->setProperty ("slot", s);
                if (f.used) o->setProperty ("fx", f.toVar());
                submit (juce::var (o));
            }
        }
    }
}
} // namespace lh
