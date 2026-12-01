#pragma once
#include <juce_audio_processors/juce_audio_processors.h>

namespace lh
{
// Liste des plugins installés sur cet ordinateur (partagée par toutes les instances).
// Le scan se fait petit à petit sur le thread message, et le résultat est gardé en cache.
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

    juce::Array<juce::PluginDescription> getTypes() const;

    /** Retrouve le plugin décrit par un autre participant (même plugin, autre machine ou autre format). */
    bool findMatch (const juce::var& desc, juce::PluginDescription& out) const;

    static juce::var describe (const juce::PluginDescription&);

    std::unique_ptr<juce::AudioPluginInstance> create (const juce::PluginDescription&,
                                                       double sampleRate, int blockSize,
                                                       juce::String& error);

private:
    void timerCallback() override;
    void nextFormat();
    void save();

    juce::AudioPluginFormatManager formatManager;
    juce::KnownPluginList knownList;
    juce::File cacheFile, deadMansPedal;

    std::unique_ptr<juce::PluginDirectoryScanner> scanner;
    int formatIndex = -1;
    float progress = 0.0f;
    juce::String scanText;
};
} // namespace lh
