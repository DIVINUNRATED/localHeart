#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    juce::String defaultTrackName()
    {
        static const char* names[] = { "Lead", "Basse", "Drums", "Pad", "Keys", "Pluck", "Vox", "FX" };
        return juce::String (names[juce::Random::getSystemRandom().nextInt (8)]) + "-"
             + juce::String (juce::Random::getSystemRandom().nextInt (900) + 100);
    }
}

//==============================================================================
LocalHeartProcessor::LocalHeartProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    trackId = defaultTrackName();
    session->ensureTrack (trackId);
    scratch.prepare (4096);
    syncEngines();
    session->addInstance (this);
    startTimerHz (30);
}

LocalHeartProcessor::~LocalHeartProcessor()
{
    stopTimer();
    syncing = true;
    session->removeInstance (this);
    {
        const juce::SpinLock::ScopedLockType sl (engineLock);
        audioEngines.clear();
        audioCurrent = nullptr;
    }
    current = nullptr;
    engines.clear();
}

//==============================================================================
lh::TrackEngine* LocalHeartProcessor::findEngine (const juce::String& id) const
{
    for (auto& e : engines)
        if (e->getTrackId() == id) return e.get();
    return nullptr;
}

void LocalHeartProcessor::syncEngines()
{
    if (syncing) return;
    const juce::ScopedValueSetter<bool> guard (syncing, true);

    // La piste ouverte, plus (pour la première instance) toutes celles qu'aucune instance n'a ouvertes
    std::vector<juce::String> wanted { trackId };
    if (session->isMainInstance (this))
        for (auto& [id, t] : session->getTracks())
            if (id != trackId && t.hasContent() && session->instanceFor (id) == this)
                wanted.push_back (id);

    bool same = current != nullptr && current->getTrackId() == trackId && wanted.size() == engines.size();
    for (auto& id : wanted) same = same && findEngine (id) != nullptr;
    if (same) return;

    std::vector<std::unique_ptr<lh::TrackEngine>> next, old = std::move (engines);
    std::vector<lh::TrackEngine*> created;
    for (auto& id : wanted)
    {
        std::unique_ptr<lh::TrackEngine> e;
        for (auto& o : old)
            if (o != nullptr && o->getTrackId() == id) { e = std::move (o); break; }
        if (e == nullptr)
        {
            e = std::make_unique<lh::TrackEngine> (static_cast<lh::EngineHost&> (*this), *session, *library, id);
            created.push_back (e.get());
        }
        next.push_back (std::move (e));
    }
    engines = std::move (next);
    current = engines.front().get();
    {
        const juce::SpinLock::ScopedLockType sl (engineLock);
        audioEngines.clear();
        for (auto& e : engines) audioEngines.push_back (e.get());
        audioCurrent = current;
    }
    old.clear();                                   // le thread audio ne les voit plus
    for (auto* e : created) e->rebuildAll (e == current);
    current->finishLoading();
    sendChangeMessage();
}

void LocalHeartProcessor::tracksChanged()
{
    syncEngines();
    sendChangeMessage();
}

void LocalHeartProcessor::trackRemoved (const juce::String& id, const juce::String& renamedTo)
{
    if (trackId != id || syncing) return;
    auto next = renamedTo;
    if (next.isEmpty())
        for (auto& [other, t] : session->getTracks())
            if (other != id && t.hasContent()) { next = other; break; }
    openTrack (next.isNotEmpty() ? next : defaultTrackName());
}

bool LocalHeartProcessor::enginePlays (const juce::String& id) const
{
    auto* owner = session->instanceFor (id);
    return (owner == nullptr || owner == this) && session->isAudible (id);
}

bool LocalHeartProcessor::engineRegion (double& start, double& length) const
{
    auto* t = session->getTrack (trackId);
    if (! regionOn || t == nullptr || regionStart + regionLen > t->loopBeats + 1.0e-6) return false;
    start = regionStart;
    length = regionLen;
    return true;
}

//==============================================================================
bool LocalHeartProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void LocalHeartProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    const bool srChanged = sampleRate != currentSampleRate;
    currentSampleRate = sampleRate;
    currentBlockSize = samplesPerBlock;
    scratch.prepare (samplesPerBlock);
    for (auto& e : engines) e->prepare (sampleRate, samplesPerBlock, srChanged);
}

