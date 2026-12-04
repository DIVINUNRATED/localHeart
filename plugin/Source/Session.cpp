#include "Session.h"

namespace lh
{
//==============================================================================
juce::var Note::toVar() const
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("id", id);
    o->setProperty ("p", pitch);
    o->setProperty ("s", start);
    o->setProperty ("l", len);
    o->setProperty ("v", vel);
    if (pan != 0.0f)  o->setProperty ("pan", pan);
    if (rel != 0.5f)  o->setProperty ("rel", rel);
    if (fine != 0.0f) o->setProperty ("fine", fine);
    if (rep != 0)     o->setProperty ("rep", rep);
    o->setProperty ("by", by);
    return juce::var (o);
}

Note Note::fromVar (const juce::var& v)
{
    Note n;
    n.id = v.getProperty ("id", "").toString();
    n.pitch = juce::jlimit (0, 127, (int) v.getProperty ("p", 60));
    n.start = juce::jmax (0.0, (double) v.getProperty ("s", 0.0));
    n.len = juce::jmax (1.0 / 64.0, (double) v.getProperty ("l", 1.0));
    n.vel = juce::jlimit (1, 127, (int) v.getProperty ("v", 100));
    n.pan = juce::jlimit (-1.0f, 1.0f, (float) (double) v.getProperty ("pan", 0.0));
    n.rel = juce::jlimit (0.0f, 1.0f, (float) (double) v.getProperty ("rel", 0.5));
    n.fine = juce::jlimit (-100.0f, 100.0f, (float) (double) v.getProperty ("fine", 0.0));
    n.rep = juce::jlimit (0, 8, (int) v.getProperty ("rep", 0));
    n.by = v.getProperty ("by", "").toString();
    return n;
}

juce::var Track::toVar() const
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("id", id);
    o->setProperty ("loopBeats", loopBeats);

    auto* notesObj = new juce::DynamicObject();
    for (auto& [nid, n] : notes)
        notesObj->setProperty (nid, n.toVar());
    o->setProperty ("notes", juce::var (notesObj));

    juce::Array<juce::var> slotArr;
    int lastUsed = -1;
    for (int i = 0; i < kNumSlots; ++i) if (slots[(size_t) i].used) lastUsed = i;
    for (int i = 0; i <= lastUsed; ++i)   // on n'envoie pas les emplacements vides de la fin
    {
        auto& s = slots[(size_t) i];
        if (! s.used) { slotArr.add (juce::var()); continue; }
        auto* so = new juce::DynamicObject();
        so->setProperty ("plugin", s.plugin);
        so->setProperty ("state", s.state);
        auto* po = new juce::DynamicObject();
        for (auto& [p, v] : s.params)
            po->setProperty (juce::String (p), v);
        so->setProperty ("params", juce::var (po));
        so->setProperty ("by", s.by);
        slotArr.add (juce::var (so));
    }
    o->setProperty ("slots", slotArr);
    if (patch.isNotEmpty()) o->setProperty ("patch", patch);
    auto* ch = new juce::DynamicObject();
    ch->setProperty ("vol", chVol); ch->setProperty ("pan", chPan); ch->setProperty ("pitch", chPitch);
    o->setProperty ("chan", juce::var (ch));
    return juce::var (o);
}

Track Track::fromVar (const juce::var& v)
{
    Track t;
    t.id = v.getProperty ("id", "").toString();
    t.patch = v.getProperty ("patch", "").toString();
    {
        auto ch = v.getProperty ("chan", juce::var());
        t.chVol = (float) (double) ch.getProperty ("vol", 1.0);
        t.chPan = (float) (double) ch.getProperty ("pan", 0.0);
        t.chPitch = (float) (double) ch.getProperty ("pitch", 0.0);
    }
    t.loopBeats = (double) v.getProperty ("loopBeats", 16.0);

    if (auto* no = v.getProperty ("notes", juce::var()).getDynamicObject())
        for (auto& prop : no->getProperties())
        {
            auto n = Note::fromVar (prop.value);
            if (n.id.isNotEmpty())
                t.notes[n.id] = n;
        }

    if (auto* arr = v.getProperty ("slots", juce::var()).getArray())
        for (int i = 0; i < juce::jmin (kNumSlots, arr->size()); ++i)
        {
            auto& sv = arr->getReference (i);
            if (! sv.isObject()) continue;
            auto& s = t.slots[(size_t) i];
            s.used = true;
            s.plugin = sv.getProperty ("plugin", juce::var());
            s.state = sv.getProperty ("state", "").toString();
            s.by = sv.getProperty ("by", "").toString();
            if (auto* po = sv.getProperty ("params", juce::var()).getDynamicObject())
                for (auto& prop : po->getProperties())
                    s.params[prop.name.toString().getIntValue()] = (float) (double) prop.value;
        }
    return t;
}

