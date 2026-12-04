#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <map>
#include <mutex>
#include <set>
#include "WebSocketClient.h"
#include "OpQueue.h"
#include "Updater.h"

namespace lh
{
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

struct Track
{
    juce::String id;
    double loopBeats = 16.0;
    std::map<juce::String, Note> notes;
    std::array<Slot, kNumSlots> slots;
    juce::String patch;            // patch du rack modulaire (JSON), vide = pas de patch

    /** Quelque chose à entendre ou à garder (sinon la piste n'est ni listée, ni jouée) */
    bool hasContent() const        { if (! notes.empty() || patch.isNotEmpty()) return true; for (auto& s : slots) if (s.used) return true; return false; }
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

struct User
{
    juce::String id, name, focus, track;
    juce::Colour colour;
    bool hasCursor = false;
    bool live = false, locked = false;     // écoute en direct / Lock in
    double cursorBeat = 0.0, cursorPitch = 0.0;
};

enum class ChangeKind { notes, loopLen, slot, slotState, param, patch, channel, reset };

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
    virtual void renderJob (const juce::String& forUser, double bpm, double sampleRate, const juce::var& priv) = 0;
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

    void setPresence (const juce::String& focus, const juce::String& track,
                      bool hasCursor, double beat, double pitch);

    void sendMessage (const juce::var& msg);
    void sendBinary (const juce::var& header, const void* data, size_t size);

    juce::String newId() const;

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

    juce::uint32 lastPresenceMs = 0;

    std::unique_ptr<juce::PropertiesFile> settings;
    Updater updater { Updater::Config::standard() };
    bool autoUpdate = true;

    JUCE_DECLARE_NON_COPYABLE (Session)
};

} // namespace lh