void LocalHeartProcessor::releaseResources()
{
    for (auto& e : engines) e->releaseResources();
}

juce::Optional<juce::AudioPlayHead::PositionInfo> LocalHeartProcessor::FollowHead::getPosition() const
{
    PositionInfo p;
    p.setIsPlaying (true);
    p.setBpm (bpm);
    p.setPpqPosition (ppq);
    p.setTimeInSamples ((juce::int64) (ppq * 60.0 / bpm * sr));
    p.setTimeSignature (TimeSignature { 4, 4 });
    p.setPpqPositionOfLastBarStart (std::floor (ppq / 4.0) * 4.0);
    return p;
}

void LocalHeartProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    buffer.clear();

    bool playing = false;
    double ppq = 0.0, bpm = 120.0;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            playing = pos->getIsPlaying();
            if (auto p = pos->getPpqPosition()) ppq = *p;
            if (auto b = pos->getBpm()) bpm = *b;
        }

    // Position propre à localHeart : elle avance en continu pendant la lecture.
    // FL renvoie sa position au début à chaque tour de pattern (souvent 1 mesure) :
    // on ignore ces retours en arrière, on suit seulement le départ et les sauts en avant.
    if (playing)
    {
        if (! transportWasPlaying || ppq > songPos + 0.5)
            songPos = ppq;
        ppq = songPos;
        songPos += n * bpm / (60.0 * currentSampleRate);
    }
    transportWasPlaying = playing;
    localPlaying = playing;

    // Écoute en direct : FL est à l'arrêt ici, mais un autre a lancé la lecture
    auto* head = getPlayHead();
    if (! playing && followOn.load())
    {
        const double fb = followBpm.load();
        if (const int q = followSeq.load(); q != followSeen)
        {
            const double target = followPpq.load();
            if (followSeen == 0 || std::abs (target - followPos) > 0.75) followPos = target;   // petits écarts = réseau, on les ignore
            followSeen = q;
        }
        playing = true;
        bpm = fb;
        ppq = followPos;
        followPos += n * fb / (60.0 * currentSampleRate);
        followHead.ppq = ppq;
        followHead.bpm = fb;
        followHead.sr = currentSampleRate;
        head = &followHead;
    }
    else if (! followOn.load())
        followSeen = 0;

    playingNow = playing;
    ppqNow = ppq;
    bpmNow = bpm;

    // Notes venues de FL ou du clavier : pour la piste ouverte, et pour ceux qui écoutent en direct
    if (wantMidiOut.load() && ! midi.isEmpty())
    {
        const double ms = juce::Time::getMillisecondCounterHiRes();
        for (const auto m : midi)
        {
            const auto msg = m.getMessage();
            if (! msg.isNoteOnOrOff()) continue;
            const auto s = midiOutFifo.write (1);
            const MidiOut o { ms + m.samplePosition * 1000.0 / currentSampleRate, msg.isNoteOn(), msg.getNoteNumber(), (int) msg.getVelocity() };
            if (s.blockSize1 > 0) midiOut[(size_t) s.startIndex1] = o;
            else if (s.blockSize2 > 0) midiOut[(size_t) s.startIndex2] = o;
        }
    }

    {
        // Toutes les pistes de la room, additionnées
        const juce::SpinLock::ScopedLockType sl (engineLock);    // le thread message ne le tient que le temps d'un échange
        const lh::TrackEngine::Transport t { playing, ppq, bpm, head };
        for (auto* e : audioEngines)
            e->process (buffer, n, t, e == audioCurrent ? midi : noMidi, scratch);
    }
    midi.clear();
}

//==============================================================================
void LocalHeartProcessor::setRegion (double start, double len, bool on)
{
    const double L = getTrack().loopBeats;
    start = juce::jlimit (0.0, juce::jmax (0.0, L - 0.25), start);
    len = juce::jlimit (0.25, L - start, len);
    regionStart = start;
    regionLen = len;
    regionOn = on;
    for (auto& e : engines) e->rebuildNotes();       // toutes les pistes bouclent sur la même zone
    sendChangeMessage();
}

