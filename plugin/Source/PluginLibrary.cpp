#include "PluginLibrary.h"
#include "BuiltinFx.h"
#include <set>

#if JUCE_MAC
 #include <AudioToolbox/AudioToolbox.h>
#endif

namespace lh
{
static juce::File appDataDir()
{
   #if JUCE_MAC
    auto d = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                 .getChildFile ("Application Support/localHeart");
   #else
    auto d = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("localHeart");
   #endif
    d.createDirectory();
    return d;
}

PluginLibrary::PluginLibrary()
{
    juce::addDefaultFormatsToManager (formatManager);

    cacheFile = appDataDir().getChildFile ("plugins.xml");
    deadMansPedal = appDataDir().getChildFile ("scan-en-cours.txt");

    if (auto xml = juce::XmlDocument::parse (cacheFile))
        knownList.recreateFromXml (*xml);

    // Un plugin a fait planter le dernier scan : il est mis de côté
    if (deadMansPedal.existsAsFile())
        juce::PluginDirectoryScanner::applyBlacklistingsFromDeadMansPedal (knownList, deadMansPedal);

    // Scan rapide automatique, une fois que FL a fini de charger
    startTimer (1500);
}

PluginLibrary::~PluginLibrary()
{
    stopTimer();
}

juce::AudioPluginFormat* PluginLibrary::formatNamed (const juce::String& n) const
{
    for (int i = 0; i < formatManager.getNumFormats(); ++i)
        if (formatManager.getFormat (i)->getName() == n)
            return formatManager.getFormat (i);
    return nullptr;
}

void PluginLibrary::save()
{
    if (auto xml = knownList.createXml())
        xml->writeTo (cacheFile);
    sinceSave = 0;
}

#if JUCE_MAC
static juce::String osTypeString (OSType t)
{
    const char c[4] = { (char) ((t >> 24) & 0xff), (char) ((t >> 16) & 0xff), (char) ((t >> 8) & 0xff), (char) (t & 0xff) };
    return juce::String (c, 4);
}
#endif

void PluginLibrary::quickScan()
{
    int added = 0;

   #if JUCE_MAC
    // Audio Units : le registre de macOS donne nom, fabricant et type sans charger le plugin.
    // Ceux qu'on connaît déjà, rangés une fois pour toutes : avec 1500 plugins, comparer chacun à toute la liste prenait des secondes.
    std::set<juce::String> known;
    for (auto& k : knownList.getTypes())
        if (k.pluginFormatName == "AudioUnit") known.insert (k.fileOrIdentifier);

    AudioComponent comp = nullptr;
    for (;;)
    {
        AudioComponentDescription cd {};
        comp = AudioComponentFindNext (comp, &cd);
        if (comp == nullptr) break;
        if (AudioComponentGetDescription (comp, &cd) != noErr) continue;

        const bool instrument = cd.componentType == kAudioUnitType_MusicDevice;
        if (! instrument && cd.componentType != kAudioUnitType_Effect && cd.componentType != kAudioUnitType_MusicEffect)
            continue;
        if ((cd.componentFlags & kAudioComponentFlag_IsV3AudioUnit) != 0)
            continue; // les AUv3 demandent un chargement asynchrone

        juce::PluginDescription d;
        d.pluginFormatName = "AudioUnit";
        d.fileOrIdentifier = juce::String ("AudioUnit:") + (instrument ? "Synths/" : "Effects/")
                           + osTypeString (cd.componentType) + "," + osTypeString (cd.componentSubType) + ","
                           + osTypeString (cd.componentManufacturer);
        d.uniqueId = d.deprecatedUid = ((int) cd.componentType) ^ ((int) cd.componentSubType) ^ ((int) cd.componentManufacturer);

        if (known.count (d.fileOrIdentifier) != 0)
            continue;

        CFStringRef cfName = nullptr;
        juce::String name;
        if (AudioComponentCopyName (comp, &cfName) == noErr && cfName != nullptr)
        {
            name = juce::String::fromCFString (cfName);
            CFRelease (cfName);
        }
        juce::String maker;
        if (name.containsChar (':'))
        {
            maker = name.upToFirstOccurrenceOf (":", false, false).trim();
            name = name.fromFirstOccurrenceOf (":", false, false).trim();
        }
        if (name.isEmpty()) continue;

        UInt32 version = 0;
        AudioComponentGetVersion (comp, &version);

        d.name = d.descriptiveName = name;
        d.manufacturerName = maker;
        d.version = juce::String ((version >> 16) & 0xffff) + "." + juce::String ((version >> 8) & 0xff) + "." + juce::String (version & 0xff);
        d.category = instrument ? "Synth" : "Effect";
        d.isInstrument = instrument;
        d.numInputChannels = instrument ? 0 : 2;
        d.numOutputChannels = 2;
        d.lastInfoUpdateTime = juce::Time::getCurrentTime();

        if (knownList.addType (d))
            ++added;
    }
   #endif

    // VST3 : ceux qui ont un moduleinfo.json se lisent sans être chargés (JUCE s'en occupe).
    if (auto* vst3 = formatNamed ("VST3"))
    {
        for (auto& f : vst3->searchPathsForPlugins (vst3->getDefaultLocationsToSearch(), true, false))
        {
            if (knownList.isListingUpToDate (f, *vst3)) continue;
            if (knownList.getBlacklistedFiles().contains (f)) continue;

            juce::File bundle (f);
            const bool hasInfo = bundle.getChildFile ("Contents/Resources/moduleinfo.json").existsAsFile()
                              || bundle.getChildFile ("Contents/moduleinfo.json").existsAsFile();
            if (! hasInfo) continue;

            juce::OwnedArray<juce::PluginDescription> found;
            knownList.scanAndAddFile (f, true, found, *vst3);
            added += found.size();
        }
    }

    pendingSlow = findSlowVst3().size();
    if (added > 0) save();

    scanText = juce::String (getNumKnown()) + " plugins"
             + (pendingSlow > 0 ? " · " + juce::String (pendingSlow) + juce::String::fromUTF8 (" VST3 à scanner") : juce::String());
    sendChangeMessage();
}

juce::StringArray PluginLibrary::findSlowVst3()
{
    juce::StringArray out;
    if (auto* vst3 = formatNamed ("VST3"))
        for (auto& f : vst3->searchPathsForPlugins (vst3->getDefaultLocationsToSearch(), true, false))
            if (! knownList.isListingUpToDate (f, *vst3) && ! knownList.getBlacklistedFiles().contains (f))
                out.add (f);
    return out;
}

void PluginLibrary::startScan()
{
    if (isScanning()) return;

    quickPending = false;
    quickScan();

    auto slow = findSlowVst3();
    auto* vst3 = formatNamed ("VST3");
    if (slow.isEmpty() || vst3 == nullptr)
    {
        scanText = juce::String (getNumKnown()) + juce::String::fromUTF8 (" plugins · tout est à jour");
        progress = 1.0f;
        sendChangeMessage();
        return;
    }

    scanner = std::make_unique<juce::PluginDirectoryScanner> (knownList, *vst3, juce::FileSearchPath(),
                                                              true, deadMansPedal, false);
    scanner->setFilesOrIdentifiersToScan (slow);
    progress = 0.0f;
    startTimer (5);
}

void PluginLibrary::timerCallback()
{
    if (quickPending)
    {
        quickPending = false;
        stopTimer();
        quickScan();
        return;
    }

    if (scanner == nullptr) { stopTimer(); return; }

    juce::String name;
    const bool more = scanner->scanNextFile (true, name);
    progress = scanner->getProgress();
    scanText = juce::File::createFileWithoutCheckingPath (name).getFileNameWithoutExtension();

    if (++sinceSave >= 5) save(); // sauvegarde au fur et à mesure : rien n'est perdu si FL plante

    if (! more)
    {
        stopTimer();
        scanner.reset();
        save();
        pendingSlow = findSlowVst3().size();
        scanText = juce::String (getNumKnown()) + juce::String::fromUTF8 (" plugins · scan terminé");
        progress = 1.0f;
    }
    sendChangeMessage();
}

juce::Array<juce::PluginDescription> PluginLibrary::getTypes() const
{
    juce::Array<juce::PluginDescription> out;
    for (auto& d : knownList.getTypes())
        if (! d.name.containsIgnoreCase ("localHeart"))
            out.add (d);
    for (auto& i : builtin::list())                 // sons intégrés : toujours là
        out.add (builtin::describe (i));

    std::sort (out.begin(), out.end(), [] (const auto& a, const auto& b)
    {
        auto c = a.manufacturerName.compareIgnoreCase (b.manufacturerName);
        return c != 0 ? c < 0 : a.name.compareIgnoreCase (b.name) < 0;
    });
    return out;
}

juce::var PluginLibrary::describe (const juce::PluginDescription& d)
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("name", d.name);
    o->setProperty ("manufacturer", d.manufacturerName);
    o->setProperty ("format", d.pluginFormatName);
    o->setProperty ("uid", d.uniqueId);
    o->setProperty ("file", d.fileOrIdentifier);
    o->setProperty ("instrument", d.isInstrument);
    return juce::var (o);
}

