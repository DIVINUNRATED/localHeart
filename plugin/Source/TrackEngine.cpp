#include "TrackEngine.h"
#include "PluginWindow.h"
#include "Sampler.h"
#include <iostream>

namespace lh
{
//==============================================================================
struct TrackEngine::ParamWatcher final : public juce::AudioProcessorParameter::Listener
{
    ParamWatcher (TrackEngine& o, int s) : owner (o), slot (s) {}
    void parameterValueChanged (int index, float value) override { owner.hostedParamChanged (slot, index, value); }
    void parameterGestureChanged (int, bool) override {}
    TrackEngine& owner;
    int slot;
};

namespace
{
    void dbg (const juce::String& s)
    {
        static const bool on = juce::SystemStats::getEnvironmentVariable ("LOCALHEART_DEBUG", {}) == "1";
        if (on) std::cerr << "[localHeart] " << s << std::endl;
    }

    // Ajoute une note au séquenceur : transposition de la piste et répétitions (« note repeat »)
    void addSeqNote (NoteSnapshot& snap, const Note& n, double start, double len, float transpose)
    {
        const int pitch = juce::jlimit (0, 127, n.pitch + (int) std::round (transpose));
        const int count = n.rep + 1;
        const double step = len / count;
        for (int i = 0; i < count; ++i)
            snap.notes.push_back ({ pitch, start + i * step, count > 1 ? step * 0.85 : len, n.vel, n.pan, n.rel, n.fine });
    }

    // Ce qui doit jouer : un pattern (mode Pattern), ou toute la playlist (mode Song)
    struct PlayWhat { bool song = false; juce::String pat { defaultPattern }; };

    PlayWhat playWhatFrom (const juce::var& v, const Session& s)
    {
        PlayWhat w;
        if (v.isObject())
        {
            w.song = (bool) v.getProperty ("song", false);
            w.pat = v.getProperty ("pat", defaultPattern).toString();
        }
        else
        {
            w.song = s.isSongMode();
            w.pat = s.getCurrentPattern();
        }
        return w;
    }

    juce::var toVar (const PlayWhat& w)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("song", w.song);
        o->setProperty ("pat", w.pat);
        return juce::var (o);
    }

    /** Le LH Sampler applique lui-même le pitch du channel (en continu, « Ajouter à la note », « Pitch du channel ») */
    bool pitchedBySampler (const Track& t)
    {
        for (auto& sl : t.slots)
            if (sl.isInstrument() && sl.plugin.getProperty ("file", juce::var()).toString() == "lh:sampler") return true;
        return false;
    }

    // Notes à jouer, posées sur la timeline. Avec une zone de boucle, on garde ce qui tombe dedans.
    std::shared_ptr<NoteSnapshot> makeSnapshot (const Session& s, const Track& t, const PlayWhat& what, bool region, double rs, double rLen,
                                                bool samplerKnowsTrack = true)
    {
        auto snap = std::make_shared<NoteSnapshot>();
        // (un sampler qui ne connaît pas la piste — rendu pour un autre — reçoit des notes déjà transposées)
        const float transpose = samplerKnowsTrack && pitchedBySampler (t) ? 0.0f : t.chPitch;
        snap->notes.reserve (t.notes.size());
        const double L = what.song ? s.songLength() : s.patternLength (what.pat);
        snap->loopBeats = region ? rLen : L;
        auto add = [&] (const Note& n, double start, double len)
        {
            if (! region) { addSeqNote (*snap, n, start, len, transpose); return; }
            const double a = juce::jmax (start, rs), e = juce::jmin (start + len, rs + rLen);
            if (e > a + 1.0e-6) addSeqNote (*snap, n, a - rs, e - a, transpose);
        };
        if (what.song)
        {
            auto& lanes = s.getLanes();
            for (auto& [cid, c] : s.getClips())
            {
                if (auto it = lanes.find (c.lane); it != lanes.end() && it->second.muted) continue;
                for (auto& [nid, n] : t.notes)
                {
                    if (n.pat != c.pat) continue;
                    const double a = n.start - c.offset, e = a + n.len;
                    if (e <= 1.0e-6 || a >= c.len - 1.0e-6) continue;
                    const double a2 = juce::jmax (0.0, a), e2 = juce::jmin (c.len, e);
                    add (n, c.start + a2, e2 - a2);
                }
            }
        }
        else
        {
            for (auto& [nid, n] : t.notes)
                if (n.pat == what.pat) add (n, n.start, n.len);
        }
        return snap;
    }
}

//==============================================================================
TrackEngine::TrackEngine (EngineHost& h, Session& s, PluginLibrary& lib, const juce::String& trackId)
    : host (h), session (s), library (lib), id (trackId), renderer (lib)
{
    genMidi.ensureSize (8192);
    liveMidi.ensureSize (4096);
    audible = host.enginePlays (id);
    gate.setCurrentAndTargetValue (audible ? 1.0f : 0.0f);
    prepare (host.engineSampleRate(), host.engineBlockSize(), true);
    session.addListener (this);
}

TrackEngine::~TrackEngine()
{
    session.removeListener (this);
    if (session.getTrack (id) != nullptr) flushOutgoing();
    for (int i = 0; i < kNumSlots; ++i)
        clearSlot (i);
}

