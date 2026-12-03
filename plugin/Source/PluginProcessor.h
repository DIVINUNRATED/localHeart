#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "Session.h"
#include "PluginLibrary.h"
#include "TrackEngine.h"

class LocalHeartProcessor : public juce::AudioProcessor,
                            public lh::InstanceListener,
                            private lh::EngineHost,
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

    //== lh::InstanceListener ====================================================
    juce::String getTrackId() const override { return trackId; }
    void tracksChanged() override;
    void trackRemoved (const juce::String& id, const juce::String& renamedTo) override;
    void liveEvents (const juce::String& from, const juce::var& msg) override;
    void liveTransport (const juce::String& from, bool on, double ppq, double bpm) override;
    void liveAudio (const juce::var& header, const char* data, size_t bytes) override;

    //== Pour l'interface =========================================================
    // Tout ce qui suit concerne la piste ouverte, sauf mention contraire.
    lh::Session& getSession()          { return *session; }
    lh::PluginLibrary& getLibrary()    { return *library; }
    lh::Track& getTrack()              { return session->ensureTrack (trackId); }
    lh::TrackEngine& open()            { return *current; }

    /** Renomme la piste ouverte (si ce nom existe déjà, on passe sur cette piste). */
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
    bool isRegionOn() const        { return regionOn; }
    double getRegionStart() const  { return regionStart; }
    double getRegionLength() const { return regionLen; }
    /** Position de lecture affichée (en temps dans le motif), selon la boucle. */
    double getDisplayBeat() const;

    /** Ajoute des notes (ex. un MIDI de la bibliothèque) à partir de 'offsetBeats'. */
    void insertNotes (const std::vector<lh::Note>&, double offsetBeats, double sourceBeats);

    /** Rack modulaire (sound design) de la piste. Remplace le piano intégré quand il est actif. */
    lh::mod::Patch getPatch()                { return open().getPatch(); }
    void setPatch (const lh::mod::Patch& p)  { open().setPatch (p); }
    lh::mod::Engine& getModular()            { return open().modular; }
    bool hasPatch()                          { return getTrack().patch.isNotEmpty(); }
    /** Le synthé localHeart joue-t-il sur cette piste ? */
    bool isSynthActive()                     { return open().isSynthActive(); }
    /** Choisir le synthé (preset) ou le piano intégré comme instrument, sans passer par le Sound Design */
    void useSynthPreset (int presetIndex)    { open().useSynthPreset (presetIndex); }
    void useBuiltinPiano()                   { open().useBuiltinPiano(); }

    /** Fait entendre une note tout de suite (quand on la pose ou qu'on clique sur le clavier). */
    void auditionNote (int pitch, int velocity = 100, float pan = 0.0f, float fine = 0.0f, float rel = 0.5f);
    int getAuditionPitch() const             { return auditionPitch; }

    void loadPlugin (int slot, const juce::PluginDescription& d)  { open().loadPlugin (slot, d); }
    void addPlugin (const juce::PluginDescription& d)             { open().addPlugin (d); }
    void removePlugin (int slot)                                  { open().removePlugin (slot); }
    void openPluginWindow (int slot)                              { open().openPluginWindow (slot); }

    using SlotStatus = lh::TrackEngine::SlotStatus;
    SlotStatus getSlotStatus (int slot) const { return current->getSlotStatus (slot); }
    bool isUsingRemoteAudio() const          { return current->useRemote.load(); }
    bool hasRemoteAudio() const              { return current->hasRemoteAudio(); }
    juce::String getRendererName() const     { return current->rendererName; }
    juce::String getRenderStatus() const     { return current->renderStatus; }

    bool isPlaying() const                   { return playingNow.load(); }
    double getPpq() const                    { return ppqNow.load(); }
    double getBpm() const                    { return bpmNow.load(); }
    /** Écoute en direct : nom de celui dont on suit la lecture (vide sinon) */
    juce::String getFollowedName() const     { return followOn.load() && playingNow.load() && ! localPlaying.load() ? session->nameFor (followFrom) : juce::String(); }
    int getNumEngines() const                { return (int) engines.size(); }

private:
    //== lh::EngineHost
    double engineSampleRate() const override { return currentSampleRate; }
    int engineBlockSize() const override     { return currentBlockSize; }
    double engineBpm() const override        { return bpmNow.load(); }
    bool engineRegion (double& start, double& length) const override;
    bool enginePlays (const juce::String& id) const override;
    bool isOpenEngine (const lh::TrackEngine& e) const override { return &e == current; }
    void engineChanged (lh::TrackEngine& e) override            { if (&e == current) sendChangeMessage(); }

    void timerCallback() override;
    /** Crée / enlève les moteurs pour que chaque piste de la room en ait un (et un seul dans ce FL). */
    void syncEngines();
    lh::TrackEngine* findEngine (const juce::String& id) const;
    void sendMidiLive();
    void sendTransportLive();

    juce::SharedResourcePointer<lh::Session> session;
    juce::SharedResourcePointer<lh::PluginLibrary> library;

    juce::String trackId;
    std::vector<std::unique_ptr<lh::TrackEngine>> engines;
    lh::TrackEngine* current = nullptr;
    bool syncing = false;

    // Liste lue par le thread audio
    juce::SpinLock engineLock;
    std::vector<lh::TrackEngine*> audioEngines;
    lh::TrackEngine* audioCurrent = nullptr;

    bool regionOn = false;
    double regionStart = 0.0, regionLen = 4.0;

    int auditionPitch = -1;
    juce::uint32 auditionEnd = 0;

    // Écoute en direct : notes du clavier / de FL à envoyer (thread audio -> thread message)
    struct MidiOut { double ms; bool on; int pitch, vel; };
    juce::AbstractFifo midiOutFifo { 1024 };
    std::array<MidiOut, 1024> midiOut {};
    std::atomic<bool> wantMidiOut { false };
    bool sentPlaying = false;
    juce::uint32 sentPlayMs = 0;
    double sentPpq = 0.0;
    struct Clock { double offset = 0.0; bool set = false; };
    std::map<juce::String, Clock> clocks;             // décalage d'horloge avec chacun
    std::map<juce::String, std::set<std::pair<juce::String, int>>> held;   // notes tenues à distance

    // Écoute en direct : on suit la lecture de l'autre quand FL est à l'arrêt ici
    juce::String followFrom;
    juce::uint32 followMs = 0;
    std::atomic<bool> followOn { false }, localPlaying { false };
    std::atomic<double> followPpq { 0.0 }, followBpm { 120.0 };
    std::atomic<int> followSeq { 0 };
    int followSeen = 0;
    double followPos = 0.0;
    struct FollowHead final : juce::AudioPlayHead
    {
        double ppq = 0.0, bpm = 120.0, sr = 48000.0;
        juce::Optional<PositionInfo> getPosition() const override;
    } followHead;

    // Thread audio
    lh::TrackEngine::Scratch scratch;
    juce::MidiBuffer noMidi;
    double currentSampleRate = 48000.0;
    int currentBlockSize = 512;
    std::atomic<bool> playingNow { false };
    bool transportWasPlaying = false;
    double songPos = 0.0;
    std::atomic<double> ppqNow { 0.0 }, bpmNow { 120.0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LocalHeartProcessor)
};