bool PluginLibrary::findMatch (const juce::var& desc, juce::PluginDescription& out) const
{
    // Sons intégrés à localHeart : tout le monde les a
    if (desc.getProperty ("format", "").toString() == builtin::formatName)
    {
        auto* i = builtin::find (desc.getProperty ("file", "").toString());
        if (i == nullptr) return false;
        out = builtin::describe (*i);
        return true;
    }
    // Tests : faire comme si cet ordinateur n'avait aucun plugin
    static const bool none = juce::SystemStats::getEnvironmentVariable ("LOCALHEART_NO_PLUGINS", {}) == "1";
    if (none) return false;

    auto name = desc.getProperty ("name", "").toString();
    auto maker = desc.getProperty ("manufacturer", "").toString();
    auto format = desc.getProperty ("format", "").toString();
    auto uid = (int) desc.getProperty ("uid", 0);

    const juce::PluginDescription* best = nullptr;
    int bestScore = 0;
    const auto types = knownList.getTypes();
    // Pour les tests : simule un plugin absent de cet ordinateur
    const auto hidden = juce::SystemStats::getEnvironmentVariable ("LOCALHEART_HIDE_PLUGIN", {});

    for (auto& d : types)
    {
        if (hidden.isNotEmpty() && d.name.containsIgnoreCase (hidden)) continue;
        int score = 0;
        if (d.pluginFormatName == format && d.uniqueId == uid && d.name == name)
            score = 100;                                   // exactement le même
        else if (d.name.equalsIgnoreCase (name) && d.manufacturerName.equalsIgnoreCase (maker))
            score = d.pluginFormatName == format ? 50 : (d.pluginFormatName == "VST3" ? 40 : 30); // même plugin, autre format

        if (score > bestScore) { bestScore = score; best = &d; }
    }

    if (best == nullptr) return false;
    out = *best;
    return true;
}

std::unique_ptr<juce::AudioPluginInstance> PluginLibrary::create (const juce::PluginDescription& d,
                                                                  double sampleRate, int blockSize,
                                                                  juce::String& error)
{
    if (builtin::isBuiltin (d))
    {
        auto p = builtin::create (d.fileOrIdentifier);
        if (p == nullptr) { error = "Son intégré inconnu : " + d.name; return nullptr; }
        p->setRateAndBufferSizeDetails (sampleRate, blockSize);
        return p;
    }
    return formatManager.createPluginInstance (d, sampleRate, blockSize, error);
}
} // namespace lh