double LocalHeartProcessor::getDisplayBeat() const
{
    const double ppq = ppqNow.load();
    if (regionOn)
        return regionStart + std::fmod (std::fmod (ppq, regionLen) + regionLen, regionLen);
    const double L = current->loopBeatsNow();
    return std::fmod (std::fmod (ppq, L) + L, L);
}

void LocalHeartProcessor::insertNotes (const std::vector<lh::Note>& notes, double offset, double sourceBeats)
{
    // Agrandit la boucle si le MIDI est plus long (jusqu'à 8 mesures)
    auto& t = getTrack();
    const double needed = std::ceil ((offset + sourceBeats) / 4.0 - 1.0e-6) * 4.0;
    if (needed > t.loopBeats + 1.0e-6)
    {
        double newLen = 4.0;
        while (newLen < needed && newLen < 32.0) newLen *= 2.0;
        setLoopBeats (newLen);
    }
    const double L = getTrack().loopBeats;
    for (auto n : notes)
    {
        n.start += offset;
        if (n.start >= L - 1.0e-6) continue;
        n.len = juce::jmin (n.len, L - n.start);
        n.id = session->newId();
        n.by = session->getMyId();
        setNote (n);
    }
}

//==============================================================================
void LocalHeartProcessor::setTrackId (const juce::String& newIdRaw)
{
    const auto newId = newIdRaw.trim(), old = trackId;
    if (newId.isEmpty() || newId == trackId) return;
    if (session->getTrack (newId) != nullptr) { openTrack (newId); return; }   // on rejoint une piste existante

    // Nouveau nom : la piste est republiée sous ce nom et l'ancien disparaît (sinon elle jouerait en double)
    current->flushOutgoing();
    lh::Track t = getTrack();
    current->captureStates (t);
    t.id = newId;
    {
        const juce::ScopedValueSetter<bool> guard (syncing, true);
        trackId = newId;
        current->rename (newId);
        session->publishTrack (t, false);            // les plugins chargés restent en place
        session->deleteTrack (old, newId);
    }
    current->updateAvailability (true);
    tracksChanged();
}

void LocalHeartProcessor::openTrack (const juce::String& nameRaw)
{
    auto name = nameRaw.trim();
    if (name.isEmpty() || name == trackId) return;
    current->flushOutgoing();
    const bool hadRegion = std::exchange (regionOn, false);
    trackId = name;
    if (session->getTrack (name) == nullptr)
    {
        lh::Track t;
        t.id = name;
        session->publishTrack (t);
    }
    syncEngines();
    if (hadRegion) for (auto& e : engines) e->rebuildNotes();
    session->trackOpened();                          // les autres instances ajustent ce qu'elles font jouer
    sendChangeMessage();
}

void LocalHeartProcessor::setChannel (float vol, float pan, float pitch)
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("type", "chan_set");
    o->setProperty ("track", trackId);
    o->setProperty ("vol", vol);
    o->setProperty ("pan", pan);
    o->setProperty ("pitch", pitch);
    session->submit (juce::var (o));
}

void LocalHeartProcessor::setNote (const lh::Note& n)
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("type", "note_set");
    o->setProperty ("track", trackId);
    o->setProperty ("note", n.toVar());
    session->submit (juce::var (o));
}

void LocalHeartProcessor::deleteNote (const juce::String& noteId)
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("type", "note_del");
    o->setProperty ("track", trackId);
    o->setProperty ("id", noteId);
    session->submit (juce::var (o));
}

void LocalHeartProcessor::setLoopBeats (double beats)
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("type", "loop_len");
    o->setProperty ("track", trackId);
    o->setProperty ("beats", beats);
    session->submit (juce::var (o));
}

//==============================================================================
void LocalHeartProcessor::auditionNote (int pitch, int velocity, float pan, float fine, float rel)
{
    pitch = juce::jlimit (0, 127, pitch);
    current->playHit (pitch, velocity, pan, fine, rel);
    auditionPitch = pitch;
    auditionEnd = juce::Time::getMillisecondCounter() + (juce::uint32) lh::TrackEngine::hitMs;
    sendChangeMessage();

    if (! session->someoneListening()) return;
    const bool stream = session->someoneNeedsAudio (trackId) && ! current->useRemote.load() && ! isPlaying();
    if (stream) current->startStream();
    auto* o = new juce::DynamicObject();
    o->setProperty ("k", "ev");
    o->setProperty ("track", trackId);
    o->setProperty ("ms", juce::Time::getMillisecondCounterHiRes());
    o->setProperty ("s", stream);
    o->setProperty ("hit", juce::Array<juce::var> { pitch, velocity, pan, fine, rel });
    session->sendLive (juce::var (o));
}

