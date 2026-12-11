#pragma once
// Presets .fst de FL glissés dans le mixer, tempo réglé dans FL.   lhtest --fst-test [--fst-file preset.fst]
#include <iostream>
#include "MixTest.h"
#include "../Source/PluginEditor.h"
#include "../Source/FstPreset.h"
#include "../Source/BuiltinFx.h"

namespace fsttest
{
inline int failures = 0;
inline void check (bool ok, const juce::String& what)
{
    std::cout << (ok ? "OK    " : "ECHEC ") << what << std::endl;
    if (! ok) ++failures;
}

// Petit .fst fait à la main (même structure que ceux de FL)
struct Writer
{
    juce::MemoryOutputStream data;
    void varint (size_t n) { do { auto c = (juce::uint8) (n & 0x7f); n >>= 7; if (n) c |= 0x80; data.writeByte ((char) c); } while (n); }
    void text (int id, const juce::String& t)
    {
        juce::MemoryOutputStream m;
        for (auto c : t) { m.writeByte ((char) (c & 0xff)); m.writeByte ((char) ((c >> 8) & 0xff)); }
        m.writeByte (0); m.writeByte (0);
        data.writeByte ((char) id);
        varint (m.getDataSize());
        data.write (m.getData(), m.getDataSize());
    }
    void blob (int id, const juce::MemoryBlock& b) { data.writeByte ((char) id); varint (b.getSize()); data.write (b.getData(), b.getSize()); }
    void dword (int id, juce::uint32 v) { data.writeByte ((char) id); data.writeInt ((int) v); }
    static void rec (juce::MemoryOutputStream& o, int id, const void* p, size_t n) { o.writeInt (id); o.writeInt64 ((juce::int64) n); o.write (p, n); }
    juce::MemoryBlock file()
    {
        juce::MemoryOutputStream f;
        f.write ("FLhd", 4); f.writeInt (6); f.writeShort (0x40); f.writeShort (6); f.writeShort (0x60);
        f.write ("FLdt", 4); f.writeInt ((int) data.getDataSize());
        f.write (data.getData(), data.getDataSize());
        return f.getMemoryBlock();
    }
};

inline int run (const juce::String& realFile, const std::function<void()>& pumpOnce)
{
    auto pump = [&] { for (int i = 0; i < 12; ++i) pumpOnce(); };

    // --- Identifiants : comme JUCE les calcule pour les plugins installés --------
    {
        lh::fst::Plugin v;
        v.id.append ("RTSVuuvmalhallar", 16);
        check ((juce::uint32) lh::fst::vst3UniqueId (v) == 0xf17e5f95u, "identifiant VST3 (ValhallaRoom) = celui du plugin installe");
        lh::fst::Plugin w;
        w.id.append ("CTSVOVcSla vocal", 16);
        check ((juce::uint32) lh::fst::vst3UniqueId (w) == 0x5a08f736u, "identifiant VST3 d'un plugin Waves (WaveShell)");
        lh::fst::Plugin a;
        a.kind = 9;
        a.id.append ("FbaFfmuap4QF", 12);
        check (lh::fst::auCodes (a) == "aumf,FQ4p,FabF", "codes Audio Unit (Pro-Q 4) : " + lh::fst::auCodes (a));
    }

    // --- Un preset de mixer : 2 effets natifs de FL + un VST3 absent -------------
    Writer wr;
    wr.dword (159, 5406);
    wr.text (201, "Fruity Reeverb 2");
    wr.text (203, "Fruity Reeverb 2");
    wr.blob (213, juce::MemoryBlock (40, true));
    wr.text (201, "Fruity Wrapper");
    wr.text (203, "Plugin Introuvable");
    {
        juce::MemoryOutputStream d;
        d.writeInt (12);
        const juce::uint32 kind[4] = { 7, 0, 0, 0 };
        Writer::rec (d, 50, kind, 16);
        Writer::rec (d, 52, "ABCDEFGHIJKLMNOP", 16);
        Writer::rec (d, 54, "Plugin Introuvable", 18);
        juce::MemoryOutputStream st;
        st.writeInt (1);
        Writer::rec (st, 3, "etat", 4);
        Writer::rec (d, 53, st.getData(), st.getDataSize());
        wr.blob (213, d.getMemoryBlock());
    }
    wr.text (201, "Fruity Limiter");
    wr.blob (213, juce::MemoryBlock (20, true));
    const auto tmp = juce::File::createTempFile (".fst");
    tmp.replaceWithData (wr.file().getData(), wr.file().getSize());

    const auto list = lh::fst::read (tmp);
    check (list.size() == 3, "lecture : 3 plugins dans le preset (" + juce::String ((int) list.size()) + ")");
    if (list.size() == 3)
    {
        check (! list[0].isWrapper() && list[0].internalName == "Fruity Reeverb 2", "1 : effet natif de FL « " + list[0].internalName + " »");
        check (list[1].isWrapper() && list[1].kind == 7 && list[1].name == "Plugin Introuvable" && list[1].component.getSize() == 4,
               "2 : VST3 du Fruity Wrapper, son nom et son etat");
        check (list[2].internalName == "Fruity Limiter", "3 : « Fruity Limiter »");
    }

    auto r = std::make_unique<mixtest::Rig>();
    std::unique_ptr<juce::AudioProcessorEditor> edp (r->lh.createEditorIfNeeded());
    auto* ed = dynamic_cast<LocalHeartEditor*> (edp.get());
    ed->setSize (1400, 900);
    ed->showWindow ("mixer");
    pump();
    auto& mv = ed->getMixerView();
    auto& s = r->lh.getSession();
    const int ins = s.addInsert();
    mv.select (ins);
    pump();
    const int n = mv.applyFst (tmp, -1, true);
    pump();
    auto* in = s.findInsert (ins);
    juce::StringArray names;
    for (int p = 0; p < lh::kFxSlots && in != nullptr; ++p)
        if (in->fx[(size_t) in->chain[(size_t) p]].used) names.add (in->fx[(size_t) in->chain[(size_t) p]].pluginName());
    check (n == 2 && names.size() == 2 && names[0] == "LH Reverb" && names[1].startsWith ("LH Limit"),
           "glisse dans le mixer : Reeverb -> LH Reverb, Limiter -> LH Limiteur, l'absent est signale (" + names.joinIntoString (", ") + ")");
    check (mv.isInterestedInFileDrag ({ tmp.getFullPathName() }), "le mixer accepte un .fst glisse depuis le Finder / l'Explorateur");

    // Lâché sur un emplacement précis : il le remplace
    const int n2 = mv.applyFst (tmp, 0, true);
    pump();
    in = s.findInsert (ins);
    check (n2 == 2 && in->fx[(size_t) in->chain[0]].pluginName() == "LH Reverb" && in->fx[(size_t) in->chain[1]].pluginName().startsWith ("LH Limit"),
           "lache sur l'emplacement 1 : la chaine se pose a partir de la");
    tmp.deleteFile();

    // --- Ajouter un insert : bouton « + » sur la première tranche vide ----------
    {
        const auto before = s.getInserts().size();
        controltest::gesture (mv, { mv.addBounds().getCentre() });
        pump();
        check (s.getInserts().size() == before + 1, "mixer : le « + » de la premiere tranche vide ajoute un insert");
    }

    // --- Tempo réglé dans FL : localHeart suit ----------------------------------
    {
        juce::AudioBuffer<float> buf (2, 512);
        juce::MidiBuffer midi;
        r->head.playing = false;
        r->head.bpm = 120.0;
        for (int i = 0; i < 20; ++i) { r->proc->processBlock (buf, midi); pump(); }
        s.setSharedBpm (120.0);
        pump();
        r->head.bpm = 137.0;                       // l'utilisateur tape 137 dans le tempo de FL
        for (int i = 0; i < 20; ++i) { r->proc->processBlock (buf, midi); pump(); }
        check (std::abs (r->lh.getTempo() - 137.0) < 1.0e-6, "tempo change dans FL (137) : localHeart le prend (" + juce::String (r->lh.getTempo()) + ")");
        s.setSharedBpm (90.0);                     // réglé dans localHeart
        for (int i = 0; i < 20; ++i) { r->proc->processBlock (buf, midi); pump(); }
        check (std::abs (r->lh.getTempo() - 90.0) < 1.0e-6, "tempo change dans localHeart (90) : FL ne le remet pas a l'ancien (" + juce::String (r->lh.getTempo()) + ")");
        const auto wanted = r->lh.getFlBridge().wanted();
        check (std::abs ((double) wanted.getProperty ("bpm", 0.0) - 90.0) < 1.0e-6, "et le script FL recoit 90 pour l'appliquer dans FL");
    }

    // --- Tout un dossier de presets : lecture sans planter, effets reconnus -----------
    if (juce::File (realFile).isDirectory())
    {
        int files = 0, withPlugins = 0, mapped = 0, total = 0;
        juce::StringArray unknown;
        for (const auto& e : juce::RangedDirectoryIterator (juce::File (realFile), true, "*.fst"))
        {
            ++files;
            const auto list = lh::fst::read (e.getFile());
            if (! list.empty()) ++withPlugins;
            for (auto& p : list)
            {
                ++total;
                lh::fst::Match m;
                if (lh::fst::resolve (p, r->lh.getLibrary(), m)) ++mapped;
                else unknown.addIfNotAlreadyThere (p.title());
            }
        }
        std::cout << "  " << files << " fichiers, " << withPlugins << " avec des effets, " << mapped << "/" << total << " effets charges" << std::endl;
        std::cout << "  pas reconnus : " << unknown.joinIntoString (", ").substring (0, 600) << std::endl;
        check (files > 0, "dossier lu sans planter");
    }
    else if (realFile.isNotEmpty())
    {
        const juce::File f (realFile);
        for (auto& p : lh::fst::read (f))
        {
            lh::fst::Match m;
            const bool ok = lh::fst::resolve (p, r->lh.getLibrary(), m);
            std::cout << "  " << p.title() << "  [" << p.internalName << ", type " << p.kind << ", etat " << (int) (p.component.getSize() + p.auState.getSize())
                      << " o]  ->  " << (ok ? m.desc.pluginFormatName + " " + m.desc.name : juce::String ("introuvable")) << (m.state.isEmpty() ? "" : " + reglage") << std::endl;
        }
        const int ins2 = s.addInsert();
        mv.select (ins2);
        const int loaded = mv.applyFst (f, -1, true);
        pump();
        auto* in2 = s.findInsert (ins2);
        int withState = 0;
        for (int p = 0; p < lh::kFxSlots; ++p)
        {
            const int sl = in2->chain[(size_t) p];
            if (! in2->fx[(size_t) sl].used) continue;
            if (in2->fx[(size_t) sl].state.isNotEmpty()) ++withState;
        }
        check (loaded > 0, "vrai preset « " + f.getFileName() + " » : " + juce::String (loaded) + " effet(s) charge(s), " + juce::String (withState) + " avec leur reglage");
        // Le réglage du preset change vraiment le plugin : même plugin chargé à neuf = réglage différent
        const int fresh = s.addInsert();
        int changed = 0, compared = 0;
        for (int p = 0; p < lh::kFxSlots; ++p)
        {
            const int sl = in2->chain[(size_t) p];
            auto* a = r->lh.getMixer().instance (ins2, sl);
            if (a == nullptr) continue;
            const auto desc = a->getPluginDescription();
            if (desc.pluginFormatName == "localHeart") continue;        // effet LH à la place d'un effet de FL : réglages par défaut
            juce::String err;
            if (! r->lh.mixLoadFx (fresh, 0, desc, err)) continue;
            pump();
            auto* b = r->lh.getMixer().instance (fresh, 0);
            if (b == nullptr) continue;
            juce::MemoryBlock sa, sb;
            a->getStateInformation (sa);
            b->getStateInformation (sb);
            ++compared;
            if (sa != sb) ++changed;
            else
            {
                // Le preset de FL était peut-être déjà le réglage d'origine : on compare avec ce que dit le fichier
                juce::String same = "?";
                if (auto x = juce::AudioProcessor::getXmlFromBinary (sb.getData(), (int) sb.getSize()))
                    if (auto* c = x->getChildByName ("IComponent"))
                    {
                        juce::MemoryBlock def;
                        def.fromBase64Encoding (c->getAllSubText());
                        for (auto& pl : lh::fst::read (f))
                            if (lh::fst::vst3UniqueId (pl) == desc.uniqueId)
                                same = pl.component == def ? "oui" : "non (" + juce::String ((int) pl.component.getSize()) + " / " + juce::String ((int) def.getSize()) + " o)";
                    }
                std::cout << "  meme reglage qu'a neuf : " << desc.name << " ; le preset de FL = reglage d'origine ? " << same << std::endl;
                if (same == "oui") --compared;
            }
        }
        if (compared > 0) check (changed == compared, "les reglages du preset sont appliques (" + juce::String (changed) + "/" + juce::String (compared) + " differents d'un plugin neuf)");
    }

    std::cout << (failures == 0 ? "FST : tout est OK" : "FST : " + juce::String (failures) + " echec(s)") << std::endl;
    return failures == 0 ? 0 : 1;
}
}
