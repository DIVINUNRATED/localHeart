#pragma once
// Entrée audio de la carte son (micro, guitare, entrées analogiques), ouverte par localHeart à côté de FL :
// vumètres, gain, écoute dans la sortie du plugin, et enregistrement (REC + lecture) en clip audio partagé.
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_formats/juce_audio_formats.h>

namespace lh
{
class AudioInput : private juce::AudioIODeviceCallback, private juce::ChangeListener
{
public:
    AudioInput();
    ~AudioInput() override;

    juce::AudioDeviceManager& getDeviceManager()     { return dm; }

    /** Ouvre l'entrée : réglages sauvés, sinon l'entrée par défaut, à la fréquence de FL si elle la prend. Renvoie l'erreur. */
    juce::String open (double preferredRate);
    void close();
    bool isOpen() const;
    /** « Scarlett 2i2 USB : entrées 1 + 2, 44100 Hz, 256 échantillons (5,8 ms) » */
    juce::String describe() const;

    std::atomic<float> gainDb { 0.0f };
    std::atomic<bool> monitor { false }, armed { false };
    /** Insert du mixer qui reçoit l'entrée (-1 : aucun) et quelles entrées : 0 = 1 + 2 (stéréo), 1 = entrée 1, 2 = entrée 2 */
    std::atomic<int> routeInsert { -1 }, routeChans { 0 };

    float level (int ch) const                       { return ch >= 0 && ch < 2 ? peaks[(size_t) ch].load() : 0.0f; }
    bool takeClip (int ch)                           { return ch >= 0 && ch < 2 && clips[(size_t) ch].exchange (false); }
    int numChannels() const                          { return activeChannels.load(); }
    double deviceRate() const                        { return rate.load(); }

    // --- thread audio de FL (processBlock) ---
    /** recordNow : REC + lecture + entrée armée ; ppq : position au début du bloc ; latency : latence de sortie estimée */
    void transport (bool recordNow, double ppq, int latencySamples);
    /** Ajoute l'entrée à la sortie (écoute) ; rien si la fréquence n'est pas celle de FL */
    void addMonitor (juce::AudioBuffer<float>&, int numSamples, double hostRate);
    /** Ajoute l'entrée dans le tampon d'un insert (routeChans), même sans l'écoute */
    void addToInsert (juce::AudioBuffer<float>&, int numSamples, double hostRate);

    // --- thread message ---
    struct Take { juce::File file; double startPpq = 0.0; double seconds = 0.0; };
    /** À appeler souvent : prépare le fichier quand c'est armé, termine la prise. true = une prise est prête. */
    bool poll (Take& finished);
    bool isRecording() const                         { return writing.load(); }
    double recordedSeconds() const                   { const double r = rate.load(); return r > 0.0 ? (double) written.load() / r : 0.0; }
    static juce::File takesFolder();

private:
    void audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut, int n,
                                           const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void prepareWriter();
    void dropWriter();

    juce::AudioDeviceManager dm;
    bool initialised = false, listening = false;
    std::atomic<int> activeChannels { 0 }, inputLatency { 0 };
    std::atomic<double> rate { 0.0 };
    std::array<std::atomic<float>, 2> peaks {};
    std::array<std::atomic<bool>, 2> clips {};
    juce::AudioBuffer<float> scratch;

    // Écoute : FIFO stéréo, écrite par la carte son, lue par FL
    static constexpr int fifoSize = 1 << 15;
    juce::AbstractFifo fifo { fifoSize };
    juce::AudioBuffer<float> fifoBuf { 2, fifoSize };

    // Enregistrement
    juce::TimeSliceThread writerThread { "localHeart entree" };
    juce::CriticalSection writerLock;
    std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> writer;
    juce::File writerFile;
    std::atomic<bool> recWanted { false }, writing { false }, finished { false };
    std::atomic<double> recStartPpq { 0.0 };
    std::atomic<juce::int64> written { 0 };
    std::atomic<int> hostLatency { 0 };
    int skip = 0;
};
}
