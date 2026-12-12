// lhtest : banc de test de localHeart sans FL Studio.
// Crée le plugin directement, lui donne un état (piste + notes + rack), simule la lecture
// à 120 BPM pendant N secondes, puis écrit l'état final et le niveau audio produit.
//
//   lhtest --state etat.json --seconds 10 --out sortie.json
//   lhtest --register-dls        (ajoute le synthé Apple intégré au cache de plugins)
#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include <cstdlib>
#include <iostream>
#include <thread>
#include "../Source/PluginProcessor.h"
#include "../Source/MidiImport.h"
#include "../Source/BuiltinFx.h"
#include "../Source/SampleStore.h"
#include "../Source/PluginEditor.h"
#include "ControlTest.h"
#include "MixTest.h"
#include "SongTest.h"
#include "MixerTest.h"
#include "BrowserTest.h"
#include "StudioTest.h"
#include "PerfTest.h"
#include "NetTest.h"
#include "FstTest.h"
#include "CursorTest.h"

#if JUCE_MAC
 #include <CoreFoundation/CoreFoundation.h>
#elif JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

// Traite les messages en attente pendant ~10 ms (timers, réseau, interface)
static void pumpMessages()
{
   #if JUCE_MAC
    CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.01, true);
   #elif JUCE_WINDOWS
    MSG msg;
    while (PeekMessageW (&msg, nullptr, 0, 0, PM_REMOVE))
    {
        TranslateMessage (&msg);
        DispatchMessageW (&msg);
    }
    Sleep (10);
   #else
    juce::Thread::sleep (10);
   #endif
}

// Pareil, mais réveillée dès qu'un message arrive : pour mesurer un retard sans compter l'attente du test
static void pumpUntilMessage()
{
   #if JUCE_WINDOWS
    MsgWaitForMultipleObjects (0, nullptr, FALSE, 10, QS_ALLINPUT);
    MSG msg;
    while (PeekMessageW (&msg, nullptr, 0, 0, PM_REMOVE))
    {
        TranslateMessage (&msg);
        DispatchMessageW (&msg);
    }
   #else
    pumpMessages();
   #endif
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

struct TestPlayHead : juce::AudioPlayHead
{
    std::atomic<double> ppq { 0.0 };
    std::atomic<bool> playing { true };
    double wrap = 0.0;   // > 0 : simule FL qui reboucle son pattern (ex. 4 temps)
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p;
        p.setIsPlaying (playing.load());
        p.setBpm (120.0);
        p.setPpqPosition (wrap > 0.0 ? std::fmod (ppq.load(), wrap) : ppq.load());
        p.setTimeSignature (TimeSignature { 4, 4 });
        return p;
    }
};


static juce::String arg (const juce::StringArray& a, const juce::String& k, const juce::String& def = {})
{
    auto i = a.indexOf (k);
    return i >= 0 && i + 1 < a.size() ? a[i + 1] : def;
}

static int registerDls()
{
    juce::AudioPluginFormatManager fm;
    juce::addDefaultFormatsToManager (fm);
    juce::AudioPluginFormat* au = nullptr;
    for (int i = 0; i < fm.getNumFormats(); ++i)
        if (fm.getFormat (i)->getName() == "AudioUnit") au = fm.getFormat (i);
    if (au == nullptr) return 1;

    auto cache = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                     .getChildFile ("Application Support/localHeart/plugins.xml");
    cache.getParentDirectory().createDirectory();
    juce::KnownPluginList list;
    if (auto xml = juce::XmlDocument::parse (cache)) list.recreateFromXml (*xml);

    juce::OwnedArray<juce::PluginDescription> found;
    au->findAllTypesForFile (found, "AudioUnit:Synths/aumu,dls ,appl");
    for (auto* d : found)
    {
        list.addType (*d);
        std::cout << "ajouté : " << d->name << " uid=" << d->uniqueId << std::endl;
    }
    if (auto xml = list.createXml()) xml->writeTo (cache);
    return found.isEmpty() ? 1 : 0;
}

static void setEnvDefault (const char* name, const juce::String& value)
{
    if (juce::SystemStats::getEnvironmentVariable (name, {}).isNotEmpty()) return;
   #if JUCE_WINDOWS
    _putenv_s (name, value.toRawUTF8());
   #else
    setenv (name, value.toRawUTF8(), 1);
   #endif
}