void TrackEngine::Scratch::prepare (int blockSize)
{
    work.setSize (32, juce::jmax (blockSize, 4096));
    inst.setSize (32, juce::jmax (blockSize, 4096));
    copy.ensureSize (8192);
}

void TrackEngine::Scratch::ensure (int n)
{
    if (work.getNumSamples() < n) work.setSize (work.getNumChannels(), n, false, false, true);
    if (inst.getNumSamples() < n) inst.setSize (inst.getNumChannels(), n, false, false, true);
}

void TrackEngine::prepare (double sampleRate, int blockSize, bool srChanged)
{
    sr = sampleRate;
    sequencer.reset();
    gate.reset (sampleRate, 0.015);
    builtin.prepare (sampleRate);
    if (srChanged || ! modularPrepared)
    {
        modular.prepare (sampleRate);
        modularPrepared = true;
        needPatchRebuild = true;   // les tampons dépendent de la fréquence : reconstruit sur le thread message
    }

    const juce::ScopedLock sl (chainLock);
    for (auto& s : live)
        if (s.instance != nullptr)
            s.instance->prepareToPlay (sampleRate, blockSize);

    if (srChanged)
        needAvailRefresh = true;   // traité par tick() (thread message)
}

void TrackEngine::releaseResources()
{
    const juce::ScopedLock sl (chainLock);
    for (auto& s : live)
        if (s.instance != nullptr)
            s.instance->releaseResources();
}

//==============================================================================
void TrackEngine::takeEvents (int n, juce::MidiBuffer& out)
{
    const auto scope = evFifo.read (evFifo.getNumReady());
    auto take = [&] (int start, int size)
    {
        for (int i = start; i < start + size; ++i)
            if (numSched < (int) sched.size())
                sched[(size_t) numSched++] = { evBuf[(size_t) i], juce::jmax (0, (int) (evBuf[(size_t) i].delayMs * 0.001 * sr)) };
    };
    take (scope.startIndex1, scope.blockSize1);
    take (scope.startIndex2, scope.blockSize2);

    int kept = 0;
    for (int i = 0; i < numSched; ++i)
    {
        auto& s = sched[(size_t) i];
        if (s.samples >= n)
        {
            s.samples -= n;
            sched[(size_t) kept++] = s;
            continue;
        }
        auto& e = s.e;
        if (e.on)
        {
            out.addEvent (juce::MidiMessage::controllerEvent (1, 10, juce::jlimit (0, 127, juce::roundToInt (64.0f + e.pan * 63.0f))), s.samples);
            out.addEvent (juce::MidiMessage::pitchWheel (1, juce::jlimit (0, 16383, juce::roundToInt (8192.0f + e.fine / 200.0f * 8191.0f))), s.samples);
        }
        out.addEvent (e.on ? juce::MidiMessage::noteOn (1, e.pitch, (juce::uint8) e.vel)
                           : juce::MidiMessage::noteOff (1, e.pitch, (juce::uint8) e.vel), s.samples);
    }
    numSched = kept;
}