//==============================================================================
Session::Session()
{
    juce::PropertiesFile::Options opts;
    opts.applicationName = "localHeart";
    opts.filenameSuffix = "settings";
    opts.folderName = "localHeart";
    opts.osxLibrarySubFolder = "Application Support";
    settings = std::make_unique<juce::PropertiesFile> (opts);

    server = settings->getValue ("server", defaultServer);
    name = settings->getValue ("name", juce::SystemStats::getFullUserName().upToFirstOccurrenceOf (" ", false, false));
    if (name.isEmpty()) name = "Moi";
    live = settings->getBoolValue ("live", false);
    autoUpdate = settings->getBoolValue ("autoUpdate", true);

    // Variables d'environnement (utiles pour les tests)
    auto env = [] (const char* k) { return juce::SystemStats::getEnvironmentVariable (k, {}); };
    if (env ("LOCALHEART_SERVER").isNotEmpty()) server = env ("LOCALHEART_SERVER");
    if (env ("LOCALHEART_LIVE").isNotEmpty())   live = env ("LOCALHEART_LIVE") == "1";
    if (env ("LOCALHEART_NAME").isNotEmpty())   name = env ("LOCALHEART_NAME");

    // Tests : créer / rejoindre une room automatiquement
    if (env ("LOCALHEART_CREATE").isNotEmpty() || env ("LOCALHEART_JOIN").isNotEmpty())
    {
        mode = env ("LOCALHEART_CREATE").isNotEmpty() ? Mode::create : Mode::join;
        room = env (mode == Mode::create ? "LOCALHEART_CREATE" : "LOCALHEART_JOIN");
        wantConnected = true;
        reconnectCountdown = 30;
        status = Status::connecting;
    }

    startTimerHz (60);
}

Session::~Session()
{
    stopTimer();
    ws.reset();
}

void Session::saveSettings()
{
    settings->setValue ("server", server);
    settings->setValue ("name", name);
    settings->saveIfNeeded();
}

void Session::setServer (const juce::String& url)
{
    server = url.trim();
    if (server.isEmpty()) server = defaultServer;
    if (! server.contains ("://")) server = "wss://" + server;
    if (server.startsWithIgnoreCase ("https://")) server = "wss://" + server.substring (8);
    if (server.startsWithIgnoreCase ("http://"))  server = "ws://" + server.substring (7);
    saveSettings();
}

juce::String Session::formatCode (const juce::String& code)
{
    auto c = code.toUpperCase().retainCharacters ("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789");
    return c.length() == 6 ? c.substring (0, 3) + "-" + c.substring (3) : c;
}

void Session::begin (Mode m, const juce::String& code, const juce::String& n)
{
    name = n.trim().isNotEmpty() ? n.trim() : name;
    saveSettings();
    mode = m;
    room = code.toUpperCase().retainCharacters ("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789");
    lastError.clear();
    clearLock();
    wantConnected = true;
    startConnection();
}

void Session::createRoom (const juce::String& n)                          { begin (Mode::create, {}, n); }
void Session::joinRoom (const juce::String& code, const juce::String& n)  { begin (Mode::join, code, n); }

void Session::startConnection()
{
    ws.reset();
    {
        std::lock_guard<std::mutex> g (inLock);
        inbox.clear();
        openedFlag = closedFlag = false;
    }
    pending.clear();
    status = Status::connecting;
    statusText = juce::String::fromUTF8 ("Connexion à ") + server + juce::String::fromUTF8 ("…");
    sendChangeMessage();

    ws = WebSocketClient::create (*this);
    ws->connect (server);
}

void Session::clearLock()
{
    locked = lockResync = false;
    lockOut.clear();
    lockIn_.clear();
    lockShared.clear();
}

void Session::disconnect()
{
    // On garde son travail ; le Lock in n'a plus de sens hors de la room
    clearLock();
    needs.clear();
    wantConnected = false;
    ws.reset();
    status = Status::offline;
    statusText = "Hors ligne";
    room.clear();
    sharedBpm = 0.0;
    midiLibrary.clear();
    users.clear();
    myId.clear();
    sendChangeMessage();
}

juce::Colour Session::colourFor (const juce::String& userId) const
{
    auto it = users.find (userId);
    if (it != users.end()) return it->second.colour;
    return juce::Colour (0xff8a8f98);
}

juce::String Session::nameFor (const juce::String& userId) const
{
    auto it = users.find (userId);
    return it != users.end() ? it->second.name : juce::String();
}

Track* Session::getTrack (const juce::String& id)
{
    auto it = tracks.find (id);
    return it != tracks.end() ? &it->second : nullptr;
}

Track* Session::getSharedTrack (const juce::String& id)
{
    auto it = lockShared.find (id);
    return it != lockShared.end() ? &it->second : nullptr;
}

Track& Session::ensureTrack (const juce::String& id)
{
    auto& t = tracks[id];
    t.id = id;
    return t;
}

void Session::addListener (TrackListener* l)    { listeners.addIfNotAlreadyThere (l); }
void Session::removeListener (TrackListener* l) { listeners.removeFirstMatchingValue (l); }

void Session::addInstance (InstanceListener* i)      { instances.addIfNotAlreadyThere (i); notifyInstances(); }
void Session::removeInstance (InstanceListener* i)   { instances.removeFirstMatchingValue (i); notifyInstances(); }

void Session::notifyInstances()
{
    for (auto* i : juce::Array<InstanceListener*> (instances))
        if (instances.contains (i)) i->tracksChanged();
    sendChangeMessage();
}

