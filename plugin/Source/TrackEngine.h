#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "Session.h"
#include "PluginLibrary.h"
#include "NoteSequencer.h"
#include "LoopRenderer.h"
#include "BuiltinSynth.h"
#include "Modular.h"
#include "LiveCodec.h"

namespace lh
{
class TrackEngine;

// Ce que le moteur d'une piste demande au plugin qui le contient
struct EngineHost
{
    virtual ~EngineHost() = default;
    virtual double engineSampleRate() const = 0;
    virtual int engineBlockSize() const = 0;
    virtual double engineBpm() const = 0;
    /** Zone de boucle locale : la même pour toutes les pistes, pour qu'elles restent calées */
    virtual bool engineRegion (double& start, double& length) const = 0;
    /** Cette instance de localHeart est-elle celle qui fait jouer la piste ? */
    virtual bool enginePlays (const juce::String& trackId) const = 0;
    /** Piste ouverte dans l'interface ? */
    virtual bool isOpenEngine (const TrackEngine&) const = 0;
    virtual void engineChanged (TrackEngine&) = 0;
};

// Moteur son d'UNE piste : notes, rack de plugins, synthé, volume, son reçu des autres.
// Chaque piste de la room a le sien, et elles jouent toutes en même temps.
class TrackEngine : public TrackListener
{
public:
    TrackEngine (EngineHost&, Session&, PluginLibrary&, const juce::String& trackId);
    ~TrackEngine() override;

    struct Transport { bool playing = false; double ppq = 0.0, bpm = 120.0; juce::AudioPlayHead* head = nullptr; bool host = false; };

    // Mémoire de travail, partagée par toutes les pistes (elles sont calculées l'une après l'autre)
    struct Scratch
    {
        juce::AudioBuffer<float> work, inst;
        juce::MidiBuffer copy, empty;
        void prepare (int blockSize);
        void ensure (int n);
    };

    //== Thread audio =============================================================
    /** Ajoute le son de la piste à 'mix'. 'hostMidi' : notes jouées depuis FL (piste ouverte seulement). */
    void process (juce::AudioBuffer<float>& mix, int numSamples, const Transport&, const juce::MidiBuffer& hostMidi, Scratch&);
    void prepare (double sampleRate, int blockSize, bool sampleRateChanged);
    void releaseResources();

    //== Thread message ===========================================================
    void tick();
    /** Change le nom de la piste sans recharger ses plugins. */
    void rename (const juce::String& newId)      { id = newId; }
    /** 'now' : charge tout de suite (piste ouverte), sinon un plugin à la fois pour ne pas figer FL. */
    void rebuildAll (bool now);
    void finishLoading();
    void rebuildNotes();
    void updateAvailability (bool forceRequest = false);
    bool isBusy() const                           { return renderer.isBusy(); }

    Track& track()                                { return session.ensureTrack (id); }

    mod::Engine modular;
    mod::Patch getPatch();
    void setPatch (const mod::Patch&);
    bool isSynthActive();
    void useSynthPreset (int index);
    void useBuiltinPiano();

    void loadPlugin (int slot, const juce::PluginDescription&);
    void addPlugin (const juce::PluginDescription&);
    void removePlugin (int slot);
    void openPluginWindow (int slot);
    void pushFullState (int slot);
    juce::AudioPluginInstance* getInstance (int slot) const;
    juce::DocumentWindow* getPluginWindow (int slot) const;

    enum class SlotStatus { empty, local, missing };
    SlotStatus getSlotStatus (int slot) const;

    /** Une note à jouer tout de suite (ou dans 'delayMs') */
    struct Event { bool on = false; int pitch = 0, vel = 0; float pan = 0.0f, fine = 0.0f; double delayMs = 0.0; };
    void play (const Event&);
    /** Note essayée à la souris : on + off 280 ms après */
    void playHit (int pitch, int velocity, float pan, float fine, float rel, double delayMs = 0.0);
    static constexpr double hitMs = 280.0;

    // Son en direct pour ceux à qui il manque un plugin
    void startStream();                           // envoi (cette piste vient de jouer une note en direct)
    void streamData (const juce::var& header, const char* data, size_t bytes);

    std::atomic<bool> useRemote { false };
    /** Insert du mixer qui reçoit cette piste (0 = Master) */
    int getInsert() const                         { return insertIdx.load(); }
    bool hasRemoteAudio() const                   { return remoteLoop.load() != nullptr; }
    juce::String rendererName, renderStatus;
    double loopBeatsNow() const                   { auto* s = audioNotes.load(); return s != nullptr ? s->loopBeats : 16.0; }