void TrackEngine::process (juce::AudioBuffer<float>& mix, int n, const Transport& t, const juce::MidiBuffer& hostMidi, Scratch& sc)
{
    liveMidi.clear();
    takeEvents (n, liveMidi);
    liveMidi.addEvents (hostMidi, 0, n, 0);

    // Une note essayée s'entend toujours, même si la piste est coupée (solo / mute)
    if (! liveMidi.isEmpty() || numSched > 0) liveHold = (int) (sr * 3.0);
    const bool plays = audible.load();
    const bool open = plays || liveHold > 0;
    if (open) tail = (int) (sr * 2.0);
    gate.setTargetValue (open ? 1.0f : 0.0f);
    if (tail <= 0 && ! gate.isSmoothing()) return;     // piste coupée : elle ne coûte rien
    liveHold = juce::jmax (0, liveHold - n);
    tail = juce::jmax (0, tail - n);

    auto& work = sc.work;
    sc.ensure (n);
    work.clear (0, n);
    const bool playing = t.playing && plays && ! (t.host && flLinked.load());

    if (useRemote.load())
    {
        // Plugins absents ici : boucle calculée par un autre, et notes en direct reçues de lui (ou au piano)
        if (playing) playRemote (work, n, t.ppq, t.bpm);
        juce::AudioBuffer<float> view (work.getArrayOfWritePointers(), 2, n);
        builtin.render (view, liveMidi, n);
        streamIn.read (work.getWritePointer (0), work.getWritePointer (1), n, sr);
    }
    else
    {
        genMidi.clear();
        sequencer.process (audioNotes.load(), playing, t.ppq, t.bpm, sr, n, genMidi);
        genMidi.addEvents (liveMidi, 0, n, 0);

        const juce::ScopedLock sl (chainLock);     // tenu un instant seulement par le thread message

        // 1) Sons intégrés : synthé localHeart (s'il est actif), sinon piano intégré quand il n'y a aucun instrument
        modular.setTransport (playing, t.ppq, t.bpm);
        if (modular.isActive())
            modular.render (work.getWritePointer (0), work.getWritePointer (1), n, genMidi);
        else if (! anyInstrument.load())
        {
            juce::AudioBuffer<float> view (work.getArrayOfWritePointers(), 2, n);
            builtin.render (view, genMidi, n);
        }

        // 2) Instruments : tous en parallèle, ils reçoivent les mêmes notes ; on additionne
        for (auto& s : live)
        {
            if (s.instance == nullptr || ! s.instrument) continue;
            auto& inst = *s.instance;
            inst.setPlayHead (t.head);
            const int ch = juce::jlimit (1, sc.inst.getNumChannels(),
                                         juce::jmax (inst.getTotalNumInputChannels(), inst.getTotalNumOutputChannels()));
            sc.inst.clear (0, n);
            juce::AudioBuffer<float> view (sc.inst.getArrayOfWritePointers(), ch, n);
            sc.copy.clear();
            sc.copy.addEvents (genMidi, 0, n, 0);      // chaque instrument a sa copie (un plugin peut écrire dedans)
            inst.processBlock (view, sc.copy);
            work.addFrom (0, 0, sc.inst, 0, 0, n);
            work.addFrom (1, 0, sc.inst, ch > 1 ? 1 : 0, 0, n);
        }

        // 3) Effets : en série, dans l'ordre du rack
        for (auto& s : live)
        {
            if (s.instance == nullptr || s.instrument) continue;
            auto& inst = *s.instance;
            inst.setPlayHead (t.head);
            const int ch = juce::jlimit (1, work.getNumChannels(),
                                         juce::jmax (inst.getTotalNumInputChannels(), inst.getTotalNumOutputChannels()));
            juce::AudioBuffer<float> view (work.getArrayOfWritePointers(), ch, n);
            sc.empty.clear();
            inst.processBlock (view, sc.empty);
        }

        // Notes en direct : le vrai son part vers ceux qui n'ont pas le plugin
        if (const int left = streamLeft.load(); left > 0)
        {
            if (t.playing) streamLeft = 0;             // en lecture, ils ont déjà la boucle calculée
            else
            {
                streamOut.write (work.getReadPointer (0), work.getReadPointer (1), n);
                const bool quiet = work.getMagnitude (0, 0, n) < 2.0e-4f && work.getMagnitude (1, 0, n) < 2.0e-4f;
                quietSamples = quiet && numSched == 0 ? quietSamples + n : 0;
                streamLeft = quietSamples > (int) (sr * 0.5) ? 0 : juce::jmax (0, left - n);
                if (streamLeft.load() == 0) quietSamples = 0;
            }
        }
    }

    applyMix (work, n);
    if (gate.isSmoothing())
        for (int i = 0; i < n; ++i)
        {
            const float g = gate.getNextValue();
            work.getWritePointer (0)[i] *= g;
            work.getWritePointer (1)[i] *= g;
        }
    else if (! open) return;
    mix.addFrom (0, 0, work, 0, 0, n);
    mix.addFrom (1, 0, work, 1, 0, n);
}

void TrackEngine::applyMix (juce::AudioBuffer<float>& buffer, int n)
{
    // Volume et pan de la piste, lissés pour éviter les clics
    const float vol = chVol.load(), pan = chPan.load();
    const float tl = vol * std::cos ((pan + 1.0f) * juce::MathConstants<float>::pi * 0.25f) * 1.414f;
    const float tr = vol * std::sin ((pan + 1.0f) * juce::MathConstants<float>::pi * 0.25f) * 1.414f;
    if (std::abs (tl - mixL) < 1.0e-5f && std::abs (tr - mixR) < 1.0e-5f && std::abs (tl - 1.0f) < 1.0e-5f && std::abs (tr - 1.0f) < 1.0e-5f)
        return;
    buffer.applyGainRamp (0, 0, n, mixL, tl);
    buffer.applyGainRamp (1, 0, n, mixR, tr);
    mixL = tl;
    mixR = tr;
}

void TrackEngine::playRemote (juce::AudioBuffer<float>& buffer, int n, double ppq, double bpm)
{
    auto* rl = remoteLoop.load();
    if (rl == nullptr) return;

    const int N = rl->audio.getNumSamples();
    if (N < 2) return;
    const double L = rl->loopBeats;
    const double beatsPerSample = bpm / (60.0 * sr);
    auto* l = rl->audio.getReadPointer (0);
    auto* r = rl->audio.getReadPointer (1);
    auto* outL = buffer.getWritePointer (0);
    auto* outR = buffer.getWritePointer (1);

    const bool rOn = regionOn.load();
    const double rs = regionStart.load(), rLen = regionLen.load();
    for (int i = 0; i < n; ++i)
    {
        const double p = ppq + i * beatsPerSample;
        double beat = rOn ? rs + std::fmod (std::fmod (p, rLen) + rLen, rLen)
                          : std::fmod (std::fmod (p, L) + L, L);
        if (beat >= L) beat = std::fmod (beat, L);
        double pos = beat / L * N;
        int i0 = juce::jlimit (0, N - 1, (int) pos);
        int i1 = (i0 + 1) % N;
        float f = (float) (pos - i0);
        outL[i] = l[i0] + f * (l[i1] - l[i0]);
        outR[i] = r[i0] + f * (r[i1] - r[i0]);
    }
}