InstanceListener* Session::instanceFor (const juce::String& trackId) const
{
    for (auto* i : instances)
        if (i->getTrackId() == trackId) return i;
    return instances.isEmpty() ? nullptr : instances.getFirst();
}

//==============================================================================
bool Session::isAudible (const juce::String& t) const
{
    return soloed.empty() ? muted.count (t) == 0 : soloed.count (t) > 0;
}

void Session::toggleSolo (const juce::String& t, bool exclusive)
{
    const bool was = soloed.count (t) > 0;
    const bool only = was && soloed.size() == 1;
    if (exclusive) { soloed.clear(); if (! only) soloed.insert (t); }
    else if (was) soloed.erase (t);
    else soloed.insert (t);
    notifyInstances();
}

void Session::setMuted (const juce::String& t, bool on)
{
    if (on) muted.insert (t); else muted.erase (t);
    notifyInstances();
}

void Session::playAll()
{
    soloed.clear();
    muted.clear();
    notifyInstances();
}

void Session::removeLocally (const juce::String& id, const juce::String& to)
{
    const bool solo = soloed.erase (id) > 0, mute = muted.erase (id) > 0;
    if (to.isNotEmpty()) { if (solo) soloed.insert (to); if (mute) muted.insert (to); }
    needs.erase (id);
    for (auto* i : juce::Array<InstanceListener*> (instances))
        if (instances.contains (i)) i->trackRemoved (id, to);
    tracks.erase (id);
    notifyInstances();
}

void Session::deleteTrack (const juce::String& id, const juce::String& renamedTo)
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("type", "track_del");
    o->setProperty ("track", id);
    if (renamedTo.isNotEmpty()) o->setProperty ("to", renamedTo);
    submit (juce::var (o));
}

//==============================================================================
void Session::sendMode()
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("t", "mode");
    o->setProperty ("live", live);
    o->setProperty ("lock", locked);
    sendMessage (juce::var (o));
}

void Session::beginUpdates()
{
    if (autoUpdate && juce::SystemStats::getEnvironmentVariable ("LOCALHEART_SERVER", {}).isEmpty())   // pas pendant les tests
        updater.begin();
}

void Session::setAutoUpdate (bool on)
{
    autoUpdate = on;
    settings->setValue ("autoUpdate", on);
    settings->saveIfNeeded();
    updater.setEnabled (on);
}

void Session::setLive (bool on)
{
    if (live == on) return;
    live = on;
    if (juce::SystemStats::getEnvironmentVariable ("LOCALHEART_LIVE", {}).isEmpty())   // pas pendant les tests
    {
        settings->setValue ("live", live);
        settings->saveIfNeeded();
    }
    if (! live)
        for (auto* i : juce::Array<InstanceListener*> (instances)) i->liveTransport ({}, false, 0.0, 0.0);
    sendMode();
    sendChangeMessage();
}

bool Session::someoneListening() const
{
    if (status != Status::online || locked) return false;
    for (auto& [id, u] : users)
        if (id != myId && u.live && ! u.locked) return true;
    return false;
}

bool Session::someoneNeedsAudio (const juce::String& trackId) const
{
    auto it = needs.find (trackId);
    if (it == needs.end() || ! someoneListening()) return false;
    for (auto& id : it->second)
    {
        auto u = users.find (id);
        if (id != myId && u != users.end() && u->second.live && ! u->second.locked) return true;
    }
    return false;
}

void Session::sendLive (const juce::var& msg)
{
    if (! someoneListening()) return;
    auto* o = new juce::DynamicObject();
    o->setProperty ("t", "live");
    o->setProperty ("d", msg);
    sendMessage (juce::var (o));
}

//==============================================================================
// Lock in : 'tracks' devient ma version à moi, 'lockShared' reste celle de la room.
void Session::lockIn()
{
    if (locked || status != Status::online) return;
    for (auto* l : juce::Array<TrackListener*> (listeners)) l->flushOutgoing();
    setPresence ("Lock in", {}, false, 0, 0);
    lockOut.clear();
    lockIn_.clear();
    lockResync = false;
    lockShared = tracks;
    for (auto* l : juce::Array<TrackListener*> (listeners))
        if (auto* t = getSharedTrack (l->getTrackId())) l->captureStates (*t);
    locked = true;
    for (auto* i : juce::Array<InstanceListener*> (instances)) i->liveTransport ({}, false, 0.0, 0.0);
    sendMode();
    sendChangeMessage();
}

