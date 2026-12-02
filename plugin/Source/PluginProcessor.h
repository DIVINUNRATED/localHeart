#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "Session.h"
#include "PluginLibrary.h"
#include "NoteSequencer.h"
#include "LoopRenderer.h"
#include "BuiltinSynth.h"
#include "Modular.h"

class LocalHeartProcessor : public juce::AudioProcessor,
                            public lh::TrackListener,
                            public juce::ChangeBroadcaster,
                            private juce::Timer
{
public:
    LocalHeartProcessor();
    ~LocalHeartProcessor() override;

    //== AudioProcessor ==========================================================
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "localHeart"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    //== lh::TrackListener =======================================================
    juce::String getTrackId() const override { return trackId; }
    void trackChanged (const lh::Change&) override;
    void renderJob (const juce::String& forUser, double bpm, double sampleRate) override;
    void renderData (const juce::var& header, const char* pcm, size_t bytes) override;
    void rendererInfo (const juce::String& userId, const juce::String& userName) override;
    void sessionOnline() override;

    //== Pour l'interface =========================================================
    lh::Session& getSession()          { return *session; }
    lh::PluginLibrary& getLibrary()    { return *library; }
    lh::Track& getTrack()              { return session->ensureTrack (trackId); }

    void setTrackId (const juce::String& newId);
    /** Passe sur une piste : existante (on la rejoint) ou nouvelle (vide). */
    void openTrack (const juce::String& name);
    void setNote (const lh::Note&);
    void deleteNote (const juce::String& noteId);
    void setLoopBeats (double beats);
    /** Contrôles de la piste (partagés) : volume 0..1.5, pan -1..1, transposition en demi-tons */
    void setChannel (float vol, float pan, float pitch);

    /** Zone de boucle locale (sélection dans la règle). Chacun a la sienne : ça ne gêne pas l'autre. */
    void setRegion (double startBeat, double lengthBeats, bool enabled);
    bool isRegionOn() const        { return regionOn.load(); }
    double getRegionStart() const  { return regionStart.load(); }
    double getRegionLength() const { return regionLen.load(); }
    /** Position de lecture affichée (en temps dans le motif), selon la boucle. */
    double getDisplayBeat() const;

    /** Ajoute des notes (ex. un MIDI de la bibliothèque) à partir de 'offsetBeats'. */
    void insertNotes (const std::vector<lh::Note>&, double offsetBeats, double sourceBeats);

    /** Rack modulaire (sound design) de la piste. Remplace le piano intégré quand il est actif. */
    lh::mod::Patch getPatch();
    void setPatch (const lh::mod::Patch&);
    lh::mod::Engine& getModular()            { return modular; }
    bool hasPatch()                          { return getTrack().patch.isNotEmpty(); }
    /** Le synthé localHeart joue-t-il sur cette piste ? (pas de plugin instrument + patch actif) */
    bool isSynthActive();
    /** Choisir le synthé (preset) ou le piano intégré comme instrument, sans passer par le Sound Design */
    void useSynthPreset (int presetIndex);
    void useBuiltinPiano();

    /** Fait entendre une note tout de suite (quand on la pose ou qu'on clique sur le clavier). */
    void auditionNote (int pitch, int velocity = 100, float pan = 0.0f, float fine = 0.0f, float rel = 0.5f);
    int getAuditionPitch() const             { return auditionPitch.load(); }

    void loadPlugin (int slot, const juce::PluginDescription&);
    /** Ajoute un plugin à la fin du rack (instrument ou effet selon le plugin) */
    void addPlugin (const juce::PluginDescription&);
    void removePlugin (int slot);
    void openPluginWindow (int slot);
    void pushFullState (int slot);

    enum class SlotStatus { empty, local, missing };
    SlotStatus getSlotStatus (int slot) const;
    bool isUsingRemoteAudio() const          { return useRemote.load(); }
    bool hasRemoteAudio() const              { return remoteLoop.load() != nullptr; }
    juce::String getRendererName() const     { return rendererName; }
    juce::String getRenderStatus() const     { return renderStatus; }

    bool isPlaying() const                   { return playingNow.load(); }
    double getPpq() const                    { return ppqNow.load(); }
    double getBpm() const                    { return bpmNow.load(); }

private:
    struct ParamWatcher;
    struct LiveSlot
    {
        std::unique_ptr<juce::AudioPluginInstance> instance;
        std::unique_ptr<ParamWatcher> watcher;
        std::unique_ptr<juce::DocumentWindow> window;
        bool missing = false;
        bool instrument = false;
    };

    struct RemoteLoop
    {
        juce::AudioBuffer<float> audio;
        double loopBeats = 16.0, bpm = 120.0;
    };

    void timerCallback() override;
    void rebuildAll();
    void rebuildSlot (int slot);
    void rebuildNotes();
    void updateAvailability (bool forceRequest = false);
    void installInstance (int slot, std::unique_ptr<juce::AudioPluginInstance>, bool instrument);
    void clearSlot (int slot);
    void hostedParamChanged (int slot, int paramIndex, float value);
    void applyRemoteParam (int slot, int paramIndex, float value);
    void startPendingRender();
    juce::String stateOf (int slot) const;
    void playRemote (juce::AudioBuffer<float>&, int numSamples, bool playing, double ppq, double bpm);

    juce::SharedResourcePointer<lh::Session> session;
    juce::SharedResourcePointer<lh::PluginLibrary> library;

    juce::String trackId;
    std::array<LiveSlot, lh::kNumSlots> live;
    juce::CriticalSection chainLock;

    // Notes pour le thread audio (pointeur atomique + copies gardées en vie)
    std::atomic<lh::NoteSnapshot*> audioNotes { nullptr };
    std::vector<std::shared_ptr<lh::NoteSnapshot>> noteKeep;

    // Boucle reçue d'un autre participant (plugins manquants)
    std::atomic<RemoteLoop*> remoteLoop { nullptr };
    std::vector<std::shared_ptr<RemoteLoop>> remoteKeep;
    std::atomic<bool> useRemote { false }, needAvailRefresh { false };
    std::atomic<bool> regionOn { false };
    std::atomic<float> chVolA { 1.0f }, chPanA { 0.0f };
    float mixL = 1.0f, mixR = 1.0f;
    void applyChannelMix (juce::AudioBuffer<float>&, int numSamples);
    std::atomic<double> regionStart { 0.0 }, regionLen { 4.0 };
    double requestedBpm = 0.0;
    juce::String rendererName, renderStatus;

    // Rendu pour les autres
    lh::LoopRenderer renderer;
    std::map<juce::String, lh::LoopRenderer::Request> pendingJobs;
    int renderCountdown = -1;

    // Paramètres modifiés dans l'interface d'un plugin hébergé, à envoyer
    juce::CriticalSection paramLock;
    std::map<std::pair<int, int>, float> paramOut;
    bool applyingRemote = false;

    // Notes jouées à la souris (thread message -> thread audio)
    struct AudEv { bool on = false; int pitch = 0; int vel = 0; float pan = 0.0f, fine = 0.0f; };
    juce::AbstractFifo audFifo { 256 };
    std::array<AudEv, 256> audBuf {};
    struct PendingOff { juce::uint32 at; int key, pitch, vel; };   // key : touche affichée, pitch : note jouée
    std::vector<PendingOff> pendingOffs;
    std::atomic<int> auditionPitch { -1 };
    void pushAudition (const AudEv&);

    // Rack modulaire
    lh::mod::Engine modular;
    juce::String patchToSend;
    juce::uint32 lastPatchSend = 0;
    void applyPatchToEngine();
    void flushPatch();
    bool modularPrepared = false;
    std::atomic<bool> needPatchRebuild { false };

    // Thread audio
    lh::BuiltinSynth builtin;
    std::atomic<bool> anyInstrument { false };
    juce::AudioBuffer<float> instWork;
    juce::MidiBuffer midiCopy;
    lh::NoteSequencer sequencer;
    juce::MidiBuffer genMidi, emptyMidi;
    juce::AudioBuffer<float> work;
    double currentSampleRate = 48000.0;
    int currentBlockSize = 512;
    std::atomic<bool> playingNow { false };
    bool transportWasPlaying = false;
    double songPos = 0.0;
    std::atomic<double> ppqNow { 0.0 }, bpmNow { 120.0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LocalHeartProcessor)
};