//==============================================================================
void TrackEngine::rebuildNotes()
{
    auto& t = track();
    chVol = t.chVol;
    chPan = t.chPan;
    insertIdx = t.insert;
    double rs = 0.0, rl = 4.0;
    const bool region = host.engineRegion (rs, rl);
    regionStart = rs;
    regionLen = rl;
    regionOn = region;

    auto snap = makeSnapshot (session, t, playWhatFrom ({}, session), region, rs, rl);
    noteKeep.push_back (snap);
    audioNotes.store (snap.get());
    while (noteKeep.size() > 16)
        noteKeep.erase (noteKeep.begin());
}

void TrackEngine::clearSlot (int i)
{
    auto& s = live[(size_t) i];
    s.window.reset();
    std::unique_ptr<juce::AudioPluginInstance> old;
    {
        const juce::ScopedLock sl (chainLock);
        old = std::move (s.instance);
    }
    if (old != nullptr && s.watcher != nullptr)
        for (auto* p : old->getParameters())
            p->removeListener (s.watcher.get());
    if (old != nullptr && s.stateWatch != nullptr) old->removeListener (s.stateWatch.get());
    s.watcher.reset();
    s.stateWatch.reset();
    s.missing = false;
    old.reset();
}

void TrackEngine::installInstance (int i, std::unique_ptr<juce::AudioPluginInstance> inst, bool instrument)
{
    clearSlot (i);
    auto& s = live[(size_t) i];
    s.instrument = instrument;
    inst->enableAllBuses();
    inst->prepareToPlay (sr, host.engineBlockSize());
    if (auto* smp = builtin::asSampler (inst.get())) smp->setTrackName (id);    // sa fenêtre montre le channel
    s.watcher = std::make_unique<ParamWatcher> (*this, i);
    for (auto* p : inst->getParameters())
        p->addListener (s.watcher.get());
    s.stateWatch = std::make_unique<StateWatcher>();
    inst->addListener (s.stateWatch.get());

    const juce::ScopedLock sl (chainLock);
    s.instance = std::move (inst);
}

void TrackEngine::rebuildSlot (int i)
{
    auto& slot = track().slots[(size_t) i];
    if (! slot.used)
    {
        clearSlot (i);
        return;
    }

    juce::PluginDescription desc;
    if (! library.findMatch (slot.plugin, desc))
    {
        clearSlot (i);
        live[(size_t) i].missing = true;
        return;
    }

    juce::String err;
    auto inst = library.create (desc, sr, host.engineBlockSize(), err);
    if (inst == nullptr)
    {
        clearSlot (i);
        live[(size_t) i].missing = true;
        return;
    }

    juce::MemoryBlock mb;
    if (slot.state.isNotEmpty() && mb.fromBase64Encoding (slot.state))
        inst->setStateInformation (mb.getData(), (int) mb.getSize());

    auto params = inst->getParameters();
    for (auto& [p, v] : slot.params)
        if (juce::isPositiveAndBelow (p, params.size()))
            params[p]->setValue (v);

    installInstance (i, std::move (inst), slot.isInstrument());
    live[(size_t) i].quietUntil = juce::Time::getMillisecondCounter() + 2000;   // état venu de la room : pas d'écho
}

void TrackEngine::applyPatchToEngine()
{
    auto& t = track();
    if (t.patch.isEmpty())
    {
        mod::Patch off;
        off.active = false;
        modular.setPatch (off);
    }
    else
        modular.setPatch (mod::Patch::fromJson (t.patch));
}

mod::Patch TrackEngine::getPatch()
{
    auto& t = track();
    if (patchToSend.isNotEmpty()) return mod::Patch::fromJson (patchToSend);
    return t.patch.isNotEmpty() ? mod::Patch::fromJson (t.patch) : mod::Patch::makeDefault();
}

void TrackEngine::setPatch (const mod::Patch& p)
{
    modular.setPatch (p);                 // on entend le changement tout de suite
    const auto json = p.toJson();
    const bool structural = track().patch.isEmpty()
                         || mod::Patch::fromJson (track().patch).structureKey() != p.structureKey();
    patchToSend = json;
    if (structural) flushPatch();         // câble / module : envoyé tout de suite ; boutons : regroupés
}

bool TrackEngine::isSynthActive()
{
    auto& t = track();
    if (patchToSend.isNotEmpty()) return mod::Patch::fromJson (patchToSend).active;
    return t.patch.isNotEmpty() && mod::Patch::fromJson (t.patch).active;
}

void TrackEngine::useSynthPreset (int index)
{
    setPatch (mod::Patch::makePreset (index));   // se superpose aux instruments du rack
    flushPatch();
    host.engineChanged (*this);
}

void TrackEngine::useBuiltinPiano()
{
    if (track().patch.isNotEmpty())
    {
        auto p = getPatch();
        p.active = false;
        setPatch (p);
        flushPatch();
    }
    host.engineChanged (*this);
}

void TrackEngine::flushPatch()
{
    if (patchToSend.isEmpty()) return;
    auto* o = new juce::DynamicObject();
    o->setProperty ("type", "patch_set");
    o->setProperty ("track", id);
    o->setProperty ("patch", patchToSend);
    patchToSend.clear();
    lastPatchSend = juce::Time::getMillisecondCounter();
    session.submit (juce::var (o));
}