void Session::unlock (bool share)
{
    if (! locked) return;
    for (auto* l : juce::Array<TrackListener*> (listeners)) l->flushOutgoing();   // encore rangé dans lockOut
    const auto mine = lockOut, theirs = lockIn_;
    const auto shared = std::move (lockShared);
    const bool resync = lockResync;
    lockOut.clear();
    lockIn_.clear();
    lockShared.clear();
    locked = lockResync = false;
    sendMode();

    auto reset = [&] (const juce::String& id)
    {
        auto it = shared.find (id);
        if (it == shared.end()) { removeLocally (id, {}); return; }     // créée (ou supprimée par l'autre) entre-temps
        tracks[id] = it->second;
        notifyTrack (id, { ChangeKind::reset });
    };

    if (! share || resync)
    {
        // On repart de la version de la room. (resync : coupure réseau pendant le Lock in, tout est à relire)
        std::set<juce::String> ids;
        for (auto& [id, t] : tracks) if (resync || mine.touches (id)) ids.insert (id);
        for (auto& [id, t] : shared) if (resync || mine.touches (id)) ids.insert (id);
        std::vector<Track> keep;
        for (auto& id : ids)
        {
            if (share && shared.count (id) == 0)
            {
                // Piste que la room n'a pas : on la publie entière
                if (auto* t = getTrack (id); t != nullptr && t->hasContent()) keep.push_back (*t);
                continue;
            }
            reset (id);
        }
        for (auto& op : theirs.ordered())
            if (const auto t = op.getProperty ("track", "").toString(); ids.count (t) == 0) applyOp (op, false);
        for (auto& t : keep) publishTrack (t, false);
        if (share)
            for (auto& op : mine.ordered())
            {
                const auto t = op.getProperty ("track", "").toString();
                if (shared.count (t) == 0) continue;
                applyOp (op, false);
                sendOp (op);
            }
    }
    else
    {
        // 1) Les modifs des autres, sauf sur ce que j'ai changé moi aussi (ma version gagne)
        std::set<juce::String> republish;
        for (auto& op : theirs.ordered())
        {
            const auto t = op.getProperty ("track", "").toString();
            const auto type = op.getProperty ("type", "").toString();
            if (type == "track_del" && mine.touches (t)) { republish.insert (t); continue; }   // supprimée, mais j'y ai travaillé
            if (mine.deletes (t) || mine.has (OpQueue::keyOf (op))) continue;
            if ((type == "param" || type == "slot_state") && mine.has ({ t, OpQueue::slotSub (op) })) continue;
            applyOp (op, false);
        }
        // 2) Les miennes
        for (auto& op : mine.ordered())
        {
            const auto t = op.getProperty ("track", "").toString();
            const auto type = op.getProperty ("type", "").toString();
            if (republish.count (t) > 0) continue;
            if ((type == "param" || type == "slot_state")
                && theirs.has ({ t, OpQueue::slotSub (op) }) && ! mine.has ({ t, OpQueue::slotSub (op) })) continue;   // l'autre a changé de plugin
            sendOp (op);
        }
        for (auto& id : republish)
            if (auto* t = getTrack (id)) { const auto copy = *t; publishTrack (copy, false); }
    }

    for (auto* l : juce::Array<TrackListener*> (listeners))
        if (listeners.contains (l)) l->sessionOnline();
    notifyInstances();
}

juce::String Session::newId() const
{
    return (myId.isNotEmpty() ? myId : juce::String ("x")) + "-"
         + juce::String::toHexString (juce::Random::getSystemRandom().nextInt64()).substring (0, 10);
}

//==============================================================================
juce::String Session::keyFor (const juce::var& op)
{
    auto type = op.getProperty ("type", "").toString();
    auto track = op.getProperty ("track", "").toString();
    if (type == "note_set") return "n|" + track + "|" + op.getProperty ("note", juce::var()).getProperty ("id", "").toString();
    if (type == "note_del") return "n|" + track + "|" + op.getProperty ("id", "").toString();
    if (type == "loop_len") return "l|" + track;
    if (type == "track" || type == "track_del") return "t|" + track;
    if (type == "patch_set") return "x|" + track;
    if (type == "chan_set") return "c|" + track;
    if (type == "slot_set" || type == "slot_state") return "s|" + track + "|" + op.getProperty ("idx", 0).toString();
    if (type == "bpm") return "bpm";
    if (type == "midi_add") return "m|" + op.getProperty ("midi", juce::var()).getProperty ("id", "").toString();
    if (type == "midi_del") return "m|" + op.getProperty ("id", "").toString();
    if (type == "param") return "p|" + track + "|" + op.getProperty ("idx", 0).toString() + "|" + op.getProperty ("p", 0).toString();
    return {};
}

void Session::submit (const juce::var& op)
{
    applyOp (op, true);
    if (locked && op.hasProperty ("track"))     // Lock in : la modif reste ici pour l'instant
    {
        lockOut.add (op);
        return;
    }
    sendOp (op);
}

void Session::sendOp (const juce::var& op)
{
    if (status != Status::online || ws == nullptr)
        return;
    auto key = keyFor (op);
    ++seq;
    if (key.isNotEmpty())
        pending[key] = seq;

    auto* m = new juce::DynamicObject();
    m->setProperty ("t", "op");
    m->setProperty ("seq", seq);
    m->setProperty ("op", op);
    ws->sendText (juce::JSON::toString (juce::var (m), true));
}

