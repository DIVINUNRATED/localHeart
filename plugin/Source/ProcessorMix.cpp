// Actions du mixer faites par l'utilisateur, avec annulation (Ctrl+Z) et partage avec la room
#include "PluginProcessor.h"

namespace
{
juce::DynamicObject* op (const char* type, int idx)
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("type", type);
    o->setProperty ("idx", idx);
    return o;
}

juce::var setOp (int idx, const lh::Insert& in)
{
    auto* o = op ("mix_set", idx);
    o->setProperty ("ins", in.propsToVar());
    return juce::var (o);
}

juce::var delOp (int idx) { return juce::var (op ("mix_del", idx)); }

juce::var fxOp (int idx, int slot, const lh::FxSlot& fx)
{
    auto* o = op ("mfx_set", idx);
    o->setProperty ("slot", slot);
    if (fx.used)
    {
        auto f = fx;
        f.params.clear();
        o->setProperty ("fx", f.toVar());
    }
    return juce::var (o);
}

juce::var optOp (int idx, int slot, bool on, float mix)
{
    auto* o = op ("mfx_opt", idx);
    o->setProperty ("slot", slot);
    o->setProperty ("on", on);
    o->setProperty ("mix", mix);
    return juce::var (o);
}

juce::var chanOp (const lh::Track& t, int ins)
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("type", "chan_set");
    o->setProperty ("track", t.id);
    o->setProperty ("vol", t.chVol);
    o->setProperty ("pan", t.chPan);
    o->setProperty ("pitch", t.chPitch);
    o->setProperty ("ins", ins);
    return juce::var (o);
}
} // namespace

/** Effet tel qu'il est maintenant (avec l'état du plugin chargé ici) : pour pouvoir le remettre */
static lh::FxSlot fxNow (lh::Session& s, lh::MixerEngine& m, int idx, int slot)
{
    auto* in = s.findInsert (idx);
    if (in == nullptr) return {};
    auto fx = in->fx[(size_t) slot];
    if (auto* inst = m.instance (idx, slot); inst != nullptr && fx.used)
    {
        juce::MemoryBlock mb;
        inst->getStateInformation (mb);
        fx.state = mb.toBase64Encoding();
    }
    return fx;
}

int LocalHeartProcessor::mixAddInsert()
{
    const int idx = session->addInsert();
    if (auto* in = session->findInsert (idx))
        record ("M|" + juce::String (idx), delOp (idx), setOp (idx, *in));
    return idx;
}

void LocalHeartProcessor::mixSetInsert (int idx, const lh::Insert& next)
{
    auto* in = session->findInsert (idx);
    if (in == nullptr) return;
    record ("M|" + juce::String (idx), setOp (idx, *in), setOp (idx, next));
    session->setInsert (idx, next);
}

void LocalHeartProcessor::mixDeleteInsert (int idx)
{
    auto* in = session->findInsert (idx);
    if (in == nullptr || idx == 0) return;
    beginEdit();
    // Les pistes qui y allaient repartent au Master ; les envois vers lui disparaissent
    for (auto& [id, t] : session->getTracks())
        if (t.insert == idx)
        {
            record ("I|" + id, chanOp (t, idx), chanOp (t, 0));
            session->submit (chanOp (t, 0));
        }
    for (auto& [i, other] : session->getInserts())
        if (other.sends.count (idx) > 0)
        {
            auto next = other;
            next.sends.erase (idx);
            record ("M|" + juce::String (i), setOp (i, other), setOp (i, next));
        }
    // Annuler remet l'insert, puis ses effets (avec leurs réglages)
    const auto copy = *in;
    for (int s = 0; s < lh::kFxSlots; ++s)
        if (copy.fx[(size_t) s].used)
            record ("F|" + juce::String (idx) + "|" + juce::String (s), fxOp (idx, s, fxNow (*session, *mixer, idx, s)), fxOp (idx, s, {}));
    record ("M|" + juce::String (idx), setOp (idx, copy), delOp (idx));
    session->deleteInsert (idx);
    endEdit();
}

bool LocalHeartProcessor::mixLoadFx (int idx, int slot, const juce::PluginDescription& d, juce::String& error)
{
    const auto before = fxNow (*session, *mixer, idx, slot);
    if (! mixer->loadFx (idx, slot, d, error)) return false;
    if (auto* in = session->findInsert (idx))
        record ("F|" + juce::String (idx) + "|" + juce::String (slot), fxOp (idx, slot, before), fxOp (idx, slot, in->fx[(size_t) slot]));
    return true;
}

void LocalHeartProcessor::mixRemoveFx (int idx, int slot)
{
    const auto before = fxNow (*session, *mixer, idx, slot);
    if (! before.used) return;
    record ("F|" + juce::String (idx) + "|" + juce::String (slot), fxOp (idx, slot, before), fxOp (idx, slot, {}));
    mixer->removeFx (idx, slot);
}

void LocalHeartProcessor::mixFxOpt (int idx, int slot, bool on, float mix)
{
    auto* in = session->findInsert (idx);
    if (in == nullptr || ! juce::isPositiveAndBelow (slot, lh::kFxSlots)) return;
    const auto& f = in->fx[(size_t) slot];
    record ("O|" + juce::String (idx) + "|" + juce::String (slot), optOp (idx, slot, f.on, f.mix), optOp (idx, slot, on, mix));
    session->setFxOpt (idx, slot, on, mix);
}

void LocalHeartProcessor::mixMoveFx (int idx, int fromPos, int toPos)
{
    auto* in = session->findInsert (idx);
    if (in == nullptr) return;
    const auto before = *in;
    mixer->moveFx (idx, fromPos, toPos);
    if (auto* after = session->findInsert (idx))
        record ("M|" + juce::String (idx), setOp (idx, before), setOp (idx, *after));
}

void LocalHeartProcessor::mixSetSend (int from, int to, bool on, float level, bool sidechain)
{
    auto* in = session->findInsert (from);
    if (in == nullptr || from == 0 || from == to || session->findInsert (to) == nullptr) return;
    if (on && in->sends.count (to) == 0 && session->wouldLoop (from, to)) return;
    auto next = *in;
    if (on) next.sends[to] = { juce::jlimit (0.0f, 1.0f, level), sidechain };
    else next.sends.erase (to);
    mixSetInsert (from, next);
}

void LocalHeartProcessor::mixMoveInsert (int idx, int newPos)
{
    auto order = session->insertOrder();             // [0] = Master
    order.erase (order.begin());
    const auto it = std::find (order.begin(), order.end(), idx);
    if (it == order.end()) return;
    order.erase (it);
    newPos = juce::jlimit (0, (int) order.size(), newPos);
    order.insert (order.begin() + newPos, idx);
    beginEdit();
    for (size_t p = 0; p < order.size(); ++p)
        if (auto* in = session->findInsert (order[p]); in != nullptr && in->order != (int) p + 1)
        {
            auto next = *in;
            next.order = (int) p + 1;
            mixSetInsert (order[p], next);
        }
    endEdit();
}

void LocalHeartProcessor::setInsertOf (const juce::String& track, int insert)
{
    auto* t = session->getTrack (track);
    if (t == nullptr) return;
    insert = juce::jlimit (0, lh::kMaxInserts - 1, insert);
    if (t->insert == insert) return;
    record ("I|" + track, chanOp (*t, t->insert), chanOp (*t, insert));
    session->submit (chanOp (*t, insert));
}
