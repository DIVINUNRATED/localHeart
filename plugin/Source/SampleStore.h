#pragma once
// Samples partagés avec la room : chaque fichier audio est identifié par son empreinte
// (« 3f2a…c1.wav »), gardé dans un cache sur le disque, envoyé une seule fois.
// Celui à qui il manque un sample le demande ; le serveur le fait suivre.
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>
#include <map>
#include <memory>
#include <set>

namespace lh
{
class Session;

class SampleStore : public juce::ChangeBroadcaster
{
public:
    explicit SampleStore (Session&);
    ~SampleStore() override;

    struct Sample
    {
        juce::AudioBuffer<float> audio;     // stéréo
        double sampleRate = 44100.0;
        juce::String id, name;
        double seconds() const              { return sampleRate > 0.0 ? audio.getNumSamples() / sampleRate : 0.0; }
    };

    /** Ajoute un fichier audio (copié dans le cache, envoyé à la room). Renvoie son id, vide si illisible. */
    juce::String addFile (const juce::File&, juce::String& error);
    /** Le son décodé, ou nullptr s'il n'est pas encore là (il est alors demandé / décodé). Tous threads. */
    std::shared_ptr<const Sample> get (const juce::String& id);
    juce::String nameOf (const juce::String& id) const;
    bool hasFile (const juce::String& id) const   { return fileFor (id).existsAsFile(); }
    juce::File fileFor (const juce::String& id) const;
    juce::File getDirectory() const                { return dir; }
    static bool isAudioFile (const juce::File&);
    static juce::String validId (const juce::String&);

    // Session -> store (thread message)
    void received (const juce::var& header, const char* data, size_t bytes);
    void wanted (const juce::String& id);
    void online();

    /** Appelé (thread message) quand un sample devient disponible. Tous threads ; renvoie un jeton pour unwatch. */
    int watch (std::function<void()>);
    void unwatch (int token);

private:
    void startDecode (const juce::String& id);
    void upload (const juce::String& id);

    Session& session;
    juce::File dir;
    juce::AudioFormatManager formats;
    juce::ThreadPool pool { 1 };
    mutable juce::CriticalSection lock;
    std::map<juce::String, std::shared_ptr<const Sample>> decoded;
    std::set<juce::String> decoding, requested, failed;
    juce::CriticalSection watchLock;
    std::map<int, std::function<void()>> watchers;
    int nextWatch = 1;

    JUCE_DECLARE_WEAK_REFERENCEABLE (SampleStore)
    JUCE_DECLARE_NON_COPYABLE (SampleStore)
};
} // namespace lh
