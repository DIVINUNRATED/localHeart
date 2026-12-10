#pragma once
// Browser : dossiers rangés, écoute, et chaque glisser-déposer jusqu'au son.   lhtest --browser-test
#include <iostream>
#include <cstdlib>
#include "MixTest.h"
#include "../Source/PluginEditor.h"
#include "../Source/DragTypes.h"
#include "../Source/BuiltinFx.h"
#include "../Source/SampleStore.h"

namespace browsertest
{
inline int failures = 0;
inline void check (bool ok, const juce::String& what)
{
    std::cout << (ok ? "OK    " : "ECHEC ") << what << std::endl;
    if (! ok) ++failures;
}

inline void writeTone (const juce::File& f, double hz, double seconds, int channels)
{
    juce::AudioBuffer<float> b (channels, (int) (44100.0 * seconds));
    for (int c = 0; c < channels; ++c)
        for (int i = 0; i < b.getNumSamples(); ++i)
            b.setSample (c, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / 44100.0) * (seconds < 2.0 ? (float) std::exp (-3.0 * i / 44100.0) : (float) (0.55 + 0.45 * std::sin (juce::MathConstants<double>::twoPi * 0.25 * i / 44100.0))));
    f.getParentDirectory().createDirectory();
    f.deleteFile();
    std::unique_ptr<juce::FileOutputStream> os (f.createOutputStream());
    juce::WavAudioFormat fmt;
    std::unique_ptr<juce::AudioFormatWriter> w (fmt.createWriterFor (os.get(), 44100.0, (unsigned int) channels, 16, {}, 0));
    if (w != nullptr) { os.release(); w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples()); }
}

inline juce::TreeViewItem* child (juce::TreeViewItem* parent, const juce::String& startsWith)
{
    if (parent == nullptr) return nullptr;
    for (int i = 0; i < parent->getNumSubItems(); ++i)
        if (auto* it = parent->getSubItem (i); it != nullptr && it->getUniqueName().startsWith (startsWith)) return it;
    return nullptr;
}