void TrackEngine::rebuildAll (bool now)
{
    patchToSend.clear();
    applyPatchToEngine();
    toLoad.clear();
    auto& t = track();
    anyInstrument = t.hasInstrument();
    for (int i = 0; i < kNumSlots; ++i)
    {
        if (t.slots[(size_t) i].used) toLoad.push_back (i);
        else clearSlot (i);
    }
    rebuildNotes();
    if (now || toLoad.empty()) { finishLoading(); updateAvailability (true); }
    host.engineChanged (*this);
}

void TrackEngine::finishLoading()
{
    if (toLoad.empty()) return;
    const auto list = std::exchange (toLoad, {});
    for (int i : list) rebuildSlot (i);
    updateAvailability (true);
}

TrackEngine::SlotStatus TrackEngine::getSlotStatus (int i) const
{
    auto& s = live[(size_t) i];
    if (s.instance != nullptr) return SlotStatus::local;
    if (s.missing) return SlotStatus::missing;
    return SlotStatus::empty;
}

void TrackEngine::updateAvailability (bool forceRequest)
{
    if (! toLoad.empty()) return;      // pas encore fini de charger : on ne dit rien
    auto& t = track();
    anyInstrument = t.hasInstrument();
    bool anyUsed = false, anyMissing = false;
    for (int i = 0; i < kNumSlots; ++i)
    {
        if (! t.slots[(size_t) i].used) continue;
        anyUsed = true;
        if (live[(size_t) i].instance == nullptr) anyMissing = true;
    }

    const bool wasRemote = useRemote.load();
    useRemote = anyMissing;
    if (! anyMissing) { remoteLoop.store (nullptr); rendererName.clear(); }

    auto msg = [&] (const char* type)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("t", type);
        o->setProperty ("track", id);
        return o;
    };

    { auto* o = msg ("avail"); o->setProperty ("ok", anyUsed && ! anyMissing); session.sendMessage (juce::var (o)); }

    if (anyMissing && (forceRequest || ! wasRemote || std::abs (requestedBpm - host.engineBpm()) > 0.01))
    {
        requestedBpm = host.engineBpm();
        auto* o = msg ("render_request");
        o->setProperty ("bpm", requestedBpm);
        const auto play = toVar (playWhatFrom ({}, session));
        requestedPlay = playKey();
        o->setProperty ("play", play);
        o->setProperty ("sr", sr);
        if (session.isLocked())
        {
            // Lock in : l'autre ne connaît pas mes notes, je les joins à la demande (pour ce calcul seulement)
            Track mine;
            mine.id = id;
            mine.loopBeats = t.loopBeats;
            mine.notes = t.notes;
            mine.patch = t.patch;
            mine.chPitch = t.chPitch;
            o->setProperty ("priv", mine.toVar());
        }
        session.sendMessage (juce::var (o));
        renderStatus = juce::String::fromUTF8 ("Plugins manquants : en attente du son de l'hôte…");
    }
    else if (! anyMissing && wasRemote)
    {
        session.sendMessage (juce::var (msg ("render_cancel")));
        renderStatus.clear();
    }
}

juce::String TrackEngine::playKey() const
{
    // Ce qu'on joue ; en mode Song, toute modif de la playlist compte
    return toVar (playWhatFrom ({}, session)).toString()
         + (session.isSongMode() ? juce::String (session.getSongRev()) : juce::String (session.patternLength (session.getCurrentPattern())));
}

//==============================================================================
void TrackEngine::trackChanged (const Change& c)
{
    switch (c.kind)
    {
        case ChangeKind::notes:
        case ChangeKind::loopLen:
            rebuildNotes();
            break;

        case ChangeKind::song:
            rebuildNotes();
            // Plugin absent ici : le son à recevoir change (autre pattern, playlist modifiée…)
            if (useRemote.load() && playKey() != requestedPlay)
                updateAvailability (true);
            return;

        case ChangeKind::slot:
            if (! c.local)
            {
                finishLoading();
                rebuildSlot (c.idx);
                updateAvailability();
            }
            break;

        case ChangeKind::slotState:
            if (! c.local)
                if (auto* inst = live[(size_t) c.idx].instance.get())
                {
                    juce::MemoryBlock mb;
                    if (mb.fromBase64Encoding (track().slots[(size_t) c.idx].state))
                    {
                        applyingRemote = true;
                        inst->setStateInformation (mb.getData(), (int) mb.getSize());
                        applyingRemote = false;
                        live[(size_t) c.idx].quietUntil = juce::Time::getMillisecondCounter() + 2000;
                    }
                }
            break;

        case ChangeKind::param:
            if (! c.local)
                applyRemoteParam (c.idx, c.param, c.value);
            break;

        case ChangeKind::patch:
            if (! c.local)
                applyPatchToEngine();
            break;

        case ChangeKind::channel:
            rebuildNotes();   // transposition + volume / pan
            break;

        case ChangeKind::reset:
            rebuildAll (host.isOpenEngine (*this));
            return;
    }
    // Lock in avec un plugin absent : le son de mes notes privées est recalculé par l'autre
    if (c.local && session.isLocked() && useRemote.load()) privateCountdown = 10;
    host.engineChanged (*this);
}

juce::String TrackEngine::stateOf (int i) const
{
    auto* inst = live[(size_t) i].instance.get();
    if (inst == nullptr) return {};
    juce::MemoryBlock mb;
    inst->getStateInformation (mb);
    return mb.toBase64Encoding();
}

