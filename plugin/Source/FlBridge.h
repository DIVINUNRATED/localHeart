#pragma once
// Lien avancé avec FL Studio (facultatif, coupé au départ) : le tempo, les patterns et les pas des pistes
// de localHeart passent dans le projet FL, par le script de contrôle « localHeart » (Resources/device_localHeart.py).
// Sans lui, rien à régler : localHeart suit déjà la lecture, la position et le tempo de FL comme tout plugin.
//
//  plugin  --(to-fl.json)-->  script dans FL  (appliqué depuis OnIdle)
//  plugin  <--(from-fl.json)--  script        (tempo de FL, channels, pistes liées)
//
// FL ne charge un script que s'il est relié à une entrée MIDI : sur Mac le plugin crée
// l'entrée virtuelle « localHeart » ; sur Windows, un port loopMIDI du même nom.
#include <juce_audio_devices/juce_audio_devices.h>
#include <set>

class LocalHeartProcessor;

namespace lh
{
class FlBridge : private juce::Timer
{
public:
    explicit FlBridge (LocalHeartProcessor&);
    ~FlBridge() override;

    /** Dossier du script dans les réglages de FL (LOCALHEART_FL_DIR pour les tests) */
    static juce::File folder();
    /** Écrit / met à jour le script dans FL. Faux si FL n'est pas installé ici. */
    bool installScript();

    struct Status
    {
        bool enabled = true, flFound = false, scriptInstalled = false, portOpen = false, alive = false;
        double flTempo = 0.0;
        int sent = 0, applied = -1, flPattern = 0, flPatternCount = 0;
        juce::StringArray channels, linked, errors;
        double secondsSinceSeen = -1.0;
    };
    Status getStatus() const;

    /** Piste reliée à un channel FL du même nom (FL la joue : localHeart la coupe quand FL joue) */
    bool isLinked (const juce::String& track) const;
    /** Calcule et écrit tout de suite (tests, ou après une grosse modif) */
    void syncNow();
    /** Ce tempo a-t-il été demandé à FL il y a peu ? (pour ne pas prendre l'écho de FL pour un réglage) */
    bool sentRecently (double bpm) const;
    /** Ce que le plugin demande à FL (pour les tests) */
    juce::var wanted() const;

    // Réglages (enregistrés dans les réglages de l'interface). « flLink » : coupé, sauf si le script a déjà servi ici
    static bool option (const char* key);

private:
    void timerCallback() override;
    void readStatus();
    void openPort();
    void removeUnused();
    juce::String buildWanted (juce::var& out) const;

    LocalHeartProcessor& proc;
    std::unique_ptr<juce::MidiOutput> port;
    juce::String lastBody;
    int seq = 0;
    double lastSentBpm = 0.0;
    std::vector<std::pair<double, juce::uint32>> sentTempos;   // tempos demandés à FL, et quand
    juce::int64 statusTime = 0;
    mutable juce::CriticalSection lock;
    Status status;
    std::set<juce::String> linkedLower;
    bool active = false, cleaned = false;
};
}
