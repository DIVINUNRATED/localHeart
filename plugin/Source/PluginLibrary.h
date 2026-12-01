#pragma once
#include <juce_audio_processors/juce_audio_processors.h>

namespace lh
{
// Liste des plugins installés sur cet ordinateur (partagée par toutes les instances,
// gardée sur le disque : on ne rescanne jamais ce qui est déjà connu).
//
// Comme le « Manage plugins » de FL, le scan se fait en deux temps :
//  1. scan rapide (automatique à l'ouverture) : on lit les infos des plugins SANS les charger
//     (registre Audio Unit de macOS, fichier moduleinfo.json des VST3 récents). Quasi instantané.
//  2. scan complet (bouton) : on charge uniquement les VST3 restants, un par un.
class PluginLibrary : private juce::Timer,
                      public juce::ChangeBroadcaster
{
public:
    PluginLibrary();
    ~PluginLibrary() override;

    void startScan();
    bool isScanning() const          { return scanner != nullptr; }
    float getProgress() const        { return progress; }
    juce::String getScanText() const { return scanText; }
    int getNumKnown() const          { return getTypes().size(); }
    int getNumPendingSlow() const     { return pendingSlow; }

    juce::Array<juce::PluginDescription> getTypes() const;

    /** Retrouve le plugin décrit par un autre participant (même plugin, autre machine ou autre format). */
    bool findMatch (const juce::var& desc, juce::PluginDescription& out) const;

    static juce::var describe (const juce::PluginDescription&);

    std::unique_ptr<juce::AudioPluginInstance> create (const juce::PluginDescription&,
                                                       double sampleRate, int blockSize,
                                                       juce::String& error);

private:
    void timerCallback() override;
    void quickScan();
    juce::StringArray findSlowVst3();
    void save();
    juce::AudioPluginFormat* formatNamed (const juce::String&) const;

    juce::AudioPluginFormatManager formatManager;
    juce::KnownPluginList knownList;
    juce::File cacheFile, deadMansPedal;

    std::unique_ptr<juce::PluginDirectoryScanner> scanner;
    bool quickPending = true;
    int sinceSave = 0, pendingSlow = 0;
    float progress = 0.0f;
    juce::String scanText;
};
} // namespace lh