void TrackEngine::loadPlugin (int i, const juce::PluginDescription& desc)
{
    juce::String err;
    auto inst = library.create (desc, sr, host.engineBlockSize(), err);
    if (inst == nullptr)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "localHeart",
                                                "Impossible de charger " + desc.name + "\n" + err);
        return;
    }

    installInstance (i, std::move (inst), desc.isInstrument);

    auto* o = new juce::DynamicObject();
    o->setProperty ("type", "slot_set");
    o->setProperty ("track", id);
    o->setProperty ("idx", i);
    o->setProperty ("plugin", PluginLibrary::describe (desc));
    o->setProperty ("state", stateOf (i));
    o->setProperty ("by", session.getMyId());
    session.submit (juce::var (o));

    updateAvailability();
    openPluginWindow (i);
    host.engineChanged (*this);
}

void TrackEngine::addPlugin (const juce::PluginDescription& desc)
{
    const int i = track().nextFreeSlot();
    if (i < 0)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "localHeart", juce::String::fromUTF8 ("Le rack est plein (64 plugins)."));
        return;
    }
    loadPlugin (i, desc);
}

void TrackEngine::removePlugin (int i)
{
    clearSlot (i);
    auto* o = new juce::DynamicObject();
    o->setProperty ("type", "slot_set");
    o->setProperty ("track", id);
    o->setProperty ("idx", i);
    o->setProperty ("plugin", juce::var());
    session.submit (juce::var (o));
    updateAvailability();
    host.engineChanged (*this);
}

void TrackEngine::pushFullState (int i)
{
    if (live[(size_t) i].instance == nullptr) return;
    auto* o = new juce::DynamicObject();
    o->setProperty ("type", "slot_state");
    o->setProperty ("track", id);
    o->setProperty ("idx", i);
    o->setProperty ("state", stateOf (i));
    session.submit (juce::var (o));
}

juce::AudioPluginInstance* TrackEngine::getInstance (int i) const
{
    return juce::isPositiveAndBelow (i, kNumSlots) ? live[(size_t) i].instance.get() : nullptr;
}

juce::DocumentWindow* TrackEngine::getPluginWindow (int i) const
{
    return juce::isPositiveAndBelow (i, kNumSlots) ? live[(size_t) i].window.get() : nullptr;
}

void TrackEngine::openPluginWindow (int i)
{
    auto& s = live[(size_t) i];
    if (s.instance == nullptr) return;
    if (s.window != nullptr) { s.window->toFront (true); return; }

    auto title = id + juce::String::fromUTF8 (" · ") + s.instance->getName();
    s.window = std::make_unique<HostedPluginWindow> (*s.instance, title, [this, i]
    {
        live[(size_t) i].window.reset();
        pushFullState (i); // à la fermeture, on envoie l'état complet (presets, etc.)
    });

    session.setPresence ("Plugin " + s.instance->getName() + juce::String::fromUTF8 (" · ") + id, id, false, 0, 0);
}

void TrackEngine::hostedParamChanged (int slot, int paramIndex, float value)
{
    if (applyingRemote && juce::MessageManager::existsAndIsCurrentThread()) return;
    const juce::ScopedLock sl (paramLock);
    paramOut[{ slot, paramIndex }] = value;
}

void TrackEngine::applyRemoteParam (int slot, int paramIndex, float value)
{
    auto* inst = live[(size_t) slot].instance.get();
    if (inst == nullptr) return;
    auto params = inst->getParameters();
    if (! juce::isPositiveAndBelow (paramIndex, params.size())) return;
    applyingRemote = true;
    params[paramIndex]->setValueNotifyingHost (value);
    applyingRemote = false;
}

void TrackEngine::captureStates (Track& t)
{
    for (int i = 0; i < kNumSlots; ++i)
        if (t.slots[(size_t) i].used && live[(size_t) i].instance != nullptr)
        {
            t.slots[(size_t) i].state = stateOf (i);
            t.slots[(size_t) i].params.clear();
        }
}

//==============================================================================
void TrackEngine::play (const Event& e)
{
    const auto scope = evFifo.write (1);
    if (scope.blockSize1 > 0) evBuf[(size_t) scope.startIndex1] = e;
    else if (scope.blockSize2 > 0) evBuf[(size_t) scope.startIndex2] = e;
}

void TrackEngine::playHit (int pitch, int velocity, float pan, float fine, float rel, double delayMs)
{
    const int sounding = juce::jlimit (0, 127, pitch + (pitchedBySampler (track()) ? 0 : (int) std::round (track().chPitch)));   // même note qu'à la lecture
    play ({ true, sounding, juce::jlimit (1, 127, velocity), pan, fine, delayMs });
    play ({ false, sounding, juce::jlimit (1, 126, juce::roundToInt (rel * 127.0f)), 0.0f, 0.0f, delayMs + hitMs });
}

void TrackEngine::startStream()
{
    if (! useRemote.load()) streamLeft = (int) (sr * 30.0);
}

