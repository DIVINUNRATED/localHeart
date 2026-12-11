#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "Session.h"
#include "PluginLibrary.h"
#include "TrackEngine.h"
#include "MixerEngine.h"
#include "FlBridge.h"
#include "AudioInput.h"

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
    lh::MixerEngine& getMixer()        { return *mixer; }
    lh::FlBridge& getFlBridge()        { return *flBridge; }
    /** Entrée audio (micro, entrées analogiques) : créée à la première demande, propre à cette instance */
    lh::AudioInput& getAudioInput();
    lh::AudioInput* findAudioInput() const   { return audioInPtr.load(); }
    /** Dernière prise posée (ou l'erreur) */
    juce::String getLastTake() const         { return lastTake; }
    /** Position dans la playlist / le pattern qui correspond à une position de lecture */
    double displayBeatOf (double ppq) const;
    lh::Track& getTrack()              { return session->ensureTrack (trackId); }
    lh::TrackEngine& open()            { return *current; }

    /** Renomme la piste ouverte (si ce nom existe déjà, on passe sur cette piste). */
    void setTrackId (const juce::String& newId);
    /** Passe sur une piste : existante (on la rejoint) ou nouvelle (vide). */
    void openTrack (const juce::String& name);
    void setNote (const lh::Note&);
    void deleteNote (const juce::String& noteId);
    /** Notes de la piste ouverte dans le pattern en cours */
    const std::map<juce::String, lh::Note>& patternNotes();
    /** Longueur jouée : le pattern en cours (mode Pattern) ou la playlist (mode Song) */
    double playLength() const;

    //== Annuler / rétablir (ses propres modifs : notes et clips) ==================
    /** Regroupe les modifs qui suivent en une seule étape (ex. un glisser de souris) */
    void beginEdit();
    void endEdit();
    void setClip (const lh::Clip&);
    void deleteClip (const juce::String& id);
    bool undo();
    bool redo();
    bool canUndo() const                     { return ! undoSteps.empty() || ! openStep.empty(); }
    bool canRedo() const                     { return ! redoSteps.empty(); }

    //== Transport =================================================================
    void play();                             // lecture (reprend après une pause)
    void pause();
    void stop();                             // arrêt, retour au marqueur de départ
    /** Espace : FL à l'arrêt, on lance / arrête la lecture de localHeart */
    void togglePlay()                        { if (isHostPlaying()) return; if (session->getTransportCmd().playing) stop(); else play(); }
    /** Clic dans la règle : place la tête de lecture (et y saute pendant la lecture) */
    void locate (double beat);
    bool isHostPlaying() const               { return localPlaying.load(); }
    /** Tempo utilisé quand localHeart joue seul */
    double getTempo() const;
    void setLoopBeats (double beats);
    /** Contrôles de la piste (partagés) : volume 0..1.5, pan -1..1, transposition en demi-tons */
    void setChannel (float vol, float pan, float pitch);
    /** Contrôles d'une piste quelconque (channel rack). colour : -1 = inchangée */
    void setChannelOf (const juce::String& track, float vol, float pan, float pitch, juce::int64 colour = -1);
    /** Envoie la piste dans un insert du mixer (0 = Master) */
    void setInsertOf (const juce::String& track, int insert);

    //== Mixer : actions de l'utilisateur (annulables, partagées) ======================
    int mixAddInsert();
    void mixSetInsert (int idx, const lh::Insert& next);
    void mixDeleteInsert (int idx);
    bool mixLoadFx (int idx, int slot, const juce::PluginDescription&, juce::String& error);
    void mixRemoveFx (int idx, int slot);
    void mixFxOpt (int idx, int slot, bool on, float mix);
    void mixMoveFx (int idx, int fromPos, int toPos);
    void mixSetSend (int from, int to, bool on, float level, bool sidechain);
    /** Place l'insert à cette position dans le mixer (0 = juste après le Master) */
    void mixMoveInsert (int idx, int newPos);

    //== Import (Browser, Finder) ==================================================
    juce::String newTrackName (const juce::String& base) const;
    /** Nouvelle piste avec cet instrument ; renvoie son nom */
    juce::String addInstrumentTrack (const juce::PluginDescription&);
    /** Nouvelle piste « sampler » qui joue ce fichier (partagé avec la room) */
    juce::String addSampleTrack (const juce::File&, juce::String& error);
    /** Remplace le sample d'une piste sampler ; false si la piste n'a pas de sampler */
    bool setTrackSample (const juce::String& track, const juce::File&, juce::String& error);
    /** Son long dans la playlist : piste sampler + pattern qui le joue en entier, posé à cet endroit */
    juce::String addAudioClip (const juce::File&, int lane, double beat, juce::String& error);
    /** Durée d'un fichier audio, en temps au tempo actuel */
    double fileBeats (const juce::File&) const;
    /** Écoute d'un fichier (re-clic : arrêt) */
    void previewFile (const juce::File&);
    void stopPreview();
    bool isPreviewing() const;
    juce::File getPreviewFile() const        { return previewPath; }

    /** Zone de boucle locale (sélection dans la règle). Chacun a la sienne : ça ne gêne pas l'autre. */
    void setRegion (double startBeat, double lengthBeats, bool enabled);
    bool isRegionOn() const        { return regionOn; }
    double getRegionStart() const  { return regionStart; }
    double getRegionLength() const { return regionLen; }
    /** Position de lecture affichée (en temps dans le motif), selon la boucle. */
    double getDisplayBeat() const;
    // Projet .lh4
    juce::var projectToVar();
    bool saveProject (const juce::File&);
    /** Ouvre un projet (remplace celui de la room). Rend un message à montrer, vide si tout va bien. */
    juce::String loadProject (const juce::File&);
    void newProject();
    /** Samples utilisés par un projet (.lh4) et le dossier où ils sont copiés */
    static juce::StringArray samplesUsedIn (const juce::var& project);
    static juce::File samplesFolderFor (const juce::File& project);
    juce::File getProjectFile() const   { return projectFile; }
    /** Position de lecture dans le pattern en cours (mode song : dans son clip sous la tête), -1 si aucun */
    double patternBeat() const;
    /** Va à cette position du pattern en cours (mode song : dans son clip le plus proche) */
    void locatePattern (double beat);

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
public:
    void timerCallbackForTests()             { timerCallback(); }