inline int run (const std::function<void()>& pumpOnce)
{
    using mixtest::level;
    auto pump = [&] { for (int i = 0; i < 12; ++i) pumpOnce(); };
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("lh-browser-test");
    dir.deleteRecursively();
    const auto kick = dir.getChildFile ("Packs/Drums 808/Kick 808.wav");
    const auto snare = dir.getChildFile ("Packs/Drums 808/Snare.wav");
    const auto song = dir.getChildFile ("Morceaux/Chanson.wav");
    const auto mid = dir.getChildFile ("MIDI/Melodie.mid");
    writeTone (kick, 440.0, 0.6, 1);
    writeTone (snare, 880.0, 0.4, 1);
    writeTone (song, 330.0, 20.0, 2);                 // ~3,5 Mo : rangé dans \" Audio \"
    {
        juce::MidiMessageSequence seq;
        for (int i = 0; i < 4; ++i)
        {
            seq.addEvent (juce::MidiMessage::noteOn (1, 60 + i * 2, (juce::uint8) 100), i * 480.0);
            seq.addEvent (juce::MidiMessage::noteOff (1, 60 + i * 2), i * 480.0 + 400.0);
        }
        seq.updateMatchedPairs();
        juce::MidiFile mf;
        mf.setTicksPerQuarterNote (480);
        mf.addTrack (seq);
        mid.getParentDirectory().createDirectory();
        juce::FileOutputStream os (mid);
        mf.writeTo (os);
    }
   #if JUCE_WINDOWS
    _putenv_s ("LOCALHEART_BROWSER", dir.getFullPathName().toRawUTF8());
   #else
    setenv ("LOCALHEART_BROWSER", dir.getFullPathName().toRawUTF8(), 1);
   #endif

    auto r = std::make_unique<mixtest::Rig>();
    auto& p = r->lh;
    auto& s = p.getSession();
    std::unique_ptr<juce::AudioProcessorEditor> edp (p.createEditorIfNeeded());
    auto* ed = dynamic_cast<LocalHeartEditor*> (edp.get());
    ed->setSize (1500, 920);
    pump();
    juce::SharedResourcePointer<lh::BrowserIndex> index;
    for (int i = 0; i < 400 && (index->isScanning() || index->getNumFiles() == 0); ++i) pumpOnce();
    pump();
    check (ed->getWorkspace().isOpen ("browser"), "Browser ouvert par defaut (a gauche)");
    check (index->getNumFiles() == 4, "dossier parcouru : " + juce::String (index->getNumFiles()) + " fichiers");
    check (lh::BrowserIndex::kindOf (kick) == lh::BrowserIndex::samples && lh::BrowserIndex::kindOf (song) == lh::BrowserIndex::audio
           && lh::BrowserIndex::kindOf (mid) == lh::BrowserIndex::midi, "rangement : sample / audio / MIDI");
    check (index->drumkits().contains (kick.getParentDirectory()), "\" Drums 808 \" reconnu comme drumkit");

    auto& br = ed->getBrowser();
    // L'arbre peut être refait quand un message arrive : on le parcourt d'une traite, sans pomper entre deux
    auto path = [&] (const juce::StringArray& names) -> juce::TreeViewItem*
    {
        juce::TreeViewItem* it = nullptr;
        for (int i = 0; i < names.size(); ++i)
        {
            it = i == 0 ? br.openCategory (names[i]) : child (it, names[i]);
            if (it == nullptr) return nullptr;
            it->setOpen (true);
        }
        return it;
    };
    auto* drums = path ({ "SAMPLES", dir.getFileName(), "Packs", "Drums 808" });
    check (drums != nullptr && drums->getNumSubItems() == 2, "SAMPLES > dossier > Packs > Drums 808 : 2 sons");
    auto* kits = br.openCategory ("DRUMKITS");
    check (kits != nullptr && kits->getNumSubItems() == 1, "DRUMKITS : 1 kit");
    auto* audio = br.openCategory ("AUDIO");
    check (audio != nullptr && audio->getNumSubItems() == 1, "AUDIO : le morceau long");
    auto* midiCat = br.openCategory ("MIDI");
    check (midiCat != nullptr && midiCat->getNumSubItems() == 1, "MIDI : le fichier .mid");
    auto* plugins = br.openCategory ("EFFETS");
    check (child (plugins, "localHeart") != nullptr, "EFFETS : les effets localHeart");
    br.openCategory ("INSTRUMENTS");
    if (auto* t = br.getTree().getItemOnRow (0)) t->setSelected (true, true);

    // Écoute
    p.previewFile (kick);
    for (int i = 0; i < 200 && ! p.isPreviewing(); ++i) pumpOnce();
    {
        juce::AudioBuffer<float> buf (2, 512);
        juce::MidiBuffer midi;
        double peak = 0.0;
        for (int i = 0; i < 20; ++i) { p.processBlock (buf, midi); peak = juce::jmax (peak, (double) buf.getMagnitude (0, 0, 512)); }
        check (p.isPreviewing() && peak > 0.1, "clic sur un son : on l'entend " + juce::String (peak, 3));
        p.stopPreview();
        p.processBlock (buf, midi);
        check (! p.isPreviewing() && buf.getMagnitude (0, 0, 512) < 1.0e-4f, "re-clic : l'ecoute s'arrete");
    }

    // Channel rack : un son lâché = une piste sampler qui le joue
    auto& rack = ed->getChannelRack();
    const auto track = rack.dropAt (kick, nullptr, { -1, -1 });
    pump();
    check (track == "Kick 808" && s.getTrack (track) != nullptr, "son glisse sur le channel rack : piste \" " + track + " \"");
    const auto* t = s.getTrack (track);
    const auto id = t != nullptr ? lh::builtin::sampleOfState (t->slots[0].state) : juce::String();
    check (id.isNotEmpty() && s.getSamples().hasFile (id), "la piste a un sampler avec ce son (partage par la room)");
    p.openTrack (track);
    for (double b = 0.0; b < 8.0; b += 1.0) r->note (60, b, 0.25);
    for (int i = 0; i < 100 && s.getSamples().get (id) == nullptr; ++i) pumpOnce();
    pump();
    double l = level (r->play (8, pump), 440.0);
    check (l > 0.01, "la piste joue le son (440 Hz) " + juce::String (l, 4));
    // Un autre son lâché sur sa ligne : le sample change
    const auto rows = rack.channels();
    const int row = rows.indexOf (track);
    rack.dropAt (snare, nullptr, rack.stepBounds (row, 0).getCentre().withX (60));
    pump();
    const auto id2 = lh::builtin::sampleOfState (s.getTrack (track)->slots[0].state);
    check (id2.isNotEmpty() && id2 != id, "son lache sur la ligne : la piste change de sample");
    for (int i = 0; i < 100 && s.getSamples().get (id2) == nullptr; ++i) pumpOnce();
    pump();
    for (int i = 0; i < 20; ++i) pumpOnce();
    auto b2 = r->play (8, pump);
    check (level (b2, 880.0) > 0.01 && level (b2, 440.0) < level (b2, 880.0) * 0.5, "elle joue maintenant la caisse claire (880 Hz) " + juce::String (level (b2, 880.0), 4));

    // Playlist : un morceau = clip audio ; un pattern du Browser = clip
    auto& pl = ed->getPlaylist();
    ed->showWindow ("playlist");
    pump();
    const auto clipsBefore = s.getClips().size();
    const auto pat = pl.dropAudio (song, { -1, -1 });
    pump();
    const double beats = p.fileBeats (song);
    const lh::Clip* clip = nullptr;
    for (auto& [cid, c] : s.getClips()) if (c.pat == pat) clip = &c;
    check (pat.isNotEmpty() && clip != nullptr && std::abs (clip->len - beats) < 0.6 && s.getClips().size() == clipsBefore + 1,
           "morceau glisse dans la playlist : clip de " + juce::String (beats, 1) + " temps");
    check (s.getTrack ("Chanson") != nullptr, "et sa piste sampler \" Chanson \"");
    {
        const juce::DragAndDropTarget::SourceDetails sd (lh::dnd::pattern (s.getCurrentPattern()), &br, pl.getLocalBounds().getCentre());
        const auto n = s.getClips().size();
        if (pl.isInterestedInDragSource (sd)) pl.itemDropped (sd);
        pump();
        check (s.getClips().size() == n + 1, "pattern glisse du Browser dans la playlist : clip pose");
    }

    // Piano roll : un MIDI lâché = ses notes
    {
        p.openTrack ("Lead");
        s.setCurrentPattern (s.addPattern());
        pump();
        const auto before = p.getTrack().notes.size();
        auto& roll = ed->getRollPanel().roll;
        const juce::DragAndDropTarget::SourceDetails sd (lh::dnd::file (mid), &br, roll.getLocalBounds().getCentre());
        check (roll.isInterestedInDragSource (sd), "le piano roll accepte le .mid du Browser");
        roll.itemDropped (sd);
        pump();
        check (p.getTrack().notes.size() == before + 4, "MIDI glisse sur le piano roll : 4 notes " + juce::String ((int) p.getTrack().notes.size()));
    }

    // Mixer : un effet lâché sur un emplacement, puis un preset
    {
        ed->showWindow ("mixer");
        pump();
        auto& mv = ed->getMixerView();
        const int ins = p.mixAddInsert();
        mv.select (ins);
        pump();
        const auto rev = lh::builtin::describe (*lh::builtin::find ("reverb"));
        const juce::DragAndDropTarget::SourceDetails sd (lh::dnd::plugin (rev), &br, mv.slotBounds (2).getCentre());
        check (mv.isInterestedInDragSource (sd), "le mixer accepte un effet du Browser");
        mv.itemDropped (sd);
        pump();
        auto* in = s.findInsert (ins);
        const int slot = in != nullptr ? in->chain[2] : -1;
        check (slot >= 0 && in->fx[(size_t) slot].used && in->fx[(size_t) slot].pluginName() == "LH Reverb", "effet lache sur l'emplacement 3 de l'insert");
        // Preset : même effet, autre réglage
        auto* inst = p.getMixer().instance (ins, slot);
        auto* size = inst != nullptr ? dynamic_cast<juce::RangedAudioParameter*> (inst->getParameters()[0]) : nullptr;
        if (size != nullptr) size->setValueNotifyingHost (0.9f);
        juce::MemoryBlock mb;
        if (inst != nullptr) inst->getStateInformation (mb);
        if (size != nullptr) size->setValueNotifyingHost (0.1f);
        const auto preset = dir.getChildFile ("Presets/Grande salle.lhfx");
        preset.getParentDirectory().createDirectory();
        auto* o = new juce::DynamicObject();
        o->setProperty ("format", "localHeart-preset");
        o->setProperty ("plugin", in->fx[(size_t) slot].plugin);
        o->setProperty ("state", mb.toBase64Encoding());
        preset.replaceWithText (juce::JSON::toString (juce::var (o)));
        const juce::DragAndDropTarget::SourceDetails ps (lh::dnd::file (preset), &br, mv.slotBounds (2).getCentre());
        check (mv.isInterestedInDragSource (ps), "le mixer accepte un preset .lhfx");
        mv.itemDropped (ps);
        pump();
        check (size != nullptr && std::abs (size->getValue() - 0.9f) < 0.01f, "preset lache sur l'effet : son reglage revient " + juce::String (size != nullptr ? size->getValue() : -1.0f, 2));
        for (int i = 0; i < 10; ++i) { p.getMixer().tick(); pumpOnce(); }
        check (s.findInsert (ins)->fx[(size_t) slot].state == mb.toBase64Encoding(), "etat complet du preset envoye a la room (op mfx_state)");
    }

    // Favoris et recherche
    index->toggleFavourite ("file:" + kick.getFullPathName());
    pump();
    auto* fav = br.openCategory ("FAVORIS");
    check (fav != nullptr && fav->getNumSubItems() == 1, "favori ajoute (clic droit) : il est dans FAVORIS");
    br.setSearch ("snare");
    pump();
    auto* res = br.getTree().getRootItem() != nullptr ? br.getTree().getRootItem()->getSubItem (0) : nullptr;
    check (res != nullptr && res->getNumSubItems() == 1, "recherche \" snare \" : 1 resultat");
    br.setSearch ("");
    pump();

    if (const auto snap = juce::SystemStats::getEnvironmentVariable ("LH_BROWSER_SNAPSHOT", {}); snap.isNotEmpty())
    {
        br.openCategory ("DRUMKITS");
        if (auto* k = br.openCategory ("DRUMKITS")) if (k->getNumSubItems() > 0) k->getSubItem (0)->setOpen (true);
        ed->showWindow ("playlist");
        pump();
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        juce::File f (snap);
        f.deleteFile();
        juce::FileOutputStream os (f);
        juce::PNGImageFormat().writeImageToStream (img, os);
    }

    // Projet .lh4 lâché sur localHeart : il s'ouvre
    {
        const auto proj = dir.getChildFile ("Projets/Essai.lh4");
        proj.getParentDirectory().createDirectory();
        check (p.saveProject (proj), "projet enregistre");
        p.newProject();
        pump();
        check (s.getTrack ("Kick 808") == nullptr || ! s.getTrack ("Kick 808")->hasContent(), "nouveau projet vide");
        const juce::DragAndDropTarget::SourceDetails sd (lh::dnd::file (proj), &br, { 400, 400 });
        check (ed->isInterestedInDragSource (sd), "la fenetre principale accepte le .lh4");
        ed->itemDropped (sd);
        pump();
        check (s.getTrack ("Kick 808") != nullptr && s.getTrack ("Kick 808")->hasContent() && s.getTrack ("Chanson") != nullptr,
               "projet .lh4 lache : il s'ouvre avec ses pistes");
    }

    edp.reset();
    r.reset();
    dir.deleteRecursively();
    std::cout << "BROWSER : " << failures << " echec(s)" << std::endl;
    return failures == 0 ? 0 : 1;
}
} // namespace browsertest
