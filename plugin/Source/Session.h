#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <atomic>
#include <map>
#include <mutex>
#include <set>
#include "LocalServer.h"
#include "WebSocketClient.h"
#include "OpQueue.h"
#include "Updater.h"
#include "MixModel.h"

namespace lh
{
class SampleStore;
constexpr int kNumSlots = 64; // rack : autant d'instruments (en parallèle) et d'effets (en série) qu'on veut, jusqu'à 64

//==============================================================================
// Modèle partagé d'un salon
struct Note
{
    juce::String id;
    int pitch = 60;
    double start = 0.0, len = 1.0;
    int vel = 100;
    float pan = 0.0f;       // -1 (gauche) .. 1 (droite)
    float rel = 0.5f;       // vélocité de relâchement 0..1
    float fine = 0.0f;      // pitch fin en cents (-100..100)
    int rep = 0;            // répétitions (0 = note simple, 1..8 = jouée 2..9 fois)
    juce::String pat { "P1" };   // pattern qui contient la note
    juce::String by;

    juce::var toVar() const;
    static Note fromVar (const juce::var&);
};

struct Slot
{
    bool used = false;
    juce::var plugin;              // { name, manufacturer, format, uid, file, instrument }
    juce::String state;            // état complet du plugin (base64)
    std::map<int, float> params;   // paramètres modifiés depuis le dernier état complet
    juce::String by;

    juce::String pluginName() const { return used ? plugin.getProperty ("name", "?").toString() : juce::String(); }
    bool isInstrument() const       { return used && (bool) plugin.getProperty ("instrument", false); }
};

/** Numéro unique donné à chaque version des notes d'une piste (pour savoir si un calcul est à refaire) */
inline juce::uint64 nextRev() { static std::atomic<juce::uint64> r { 1 }; return ++r; }

struct Track
{
    juce::String id;
    juce::uint64 rev = nextRev();  // change à chaque modif des notes
    double loopBeats = 16.0;
    std::map<juce::String, Note> notes;
    std::array<Slot, kNumSlots> slots;
    juce::String patch;            // ancien synthé Sound Design (retiré) : gardé tel quel dans les projets, ne joue plus

    /** Quelque chose à entendre ou à garder (sinon la piste n'est ni listée, ni jouée) */
    bool hasContent() const        { if (! notes.empty()) return true; for (auto& s : slots) if (s.used) return true; return false; }
    bool hasInstrument() const     { for (auto& s : slots) if (s.isInstrument()) return true; return false; }
    juce::String firstInstrumentName() const { for (auto& s : slots) if (s.isInstrument()) return s.pluginName(); return {}; }
    /** Emplacement pour un nouveau plugin : après le dernier utilisé (l'ordre des effets compte) */
    int nextFreeSlot() const
    {
        int last = -1;
        for (int i = 0; i < kNumSlots; ++i) if (slots[(size_t) i].used) last = i;
        if (last + 1 < kNumSlots) return last + 1;
        for (int i = 0; i < kNumSlots; ++i) if (! slots[(size_t) i].used) return i;
        return -1;
    }
    float chVol = 1.0f, chPan = 0.0f, chPitch = 0.0f;   // contrôles de la piste (volume, pan, transposition)
    juce::uint32 colour = 0;                             // couleur dans le channel rack (0 = auto)
    int insert = 0;                                      // insert du mixer qui reçoit la piste (0 = Master)