void TrackEngine::sendStream()
{
    const bool over = streamLeft.load() == 0;
    float l[4096], r[4096];
    for (;;)
    {
        const int n = streamOut.read (l, r, 4096);
        if (n == 0 && ! (streaming && over)) return;
        auto* h = new juce::DynamicObject();
        h->setProperty ("t", "live_audio");
        h->setProperty ("to", "*needs");
        h->setProperty ("track", id);
        h->setProperty ("sr", sr);
        juce::MemoryBlock data;
        if (n > 0)
        {
            streaming = true;
            adpcm::encode (streamCodec, l, r, n, data);
        }
        else
        {
            streaming = false;
            h->setProperty ("end", true);
        }
        session.sendBinary (juce::var (h), data.getData(), data.getSize());
        if (n == 0) return;
    }
}

void TrackEngine::streamData (const juce::var& header, const char* data, size_t bytes)
{
    if (! useRemote.load()) return;
    // Un seul émetteur à la fois sur une piste
    const auto from = header.getProperty ("from", "").toString();
    const auto now = juce::Time::getMillisecondCounter();
    if (from != streamFrom && now - streamFromMs < 400) return;
    streamFrom = from;
    streamFromMs = now;
    if (bytes > 0)
    {
        streamIn.push (data, bytes, (double) header.getProperty ("sr", 48000.0));
        play ({ false, 0, 1, 0.0f, 0.0f, 0.0 });        // réveille la piste si elle est coupée (solo / mute)
    }
    if ((bool) header.getProperty ("end", false)) { streamIn.end(); streamFromMs = now - 1000; }
}

void TrackEngine::flushParams()
{
    std::map<std::pair<int, int>, float> out;
    {
        const juce::ScopedLock sl (paramLock);
        out.swap (paramOut);
    }
    for (auto& [key, v] : out)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("type", "param");
        o->setProperty ("track", id);
        o->setProperty ("idx", key.first);
        o->setProperty ("p", key.second);
        o->setProperty ("v", v);
        session.submit (juce::var (o));
    }
}

void TrackEngine::tick()
{
    audible = host.enginePlays (id);

    if (! toLoad.empty())
    {
        const int i = toLoad.front();
        toLoad.erase (toLoad.begin());
        rebuildSlot (i);
        if (toLoad.empty()) updateAvailability (true);
        host.engineChanged (*this);
    }

    // Patch modulaire : envoi regroupé des mouvements de boutons
    if (patchToSend.isNotEmpty() && juce::Time::getMillisecondCounter() - lastPatchSend > 80)
        flushPatch();
    if (needPatchRebuild.exchange (false))
    {
        const auto pending = getPatch();
        const bool has = patchToSend.isNotEmpty();
        mod::Patch empty;
        empty.modules.clear();
        modular.setPatch (empty);         // force la reconstruction (nouvelle fréquence)
        if (has) modular.setPatch (pending);
        else applyPatchToEngine();
    }

    flushParams();                        // boutons touchés dans les fenêtres des plugins -> les autres
    // Preset chargé, sample changé… dans un plugin : son état complet part tout de suite (au plus 2 fois / s)
    const auto nowMs = juce::Time::getMillisecondCounter();
    for (int i = 0; i < kNumSlots; ++i)
    {
        auto& s = live[(size_t) i];
        if (s.stateWatch != nullptr && s.stateWatch->dirty.load() && nowMs - s.lastPush > 500)
        {
            s.stateWatch->dirty = false;
            if (nowMs < s.quietUntil) continue;
            s.lastPush = nowMs;
            if (! applyingRemote) pushFullState (i);
        }
    }
    sendStream();

    // Tempo ou fréquence changés alors qu'on dépend du son d'un autre : nouvelle demande
    if (needAvailRefresh.exchange (false))
        updateAvailability (true);
    else if (useRemote.load() && std::abs (requestedBpm - host.engineBpm()) > 0.01)
        updateAvailability();
    if (privateCountdown > 0 && --privateCountdown == 0)
        updateAvailability (true);

    // Rendus demandés par les autres (regroupés : on attend un court instant de calme)
    if (renderCountdown > 0 && --renderCountdown == 0)
        startPendingRender();
}

void TrackEngine::renderJob (const juce::String& forUser, double bpm, double sampleRate, const juce::var& priv, const juce::var& play)
{
    LoopRenderer::Request r;
    r.play = play;
    r.forUser = forUser;
    r.bpm = bpm;
    r.sampleRate = sampleRate;
    r.priv = priv;
    pendingJobs[forUser] = r;
    renderCountdown = 10; // ~330 ms
    dbg ("render job pour " + forUser + " bpm=" + juce::String (bpm) + " sr=" + juce::String (sampleRate));
}