void Session::publishTrack (const Track& t, bool notify)
{
    auto& dst = ensureTrack (t.id);
    dst = t;
    if (notify) notifyTrack (t.id, { ChangeKind::reset });
    notifyInstances();
    if (status != Status::online && ! locked) return;
    auto mk = [&] (const char* type) { auto* o = new juce::DynamicObject(); o->setProperty ("type", type); o->setProperty ("track", t.id); return o; };

    { auto* o = mk ("track"); submit (juce::var (o)); }
    { auto* o = mk ("loop_len"); o->setProperty ("beats", t.loopBeats); submit (juce::var (o)); }
    for (int i = 0; i < kNumSlots; ++i)
    {
        auto& s = t.slots[(size_t) i];
        if (! s.used) continue;
        auto* o = mk ("slot_set");
        o->setProperty ("idx", i);
        o->setProperty ("plugin", s.plugin);
        o->setProperty ("state", s.state);
        submit (juce::var (o));
    }
    {
        auto* o = mk ("chan_set");
        o->setProperty ("vol", t.chVol); o->setProperty ("pan", t.chPan); o->setProperty ("pitch", t.chPitch);
        submit (juce::var (o));
    }
    if (t.patch.isNotEmpty())
    {
        auto* o = mk ("patch_set");
        o->setProperty ("patch", t.patch);
        submit (juce::var (o));
    }
    for (auto& [id, n] : t.notes)
    {
        auto* o = mk ("note_set");
        o->setProperty ("note", n.toVar());
        submit (juce::var (o));
    }
}

void Session::setSharedBpm (double bpm)
{
    bpm = juce::jlimit (20.0, 999.0, bpm);
    auto* o = new juce::DynamicObject();
    o->setProperty ("type", "bpm");
    o->setProperty ("bpm", bpm);
    submit (juce::var (o));
}

MidiItem Session::midiFromVar (const juce::var& v)
{
    MidiItem m;
    m.id = v.getProperty ("id", "").toString();
    m.name = v.getProperty ("name", "MIDI").toString();
    m.by = v.getProperty ("by", "").toString();
    m.beats = (double) v.getProperty ("beats", 16.0);
    if (auto* arr = v.getProperty ("notes", juce::var()).getArray())
        for (auto& n : *arr)
            if (auto* a = n.getArray(); a != nullptr && a->size() >= 4)
            {
                Note x;
                x.pitch = juce::jlimit (0, 127, (int) (*a)[0]);
                x.start = (double) (*a)[1];
                x.len = juce::jmax (1.0 / 64.0, (double) (*a)[2]);
                x.vel = juce::jlimit (1, 127, (int) (*a)[3]);
                m.notes.push_back (x);
            }
    return m;
}

void Session::addMidi (const MidiItem& m)
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("id", m.id);
    o->setProperty ("name", m.name);
    o->setProperty ("by", myId);
    o->setProperty ("beats", m.beats);
    juce::Array<juce::var> notes;
    for (auto& n : m.notes)
        notes.add (juce::Array<juce::var> { n.pitch, n.start, n.len, n.vel });
    o->setProperty ("notes", notes);
    auto* op = new juce::DynamicObject();
    op->setProperty ("type", "midi_add");
    op->setProperty ("midi", juce::var (o));
    submit (juce::var (op));
}

void Session::removeMidi (const juce::String& id)
{
    auto* op = new juce::DynamicObject();
    op->setProperty ("type", "midi_del");
    op->setProperty ("id", id);
    submit (juce::var (op));
}

void Session::applyOp (const juce::var& op, bool local)
{
    auto type = op.getProperty ("type", "").toString();
    if (type == "midi_add" || type == "midi_del")
    {
        const auto id = type == "midi_add" ? op.getProperty ("midi", juce::var()).getProperty ("id", "").toString()
                                           : op.getProperty ("id", "").toString();
        midiLibrary.erase (std::remove_if (midiLibrary.begin(), midiLibrary.end(),
                                           [&] (const MidiItem& m) { return m.id == id; }), midiLibrary.end());
        if (type == "midi_add")
            midiLibrary.push_back (midiFromVar (op.getProperty ("midi", juce::var())));
        sendChangeMessage();
        return;
    }
    if (type == "bpm")
    {
        sharedBpm = (double) op.getProperty ("bpm", 0.0);
        sendChangeMessage();
        return;
    }
    const auto trackId = op.getProperty ("track", "").toString();
    if (trackId.isEmpty()) return;
    if (type == "track_del")
    {
        removeLocally (trackId, op.getProperty ("to", "").toString());
        return;
    }
    const bool isNew = tracks.count (trackId) == 0;
    Change c;
    c.local = local;
    if (applyToTracks (tracks, op, c)) notifyTrack (trackId, c);
    if (isNew) notifyInstances();
}

