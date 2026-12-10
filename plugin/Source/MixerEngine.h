#pragma once
// Moteur du mixer : chaque piste arrive dans son insert, puis effets (dans l'ordre de la chaîne),
// fader, pan, mute / solo, envois (et sidechain) vers d'autres inserts, et enfin le Master.
// Chaque instance de localHeart dans FL a le sien ; les réglages, eux, sont partagés avec la room.
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <set>
#include <tuple>
#include <functional>
#include "Session.h"
#include "PluginLibrary.h"

namespace lh
{
struct StateWatcher;

class MixerEngine : public MixListener
{
public:
    MixerEngine (Session&, PluginLibrary&);
    ~MixerEngine() override;

    //== Thread audio =============================================================
    void prepare (double sampleRate, int blockSize);
    void release();
    /** Début d'un bloc : tous les inserts sont vidés. À appeler avec lockAudio() tenu. */
    void begin (int numSamples);
    /** Tampon d'entrée d'un insert (Master s'il n'existe pas) */
    juce::AudioBuffer<float>& input (int insertIdx);
    /** L'insert a-t-il un tampon dans le traitement en cours (thread audio) */
    bool hasBus (int insertIdx) const       { return juce::isPositiveAndBelow (insertIdx, kMaxInserts) && plan->busOf[(size_t) insertIdx] >= 0; }
    /** Effets, faders, envois, Master -> out (remplacé) */
    void finish (juce::AudioBuffer<float>& out, int numSamples, juce::AudioPlayHead*);
    juce::CriticalSection& lockAudio()                          { return audioLock; }

    //== Thread message ===========================================================
    void tick();
    /** L'utilisateur choisit un effet pour cet emplacement (chargé ici, puis partagé) */
    bool loadFx (int idx, int slot, const juce::PluginDescription&, juce::String& error);
    void removeFx (int idx, int slot);
    /** Déplace l'effet de la position 'from' à la position 'to' dans la chaîne */
    void moveFx (int idx, int fromPos, int toPos);
    void openFx (int idx, int slot);
    /** Envoie tout de suite l'état complet d'un effet */
    void pushState (int idx, int slot);

    enum class FxStatus { empty, local, missing, loading };
    FxStatus status (int idx, int slot) const;
    juce::AudioPluginInstance* instance (int idx, int slot) const;
    /** États complets des effets chargés ici (projet enregistré) */
    void captureStates (juce::var& mixerVar) const;

    /** Crête depuis la dernière lecture (0..), et saturation (> 0 dB) depuis le dernier clic */
    float takePeak (int idx, int ch);
    bool hasClipped (int idx) const                             { return juce::isPositiveAndBelow (idx, kMaxInserts) && clip[(size_t) idx].load(); }
    void resetClip (int idx)                                    { if (juce::isPositiveAndBelow (idx, kMaxInserts)) clip[(size_t) idx] = false; }

    //== MixListener ==============================================================
    void mixChanged (const MixChange&) override;

private:
    struct ParamWatcher;
    struct LiveFx
    {
        std::unique_ptr<juce::AudioPluginInstance> instance;
        std::unique_ptr<ParamWatcher> watcher;
        std::unique_ptr<StateWatcher> stateWatch;
        std::unique_ptr<juce::DocumentWindow> window;
        bool missing = false, pending = false;
        juce::uint32 lastPush = 0, quietUntil = 0;
    };
    using Strip = std::array<LiveFx, kFxSlots>;

    struct FxRef { juce::AudioPluginInstance* inst = nullptr; bool on = true; float mix = 1.0f; int chans = 2; bool sidechain = false; };
    struct SendRef { int toBus = 0; float gain = 1.0f; bool sidechain = false; };
    struct Node
    {
        int idx = 0, bus = 0;
        float gainL = 1.0f, gainR = 1.0f;
        bool audible = true;
        float sep = 0.0f;
        bool swapLR = false, phase = false, eqOn = false;
        std::array<EqBand, 3> eq;
        double coefRate = 0.0;                       // coefficients calculés pour cette fréquence
        std::array<std::array<float, 5>, 3> coef {};
        std::vector<FxRef> fx;
        std::vector<SendRef> sends;
    };
    struct Plan
    {
        std::vector<Node> nodes;                     // ordre de traitement, Master en dernier
        std::array<int, kMaxInserts> busOf;          // insert -> tampon (-1 : n'existe pas)
        Plan() { busOf.fill (-1); }
    };

    void rebuildPlan();
    void rebuildSlot (int idx, int slot);
    void installInstance (int idx, int slot, std::unique_ptr<juce::AudioPluginInstance>);
    void clearSlot (int idx, int slot);
    void syncAll();
    void applyRemoteParam (int idx, int slot, int param, float value);
    void hostedParamChanged (int idx, int slot, int param, float value);
    juce::String stateOf (const juce::AudioPluginInstance&) const;
    LiveFx* liveAt (int idx, int slot);
    const LiveFx* liveAt (int idx, int slot) const;
    /** Envoie une op en sachant qu'elle vient d'ici (les autres instances de ce FL l'appliquent) */
    template <class Fn> void fromHere (Fn&& fn) { const juce::ScopedValueSetter<bool> g (selfOrigin, true); fn(); }

    Session& session;
    PluginLibrary& library;
    std::map<int, Strip> strips;
    std::vector<std::pair<int, int>> toLoad;
    bool selfOrigin = false, applyingRemote = false;

    juce::CriticalSection paramLock;
    std::map<std::tuple<int, int, int>, float> paramOut;

    // Thread audio
    juce::CriticalSection audioLock;
    std::unique_ptr<Plan> plan;
    std::vector<juce::AudioBuffer<float>> buses;     // 4 canaux : signal (0-1) + sidechain (2-3)
    juce::AudioBuffer<float> fxBuf, dryBuf;
    juce::MidiBuffer noMidi;
    std::array<float, kMaxInserts> lastL {}, lastR {}, lastGate {};
    std::array<std::array<float, 12>, kMaxInserts> eqState {};    // EQ : 3 bandes x (z1, z2) x 2 canaux
    std::array<std::atomic<float>, kMaxInserts> peakL {}, peakR {};
    std::array<std::atomic<bool>, kMaxInserts> clip {};
    double sr = 48000.0;
    int block = 512;

    JUCE_DECLARE_NON_COPYABLE (MixerEngine)
};
} // namespace lh
