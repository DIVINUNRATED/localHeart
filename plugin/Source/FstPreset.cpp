#include "FstPreset.h"
#include "BuiltinFx.h"

// Format des fichiers de FL : « FLhd » (en-tête) puis « FLdt » (une suite d'événements).
// Événement = 1 octet d'identifiant, puis : 0-63 un octet, 64-127 deux, 128-191 quatre,
// 192 et plus une taille (entier variable) et des données.
//   201 : nom interne du plugin (UTF-16) — « Fruity Wrapper » pour un VST3 / AU
//   203 : nom donné dans FL
//   213 : données du plugin. Pour le Fruity Wrapper : un type (u32) puis des fiches [id u32][taille u64][données] :
//         50 = format (7 VST3, 9 AU, 10 VST2), 52 = identifiant, 53 = état, 54 = nom, 55 = chemin, 56 = éditeur.
//   État VST3 (fiche 53) : version (u32) puis des sections [type u32][taille u64] : 3 = composant, 2 = contrôleur.

namespace lh::fst
{
namespace
{
    struct Reader
    {
        const juce::uint8* d;
        size_t n;
        bool u32 (size_t at, juce::uint32& v) const
        {
            if (at + 4 > n) return false;
            v = (juce::uint32) d[at] | ((juce::uint32) d[at + 1] << 8) | ((juce::uint32) d[at + 2] << 16) | ((juce::uint32) d[at + 3] << 24);
            return true;
        }
        bool u64 (size_t at, juce::uint64& v) const
        {
            juce::uint32 lo = 0, hi = 0;
            if (! u32 (at, lo) || ! u32 (at + 4, hi)) return false;
            v = (juce::uint64) lo | ((juce::uint64) hi << 32);
            return true;
        }
        bool varint (size_t& at, size_t& v) const
        {
            v = 0;
            for (int shift = 0; shift < 35; shift += 7)
            {
                if (at >= n) return false;
                const auto c = d[at++];
                v |= (size_t) (c & 0x7f) << shift;
                if ((c & 0x80) == 0) return true;
            }
            return false;
        }
    };

    /** Texte terminé par un zéro : UTF-16 (FL récent) ou simple octets (anciens presets). false si ce n'en est pas un */
    bool utf8z (const juce::uint8* p, size_t len, juce::String& out)
    {
        if (len < 2 || len > 512 || p[len - 1] != 0) return false;
        for (size_t i = 0; i + 1 < len; ++i)
            if (p[i] < 32 && p[i] != 0) return false;
        const auto s = juce::String::fromUTF8 ((const char*) p, (int) std::strlen ((const char*) p));
        if (s.isEmpty() || ! juce::CharPointer_UTF8::isValidString ((const char*) p, (int) len)) return false;
        out = s;
        return true;
    }

    bool utf16 (const juce::uint8* p, size_t len, juce::String& out)
    {
        if (len >= 3 && (len & 1) == 0 && p[1] != 0 && utf8z (p, len, out)) return true;
        if (len < 2 || (len & 1) != 0 || len > 512) return utf8z (p, len, out);
        if (p[len - 2] != 0 || p[len - 1] != 0) return false;
        juce::String s;
        for (size_t i = 0; i + 2 < len + 1 && i + 1 < len - 1; i += 2)
        {
            const auto c = (juce::juce_wchar) (p[i] | (p[i + 1] << 8));
            if (c == 0) break;
            if (c < 32) return false;
            s += juce::String::charToString (c);
        }
        if (s.isEmpty()) return false;
        out = s;
        return true;
    }