bool Session::applyToTracks (std::map<juce::String, Track>& dst, const juce::var& op, Change& c)
{
    const auto type = op.getProperty ("type", "").toString();
    const auto trackId = op.getProperty ("track", "").toString();
    if (type == "track_del") { dst.erase (trackId); return false; }
    auto& t = dst[trackId];
    t.id = trackId;

    if (type == "track")
    {
        return false;
    }
    if (type == "note_set")
    {
        auto n = Note::fromVar (op.getProperty ("note", juce::var()));
        if (n.id.isEmpty()) return false;
        t.notes[n.id] = n;
        c.kind = ChangeKind::notes;
    }
    else if (type == "note_del")
    {
        t.notes.erase (op.getProperty ("id", "").toString());
        c.kind = ChangeKind::notes;
    }
    else if (type == "chan_set")
    {
        t.chVol = juce::jlimit (0.0f, 1.5f, (float) (double) op.getProperty ("vol", 1.0));
        t.chPan = juce::jlimit (-1.0f, 1.0f, (float) (double) op.getProperty ("pan", 0.0));
        t.chPitch = juce::jlimit (-24.0f, 24.0f, (float) (double) op.getProperty ("pitch", 0.0));
        c.kind = ChangeKind::channel;
    }
    else if (type == "patch_set")
    {
        t.patch = op.getProperty ("patch", "").toString();
        c.kind = ChangeKind::patch;
    }
    else if (type == "loop_len")
    {
        t.loopBeats = juce::jlimit (1.0, 128.0, (double) op.getProperty ("beats", 16.0));
        c.kind = ChangeKind::loopLen;
    }
    else if (type == "slot_set")
    {
        int i = (int) op.getProperty ("idx", 0);
        if (! juce::isPositiveAndBelow (i, kNumSlots)) return false;
        auto& s = t.slots[(size_t) i];
        auto plugin = op.getProperty ("plugin", juce::var());
        s = Slot();
        if (plugin.isObject())
        {
            s.used = true;
            s.plugin = plugin;
            s.state = op.getProperty ("state", "").toString();
            s.by = op.getProperty ("by", "").toString();
        }
        c.kind = ChangeKind::slot;
        c.idx = i;
    }
    else if (type == "slot_state")
    {
        int i = (int) op.getProperty ("idx", 0);
        if (! juce::isPositiveAndBelow (i, kNumSlots) || ! t.slots[(size_t) i].used) return false;
        t.slots[(size_t) i].state = op.getProperty ("state", "").toString();
        t.slots[(size_t) i].params.clear();
        c.kind = ChangeKind::slotState;
        c.idx = i;
    }
    else if (type == "param")
    {
        int i = (int) op.getProperty ("idx", 0);
        if (! juce::isPositiveAndBelow (i, kNumSlots) || ! t.slots[(size_t) i].used) return false;
        c.kind = ChangeKind::param;
        c.idx = i;
        c.param = (int) op.getProperty ("p", 0);
        c.value = (float) (double) op.getProperty ("v", 0.0);
        t.slots[(size_t) i].params[c.param] = c.value;
    }
    else
    {
        return false;
    }

    return true;
}

void Session::notifyTrack (const juce::String& trackId, const Change& c)
{
    for (auto* l : juce::Array<TrackListener*> (listeners))
        if (listeners.contains (l) && l->getTrackId() == trackId)
            l->trackChanged (c);
    sendChangeMessage();
}

//==============================================================================
void Session::setPresence (const juce::String& focus, const juce::String& track,
                           bool hasCursor, double beat, double pitch)
{
    if (status != Status::online || ws == nullptr || locked) return;   // Lock in : on ne montre plus ce qu'on fait
    auto now = juce::Time::getMillisecondCounter();
    if (hasCursor && now - lastPresenceMs < 33) return; // ~30 fois par seconde max
    lastPresenceMs = now;

    auto* m = new juce::DynamicObject();
    m->setProperty ("t", "presence");
    m->setProperty ("focus", focus);
    m->setProperty ("track", track);
    if (hasCursor)
    {
        auto* cur = new juce::DynamicObject();
        cur->setProperty ("b", beat);
        cur->setProperty ("p", pitch);
        m->setProperty ("cursor", juce::var (cur));
    }
    ws->sendText (juce::JSON::toString (juce::var (m), true));
}

void Session::sendMessage (const juce::var& msg)
{
    if (status == Status::online && ws != nullptr)
        ws->sendText (juce::JSON::toString (msg, true));
}

void Session::sendBinary (const juce::var& header, const void* data, size_t size)
{
    if (status != Status::online || ws == nullptr) return;

    auto h = juce::JSON::toString (header, true).toStdString();
    juce::MemoryBlock mb;
    auto len = (juce::uint32) h.size();
    juce::uint8 lenBytes[4] = { (juce::uint8) (len & 0xff), (juce::uint8) ((len >> 8) & 0xff),
                                (juce::uint8) ((len >> 16) & 0xff), (juce::uint8) ((len >> 24) & 0xff) };
    mb.append (lenBytes, 4);
    mb.append (h.data(), h.size());
    mb.append (data, size);
    ws->sendBinary (mb.getData(), mb.getSize());
}

//==============================================================================
// Callbacks réseau -> file d'attente, traitée sur le thread message par le timer
void Session::wsOpened()
{
    std::lock_guard<std::mutex> g (inLock);
    openedFlag = true;
}

void Session::wsClosed (const juce::String& reason)
{
    std::lock_guard<std::mutex> g (inLock);
    closedFlag = true;
    closeReason = reason;
}

void Session::wsText (const juce::String& text)
{
    std::lock_guard<std::mutex> g (inLock);
    inbox.push_back ({ false, text, {} });
}

void Session::wsBinary (juce::MemoryBlock data)
{
    std::lock_guard<std::mutex> g (inLock);
    inbox.push_back ({ true, {}, std::move (data) });
}

