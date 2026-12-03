// lhtest : banc de test de localHeart sans FL Studio.
// Crée le plugin directement, lui donne un état (piste + notes + rack), simule la lecture
// à 120 BPM pendant N secondes, puis écrit l'état final et le niveau audio produit.
//
//   lhtest --state etat.json --seconds 10 --out sortie.json
//   lhtest --register-dls        (ajoute le synthé Apple intégré au cache de plugins)
#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include <iostream>
#include <thread>
#include "../Source/PluginProcessor.h"
#include "../Source/MidiImport.h"
#include "../Source/PluginEditor.h"
#include "ControlTest.h"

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

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

struct TestPlayHead : juce::AudioPlayHead
{
    std::atomic<double> ppq { 0.0 };
    double wrap = 0.0;   // > 0 : simule FL qui reboucle son pattern (ex. 4 temps)
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p;
        p.setIsPlaying (true);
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

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    juce::StringArray args;
    for (int i = 1; i < argc; ++i) args.add (argv[i]);

    if (args.contains ("--register-dls"))
        return registerDls();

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
    // Test de la piste Control : souris et son  (--control-test)
    if (args.contains ("--control-test"))
        return controltest::run (dynamic_cast<LocalHeartProcessor&> (*proc), arg (args, "--control-snapshot"), [] { pumpMessages(); });

    // Option : activer le patch modulaire de départ  (--default-patch)
    if (args.contains ("--studio-patch"))
        if (auto* lhp = dynamic_cast<LocalHeartProcessor*> (proc.get()))
            lhp->setPatch (lh::mod::Patch::makePreset (5));
    if (args.contains ("--default-patch"))
        if (auto* lhp = dynamic_cast<LocalHeartProcessor*> (proc.get()))
            lhp->setPatch (lh::mod::Patch::makeDefault());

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
            head.ppq = head.ppq.load() + 512.0 / 48000.0 * 2.0; // 120 BPM = 2 temps/s
            const double rms = 0.5 * (buf.getRMSLevel (0, 0, 512) + buf.getRMSLevel (1, 0, 512));
            if (rms > maxRms) maxRms = rms;
            if (rms > 1.0e-4) ++loudBlocks;
            sumRms = sumRms + rms;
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
    auto snapPath = arg (args, "--snapshot");
    if (snapPath.isNotEmpty())
    {
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc->createEditorIfNeeded());
        if (args.contains ("--sound-page"))
            for (auto* c : ed->getChildren())
                if (auto* page = dynamic_cast<SoundDesignPage*> (c)) { page->setVisible (true); page->open(); }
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
        std::cout << "bibliotheque_midi=" << lhp->getSession().getMidiLibrary().size() << std::endl;
    std::cout << "blocs=" << blocks.load() << " blocs_avec_son=" << loudBlocks.load()
              << " rms_max=" << maxRms.load() << std::endl;

    proc->releaseResources();
    proc.reset();
    return 0;
}
