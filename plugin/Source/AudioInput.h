#pragma once
// Entrée audio de la carte son (micro, guitare, entrées analogiques), ouverte par localHeart à côté de FL :
// vumètres, gain, retour (s'entendre), et enregistrement (REC + lecture) en clip audio partagé.
//
// Deux chemins pour le retour, jamais les deux à la fois :
//  - direct : la carte son renvoie l'entrée dans sa propre sortie, dans le même appel (le plus rapide) ;
//  - par FL : l'entrée passe par localHeart (et ses effets si elle est branchée sur un insert du mixer).
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "DriftFifo.h"

namespace lh
{
class AudioInput : private juce::AudioIODeviceCallback, private juce::ChangeListener
{
public:
    AudioInput();
    ~AudioInput() override;

    juce::AudioDeviceManager& getDeviceManager()     { return dm; }

    /** Ouvre l'entrée : la carte choisie la dernière fois, sinon celle qui fait aussi la sortie du système
        (carte son externe), sinon l'entrée par défaut. La fréquence et le buffer en cours de la carte sont gardés :
        dans FL, les changer changerait aussi ceux de FL. Renvoie l'erreur. */
    juce::String open (double preferredRate);
    void close();
    bool isOpen() const;
    /** « Scarlett 2i2 USB : entrées 1 + 2, 44100 Hz, 256 échantillons (5,8 ms) » */
    juce::String describe() const;

    /** Entrées trouvées sur ce Mac / PC, et celle qui est ouverte */
    juce::StringArray deviceNames();
    juce::String deviceName() const;
    juce::String useDevice (const juce::String& name);

    std::atomic<float> gainDb { 0.0f };
    /** monitor : s'entendre. directWanted : par la carte son quand c'est possible */
    std::atomic<bool> monitor { false }, directWanted { true };
    /** Insert du mixer qui reçoit l'entrée (-1 : aucun) et quelles entrées : 0 = 1 + 2 (stéréo), 1 = entrée 1, 2 = entrée 2 */
    std::atomic<int> routeInsert { -1 }, routeChans { 0 };
    /** Ce qu'on écoute et enregistre : auto (une seule entrée branchée = au centre), entrée 1, entrée 2, stéréo */
    enum Chans { chAuto, ch1, ch2, chStereo };
    std::atomic<int> chans { chAuto };

    bool isArmed() const                             { return armed.load(); }
    /** Armer prépare tout de suite le fichier : la prise part au premier bloc */
    void setArmed (bool);

    float level (int ch) const                       { return ch >= 0 && ch < 2 ? peaks[(size_t) ch].load() : 0.0f; }
    bool takeClip (int ch)                           { return ch >= 0 && ch < 2 && clips[(size_t) ch].exchange (false); }
    int numChannels() const                          { return activeChannels.load(); }
    double deviceRate() const                        { return rate.load(); }
    /** Le retour passe-t-il par la carte son directement ? */
    bool isDirect() const                            { return monitor.load() && directWanted.load() && hasDirect.load() && routeInsert.load() < 0; }
    bool canBeDirect() const                         { return hasDirect.load(); }
    /** Retard du retour (bouche -> casque), en ms */
    double monitorLatencyMs (double hostRate, int hostBlock) const;
    /** Le retour a été coupé parce que le micro reprenait les enceintes (larsen) ; remis à zéro par la lecture */
    bool takeHowl()                                  { return howl.exchange (false); }
    int monitorGaps() const                          { return fifo.gaps(); }

    // --- thread audio de FL (processBlock) ---
    /** recordNow : REC + lecture + entrée armée ; ppq : position au début du bloc ; latency : latence de sortie estimée */
    void transport (bool recordNow, double ppq, int latencySamples, double hostRate);
    /** Ajoute l'entrée à la sortie (retour par FL) */
    void addMonitor (juce::AudioBuffer<float>&, int numSamples, double hostRate, int hostBlock);
    /** Ajoute l'entrée dans le tampon d'un insert (routeChans), même sans l'écoute */
    void addToInsert (juce::AudioBuffer<float>&, int numSamples, double hostRate, int hostBlock);

    // --- thread message ---
    struct Take { juce::File file; double startPpq = 0.0; double seconds = 0.0; float peak = 0.0f; };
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
    juce::String openDevice (const juce::String& type, const juce::String& name, const juce::BigInteger& inputs, double preferredRate);
    void prepareWriter();
    void dropWriter();
    /** Une seule entrée utile : la prise est réécrite en mono (au centre) */
    juce::File tidy (const juce::File&, int from, double rate);

    juce::AudioDeviceManager dm;
    bool initialised = false, listening = false, fixing = false;
    std::atomic<bool> armed { false };
    std::atomic<int> activeChannels { 0 }, inputLatency { 0 }, outputLatency { 0 }, deviceBlock { 0 };
    std::atomic<double> rate { 0.0 };
    std::atomic<bool> hasDirect { false }, howl { false };
    std::array<std::atomic<float>, 2> peaks {};
    std::array<std::atomic<bool>, 2> clips {};
    juce::AudioBuffer<float> scratch, heard;

    // Thread de la carte son : quelle entrée va où (matrice 2 x 2 lissée), retour direct, larsen
    std::array<float, 4> mix { 1.0f, 0.0f, 0.0f, 1.0f };
    std::array<float, 2> slow {};
    int autoFrom = -1;
    float directGain = 0.0f;
    int loud = 0;
    int pickInput (int numChannels) const;

    DriftFifo fifo;                                  // retour par FL

    // Enregistrement
    juce::TimeSliceThread writerThread { "localHeart entree" };
    juce::CriticalSection writerLock;
    std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> writer;
    juce::File writerFile;
    int writerChannels = 2;
    std::atomic<bool> recWanted { false }, recFresh { false }, writing { false }, finished { false };
    std::atomic<double> recStartPpq { 0.0 }, recStartMs { 0.0 }, hostLatencyMs { 0.0 };
    std::atomic<juce::int64> written { 0 };
    std::array<std::atomic<float>, 2> takePeak {};
    int skip = 0;
};
}