    //== TrackListener =============================================================
    juce::String getTrackId() const override { return id; }
    void trackChanged (const Change&) override;
    void renderJob (const juce::String& forUser, double bpm, double sampleRate, const juce::var& priv, const juce::var& play) override;
    void renderData (const juce::var& header, const char* pcm, size_t bytes) override;
    void rendererInfo (const juce::String& userId, const juce::String& userName) override;
    void sessionOnline() override                 { updateAvailability (true); }
    void flushOutgoing() override                 { flushPatch(); flushParams(); }
    void captureStates (Track&) override;

private:
    struct ParamWatcher;
    struct LiveSlot
    {
        std::unique_ptr<juce::AudioPluginInstance> instance;
        std::unique_ptr<ParamWatcher> watcher;
        std::unique_ptr<struct StateWatcher> stateWatch;
        juce::uint32 lastPush = 0, quietUntil = 0;   // état reçu d'un autre : on ne le renvoie pas
        std::unique_ptr<juce::DocumentWindow> window;
        bool missing = false;
        bool instrument = false;
    };
    struct RemoteLoop
    {
        juce::AudioBuffer<float> audio;
        double loopBeats = 16.0, bpm = 120.0;
    };

    void rebuildSlot (int slot);
    void installInstance (int slot, std::unique_ptr<juce::AudioPluginInstance>, bool instrument);
    void clearSlot (int slot);
    void hostedParamChanged (int slot, int paramIndex, float value);
    void applyRemoteParam (int slot, int paramIndex, float value);
    void startPendingRender();
    juce::String stateOf (int slot) const;
    void playRemote (juce::AudioBuffer<float>&, int numSamples, double ppq, double bpm);
    void applyMix (juce::AudioBuffer<float>&, int numSamples);
    void takeEvents (int numSamples, juce::MidiBuffer&);
    void applyPatchToEngine();
    void flushPatch();
    void flushParams();
    void sendStream();

    EngineHost& host;
    Session& session;
    PluginLibrary& library;
    juce::String id;

    std::array<LiveSlot, kNumSlots> live;
    juce::CriticalSection chainLock;
    std::vector<int> toLoad;                      // emplacements à charger, un par tour de timer

    // Notes pour le thread audio (pointeur atomique + copies gardées en vie)
    std::atomic<NoteSnapshot*> audioNotes { nullptr };
    std::vector<std::shared_ptr<NoteSnapshot>> noteKeep;

    // Boucle reçue d'un autre participant (plugins manquants)
    std::atomic<RemoteLoop*> remoteLoop { nullptr };
    std::vector<std::shared_ptr<RemoteLoop>> remoteKeep;
    std::atomic<bool> regionOn { false };
    std::atomic<double> regionStart { 0.0 }, regionLen { 4.0 };
    double requestedBpm = 0.0;
    juce::String requestedPlay;
    juce::String playKey() const;                   // pattern / playlist demandé aux autres (plugin absent)
    int privateCountdown = -1;                    // Lock in : notes privées à faire calculer par l'autre
    std::atomic<bool> needAvailRefresh { false };

    // Rendu pour les autres
    LoopRenderer renderer;
    std::map<juce::String, LoopRenderer::Request> pendingJobs;
    int renderCountdown = -1;

    // Paramètres modifiés dans l'interface d'un plugin hébergé, à envoyer
    juce::CriticalSection paramLock;
    std::map<std::pair<int, int>, float> paramOut;
    bool applyingRemote = false;

    // Notes jouées en direct (thread message -> thread audio)
    struct Timed { Event e; int samples = 0; };
    juce::AbstractFifo evFifo { 512 };
    std::array<Event, 512> evBuf {};
    std::array<Timed, 512> sched {};
    int numSched = 0;

    // Son en direct envoyé / reçu
    std::atomic<int> streamLeft { 0 };            // échantillons encore à envoyer après la dernière note
    int quietSamples = 0;
    StereoFifo streamOut { 1 << 16 };
    adpcm::Channel streamCodec[2];
    bool streaming = false;
    StreamPlayer streamIn;
    juce::String streamFrom;
    juce::uint32 streamFromMs = 0;

    // Rack modulaire
    juce::String patchToSend;
    juce::uint32 lastPatchSend = 0;
    bool modularPrepared = false;
    std::atomic<bool> needPatchRebuild { false };

    // Thread audio
    BuiltinSynth builtin;
    std::atomic<bool> anyInstrument { false }, audible { true };
    std::atomic<float> chVol { 1.0f }, chPan { 0.0f };
    std::atomic<int> insertIdx { 0 };
public:
    std::atomic<bool> flLinked { false };       // FL a un channel du même nom : pendant la lecture de FL, c'est lui qui joue
private:
    float mixL = 1.0f, mixR = 1.0f;
    juce::SmoothedValue<float> gate { 1.0f };     // solo / mute sans clic
    int liveHold = 0, tail = 0;
    NoteSequencer sequencer;
    juce::MidiBuffer genMidi, liveMidi;
    double sr = 48000.0;

    JUCE_DECLARE_NON_COPYABLE (TrackEngine)
};
} // namespace lh