void Session::timerCallback()
{
    std::vector<Incoming> batch;
    bool opened = false, closed = false;
    juce::String reason;
    {
        std::lock_guard<std::mutex> g (inLock);
        batch.swap (inbox);
        opened = std::exchange (openedFlag, false);
        closed = std::exchange (closedFlag, false);
        reason = closeReason;
    }

    if (opened && ws != nullptr)
    {
        statusText = juce::String::fromUTF8 ("Connecté, entrée dans le salon…");
        auto* m = new juce::DynamicObject();
        // Après une coupure, on revient dans la même room (même si on l'avait créée)
        m->setProperty ("t", mode == Mode::create ? "create" : "join");
        m->setProperty ("code", room);
        m->setProperty ("name", name);
        ws->sendText (juce::JSON::toString (juce::var (m), true));
        sendChangeMessage();
    }

    for (auto& in : batch)
    {
        if (in.binary) handleBinary (in.data);
        else           handleText (in.text);
    }

    if (closed)
    {
        ws.reset();
        users.clear();
        myId.clear();
        status = Status::offline;
        statusText = juce::String::fromUTF8 ("Déconnecté : ") + reason + (wantConnected ? " (nouvel essai dans 3 s)" : "");
        reconnectCountdown = 60 * 3;
        sendChangeMessage();
    }

    if (wantConnected && ws == nullptr && --reconnectCountdown <= 0)
        startConnection();
}

User Session::userFromVar (const juce::var& v) const
{
    User u;
    u.id = v.getProperty ("id", "").toString();
    u.name = v.getProperty ("name", "?").toString();
    u.colour = juce::Colour::fromString ("ff" + v.getProperty ("color", "#888888").toString().removeCharacters ("#"));
    u.focus = v.getProperty ("focus", "").toString();
    u.track = v.getProperty ("track", "").toString();
    u.live = (bool) v.getProperty ("live", false);
    u.locked = (bool) v.getProperty ("lock", false);
    auto cur = v.getProperty ("cursor", juce::var());
    u.hasCursor = cur.isObject();
    if (u.hasCursor)
    {
        u.cursorBeat = (double) cur.getProperty ("b", 0.0);
        u.cursorPitch = (double) cur.getProperty ("p", 0.0);
    }
    return u;
}

void Session::handleWelcome (const juce::var& msg)
{
    auto you = userFromVar (msg.getProperty ("you", juce::var()));
    myId = you.id;

    users.clear();
    if (auto* arr = msg.getProperty ("users", juce::var()).getArray())
        for (auto& v : *arr)
        {
            auto u = userFromVar (v);
            users[u.id] = u;
        }

    // État du serveur : les pistes qu'il connaît remplacent les nôtres,
    // celles qu'il ne connaît pas sont publiées.
    std::map<juce::String, Track> serverTracks;
    if (auto* to = msg.getProperty ("state", juce::var()).getProperty ("tracks", juce::var()).getDynamicObject())
        for (auto& prop : to->getProperties())
        {
            auto t = Track::fromVar (prop.value);
            t.id = prop.name.toString();
            serverTracks[t.id] = t;
        }

    sharedBpm = (double) msg.getProperty ("state", juce::var()).getProperty ("bpm", 0.0);
    midiLibrary.clear();
    if (auto* ml = msg.getProperty ("state", juce::var()).getProperty ("midi", juce::var()).getArray())
        for (auto& v : *ml)
            midiLibrary.push_back (midiFromVar (v));

    needs.clear();
    if (auto* no = msg.getProperty ("state", juce::var()).getProperty ("needs", juce::var()).getDynamicObject())
        for (auto& prop : no->getProperties())
            if (auto* ids = prop.value.getArray())
                for (auto& u : *ids) needs[prop.name.toString()].insert (u.toString());

    std::set<juce::String> deleted;       // supprimées pendant qu'on était coupé
    if (auto* dl = msg.getProperty ("state", juce::var()).getProperty ("deleted", juce::var()).getArray())
        for (auto& d : *dl) deleted.insert (d.toString());

    std::vector<Track> toPublish;
    if (locked)
    {
        // Coupure pendant un Lock in : on garde sa version, celle de la room attend le retour
        lockShared = serverTracks;
        lockIn_.clear();
        lockResync = true;
    }
    else
    {
        for (auto& [id, t] : tracks)
            if (t.hasContent() && serverTracks.count (id) == 0 && deleted.count (id) == 0)
                toPublish.push_back (t);
        for (auto& id : deleted)
            if (tracks.count (id) > 0 && serverTracks.count (id) == 0) removeLocally (id, {});

        for (auto& [id, t] : serverTracks)
        {
            tracks[id] = t;
            notifyTrack (id, { ChangeKind::reset });
        }
    }

    status = Status::online;
    room = msg.getProperty ("room", room).toString();
    mode = Mode::join;   // en cas de coupure : on rejoint cette room
    statusText = juce::String::fromUTF8 ("En ligne · room ") + formatCode (room);

    for (auto& t : toPublish)
        publishTrack (t);

    for (auto* l : juce::Array<TrackListener*> (listeners))
        if (listeners.contains (l))
            l->sessionOnline();

    sendMode();
    notifyInstances();
}

