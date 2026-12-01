#include "PluginLibrary.h"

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
}

PluginLibrary::~PluginLibrary()
{
    stopTimer();
}

void PluginLibrary::save()
{
    if (auto xml = knownList.createXml())
        xml->writeTo (cacheFile);
}

void PluginLibrary::startScan()
{
    if (isScanning()) return;
    formatIndex = -1;
    progress = 0.0f;
    nextFormat();
    startTimer (5);
}

void PluginLibrary::nextFormat()
{
    scanner.reset();

    while (++formatIndex < formatManager.getNumFormats())
    {
        auto* f = formatManager.getFormat (formatIndex);
        if (f->getName() != "VST3" && f->getName() != "AudioUnit")
            continue;

        scanner = std::make_unique<juce::PluginDirectoryScanner> (
            knownList, *f, f->getDefaultLocationsToSearch(), true, deadMansPedal, false);
        return;
    }

    // Fini
    stopTimer();
    save();
    scanText = juce::String::fromUTF8 ("Scan terminé : ") + juce::String (knownList.getNumTypes()) + " plugins";
    progress = 1.0f;
    sendChangeMessage();
}

void PluginLibrary::timerCallback()
{
    if (scanner == nullptr) { stopTimer(); return; }

    juce::String name;
    bool more = scanner->scanNextFile (true, name);
    progress = scanner->getProgress();
    auto fmt = formatManager.getFormat (formatIndex)->getName();
    scanText = "Scan " + fmt + " : " + juce::File::createFileWithoutCheckingPath (name).getFileName();
    sendChangeMessage();

    if (! more)
    {
        save();
        nextFormat();
    }
}

juce::Array<juce::PluginDescription> PluginLibrary::getTypes() const
{
    juce::Array<juce::PluginDescription> out;
    for (auto& d : knownList.getTypes())
        if (! d.name.containsIgnoreCase ("localHeart"))
            out.add (d);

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
    return formatManager.createPluginInstance (d, sampleRate, blockSize, error);
}
} // namespace lh