    juce::var toVar() const;
    static Track fromVar (const juce::var&);
};

// Fichier MIDI partagé dans la room (déjà converti en notes, en temps)
struct MidiItem
{
    juce::String id, name, by;
    double beats = 16.0;
    std::vector<Note> notes;   // id vides : on en crée à l'insertion
};

// Pattern (comme dans FL) : un morceau de séquence qui peut contenir des notes de toutes les pistes.
struct Pattern
{
    juce::String id, name;
    juce::uint32 colour = 0;       // 0 = couleur automatique
    int order = 0;
    juce::var toVar() const;
    static Pattern fromVar (const juce::var&);
};

// Clip de la playlist : un pattern posé sur la timeline
struct Clip
{
    juce::String id, pat, by;
    int lane = 0;
    double start = 0.0, len = 4.0;   // en temps
    double offset = 0.0;             // début lu dans le pattern
    juce::var toVar() const;
    static Clip fromVar (const juce::var&);
};

// Piste de la playlist (indépendante des instruments, comme dans FL)
struct Lane
{
    juce::String name;
    juce::uint32 colour = 0;
    int height = 0;                  // 0 = hauteur par défaut
    bool muted = false;
    juce::var toVar() const;
    static Lane fromVar (const juce::var&);
};

constexpr const char* defaultPattern = "P1";

struct User
{
    juce::String id, name, focus, track;
    juce::Colour colour;
    bool hasCursor = false;
    bool live = false, locked = false;     // écoute en direct / Lock in
    juce::var cursor;                      // place de sa souris (voir Cursors.h)
};

enum class ChangeKind { notes, loopLen, slot, slotState, param, channel, reset, song };

struct Change
{
    ChangeKind kind = ChangeKind::reset;
    int idx = -1;
    int param = -1;
    float value = 0.0f;
    bool local = false; // vrai si la modif vient de ce FL (déjà appliquée côté plugin)
};

//==============================================================================
class TrackListener
{
public:
    virtual ~TrackListener() = default;
    virtual juce::String getTrackId() const = 0;
    virtual void trackChanged (const Change&) = 0;
    virtual void renderJob (const juce::String& forUser, double bpm, double sampleRate, const juce::var& priv, const juce::var& play) = 0;
    virtual void renderData (const juce::var& header, const char* pcm, size_t bytes) = 0;
    virtual void rendererInfo (const juce::String& userId, const juce::String& userName) = 0;
    virtual void sessionOnline() = 0; // (re)connexion : renvoyer l'état "avail" etc.
    virtual void flushOutgoing() = 0;           // envoyer tout de suite les réglages en attente
    virtual void captureStates (Track&) = 0;    // écrire l'état complet des plugins dans la piste
};

// Une instance de localHeart (un plugin posé dans FL). Plusieurs instances partagent la même session.
class InstanceListener
{
public:
    virtual ~InstanceListener() = default;
    virtual juce::String getTrackId() const = 0;                      // piste ouverte
    virtual void tracksChanged() = 0;                                 // pistes, solo ou mute changés
    virtual void trackRemoved (const juce::String& id, const juce::String& renamedTo) = 0;
    virtual void liveEvents (const juce::String& from, const juce::var& msg) = 0;
    virtual void liveTransport (const juce::String& from, bool on, double ppq, double bpm) = 0;
    virtual void liveAudio (const juce::var& header, const char* data, size_t bytes) = 0;
};

//==============================================================================
// Une seule connexion par FL Studio, partagée par toutes les instances de localHeart.
class Session : private WebSocketClient::Listener,
                private juce::Timer,
                public juce::ChangeBroadcaster
{
public:
    Session();
    ~Session() override;

    enum class Status { offline, connecting, online };

    static constexpr const char* defaultServer = "wss://constrict-sprite-aviation.ngrok-free.dev";

    /** Crée une nouvelle room : le serveur donne un code à partager. */
    void createRoom (const juce::String& name);
    /** Rejoint une room déjà lancée avec son code. */
    void joinRoom (const juce::String& code, const juce::String& name);
    /** Quitte la room. */
    void disconnect();

    void setServer (const juce::String& url);
    static juce::String formatCode (const juce::String& code);   // "K7M2QX" -> "K7M-2QX"
    juce::String getLastError() const      { return lastError; }

    Status getStatus() const               { return status; }
    juce::String getStatusText() const     { return statusText; }
    /** Aller-retour avec le serveur, en ms (-1 : pas encore mesuré, ou serveur d'avant cette mesure) */
    double getPingMs() const               { return status == Status::online ? pingMs : -1.0; }
    /** Vrai si le serveur de la room tourne sur cette machine et qu'on lui parle en direct */
    bool isDirect() const                  { return direct && status == Status::online; }
    juce::String getServer() const         { return server; }
    juce::String getRoom() const           { return room; }      // code de la room en cours
    juce::String getName() const           { return name; }
    juce::String getMyId() const           { return myId; }
    const std::map<juce::String, User>& getUsers() const { return users; }
    juce::Colour colourFor (const juce::String& userId) const;
    juce::String nameFor (const juce::String& userId) const;

    /** Tempo commun du salon (0 = pas encore défini). */
    double getSharedBpm() const            { return sharedBpm; }
    void setSharedBpm (double bpm);

    const std::map<juce::String, Track>& getTracks() const { return tracks; }

    //== Patterns et playlist (partagés) ==========================================
    const std::map<juce::String, Pattern>& getPatterns() const   { return patterns; }
    const std::map<juce::String, Clip>& getClips() const         { return clips; }
    const std::map<int, Lane>& getLanes() const                  { return lanes; }
    /** Patterns triés dans l'ordre d'affichage */
    std::vector<const Pattern*> patternList() const;
    const Pattern* findPattern (const juce::String& id) const;
    juce::String patternName (const juce::String& id) const;
    juce::Colour patternColour (const juce::String& id) const;
    /** Longueur du pattern : jusqu'à la fin de la mesure de sa dernière note (1 mesure au moins) */
    double patternLength (const juce::String& id) const;
    /** Fin du morceau (dernier clip), arrondie à la mesure, 1 mesure au moins */
    double songLength() const;
    void setPattern (const Pattern&);
    /** Supprime le pattern, ses notes (toutes pistes) et ses clips */
    void deletePattern (const juce::String& id);
    /** Nouveau pattern vide (nom « Pattern N ») */
    juce::String addPattern();
    /** Copie indépendante d'un pattern (notes de toutes les pistes comprises) */
    juce::String clonePattern (const juce::String& id);
    void setClip (const Clip&);
    void deleteClip (const juce::String& id);
    void setLane (int index, const Lane&);
    /** Empreinte des notes de toutes les pistes : change à chaque modif */
    juce::uint64 notesRevSum() const;
    /** Patterns + playlist en JSON (projet, sauvegarde FL) */
    juce::var songToVar() const;
    /** Remplace patterns, clips et pistes de playlist par ceux-ci (pour toute la room) */
    void loadSong (const juce::var&);
    /** Rien d'autre que le pattern de départ, aucun clip */
    bool isSongEmpty() const;
    /** Copie d'une piste avec ses notes posées sur la timeline : le morceau (song) ou un pattern */
    Track arrange (const Track&, bool song, const juce::String& pat) const;
    /** Version des patterns / clips : change à chaque modif */
    juce::uint64 getSongRev() const                              { return songRev; }

    //== Mixer (partagé) ============================================================
    const std::map<int, Insert>& getInserts() const              { return inserts; }
    const Insert* findInsert (int idx) const                     { auto it = inserts.find (idx); return it != inserts.end() ? &it->second : nullptr; }
    /** Inserts dans l'ordre d'affichage (Master en premier) */
    std::vector<int> insertOrder() const;
    /** Numéro affiché d'un insert : sa place dans le mixer (0 = Master) */
    int insertNumber (int idx) const;
    /** Nouvel insert (renvoie son numéro, -1 si plein) */
    int addInsert();
    /** Réglages d'un insert (nom, couleur, volume, pan, mute, envois, ordre des effets) */
    void setInsert (int idx, const Insert& props);
    void deleteInsert (int idx);
    /** Effet dans un emplacement (nullptr = le retirer) */
    void setFx (int idx, int slot, const FxSlot* fx);
    void setFxState (int idx, int slot, const juce::String& state);
    void setFxParam (int idx, int slot, int param, float value);
    void setFxOpt (int idx, int slot, bool on, float mix);
    /** Un envoi de 'from' vers 'to' bouclerait-il le signal ? */
    bool wouldLoop (int from, int to) const;
    juce::var mixerToVar() const;
    /** Remplace tout le mixer (projet ouvert), pour toute la room */
    void loadMixer (const juce::var&);
    bool isMixerEmpty() const;
    juce::uint64 getMixRev() const                               { return mixRev; }
    void addMixListener (MixListener* l)                         { mixListeners.addIfNotAlreadyThere (l); }
    void removeMixListener (MixListener* l)                      { mixListeners.removeAllInstancesOf (l); }
    // Solo d'un insert : à soi (comme le solo des pistes)
    const std::set<int>& getSoloInserts() const                  { return soloInserts; }
    void toggleInsertSolo (int idx, bool exclusive);

    //== Ce que joue ce FL (à soi, pas partagé) ====================================
    juce::String getCurrentPattern() const                       { return currentPattern; }
    void setCurrentPattern (const juce::String& id);
    bool isSongMode() const                                      { return songMode; }
    void setSongMode (bool);

    //== Transport de localHeart (quand FL est à l'arrêt) ==========================
    struct TransportCmd { int serial = 0; bool playing = false; double pos = 0.0; };
    TransportCmd getTransportCmd() const                         { const juce::SpinLock::ScopedLockType l (transportLock); return transportCmd; }
    /** Lecture / arrêt / saut : toutes les instances de ce FL suivent */
    void transport (bool playing, double pos);
    double getStartMarker() const                                { return startMarker; }
    void setStartMarker (double b)                               { startMarker = juce::jmax (0.0, b); sendChangeMessage(); }
    bool isMetronomeOn() const                                   { return metronome.load(); }
    void setMetronome (bool on)                                  { metronome = on; sendChangeMessage(); }
    bool isRecording() const                                     { return recording.load(); }
    void setRecording (bool on)                                  { recording = on; sendChangeMessage(); }
    /** Position affichée par l'instance principale (temps) */
    std::atomic<double> shownPos { 0.0 };
    const std::vector<MidiItem>& getMidiLibrary() const    { return midiLibrary; }
    void addMidi (const MidiItem&);
    void removeMidi (const juce::String& id);

    Track* getTrack (const juce::String& id);
    Track& ensureTrack (const juce::String& id);

    void addListener (TrackListener*);
    void removeListener (TrackListener*);

    void addInstance (InstanceListener*);
    void removeInstance (InstanceListener*);
    /** Première instance : elle fait jouer toutes les pistes qui ne sont ouvertes dans aucune autre. */
    bool isMainInstance (const InstanceListener* i) const   { return ! instances.isEmpty() && instances.getFirst() == i; }
    /** L'instance qui fait jouer cette piste (une seule, sinon on l'entendrait en double). */
    InstanceListener* instanceFor (const juce::String& trackId) const;

    /** Une instance a changé de piste ouverte. */
    void trackOpened()                                      { notifyInstances(); }

    //== Solo / mute : chacun les siens ===========================================
    bool isAudible (const juce::String& trackId) const;
    bool isSolo (const juce::String& t) const               { return soloed.count (t) > 0; }
    bool isMuted (const juce::String& t) const              { return muted.count (t) > 0; }
    bool anySolo() const                                    { return ! soloed.empty(); }
    const std::set<juce::String>& getMuted() const          { return muted; }
    /** exclusive : seule cette piste s'entend (re-cliquer remet tout) */
    void toggleSolo (const juce::String& t, bool exclusive);
    void setMuted (const juce::String& t, bool on);
    void playAll();

    /** Supprime une piste pour toute la room. 'renamedTo' : elle a seulement changé de nom. */
    void deleteTrack (const juce::String& id, const juce::String& renamedTo = {});

    //== Mises à jour =============================================================
    Updater& getUpdater()                                   { return updater; }
    bool isAutoUpdate() const                               { return autoUpdate; }
    void setAutoUpdate (bool);
    void beginUpdates();   // à l'ouverture de l'interface

    //== Écoute en direct =========================================================
    bool isLive() const                                     { return live; }
    void setLive (bool);
    /** Quelqu'un écoute-t-il en direct ? (sinon, rien à envoyer) */
    bool someoneListening() const;
    /** Quelqu'un qui écoute n'a pas les plugins de cette piste ? */
    bool someoneNeedsAudio (const juce::String& trackId) const;
    void sendLive (const juce::var& msg);

    //== Lock in : chacun de son côté =============================================
    bool isLocked() const                                   { return locked; }
    /** Mes modifs restent chez moi, celles des autres attendent. */
    void lockIn();
    /** Retour dans la room. share : mes modifs partent chez les autres ; sinon elles sont jetées. */
    void unlock (bool share);
    int getLockedChanges() const                            { return lockOut.size(); }
    int getWaitingChanges() const                           { return lockIn_.size(); }
    /** Version partagée d'une piste pendant le Lock in */
    Track* getSharedTrack (const juce::String& id);

    /** Applique une opération localement puis l'envoie aux autres. */
    void submit (const juce::var& op);

    /** Publie une piste complète (ex: projet rechargé, ou piste renommée). */
    void publishTrack (const Track& t, bool notify = true);

    /** Ce que je fais, et où est ma souris (objet décrit dans Cursors.h ; vide = pas de souris). */
    void setPresence (const juce::String& focus, const juce::String& track, const juce::var& cursor = {});

    void sendMessage (const juce::var& msg);
    void sendBinary (const juce::var& header, const void* data, size_t size);

    juce::String newId() const;
    /** Samples partagés avec la room */
    SampleStore& getSamples()                                    { return *samples; }

private:
    // WebSocketClient::Listener (thread réseau)
    void wsOpened() override;
    void wsClosed (const juce::String& reason) override;
    void wsText (const juce::String& text) override;
    void wsBinary (juce::MemoryBlock data) override;

    void timerCallback() override;
    void handleText (const juce::String& text);
    void handleBinary (const juce::MemoryBlock& data);
    void handleWelcome (const juce::var& msg);
    void applyOp (const juce::var& op, bool local);
    /** Applique une modif de piste. false : rien à signaler. */
    static bool applyToTracks (std::map<juce::String, Track>&, const juce::var& op, Change&);
    void removeLocally (const juce::String& id, const juce::String& renamedTo);
    void sendOp (const juce::var& op);
    void sendMode();
    void clearLock();
    void notifyInstances();
    void notifyTrack (const juce::String& trackId, const Change& c);
    void startConnection();
    static juce::String keyFor (const juce::var& op);
    User userFromVar (const juce::var& v) const;
    void saveSettings();

    std::unique_ptr<WebSocketClient> ws;
    Status status = Status::offline;
    juce::String statusText { "Hors ligne" };
    juce::String server, room, name, myId;
    bool wantConnected = false;
    enum class Mode { create, join } mode = Mode::join;
    juce::String lastError;
    void begin (Mode m, const juce::String& code, const juce::String& name);
    int reconnectCountdown = 0;

    std::map<juce::String, User> users;
    std::map<juce::String, Track> tracks;
    std::map<juce::String, Pattern> patterns;
    std::map<juce::String, Clip> clips;
    std::map<int, Lane> lanes;
    juce::uint64 songRev = 1;
    mutable juce::uint64 lenCacheRev = 0;
    mutable std::map<juce::String, double> lenCache;
    bool applySong (const juce::var& op);
    void notifySong();
    std::map<int, Insert> inserts;
    juce::uint64 mixRev = 1;
    bool mixToPublish = false;
    juce::Array<MixListener*> mixListeners;
    std::set<int> soloInserts;
    bool applyMix (const juce::var& op, bool local);
    void notifyMix (const MixChange&);
    void loadMixerFromVar (const juce::var& mixer);
    void publishMixer();
    juce::String currentPattern { defaultPattern };
    bool songMode = false, songToPublish = false;
    juce::SpinLock transportLock;
    TransportCmd transportCmd;
    double startMarker = 0.0;
    std::atomic<bool> metronome { false }, recording { false };
    juce::Array<TrackListener*> listeners;
    juce::Array<InstanceListener*> instances;
    std::set<juce::String> soloed, muted;
    std::map<juce::String, std::set<juce::String>> needs;   // piste -> participants sans ses plugins

    bool live = false, locked = false, lockResync = false;
    OpQueue lockOut, lockIn_;                  // mes modifs / celles des autres, en attente
    std::map<juce::String, Track> lockShared;  // la room telle que les autres la voient

    std::map<juce::String, int> pending; // clé -> dernier seq local non confirmé
    int seq = 0;
    double sharedBpm = 0.0;
    std::vector<MidiItem> midiLibrary;
    static MidiItem midiFromVar (const juce::var&);

    struct Incoming { bool binary; juce::String text; juce::MemoryBlock data; };
    std::mutex inLock;
    std::vector<Incoming> inbox;
    bool openedFlag = false, closedFlag = false;
    juce::String closeReason;
    // Un message reçu est traité tout de suite (avant : au prochain passage d'une minuterie, jusqu'à 17 ms après)
    struct Wake : juce::AsyncUpdater
    {
        explicit Wake (Session& x) : s (x) {}
        ~Wake() override { cancelPendingUpdate(); }
        void handleAsyncUpdate() override { s.drainInbox(); }
        Session& s;
    } wake { *this };
    void drainInbox();
    void openConnection (const juce::String& url);
    std::unique_ptr<LocalServerCheck> localCheck;
    bool direct = false;                       // connecté au serveur de cette machine, sans passer par Internet
    juce::uint32 pingSentAt = 0;
    double pingMs = -1.0, pingStart = 0.0;
    bool pingWaiting = false;


    std::unique_ptr<juce::PropertiesFile> settings;
    std::unique_ptr<SampleStore> samples;
    Updater updater { Updater::Config::standard() };
    bool autoUpdate = true;

    JUCE_DECLARE_NON_COPYABLE (Session)
};

} // namespace lh