void LocalHeartProcessor::sendMidiLive()
{
    wantMidiOut = session->someoneListening();
    const int ready = midiOutFifo.getNumReady();
    if (ready == 0) return;
    juce::Array<juce::var> ev;
    double first = 0.0;
    const auto s = midiOutFifo.read (ready);
    auto take = [&] (int start, int size)
    {
        for (int i = start; i < start + size; ++i)
        {
            auto& m = midiOut[(size_t) i];
            if (ev.isEmpty()) first = m.ms;
            ev.add (juce::Array<juce::var> { m.ms - first, m.on ? 1 : 0, m.pitch, m.vel });
        }
    };
    take (s.startIndex1, s.blockSize1);
    take (s.startIndex2, s.blockSize2);
    if (! wantMidiOut.load()) return;

    const bool stream = session->someoneNeedsAudio (trackId) && ! current->useRemote.load() && ! isPlaying();
    if (stream) current->startStream();
    auto* o = new juce::DynamicObject();
    o->setProperty ("k", "ev");
    o->setProperty ("track", trackId);
    o->setProperty ("ms", first);
    o->setProperty ("s", stream);
    o->setProperty ("midi", ev);
    session->sendLive (juce::var (o));
}

void LocalHeartProcessor::sendTransportLive()
{
    if (! session->isMainInstance (this)) return;
    if (! session->someoneListening()) { sentPlaying = false; return; }
    const bool playing = localPlaying.load();
    const auto now = juce::Time::getMillisecondCounter();
    const double ppq = ppqNow.load(), bpm = bpmNow.load();
    const double expected = sentPpq + (now - sentPlayMs) * 0.001 * bpm / 60.0;
    if (playing == sentPlaying && ! (playing && (now - sentPlayMs > 1000 || std::abs (ppq - expected) > 0.5))) return;
    sentPlaying = playing;
    sentPlayMs = now;
    sentPpq = ppq;
    auto* o = new juce::DynamicObject();
    o->setProperty ("k", "play");
    o->setProperty ("on", playing);
    o->setProperty ("ppq", ppq);
    o->setProperty ("bpm", bpm);
    session->sendLive (juce::var (o));
}

void LocalHeartProcessor::liveEvents (const juce::String& from, const juce::var& d)
{
    const auto id = d.getProperty ("track", "").toString();
    auto* e = findEngine (id);
    if (e == nullptr) { syncEngines(); e = findEngine (id); }
    if (e == nullptr) return;
    // Plugin absent ici : l'autre envoie le vrai son, pas la peine de jouer la note au piano
    if (e->useRemote.load() && (bool) d.getProperty ("s", false)) return;

    // Les notes gardent leur rythme : même retard (petit) pour toutes, quels que soient les à-coups du réseau
    const double now = juce::Time::getMillisecondCounterHiRes(), sent = (double) d.getProperty ("ms", now);
    auto& c = clocks[from];
    c.offset = c.set ? juce::jmin (c.offset + 1.0, now - sent) : now - sent;
    c.set = true;
    const double delay = juce::jlimit (0.0, 400.0, sent + c.offset + 45.0 - now);

    if (auto* h = d.getProperty ("hit", juce::var()).getArray(); h != nullptr && h->size() >= 5)
        e->playHit ((int) (*h)[0], (int) (*h)[1], (float) (double) (*h)[2], (float) (double) (*h)[3], (float) (double) (*h)[4], delay);

    if (auto* ev = d.getProperty ("midi", juce::var()).getArray())
        for (auto& v : *ev)
        {
            auto* a = v.getArray();
            if (a == nullptr || a->size() < 4) continue;
            const int pitch = juce::jlimit (0, 127, (int) (*a)[2]);
            const bool on = (int) (*a)[1] != 0;
            e->play ({ on, pitch, juce::jlimit (1, 127, (int) (*a)[3]), 0.0f, 0.0f, delay + juce::jlimit (0.0, 200.0, (double) (*a)[0]) });
            if (on) held[from].insert ({ id, pitch });
            else held[from].erase ({ id, pitch });
        }
}