private:
    /** Crée / enlève les moteurs pour que chaque piste de la room en ait un (et un seul dans ce FL). */
    void syncEngines();
    lh::TrackEngine* findEngine (const juce::String& id) const;
    void sendMidiLive();
    void sendTransportLive();

    juce::SharedResourcePointer<lh::Session> session;
    juce::SharedResourcePointer<lh::PluginLibrary> library;
    std::unique_ptr<lh::MixerEngine> mixer;
    std::unique_ptr<lh::FlBridge> flBridge;
    std::unique_ptr<lh::AudioInput> audioIn;
    std::atomic<lh::AudioInput*> audioInPtr { nullptr };
    juce::String lastTake;
    void placeTake (const lh::AudioInput::Take&);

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

    // Notes du pattern en cours (copie gardée tant que rien ne change)
    std::map<juce::String, lh::Note> patCache;
    juce::uint64 patCacheRev = 0;
    juce::String patCacheKey;

    // Annuler / rétablir : pour chaque élément touché, l'opération qui le remet comme avant / après
    struct UndoChange { juce::String key; juce::var undoOp, redoOp; };
    using UndoStep = std::vector<UndoChange>;
    std::vector<UndoStep> undoSteps, redoSteps;
    UndoStep openStep;
    int editDepth = 0;
    bool applyingUndo = false;
    void record (const juce::String& key, const juce::var& undoOp, const juce::var& redoOp);
    void closeStep();

    // Transport interne et métronome
    int transportSerial = 0;
    bool lastSongMode = false;
    double lastPlayLength = -1.0;            // longueur du pattern / du morceau : toutes les pistes bouclent dessus
    juce::File projectFile;
    bool internalPlaying = false;
    double internalPos = 0.0;
    std::atomic<double> hostBpm { 120.0 };      // tempo de FL (donné même à l'arrêt)
    std::atomic<bool> hostBpmKnown { false };
    double lastHostBpm = 0.0;                    // pour voir quand on change le tempo dans FL
    struct Click { int left = 0; double phase = 0.0, freq = 1000.0; float amp = 0.0f; } click;
    juce::int64 lastClickBeat = -1;
    void renderMetronome (juce::AudioBuffer<float>&, int n, double ppq, double bpm);

    // Enregistrement des notes jouées (clavier / FL) pendant la lecture
    struct RecEv { bool on; int pitch, vel; double beat; };
    juce::AbstractFifo recFifo { 512 };
    std::array<RecEv, 512> recBuf {};
    std::map<int, std::pair<double, int>> recHeld;   // hauteur -> (début, vélocité)
    void takeRecorded();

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

    // Écoute d'un fichier du Browser
    struct Preview { juce::AudioBuffer<float> audio; double rate = 44100.0; };
    juce::SpinLock previewLock;
    std::shared_ptr<Preview> preview;
    double previewPos = 0.0;
    std::atomic<bool> previewDone { false };
    std::atomic<int> previewGen { 0 };
    juce::File previewPath;
    juce::ThreadPool previewPool { 1 };
    void renderPreview (juce::AudioBuffer<float>&, int n);
    juce::MidiBuffer noMidi;
    double currentSampleRate = 48000.0;
    int currentBlockSize = 512;
    std::atomic<bool> playingNow { false };
    bool transportWasPlaying = false;
    double songPos = 0.0;
    std::atomic<double> ppqNow { 0.0 }, bpmNow { 120.0 };

    JUCE_DECLARE_WEAK_REFERENCEABLE (LocalHeartProcessor)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LocalHeartProcessor)
};
