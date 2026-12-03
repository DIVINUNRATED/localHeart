#pragma once
#include <juce_core/juce_core.h>
#include <algorithm>
#include <map>
#include <vector>

namespace lh
{
// Modifs mises de côté pendant le « Lock in ». Une seule modif gardée par chose modifiée
// (une note, un bouton…) : la dernière. Elles ressortent dans l'ordre.
class OpQueue
{
public:
    using Key = std::pair<juce::String, juce::String>;   // piste, chose modifiée

    static juce::String slotSub (const juce::var& op) { return "S" + op.getProperty ("idx", 0).toString(); }

    static Key keyOf (const juce::var& op)
    {
        const auto type = op.getProperty ("type", "").toString();
        const auto idx = op.getProperty ("idx", 0).toString();
        juce::String sub = type;
        if (type == "note_set")        sub = "n" + op.getProperty ("note", juce::var()).getProperty ("id", "").toString();
        else if (type == "note_del")   sub = "n" + op.getProperty ("id", "").toString();
        else if (type == "slot_set")   sub = "S" + idx;
        else if (type == "slot_state") sub = "T" + idx;
        else if (type == "param")      sub = "P" + idx + ":" + op.getProperty ("p", 0).toString();
        else if (type == "track" || type == "track_del") sub = "track";
        return { op.getProperty ("track", "").toString(), sub };
    }

    void add (const juce::var& op)
    {
        const auto type = op.getProperty ("type", "").toString();
        const auto k = keyOf (op);
        const auto idx = op.getProperty ("idx", 0).toString();
        if (type == "track_del")
            eraseIf ([&] (const Key& x) { return x.first == k.first; });
        else if (type == "slot_set")      // nouveau plugin : les anciens réglages ne comptent plus
            eraseIf ([&] (const Key& x) { return x.first == k.first && (x.second == "T" + idx || x.second.startsWith ("P" + idx + ":")); });
        else if (type == "slot_state")
            eraseIf ([&] (const Key& x) { return x.first == k.first && x.second.startsWith ("P" + idx + ":"); });
        ops[k] = { ++counter, op };
    }

    void clear()                              { ops.clear(); counter = 0; }
    int size() const                          { return (int) ops.size(); }
    bool has (const Key& k) const             { return ops.count (k) > 0; }
    bool touches (const juce::String& t) const
    {
        for (auto& [k, v] : ops) if (k.first == t) return true;
        return false;
    }
    bool deletes (const juce::String& t) const
    {
        auto it = ops.find ({ t, "track" });
        return it != ops.end() && it->second.second.getProperty ("type", "").toString() == "track_del";
    }

    std::vector<juce::var> ordered() const
    {
        std::vector<std::pair<int, juce::var>> v;
        for (auto& [k, x] : ops) v.push_back (x);
        std::sort (v.begin(), v.end(), [] (auto& a, auto& b) { return a.first < b.first; });
        std::vector<juce::var> out;
        for (auto& x : v) out.push_back (x.second);
        return out;
    }

private:
    template <typename Fn> void eraseIf (Fn fn)
    {
        for (auto it = ops.begin(); it != ops.end();) it = fn (it->first) ? ops.erase (it) : std::next (it);
    }
    std::map<Key, std::pair<int, juce::var>> ops;
    int counter = 0;
};
} // namespace lh