void LocalHeartProcessor::liveTransport (const juce::String& from, bool on, double ppq, double bpm)
{
    if (on)
    {
        if (followOn.load() && followFrom != from) return;     // on suit déjà quelqu'un
        followFrom = from;
        followMs = juce::Time::getMillisecondCounter();
        followPpq = ppq;
        followBpm = juce::jlimit (20.0, 999.0, bpm);
        ++followSeq;
        followOn = true;
        sendChangeMessage();
        return;
    }

    // Arrêt, départ de l'autre, ou écoute coupée ('from' vide) : rien ne doit rester tenu
    for (auto& [user, notes] : held)
    {
        if (from.isNotEmpty() && user != from) continue;
        for (auto& [id, pitch] : notes)
            if (auto* e = findEngine (id)) e->play ({ false, pitch, 64, 0.0f, 0.0f, 450.0 });
        notes.clear();
    }
    if (from.isEmpty() || from == followFrom)
    {
        followOn = false;
        sendChangeMessage();
    }
}

void LocalHeartProcessor::liveAudio (const juce::var& header, const char* data, size_t bytes)
{
    if (auto* e = findEngine (header.getProperty ("track", "").toString()))
        e->streamData (header, data, bytes);
}

void LocalHeartProcessor::timerCallback()
{
    const auto now = juce::Time::getMillisecondCounter();
    if (auditionPitch >= 0 && now >= auditionEnd) auditionPitch = -1;

    syncEngines();
    if (regionOn && regionStart + regionLen > getTrack().loopBeats + 1.0e-6)
        setRegion (0.0, getTrack().loopBeats, false);          // la boucle a raccourci

    // Le salon n'a pas encore de tempo : on lui donne celui de notre FL
    if (session->getStatus() == lh::Session::Status::online && session->getSharedBpm() <= 0.0 && bpmNow.load() > 0.0)
        session->setSharedBpm (bpmNow.load());

    for (auto& e : engines) e->tick();

    sendMidiLive();
    sendTransportLive();
    if (followOn.load() && now - followMs > 3500) liveTransport (followFrom, false, 0.0, 0.0);   // plus de nouvelles
}

//==============================================================================
void LocalHeartProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto full = [] (lh::TrackEngine& e)
    {
        lh::Track t = e.track();
        e.captureStates (t);
        return t.toVar();
    };

    auto* o = new juce::DynamicObject();
    o->setProperty ("version", 2);
    o->setProperty ("trackId", trackId);
    o->setProperty ("track", full (*current));
    juce::Array<juce::var> others, muted;            // les autres pistes jouées par cette instance
    for (auto& e : engines)
        if (e.get() != current) others.add (full (*e));
    for (auto& m : session->getMuted()) muted.add (m);
    o->setProperty ("others", others);
    o->setProperty ("muted", muted);
    auto json = juce::JSON::toString (juce::var (o), true);
    dest.replaceAll (json.toRawUTF8(), json.getNumBytesAsUTF8());
}

void LocalHeartProcessor::setStateInformation (const void* data, int size)
{
    auto v = juce::JSON::parse (juce::String::fromUTF8 (static_cast<const char*> (data), size));
    auto id = v.getProperty ("trackId", "").toString();
    if (id.isEmpty()) return;

    trackId = id;
    auto restore = [this] (const juce::var& tv, const juce::String& name)
    {
        auto saved = lh::Track::fromVar (tv);
        saved.id = name;
        // Si le salon connaît déjà cette piste (en ligne), c'est sa version qui compte.
        if (name.isEmpty() || (session->getStatus() == lh::Session::Status::online && session->getTrack (name) != nullptr)) return;
        session->publishTrack (saved);
    };
    restore (v.getProperty ("track", juce::var()), id);
    if (auto* others = v.getProperty ("others", juce::var()).getArray())
        for (auto& t : *others) restore (t, t.getProperty ("id", "").toString());
    if (auto* muted = v.getProperty ("muted", juce::var()).getArray())
        for (auto& m : *muted) session->setMuted (m.toString(), true);
    tracksChanged();
}

//==============================================================================
juce::AudioProcessorEditor* LocalHeartProcessor::createEditor()
{
    return new LocalHeartEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new LocalHeartProcessor();
}