int main (int argc, char** argv)
{
    // Réglages de l'interface et samples des tests : à part, jamais ceux de l'utilisateur
    {
        const auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("lhtest-" + juce::String (juce::Time::currentTimeMillis()));
        setEnvDefault ("LOCALHEART_UI_SETTINGS", tmp.getChildFile ("interface.settings").getFullPathName());
        setEnvDefault ("LOCALHEART_SAMPLES", tmp.getChildFile ("Samples").getFullPathName());
        setEnvDefault ("LOCALHEART_FL_DIR", tmp.getChildFile ("FL Studio/Settings/Hardware/localHeart").getFullPathName());
        setEnvDefault ("LOCALHEART_TESTS", LH_TESTS_DIR);
    }
    juce::ScopedJuceInitialiser_GUI init;
    juce::StringArray args;
    for (int i = 1; i < argc; ++i) args.add (argv[i]);

    if (args.contains ("--register-dls"))
        return registerDls();

    // Mise à jour automatique, depuis un faux GitHub local (voir Tests/ci/update.sh)
    if (args.contains ("--update-test"))
    {
        lh::Updater::Config c;
        c.current = arg (args, "--from", "0.2.5");
        c.manifestUrl = arg (args, "--update-test") + "/latest/version.json";
        c.filesUrl = arg (args, "--update-test") + "/v%V%/";
        c.workDir = juce::File (arg (args, "--work"));
        c.bundle = juce::File (arg (args, "--bundle"));
        c.helper = juce::File (arg (args, "--helper", "/rien"));
        c.quiet = true;
        lh::Updater u (c);
        u.begin();
        using S = lh::Updater::State;
        for (int i = 0; i < 600 && (u.getState() == S::idle || u.getState() == S::checking || u.getState() == S::downloading); ++i)
            juce::Thread::sleep (100);
        std::cout << "ETAT " << (int) u.getState() << " " << u.describe() << std::endl;
        if (args.contains ("--cancel")) u.setEnabled (false);
        juce::Thread::sleep (arg (args, "--hold", "0").getIntValue() * 1000);
        return 0;
    }

    // Essai avec le vrai FL : installe le script, ouvre l'entrée MIDI « localHeart », attend une réponse de FL
    if (args.contains ("--fl-probe"))
    {
        auto proc = std::unique_ptr<juce::AudioProcessor> (createPluginFilter());
        auto& lhp = dynamic_cast<LocalHeartProcessor&> (*proc);
        const bool ok = lhp.getFlBridge().installScript();
        std::cout << "script " << (ok ? "installe" : "NON installe") << " : " << lh::FlBridge::folder().getFullPathName() << std::endl;
        std::unique_ptr<juce::MidiOutput> port (juce::MidiOutput::createNewDevice ("localHeart"));
        std::cout << "entree MIDI : " << (port != nullptr ? "ouverte" : "ECHEC") << std::endl;
        const auto f = lh::FlBridge::folder().getChildFile ("from-fl.json");
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        const double secs = arg (args, "--fl-probe", "20").getDoubleValue();
        while (juce::Time::getMillisecondCounterHiRes() - t0 < secs * 1000.0)
        {
            pumpMessages();
            const auto j = juce::JSON::parse (f.loadFileAsString());
            if (j.isObject() && (double) j["time"] > juce::Time::currentTimeMillis() / 1000.0 - 3.0)
            {
                std::cout << "FL REPOND apres " << (int) ((juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0) << " s : " << f.loadFileAsString() << std::endl;
                return 0;
            }
            juce::Thread::sleep (200);
        }
        std::cout << "FL n a pas repondu" << std::endl;
        return 2;
    }

    if (args.contains ("--mix-test"))
        return mixtest::run ([] { pumpMessages(); });
    // Mixer : inserts, effets, envois, sidechain, solo, Master, sampler, projet  (--mixer-test)
    if (args.contains ("--mixer-test"))
        return mixertest::run ([] { pumpMessages(); });
    // Browser : rangement, écoute, glisser-déposer partout  (--browser-test)
    if (args.contains ("--browser-test"))
        return browsertest::run ([] { pumpMessages(); });
    // Plein écran, lien avec FL, palette, sampler, mixer façon FL, audio  (--studio-test)
    if (args.contains ("--studio-test"))
        return studiotest::run ([] { pumpMessages(); });
    // Presets .fst de FL dans le mixer, « + » des inserts, tempo de FL  (--fst-test [--fst-file x.fst])
    if (args.contains ("--fst-test"))
        return fsttest::run (arg (args, "--fst-file"), [] { pumpMessages(); });

    // Souris des autres dans toutes les fenêtres, avec un vrai serveur  (--cursor-test, voir ci/cursors-room.sh)
    if (args.contains ("--cursor-test"))
        return cursortest::run ([] { pumpMessages(); });

    auto stateFile = juce::File (arg (args, "--state"));
    auto outFile = juce::File (arg (args, "--out"));
    const double seconds = arg (args, "--seconds", "10").getDoubleValue();

    std::unique_ptr<juce::AudioProcessor> proc (createPluginFilter());

    TestPlayHead head;
    head.wrap = arg (args, "--fl-loop-beats", "0").getDoubleValue();
    proc->setPlayHead (&head);
    proc->setPlayConfigDetails (0, 2, 48000.0, 512);
    proc->prepareToPlay (48000.0, 512);

    if (stateFile.existsAsFile())
    {
        auto s = stateFile.loadFileAsString();
        proc->setStateInformation (s.toRawUTF8(), (int) s.getNumBytesAsUTF8());
    }

    if (args.contains ("--notes-snapshot"))
    {
        controltest::notesSnapshot (dynamic_cast<LocalHeartProcessor&> (*proc), arg (args, "--notes-snapshot"), [] { pumpMessages(); });
        return 0;
    }
    // Retard du réseau, avec deux vrais serveurs  (--net-test <adresse> <autre adresse>, voir ci/net-room.sh)
    if (const int i = args.indexOf ("--net-test"); i >= 0)
        return nettest::run (dynamic_cast<LocalHeartProcessor&> (*proc), args[i + 1], args[i + 2], [] { pumpUntilMessage(); });
    // Mesures : charge du processeur et temps de calcul du son  (--perf-test)
    if (args.contains ("--perf-test"))
        return perftest::run (arg (args, "--perf-seconds", "4").getDoubleValue(), [] { pumpMessages(); });
    // Patterns, playlist, transport, annulation, outils, projet, interface  (--song-test)
    if (args.contains ("--song-test"))
        return songtest::run (dynamic_cast<LocalHeartProcessor&> (*proc), [] { pumpMessages(); });
    // Test de la piste Control : souris et son  (--control-test)
    if (args.contains ("--control-test"))
        return controltest::run (dynamic_cast<LocalHeartProcessor&> (*proc), arg (args, "--control-snapshot"), [] { pumpMessages(); });

    // Option : mettre un vrai plugin sur la piste, pris dans la liste des plugins connus  (--instrument DLSMusicDevice)
    if (const auto wantedPlugin = arg (args, "--instrument"); wantedPlugin.isNotEmpty())
    {
        auto& lhp = dynamic_cast<LocalHeartProcessor&> (*proc);
        bool found = false;
        for (auto& d : lhp.getLibrary().getTypes())
            if (! found && d.isInstrument && d.name.containsIgnoreCase (wantedPlugin))
            {
                found = true;
                auto t = lhp.getTrack();
                t.slots[0].used = true;
                t.slots[0].plugin = lh::PluginLibrary::describe (d);
                lhp.getSession().publishTrack (t);
            }
        std::cout << "instrument=" << (found ? "ok" : "absent") << std::endl;
        if (! found) return 3;
    }

    // Scénario : actions à des moments précis  (--do "3 play" --do "6 hit 72" --do "8 lock"…)
    struct Step { double at; juce::StringArray cmd; };
    std::vector<Step> steps;
    for (int i = 0; i + 1 < args.size(); ++i)
        if (args[i] == "--do")
        {
            auto t = juce::StringArray::fromTokens (args[i + 1], " ", {});
            const double at = t[0].getDoubleValue();
            t.remove (0);
            steps.push_back ({ at, t });
        }
    if (args.contains ("--stopped")) head.playing = false;
    std::vector<double> perSecond;              // niveau max, demi-seconde par demi-seconde

    std::atomic<bool> run { true };
    std::atomic<double> maxRms { 0.0 }, sumRms { 0.0 };
    std::atomic<int> blocks { 0 }, loudBlocks { 0 };
    std::thread audio ([&]
    {
        juce::AudioBuffer<float> buf (2, 512);
        juce::MidiBuffer midi;
        auto next = std::chrono::steady_clock::now();
        while (run)
        {
            buf.clear();
            midi.clear();
            proc->processBlock (buf, midi);
            if (head.playing.load()) head.ppq = head.ppq.load() + 512.0 / 48000.0 * 2.0; // 120 BPM = 2 temps/s
            const double rms = 0.5 * (buf.getRMSLevel (0, 0, 512) + buf.getRMSLevel (1, 0, 512));
            if (rms > maxRms) maxRms = rms;
            if (rms > 1.0e-4) ++loudBlocks;
            sumRms = sumRms + rms;
            const size_t slot = (size_t) (blocks.load() * 512 / 24000);
            if (perSecond.size() <= slot) perSecond.resize (slot + 1, 0.0);
            perSecond[slot] = juce::jmax (perSecond[slot], rms);
            ++blocks;
            next += std::chrono::microseconds (10667);
            std::this_thread::sleep_until (next);
        }
    });

    // Option : ajouter une note pendant la session  (--add-note 72 --at 5)
    const int addPitch = arg (args, "--add-note", "-1").getIntValue();
    const double addAt = arg (args, "--at", "5").getDoubleValue();
    bool added = false;

    // Option : importer un .mid dans la bibliothèque partagée de la room  (--import-midi fichier.mid)
    const auto midiPath = arg (args, "--import-midi");
    bool midiDone = midiPath.isEmpty();

    // Boucle de messages pendant N secondes
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    const auto end = t0 + seconds * 1000.0;
    while (juce::Time::getMillisecondCounterHiRes() < end)
    {
        pumpMessages();
        if (! midiDone && juce::Time::getMillisecondCounterHiRes() - t0 > 2000.0)
        {
            midiDone = true;
            lh::MidiItem item;
            juce::String err;
            auto* lhp = dynamic_cast<LocalHeartProcessor*> (proc.get());
            if (lh::importMidiFile (juce::File (midiPath), item, err))
            {
                lhp->getSession().addMidi (item);
                std::cout << "midi importé : " << item.name << " (" << item.notes.size() << " notes)" << std::endl;
            }
            else std::cout << "midi : " << err << std::endl;
        }
        for (auto& st : steps)
        {
            if (st.at < 0.0 || juce::Time::getMillisecondCounterHiRes() - t0 < st.at * 1000.0) continue;
            st.at = -1.0;
            auto& lhp = dynamic_cast<LocalHeartProcessor&> (*proc);
            const auto c = st.cmd[0];
            if (c == "play") { head.ppq = 0.0; head.playing = true; }
            else if (c == "stop") head.playing = false;
            else if (c == "hit") lhp.auditionNote (st.cmd[1].getIntValue());
            else if (c == "lock") lhp.getSession().lockIn();
            else if (c == "share") lhp.getSession().unlock (true);
            else if (c == "discard") lhp.getSession().unlock (false);
            else if (c == "open") lhp.openTrack (st.cmd[1]);
            else if (c == "del") lhp.deleteNote (st.cmd[1]);
            else if (c == "song") lhp.getSession().setSongMode (true);
            else if (c == "pattern") lhp.getSession().setSongMode (false);
            else if (c == "clip")                       // clip du pattern 1 posé dans la playlist au temps donné
            {
                lh::Clip cl;
                cl.id = "c" + st.cmd[1];
                cl.pat = lh::defaultPattern;
                cl.lane = 0;
                cl.start = st.cmd[1].getDoubleValue();
                cl.len = lhp.getSession().patternLength (lh::defaultPattern);
                lhp.getSession().setClip (cl);
            }
            else if (c == "note")
            {
                lh::Note n;
                n.id = "t" + st.cmd[1];
                n.pitch = st.cmd[1].getIntValue();
                n.start = 1.5;
                n.len = 0.5;
                lhp.setNote (n);
            }
            // Mixer et samples (Tests/ci/mixer-room.sh)
            else if (c == "insert") std::cout << "insert=" << lhp.mixAddInsert() << std::endl;
            else if (c == "route") lhp.setInsertOf (st.cmd[1], st.cmd[2].getIntValue());
            else if (c == "fx")
            {
                juce::String err;
                const bool ok = lhp.mixLoadFx (st.cmd[1].getIntValue(), st.cmd[2].getIntValue(), lh::builtin::describe (*lh::builtin::find (st.cmd[3])), err);
                std::cout << "fx " << st.cmd[3] << " " << (ok ? "ok" : err) << std::endl;
            }
            else if (c == "fxparam")
                if (auto* inst = lhp.getMixer().instance (st.cmd[1].getIntValue(), st.cmd[2].getIntValue()))
                    for (auto* prm : inst->getParameters())
                        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (prm); rp != nullptr && rp->getParameterID() == st.cmd[3])
                            rp->setValueNotifyingHost (rp->convertTo0to1 (st.cmd[4].getFloatValue()));
            if (c == "mixvol")
                if (auto* in = lhp.getSession().findInsert (st.cmd[1].getIntValue()))
                {
                    auto next = *in;
                    next.vol = st.cmd[2].getFloatValue();
                    lhp.mixSetInsert (st.cmd[1].getIntValue(), next);
                }
            if (c == "sample")                          // piste sampler avec ce fichier, 4 notes
            {
                juce::String err;
                const auto name = lhp.addSampleTrack (juce::File (st.cmd[1]), err);
                std::cout << "sample_track=" << name << " " << err << std::endl;
                for (int b = 0; b < 4; ++b)
                {
                    lh::Note n;
                    n.id = "s" + juce::String (b);
                    n.pitch = 60;
                    n.start = b;
                    n.len = 0.25;
                    lhp.setNote (n);
                }
            }
            else if (c == "dump")
            {
                juce::MemoryBlock m;
                proc->getStateInformation (m);
                juce::File (st.cmd[1]).replaceWithData (m.getData(), m.getSize());
            }
        }
        if (addPitch >= 0 && ! added && juce::Time::getMillisecondCounterHiRes() - t0 > addAt * 1000.0)
        {
            added = true;
            auto* lh = dynamic_cast<LocalHeartProcessor*> (proc.get());
            lh::Note n;
            n.id = lh->getSession().newId();
            n.pitch = addPitch;
            n.start = 3.0;
            n.len = 0.5;
            n.by = lh->getSession().getMyId();
            lh->setNote (n);
            std::cout << "note ajoutée : " << addPitch << std::endl;
        }
    }

    run = false;
    audio.join();

    // Option : capture de l'interface  (--snapshot fichier.png)
    if (args.contains ("--solo")) dynamic_cast<LocalHeartProcessor&> (*proc).getSession().toggleSolo (arg (args, "--solo"), true);
    auto snapPath = arg (args, "--snapshot");
    if (snapPath.isNotEmpty())
    {
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc->createEditorIfNeeded());
        if (args.contains ("--width")) ed->setSize (arg (args, "--width").getIntValue(), arg (args, "--height", "800").getIntValue());
        for (int i = 0; i < 20; ++i) pumpMessages();
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        juce::File f (snapPath);
        f.deleteFile();
        juce::FileOutputStream os (f);
        juce::PNGImageFormat().writeImageToStream (img, os);
    }

    juce::MemoryBlock mb;
    proc->getStateInformation (mb);
    if (outFile != juce::File())
        outFile.replaceWithData (mb.getData(), mb.getSize());

    if (auto* lhp = dynamic_cast<LocalHeartProcessor*> (proc.get()))
    {
        std::cout << "bibliotheque_midi=" << lhp->getSession().getMidiLibrary().size() << std::endl;
        // Mixer vu d'ici : inserts, effets (chargés ici ?), pistes routées ; samples reçus
        auto& se = lhp->getSession();
        for (int i : se.insertOrder())
        {
            auto* in = se.findInsert (i);
            std::cout << "mixer_insert=" << i << " vol=" << in->vol << " fx=";
            for (int sl = 0; sl < lh::kFxSlots; ++sl)
                if (in->fx[(size_t) sl].used)
                    std::cout << in->fx[(size_t) sl].pluginName().replace (" ", "_") << ":"
                              << (lhp->getMixer().status (i, sl) == lh::MixerEngine::FxStatus::local ? "local" : "absent") << ",";
            std::cout << std::endl;
            for (int sl = 0; sl < lh::kFxSlots; ++sl)
                if (auto* inst = lhp->getMixer().instance (i, sl))
                {
                    std::cout << "fxparam " << i << " " << sl;
                    for (auto* prm : inst->getParameters())
                        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (prm))
                            std::cout << " " << rp->getParameterID() << "=" << juce::String (rp->convertFrom0to1 (rp->getValue()), 2);
                    std::cout << std::endl;
                }
        }
        for (auto& [id, t] : se.getTracks())
        {
            if (t.insert != 0) std::cout << "route " << id << "=" << t.insert << std::endl;
            for (auto& sl : t.slots)
                if (sl.used)
                    if (const auto sid = lh::builtin::sampleOfState (sl.state); sid.isNotEmpty())
                        std::cout << "sample " << id << " fichier=" << (se.getSamples().hasFile (sid) ? 1 : 0)
                                  << " decode=" << (se.getSamples().get (sid) != nullptr ? 1 : 0) << std::endl;
        }
    }
    std::cout << "niveaux=";
    for (double v : perSecond) std::cout << juce::String (v, 4) << " ";
    std::cout << std::endl;
    std::cout << "blocs=" << blocks.load() << " blocs_avec_son=" << loudBlocks.load()
              << " rms_max=" << maxRms.load() << std::endl;

    proc->releaseResources();
    proc.reset();
    return 0;
}