    void readWrapper (const juce::uint8* p, size_t len, Plugin& pl)
    {
        Reader r { p, len };
        juce::uint32 type = 0;
        if (! r.u32 (0, type)) return;
        size_t at = 4;
        juce::MemoryBlock state;
        while (at + 12 <= len)
        {
            juce::uint32 id = 0;
            juce::uint64 size = 0;
            r.u32 (at, id);
            r.u64 (at + 4, size);
            at += 12;
            if (size > len - at) break;
            const auto* v = p + at;
            const auto sz = (size_t) size;
            auto text = [&] { return juce::String::fromUTF8 ((const char*) v, (int) sz).trimCharactersAtEnd (juce::String::charToString (0)); };
            switch (id)
            {
                case 50: { juce::uint32 k = 0; if (Reader { v, sz }.u32 (0, k)) pl.kind = (int) k; break; }
                case 52: pl.id.replaceAll (v, sz); break;
                case 53: state.replaceAll (v, sz); break;
                case 54: pl.name = text(); break;
                case 55: pl.path = text(); break;
                case 56: pl.vendor = text(); break;
                default: break;
            }
            at += sz;
        }
        if (state.isEmpty()) return;

        const auto* s = (const juce::uint8*) state.getData();
        const auto sn = state.getSize();
        if (pl.kind == 9)
        {
            // Audio Unit : la plist (binaire ou XML) qui suit un petit en-tête
            for (size_t i = 0; i + 8 <= sn; ++i)
                if (std::memcmp (s + i, "bplist00", 8) == 0 || (i + 5 <= sn && std::memcmp (s + i, "<?xml", 5) == 0))
                {
                    pl.auState.replaceAll (s + i, sn - i);
                    break;
                }
            return;
        }
        if (pl.kind == 7)
        {
            Reader sr { s, sn };
            size_t k = 4;
            while (k + 12 <= sn)
            {
                juce::uint32 t = 0;
                juce::uint64 size = 0;
                sr.u32 (k, t);
                sr.u64 (k + 4, size);
                k += 12;
                if (size > sn - k) break;
                if (t == 3) pl.component.replaceAll (s + k, (size_t) size);
                if (t == 2) pl.controller.replaceAll (s + k, (size_t) size);
                k += (size_t) size;
            }
            return;
        }
        pl.vst2Chunk = state;
    }
}

std::vector<Plugin> read (const juce::File& f)
{
    juce::MemoryBlock mb;
    if (f.getSize() > 64 * 1024 * 1024 || ! f.loadFileAsData (mb)) return {};
    return read (mb);
}

std::vector<Plugin> read (const juce::MemoryBlock& mb)
{
    std::vector<Plugin> out;
    const auto* b = (const juce::uint8*) mb.getData();
    Reader f { b, mb.getSize() };
    juce::uint32 hl = 0, dl = 0;
    if (mb.getSize() < 22 || std::memcmp (b, "FLhd", 4) != 0 || ! f.u32 (4, hl)) return out;
    const size_t dataTag = 8 + hl;
    if (dataTag + 8 > mb.getSize() || std::memcmp (b + dataTag, "FLdt", 4) != 0 || ! f.u32 (dataTag + 4, dl)) return out;
    const size_t start = dataTag + 8, end = juce::jmin (mb.getSize(), start + (size_t) dl);
    Reader r { b, end };

    // On cherche chaque « nom interne » (201) : c'est le début d'un plugin. Les événements qui suivent
    // (nom, données) se lisent ensuite un par un. Les autres événements du fichier changent selon la
    // version de FL : on ne compte pas dessus.
    for (size_t i = start; i < end; ++i)
    {
        if (b[i] != 201) continue;
        size_t at = i + 1, len = 0;
        juce::String internal;
        if (! r.varint (at, len) || at + len > end || ! utf16 (b + at, len, internal)) continue;
        Plugin pl;
        pl.internalName = internal;
        at += len;
        bool gotData = false;
        while (at < end && ! gotData)
        {
            const auto id = b[at++];
            if (id < 64)       { at += 1; continue; }
            if (id < 128)      { at += 2; continue; }
            if (id < 192)      { at += 4; continue; }
            size_t n = 0;
            if (! r.varint (at, n) || at + n > end) break;
            if (id == 201) { at -= 1; break; }                 // plugin suivant
            if (id == 203) { juce::String t; if (utf16 (b + at, n, t)) pl.displayName = t; }
            if (id == 213)
            {
                if (pl.isWrapper()) readWrapper (b + at, n, pl);
                gotData = true;
            }
            at += n;
        }
        // Un vrai plugin a ses données (213) ; sinon c'est un octet 201 au milieu d'autre chose
        const bool real = pl.isWrapper() ? (pl.name.isNotEmpty() || pl.id.getSize() >= 12) : gotData;
        if (real)
        {
            out.push_back (pl);
            i = juce::jmax (i, at - 1);
        }
    }
    return out;
}

int vst3UniqueId (const Plugin& p)
{
    if (p.id.getSize() < 16) return 0;
    // FL range l'identifiant de classe comme un GUID Windows (Data1, Data2, Data3 en petit-boutiste) ;
    // JUCE le hache en quatre entiers « normalisés » (comme FUID::getLong1..4)
    Reader r { (const juce::uint8*) p.id.getData(), p.id.getSize() };
    const auto* d = (const juce::uint8*) p.id.getData();
    juce::uint32 d1 = 0;
    r.u32 (0, d1);
    const juce::uint32 d2 = (juce::uint32) (d[4] | (d[5] << 8)), d3 = (juce::uint32) (d[6] | (d[7] << 8));
    auto be = [d] (int o) { return ((juce::uint32) d[o] << 24) | ((juce::uint32) d[o + 1] << 16) | ((juce::uint32) d[o + 2] << 8) | (juce::uint32) d[o + 3]; };
    const juce::uint32 longs[] = { d1, (d2 << 16) | d3, be (8), be (12) };
    juce::uint32 v = 0;
    for (auto l : longs) v = v * 31 + l;
    return (int) v;
}

juce::String auCodes (const Plugin& p)
{
    if (p.id.getSize() < 12) return {};
    Reader r { (const juce::uint8*) p.id.getData(), p.id.getSize() };
    auto code = [&r] (size_t at)
    {
        juce::uint32 v = 0;
        r.u32 (at, v);
        juce::String s;
        for (int sh = 24; sh >= 0; sh -= 8) s += juce::String::charToString ((juce::juce_wchar) ((v >> sh) & 0xff));
        return s;
    };
    return code (4) + "," + code (8) + "," + code (0);     // type, sous-type, fabricant
}

juce::String builtinFor (const juce::String& n)
{
    const auto s = n.toLowerCase();
    if (s.contains ("reeverb") || s.contains ("reverb") || s.contains ("verb") || s.contains ("convolver")) return "reverb";
    if (s.contains ("delay") || s.contains ("echo")) return "delay";
    if (s.contains ("parametric eq") || s.contains ("eq 2") || s == "fruity eq" || s.contains ("7 band") || s.contains ("equo")) return "eq";
    if (s.contains ("limiter") || s.contains ("maximus") || s.contains ("soft clipper")) return "limit";
    if (s.contains ("compressor") || s.contains ("multiband") || s.contains ("emphasis") || s.contains ("transient") || s.contains ("soundgoodizer")) return "comp";
    if (s.contains ("chorus") || s.contains ("flang") || s.contains ("phaser")) return "chorus";
    if (s.contains ("filter") || s.contains ("philter")) return "filter";
    if (s.contains ("dist") || s.contains ("structor") || s.contains ("overdrive") || s.contains ("waveshaper") || s.contains ("squeeze") || s.contains ("saturat")) return "sat";
    if (s.contains ("balance") || s.contains ("stereo") || s.contains ("panomatic")) return "util";
    return {};
}

bool resolve (const Plugin& p, const PluginLibrary& lib, Match& m)
{
    m = {};
    if (! p.isWrapper())
    {
        const auto id = builtinFor (p.internalName);
        auto* info = builtin::find (id);
        if (info == nullptr) return false;
        m.desc = builtin::describe (*info);
        return true;
    }

    const auto types = lib.getTypes();
    const juce::PluginDescription* best = nullptr;
    int bestScore = 0;
    const int uid = p.kind == 7 ? vst3UniqueId (p) : 0;
    const auto codes = p.kind == 9 ? auCodes (p) : juce::String();
    const auto wantedFormat = p.kind == 7 ? juce::String ("VST3") : p.kind == 9 ? juce::String ("AudioUnit") : juce::String ("VST");
    for (auto& d : types)
    {
        int score = 0;
        if (p.kind == 7 && d.pluginFormatName == "VST3" && uid != 0 && d.uniqueId == uid)
            score = 100;
        else if (p.kind == 9 && d.pluginFormatName == "AudioUnit" && codes.isNotEmpty() && d.fileOrIdentifier.endsWith (codes))
            score = 100;
        else
        {
            // Par le nom (« FabFilter Pro-Q 4 » dans FL = « Pro-Q 4 » ici : sans le nom de l'éditeur)
            auto bare = [] (juce::String n, const juce::String& maker)
            {
                n = n.trim();
                if (maker.isNotEmpty() && n.startsWithIgnoreCase (maker)) n = n.substring (maker.length()).trim();
                return n;
            };
            const auto dn = bare (d.name, d.manufacturerName);
            bool same = false;
            for (auto& n : { p.displayName, p.name.startsWithIgnoreCase ("WaveShell") ? juce::String() : p.name })
                if (n.isNotEmpty() && (d.name.equalsIgnoreCase (n) || dn.equalsIgnoreCase (bare (n, p.vendor)) || dn.equalsIgnoreCase (bare (n, d.manufacturerName))))
                    same = true;
            if (same)
                score = d.pluginFormatName == wantedFormat ? 60 : (d.pluginFormatName == "VST3" ? 40 : 30);
        }
        if (score > bestScore) { bestScore = score; best = &d; }
    }
    if (best == nullptr) return false;
    m.desc = *best;
    m.exact = true;

    // Réglage : seulement dans le même format (un état VST3 ne va pas dans un AU)
    if (best->pluginFormatName == "VST3" && p.kind == 7 && ! p.component.isEmpty())
    {
        juce::XmlElement x ("VST3PluginState");
        x.createNewChildElement ("IComponent")->addTextElement (p.component.toBase64Encoding());
        if (! p.controller.isEmpty())
            x.createNewChildElement ("IEditController")->addTextElement (p.controller.toBase64Encoding());
        juce::AudioProcessor::copyXmlToBinary (x, m.state);
    }
    else if (best->pluginFormatName == "AudioUnit" && p.kind == 9 && ! p.auState.isEmpty())
        m.state = p.auState;
    return true;
}
} // namespace lh::fst