void Session::handleText (const juce::String& text)
{
    auto msg = juce::JSON::parse (text);
    auto t = msg.getProperty ("t", "").toString();

    if (t == "welcome")
    {
        handleWelcome (msg);
    }
    else if (t == "error")
    {
        lastError = msg.getProperty ("message", "Erreur").toString();
        wantConnected = false;
        clearLock();
        ws.reset();
        status = Status::offline;
        statusText = lastError;
        room.clear();
        sendChangeMessage();
    }
    else if (t == "op")
    {
        auto op = msg.getProperty ("op", juce::var());
        auto from = msg.getProperty ("from", "").toString();
        auto key = keyFor (op);

        if (from == myId)
        {
            int s = (int) msg.getProperty ("seq", 0);
            auto it = pending.find (key);
            if (it != pending.end() && it->second == s)
                pending.erase (it);
            return; // déjà appliqué localement
        }

        if (key.isNotEmpty() && pending.count (key) > 0)
            return; // notre modif plus récente va arriver après et gagner

        if (locked && op.hasProperty ("track"))
        {
            // Lock in : la modif de l'autre attend, mais la version partagée reste à jour
            Change c;
            applyToTracks (lockShared, op, c);
            lockIn_.add (op);
            sendChangeMessage();
            return;
        }
        applyOp (op, false);
    }
    else if (t == "mode")
    {
        auto it = users.find (msg.getProperty ("id", "").toString());
        if (it != users.end())
        {
            it->second.live = (bool) msg.getProperty ("live", false);
            it->second.locked = (bool) msg.getProperty ("lock", false);
            if (it->second.locked) it->second.hasCursor = false;
            sendChangeMessage();
        }
    }
    else if (t == "needs")
    {
        auto& set = needs[msg.getProperty ("track", "").toString()];
        set.clear();
        if (auto* ids = msg.getProperty ("ids", juce::var()).getArray())
            for (auto& u : *ids) set.insert (u.toString());
    }
    else if (t == "live")
    {
        if (! live || locked) return;
        const auto from = msg.getProperty ("from", "").toString();
        const auto d = msg.getProperty ("d", juce::var());
        if (d.getProperty ("k", "").toString() == "play")
        {
            for (auto* i : juce::Array<InstanceListener*> (instances))
                i->liveTransport (from, (bool) d.getProperty ("on", false), (double) d.getProperty ("ppq", 0.0), (double) d.getProperty ("bpm", 120.0));
        }
        else if (auto* i = instanceFor (d.getProperty ("track", "").toString()))
            i->liveEvents (from, d);
    }
    else if (t == "user_join")
    {
        auto u = userFromVar (msg.getProperty ("user", juce::var()));
        users[u.id] = u;
        sendChangeMessage();
    }
    else if (t == "user_leave")
    {
        const auto gone = msg.getProperty ("id", "").toString();
        users.erase (gone);
        for (auto* i : juce::Array<InstanceListener*> (instances)) i->liveTransport (gone, false, 0.0, 0.0);
        sendChangeMessage();
    }
    else if (t == "presence")
    {
        auto id = msg.getProperty ("id", "").toString();
        auto it = users.find (id);
        if (it != users.end())
        {
            auto& u = it->second;
            u.focus = msg.getProperty ("focus", "").toString();
            u.track = msg.getProperty ("track", "").toString();
            auto cur = msg.getProperty ("cursor", juce::var());
            u.hasCursor = cur.isObject();
            if (u.hasCursor)
            {
                u.cursorBeat = (double) cur.getProperty ("b", 0.0);
                u.cursorPitch = (double) cur.getProperty ("p", 0.0);
            }
            sendChangeMessage();
        }
    }
    else if (t == "render_job")
    {
        auto track = msg.getProperty ("track", "").toString();
        for (auto* l : listeners)
            if (l->getTrackId() == track)
            {
                l->renderJob (msg.getProperty ("for", "").toString(),
                              (double) msg.getProperty ("bpm", 120.0),
                              (double) msg.getProperty ("sr", 48000.0),
                              msg.getProperty ("priv", juce::var()));
                break; // une seule instance rend
            }
    }
    else if (t == "renderer")
    {
        auto track = msg.getProperty ("track", "").toString();
        for (auto* l : juce::Array<TrackListener*> (listeners))
            if (listeners.contains (l) && l->getTrackId() == track)
                l->rendererInfo (msg.getProperty ("id", "").toString(), msg.getProperty ("name", "").toString());
    }
}

void Session::handleBinary (const juce::MemoryBlock& data)
{
    if (data.getSize() < 4) return;
    auto* b = static_cast<const juce::uint8*> (data.getData());
    auto len = (size_t) b[0] | ((size_t) b[1] << 8) | ((size_t) b[2] << 16) | ((size_t) b[3] << 24);
    if (len > data.getSize() - 4) return;

    auto header = juce::JSON::parse (juce::String::fromUTF8 ((const char*) b + 4, (int) len));
    const auto kind = header.getProperty ("t", "").toString();
    if (kind != "render_data" && kind != "live_audio") return;

    auto track = header.getProperty ("track", "").toString();
    auto* pcm = (const char*) b + 4 + len;
    auto bytes = data.getSize() - 4 - len;
    if (kind == "live_audio")
    {
        if (live && ! locked)
            if (auto* i = instanceFor (track)) i->liveAudio (header, pcm, bytes);
        return;
    }

    for (auto* l : juce::Array<TrackListener*> (listeners))
        if (listeners.contains (l) && l->getTrackId() == track)
            l->renderData (header, pcm, bytes);
}

} // namespace lh