void TrackEngine::startPendingRender()
{
    if (pendingJobs.empty()) return;
    if (renderer.isBusy()) { renderCountdown = 5; return; }

    auto req = pendingJobs.begin()->second;
    pendingJobs.erase (pendingJobs.begin());

    std::vector<LoopRenderer::SlotSpec> specs;
    Track base;
    if (session.isLocked())
    {
        // Lock in : les autres doivent entendre la version partagée, pas mes essais
        auto* shared = session.getSharedTrack (id);
        if (shared == nullptr) return;
        base = *shared;
        for (auto& slot : base.slots)
        {
            if (! slot.used) continue;
            LoopRenderer::SlotSpec s;
            if (! library.findMatch (slot.plugin, s.desc)) return;
            s.instrument = slot.isInstrument();
            if (slot.state.isNotEmpty()) s.state.fromBase64Encoding (slot.state);
            s.params = slot.params;
            specs.push_back (std::move (s));
        }
    }
    else
    {
        base = track();
        for (int i = 0; i < kNumSlots; ++i)
        {
            auto* inst = live[(size_t) i].instance.get();
            if (inst == nullptr) continue;
            LoopRenderer::SlotSpec s;
            s.instrument = live[(size_t) i].instrument;
            s.desc = inst->getPluginDescription();
            inst->getStateInformation (s.state);
            specs.push_back (std::move (s));
        }
    }
    if (req.priv.isObject())       // l'autre est en Lock in : ce sont ses notes à lui qu'il veut entendre
    {
        const auto mine = Track::fromVar (req.priv);
        base.notes = mine.notes;
        base.loopBeats = mine.loopBeats;
        base.chPitch = mine.chPitch;
        base.patch = mine.patch;
    }
    dbg ("rendu : " + juce::String ((int) specs.size()) + " plugin(s)");
    const bool useBuiltin = ! base.hasInstrument();
    if (specs.empty() && ! useBuiltin) return;
    const NoteSnapshot notes = *makeSnapshot (session, base, playWhatFrom (req.play, session), false, 0.0, 4.0, false);

    renderer.start (req, specs, notes, useBuiltin, base.patch, [this] (const LoopRenderer::Request& r, juce::AudioBuffer<float>& audio,
                                               double loopBeats, const juce::String& error)
    {
        dbg (juce::String::fromUTF8 ("rendu terminé : ") + juce::String (audio.getNumSamples()) + juce::String::fromUTF8 (" échantillons ") + error);
        if (error.isNotEmpty() || audio.getNumSamples() == 0)
        {
            renderStatus = error;
        }
        else
        {
            // Envoi en 16 bits stéréo entrelacé
            const int frames = audio.getNumSamples();
            juce::MemoryBlock pcm ((size_t) frames * 4);
            auto* d = static_cast<juce::int16*> (pcm.getData());
            for (int f = 0; f < frames; ++f)
            {
                d[f * 2]     = (juce::int16) juce::jlimit (-32767, 32767, (int) std::lrint (audio.getSample (0, f) * 32767.0f));
                d[f * 2 + 1] = (juce::int16) juce::jlimit (-32767, 32767, (int) std::lrint (audio.getSample (1, f) * 32767.0f));
            }

            auto* h = new juce::DynamicObject();
            h->setProperty ("t", "render_data");
            h->setProperty ("to", r.forUser);
            h->setProperty ("track", id);
            h->setProperty ("bpm", r.bpm);
            h->setProperty ("sr", r.sampleRate);
            h->setProperty ("loopBeats", loopBeats);
            h->setProperty ("frames", frames);
            session.sendBinary (juce::var (h), pcm.getData(), pcm.getSize());
            renderStatus = juce::String::fromUTF8 ("Son envoyé à ") + session.nameFor (r.forUser) + " ("
                         + juce::String (pcm.getSize() / 1024) + " Ko)";
        }
        host.engineChanged (*this);
        if (! pendingJobs.empty()) renderCountdown = 1;
    });
}

void TrackEngine::renderData (const juce::var& header, const char* pcm, size_t bytes)
{
    const int frames = juce::jmin ((int) header.getProperty ("frames", 0), (int) (bytes / 4));
    dbg (juce::String::fromUTF8 ("son reçu : ") + juce::String (frames) + juce::String::fromUTF8 (" échantillons"));
    if (frames <= 0) return;

    auto rl = std::make_shared<RemoteLoop>();
    rl->loopBeats = (double) header.getProperty ("loopBeats", 16.0);
    rl->bpm = (double) header.getProperty ("bpm", 120.0);
    rl->audio.setSize (2, frames);
    auto* s = reinterpret_cast<const juce::int16*> (pcm);
    for (int f = 0; f < frames; ++f)
    {
        juce::int16 l, r;
        std::memcpy (&l, s + f * 2, 2);
        std::memcpy (&r, s + f * 2 + 1, 2);
        rl->audio.setSample (0, f, l / 32767.0f);
        rl->audio.setSample (1, f, r / 32767.0f);
    }

    remoteKeep.push_back (rl);
    remoteLoop.store (rl.get());
    while (remoteKeep.size() > 4)
        remoteKeep.erase (remoteKeep.begin());

    auto from = session.nameFor (header.getProperty ("from", "").toString());
    renderStatus = juce::String::fromUTF8 ("Son reçu de ") + (from.isNotEmpty() ? from : juce::String (juce::String::fromUTF8 ("l'hôte")))
                 + juce::String::fromUTF8 (" · ") + juce::String (rl->bpm, 1) + " BPM";
    host.engineChanged (*this);
}

void TrackEngine::rendererInfo (const juce::String& userId, const juce::String& userName)
{
    rendererName = userName;
    if (userId.isEmpty())
        renderStatus = "Personne dans le salon n'a ces plugins pour l'instant";
    else if (remoteLoop.load() == nullptr)
        renderStatus = userName + juce::String::fromUTF8 (" calcule le son pour toi…");
    host.engineChanged (*this);
}
} // namespace lh
