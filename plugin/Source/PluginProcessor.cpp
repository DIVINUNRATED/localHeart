#include "PluginProcessor.h"
#include "PluginEditor.h"

//==============================================================================
struct LocalHeartProcessor::ParamWatcher final : public juce::AudioProcessorParameter::Listener
{
    ParamWatcher (LocalHeartProcessor& o, int s) : owner (o), slot (s) {}
    void parameterValueChanged (int index, float value) override { owner.hostedParamChanged (slot, index, value); }
    void parameterGestureChanged (int, bool) override {}
    LocalHeartProcessor& owner;
    int slot;
};

namespace
{
    void dbg (const juce::String& s)
    {
        static const bool on = juce::SystemStats::getEnvironmentVariable ("LOCALHEART_DEBUG", {}) == "1";
        if (on) std::cerr << "[localHeart] " << s << std::endl;
    }

    class HostedPluginWindow final : public juce::DocumentWindow
    {
    public:
        HostedPluginWindow (juce::AudioPluginInstance& inst, const juce::String& title, std::function<void()> onClose)
            : DocumentWindow (title, juce::Colour (0xff1b1d22), DocumentWindow::closeButton), closeFn (std::move (onClose))
        {
            setUsingNativeTitleBar (true);
            if (auto* ed = inst.createEditorIfNeeded())
                setContentOwned (ed, true);
            else
                setContentOwned (new juce::GenericAudioProcessorEditor (inst), true);
            setResizable (false, false);
            centreWithSize (getWidth(), getHeight());
            setVisible (true);
            setAlwaysOnTop (true);
            toFront (true);
        }

        void closeButtonPressed() override
        {
            // Appelé de façon asynchrone : la fenêtre est détruite par son propriétaire.
            auto fn = closeFn;
            juce::MessageManager::callAsync ([fn] { if (fn) fn(); });
        }

    private:
        std::function<void()> closeFn;
    };

    juce::String defaultTrackName()
    {
        static const char* names[] = { "Lead", "Basse", "Drums", "Pad", "Keys", "Pluck", "Vox", "FX" };
        return juce::String (names[juce::Random::getSystemRandom().nextInt (8)]) + "-"
             + juce::String (juce::Random::getSystemRandom().nextInt (900) + 100);
    }
}

//==============================================================================
LocalHeartProcessor::LocalHeartProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      renderer (*library)
{
    trackId = defaultTrackName();
    session->ensureTrack (trackId);
    session->addListener (this);
    rebuildNotes();
    startTimerHz (30);
}

LocalHeartProcessor::~LocalHeartProcessor()
{
    stopTimer();
    session->removeListener (this);
    for (int i = 0; i < lh::kNumSlots; ++i)
        clearSlot (i);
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
    work.setSize (32, juce::jmax (samplesPerBlock, 4096));
    instWork.setSize (32, juce::jmax (samplesPerBlock, 4096));
    midiCopy.ensureSize (8192);
    sequencer.reset();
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
            s.instance->prepareToPlay (sampleRate, samplesPerBlock);

    if (srChanged)
        needAvailRefresh = true; // traité par le timer (thread message)
}

void LocalHeartProcessor::releaseResources()
{
    const juce::ScopedLock sl (chainLock);
    for (auto& s : live)
        if (s.instance != nullptr)
            s.instance->releaseResources();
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

    playingNow = playing;
    ppqNow = ppq;
    bpmNow = bpm;

    genMidi.clear();
    sequencer.process (audioNotes.load(), playing, ppq, bpm, currentSampleRate, n, genMidi);
    genMidi.addEvents (midi, 0, n, 0); // les notes de FL passent aussi (en local seulement)
    midi.clear();

    // Notes jouées à la souris dans le piano roll
    {
        const auto scope = audFifo.read (audFifo.getNumReady());
        auto take = [&] (int start, int size)
        {
            for (int i = start; i < start + size; ++i)
            {
                auto& e = audBuf[(size_t) i];
                if (e.on)
                {
                    genMidi.addEvent (juce::MidiMessage::controllerEvent (1, 10, juce::jlimit (0, 127, juce::roundToInt (64.0f + e.pan * 63.0f))), 0);
                    genMidi.addEvent (juce::MidiMessage::pitchWheel (1, juce::jlimit (0, 16383, juce::roundToInt (8192.0f + e.fine / 200.0f * 8191.0f))), 0);
                }
                genMidi.addEvent (e.on ? juce::MidiMessage::noteOn (1, e.pitch, (juce::uint8) e.vel)
                                       : juce::MidiMessage::noteOff (1, e.pitch, (juce::uint8) e.vel), 0);
            }
        };
        take (scope.startIndex1, scope.blockSize1);
        take (scope.startIndex2, scope.blockSize2);
    }

    if (useRemote.load())
    {
        playRemote (buffer, n, playing, ppq, bpm);
        applyChannelMix (buffer, n);
        return;
    }

    const juce::ScopedTryLock sl (chainLock);
    if (! sl.isLocked()) return;

    if (work.getNumSamples() < n)
        work.setSize (work.getNumChannels(), n, false, false, true);
    work.clear();

    // 1) Sons intégrés : synthé localHeart (s'il est actif), sinon piano intégré quand il n'y a aucun instrument
    modular.setTransport (playing, ppq, bpm);
    if (modular.isActive())
        modular.render (work.getWritePointer (0), work.getWritePointer (1), n, genMidi);
    else if (! anyInstrument.load())
    {
        juce::AudioBuffer<float> view (work.getArrayOfWritePointers(), 2, n);
        builtin.render (view, genMidi, n);
    }

    // 2) Instruments : tous en parallèle, ils reçoivent les mêmes notes ; on additionne
    if (instWork.getNumSamples() < n)
        instWork.setSize (instWork.getNumChannels(), n, false, false, true);
    for (auto& s : live)
    {
        if (s.instance == nullptr || ! s.instrument) continue;
        auto& inst = *s.instance;
        inst.setPlayHead (getPlayHead());
        const int ch = juce::jlimit (1, instWork.getNumChannels(),
                                     juce::jmax (inst.getTotalNumInputChannels(), inst.getTotalNumOutputChannels()));
        instWork.clear (0, n);
        juce::AudioBuffer<float> view (instWork.getArrayOfWritePointers(), ch, n);
        midiCopy.clear();
        midiCopy.addEvents (genMidi, 0, n, 0);       // chaque instrument a sa copie (un plugin peut écrire dedans)
        inst.processBlock (view, midiCopy);
        work.addFrom (0, 0, instWork, 0, 0, n);
        work.addFrom (1, 0, instWork, ch > 1 ? 1 : 0, 0, n);
    }

    // 3) Effets : en série, dans l'ordre du rack
    for (auto& s : live)
    {
        if (s.instance == nullptr || s.instrument) continue;
        auto& inst = *s.instance;
        inst.setPlayHead (getPlayHead());
        const int ch = juce::jlimit (1, work.getNumChannels(),
                                     juce::jmax (inst.getTotalNumInputChannels(), inst.getTotalNumOutputChannels()));
        juce::AudioBuffer<float> view (work.getArrayOfWritePointers(), ch, n);
        emptyMidi.clear();
        inst.processBlock (view, emptyMidi);
    }

    buffer.copyFrom (0, 0, work, 0, 0, n);
    buffer.copyFrom (1, 0, work, 1, 0, n);
    applyChannelMix (buffer, n);
}

void LocalHeartProcessor::applyChannelMix (juce::AudioBuffer<float>& buffer, int n)
{
    // Volume et pan de la piste, lissés pour éviter les clics
    const float vol = chVolA.load(), pan = chPanA.load();
    const float tl = vol * std::cos ((pan + 1.0f) * juce::MathConstants<float>::pi * 0.25f) * 1.414f;
    const float tr = vol * std::sin ((pan + 1.0f) * juce::MathConstants<float>::pi * 0.25f) * 1.414f;
    if (std::abs (tl - mixL) < 1.0e-5f && std::abs (tr - mixR) < 1.0e-5f && std::abs (tl - 1.0f) < 1.0e-5f && std::abs (tr - 1.0f) < 1.0e-5f)
        return;
    buffer.applyGainRamp (0, 0, n, mixL, tl);
    buffer.applyGainRamp (1, 0, n, mixR, tr);
    mixL = tl;
    mixR = tr;
}

void LocalHeartProcessor::playRemote (juce::AudioBuffer<float>& buffer, int n, bool playing, double ppq, double bpm)
{
    auto* rl = remoteLoop.load();
    if (rl == nullptr || ! playing) return;

    const int N = rl->audio.getNumSamples();
    if (N < 2) return;
    const double L = rl->loopBeats;
    const double beatsPerSample = bpm / (60.0 * currentSampleRate);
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
void LocalHeartProcessor::setRegion (double start, double len, bool on)
{
    const double L = getTrack().loopBeats;
    start = juce::jlimit (0.0, juce::jmax (0.0, L - 0.25), start);
    len = juce::jlimit (0.25, L - start, len);
    regionStart = start;
    regionLen = len;
    regionOn = on;
    rebuildNotes();
    sendChangeMessage();
}

double LocalHeartProcessor::getDisplayBeat() const
{
    const double ppq = ppqNow.load();
    if (regionOn.load())
    {
        const double rl = regionLen.load();
        return regionStart.load() + std::fmod (std::fmod (ppq, rl) + rl, rl);
    }
    auto* snap = audioNotes.load();
    const double L = snap != nullptr ? snap->loopBeats : 16.0;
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

// Ajoute une note au séquenceur : transposition de la piste et répétitions (« note repeat »)
static void addSeqNote (lh::NoteSnapshot& snap, const lh::Note& n, double start, double len, float transpose)
{
    const int pitch = juce::jlimit (0, 127, n.pitch + (int) std::round (transpose));
    const int count = n.rep + 1;
    const double step = len / count;
    for (int i = 0; i < count; ++i)
        snap.notes.push_back ({ pitch, start + i * step, count > 1 ? step * 0.85 : len, n.vel, n.pan, n.rel, n.fine });
}

void LocalHeartProcessor::rebuildNotes()
{
    {
        auto& tr = getTrack();
        chVolA = tr.chVol;
        chPanA = tr.chPan;
    }
    auto& t = getTrack();
    auto snap = std::make_shared<lh::NoteSnapshot>();
    snap->loopBeats = t.loopBeats;
    snap->notes.reserve (t.notes.size());

    const double L = t.loopBeats;
    if (regionOn.load() && regionStart.load() + regionLen.load() > L + 1.0e-6)
        regionOn = false;   // la boucle a raccourci

    if (regionOn.load())
    {
        // Lecture limitée à la zone : notes recadrées et décalées au début
        const double rs = regionStart.load(), re = rs + regionLen.load();
        snap->loopBeats = regionLen.load();
        for (auto& [id, n] : t.notes)
            if (n.start >= rs - 1.0e-6 && n.start < re - 1.0e-6)
                addSeqNote (*snap, n, n.start - rs, juce::jmin (n.len, re - n.start), t.chPitch);
    }
    else
        for (auto& [id, n] : t.notes)
            addSeqNote (*snap, n, n.start, n.len, t.chPitch);

    noteKeep.push_back (snap);
    audioNotes.store (snap.get());
    while (noteKeep.size() > 16)
        noteKeep.erase (noteKeep.begin());
}

void LocalHeartProcessor::clearSlot (int i)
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
    s.watcher.reset();
    s.missing = false;
    old.reset();
}

void LocalHeartProcessor::installInstance (int i, std::unique_ptr<juce::AudioPluginInstance> inst, bool instrument)
{
    clearSlot (i);
    auto& s = live[(size_t) i];
    s.instrument = instrument;
    inst->enableAllBuses();
    inst->prepareToPlay (currentSampleRate, currentBlockSize);
    s.watcher = std::make_unique<ParamWatcher> (*this, i);
    for (auto* p : inst->getParameters())
        p->addListener (s.watcher.get());

    const juce::ScopedLock sl (chainLock);
    s.instance = std::move (inst);
}

void LocalHeartProcessor::rebuildSlot (int i)
{
    auto& slot = getTrack().slots[(size_t) i];
    if (! slot.used)
    {
        clearSlot (i);
        return;
    }

    juce::PluginDescription desc;
    if (! library->findMatch (slot.plugin, desc))
    {
        clearSlot (i);
        live[(size_t) i].missing = true;
        return;
    }

    juce::String err;
    auto inst = library->create (desc, currentSampleRate, currentBlockSize, err);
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
}

void LocalHeartProcessor::applyPatchToEngine()
{
    auto& t = getTrack();
    if (t.patch.isEmpty())
    {
        lh::mod::Patch off;
        off.active = false;
        modular.setPatch (off);
    }
    else
        modular.setPatch (lh::mod::Patch::fromJson (t.patch));
}

lh::mod::Patch LocalHeartProcessor::getPatch()
{
    auto& t = getTrack();
    if (patchToSend.isNotEmpty()) return lh::mod::Patch::fromJson (patchToSend);
    return t.patch.isNotEmpty() ? lh::mod::Patch::fromJson (t.patch) : lh::mod::Patch::makeDefault();
}

void LocalHeartProcessor::setPatch (const lh::mod::Patch& p)
{
    modular.setPatch (p);                 // on entend le changement tout de suite
    const auto json = p.toJson();
    const bool structural = getTrack().patch.isEmpty()
                         || lh::mod::Patch::fromJson (getTrack().patch).structureKey() != p.structureKey();
    patchToSend = json;
    if (structural) flushPatch();         // câble / module : envoyé tout de suite ; boutons : regroupés
}

bool LocalHeartProcessor::isSynthActive()
{
    auto& t = getTrack();
    if (patchToSend.isNotEmpty()) return lh::mod::Patch::fromJson (patchToSend).active;
    return t.patch.isNotEmpty() && lh::mod::Patch::fromJson (t.patch).active;
}

void LocalHeartProcessor::useSynthPreset (int index)
{
    setPatch (lh::mod::Patch::makePreset (index));   // se superpose aux instruments du rack
    flushPatch();
    sendChangeMessage();
}

void LocalHeartProcessor::useBuiltinPiano()
{
    if (hasPatch())
    {
        auto p = getPatch();
        p.active = false;
        setPatch (p);
        flushPatch();
    }
    sendChangeMessage();
}

void LocalHeartProcessor::flushPatch()
{
    if (patchToSend.isEmpty()) return;
    auto* o = new juce::DynamicObject();
    o->setProperty ("type", "patch_set");
    o->setProperty ("track", trackId);
    o->setProperty ("patch", patchToSend);
    patchToSend.clear();
    lastPatchSend = juce::Time::getMillisecondCounter();
    session->submit (juce::var (o));
}

void LocalHeartProcessor::rebuildAll()
{
    applyPatchToEngine();
    for (int i = 0; i < lh::kNumSlots; ++i)
        rebuildSlot (i);
    rebuildNotes();
    updateAvailability (true);
    sendChangeMessage();
}

LocalHeartProcessor::SlotStatus LocalHeartProcessor::getSlotStatus (int i) const
{
    auto& s = live[(size_t) i];
    if (s.instance != nullptr) return SlotStatus::local;
    if (s.missing) return SlotStatus::missing;
    return SlotStatus::empty;
}

void LocalHeartProcessor::updateAvailability (bool forceRequest)
{
    auto& t = getTrack();
    anyInstrument = t.hasInstrument();
    bool anyUsed = false, anyMissing = false;
    for (int i = 0; i < lh::kNumSlots; ++i)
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
        o->setProperty ("track", trackId);
        return o;
    };

    { auto* o = msg ("avail"); o->setProperty ("ok", anyUsed && ! anyMissing); session->sendMessage (juce::var (o)); }

    if (anyMissing && (forceRequest || ! wasRemote || std::abs (requestedBpm - bpmNow.load()) > 0.01))
    {
        requestedBpm = bpmNow.load();
        auto* o = msg ("render_request");
        o->setProperty ("bpm", requestedBpm);
        o->setProperty ("sr", currentSampleRate);
        session->sendMessage (juce::var (o));
        renderStatus = juce::String::fromUTF8 ("Plugins manquants : en attente du son de l'hôte…");
    }
    else if (! anyMissing && wasRemote)
    {
        session->sendMessage (juce::var (msg ("render_cancel")));
        renderStatus.clear();
    }
}

//==============================================================================
void LocalHeartProcessor::trackChanged (const lh::Change& c)
{
    switch (c.kind)
    {
        case lh::ChangeKind::notes:
        case lh::ChangeKind::loopLen:
            rebuildNotes();
            break;

        case lh::ChangeKind::slot:
            if (! c.local)
            {
                rebuildSlot (c.idx);
                updateAvailability();
            }
            break;

        case lh::ChangeKind::slotState:
            if (! c.local)
                if (auto* inst = live[(size_t) c.idx].instance.get())
                {
                    juce::MemoryBlock mb;
                    if (mb.fromBase64Encoding (getTrack().slots[(size_t) c.idx].state))
                    {
                        applyingRemote = true;
                        inst->setStateInformation (mb.getData(), (int) mb.getSize());
                        applyingRemote = false;
                    }
                }
            break;

        case lh::ChangeKind::param:
            if (! c.local)
                applyRemoteParam (c.idx, c.param, c.value);
            break;

        case lh::ChangeKind::patch:
            if (! c.local)
                applyPatchToEngine();
            break;

        case lh::ChangeKind::channel:
            rebuildNotes();   // transposition + volume / pan
            break;

        case lh::ChangeKind::reset:
            rebuildAll();
            return;
    }
    sendChangeMessage();
}

void LocalHeartProcessor::sessionOnline()
{
    updateAvailability (true);
}

//==============================================================================
void LocalHeartProcessor::setTrackId (const juce::String& newIdRaw)
{
    auto newId = newIdRaw.trim();
    if (newId.isEmpty() || newId == trackId) return;

    lh::Track current = getTrack();
    trackId = newId;

    if (session->getTrack (newId) != nullptr)
    {
        rebuildAll(); // on rejoint une piste existante
    }
    else
    {
        // Nouvelle piste : on y publie le contenu actuel
        current.id = newId;
        for (int i = 0; i < lh::kNumSlots; ++i)
            if (current.slots[(size_t) i].used && live[(size_t) i].instance != nullptr)
            {
                current.slots[(size_t) i].state = stateOf (i);
                current.slots[(size_t) i].params.clear();
            }
        session->publishTrack (current);
    }
    updateAvailability (true);
    sendChangeMessage();
}

void LocalHeartProcessor::openTrack (const juce::String& nameRaw)
{
    auto name = nameRaw.trim();
    if (name.isEmpty() || name == trackId) return;
    regionOn = false;
    trackId = name;
    if (session->getTrack (name) == nullptr)
    {
        lh::Track t;
        t.id = name;
        session->publishTrack (t);   // -> reset -> rebuildAll()
    }
    else
        rebuildAll();
    updateAvailability (true);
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

juce::String LocalHeartProcessor::stateOf (int i) const
{
    auto* inst = live[(size_t) i].instance.get();
    if (inst == nullptr) return {};
    juce::MemoryBlock mb;
    inst->getStateInformation (mb);
    return mb.toBase64Encoding();
}

void LocalHeartProcessor::loadPlugin (int i, const juce::PluginDescription& desc)
{
    juce::String err;
    auto inst = library->create (desc, currentSampleRate, currentBlockSize, err);
    if (inst == nullptr)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "localHeart",
                                                "Impossible de charger " + desc.name + "\n" + err);
        return;
    }

    installInstance (i, std::move (inst), desc.isInstrument);

    auto* o = new juce::DynamicObject();
    o->setProperty ("type", "slot_set");
    o->setProperty ("track", trackId);
    o->setProperty ("idx", i);
    o->setProperty ("plugin", lh::PluginLibrary::describe (desc));
    o->setProperty ("state", stateOf (i));
    o->setProperty ("by", session->getMyId());
    session->submit (juce::var (o));

    updateAvailability();
    openPluginWindow (i);
    sendChangeMessage();
}

void LocalHeartProcessor::addPlugin (const juce::PluginDescription& desc)
{
    const int i = getTrack().nextFreeSlot();
    if (i < 0)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "localHeart", juce::String::fromUTF8 ("Le rack est plein (64 plugins)."));
        return;
    }
    loadPlugin (i, desc);
}

void LocalHeartProcessor::removePlugin (int i)
{
    clearSlot (i);
    auto* o = new juce::DynamicObject();
    o->setProperty ("type", "slot_set");
    o->setProperty ("track", trackId);
    o->setProperty ("idx", i);
    o->setProperty ("plugin", juce::var());
    session->submit (juce::var (o));
    updateAvailability();
    sendChangeMessage();
}

void LocalHeartProcessor::pushFullState (int i)
{
    if (live[(size_t) i].instance == nullptr) return;
    auto* o = new juce::DynamicObject();
    o->setProperty ("type", "slot_state");
    o->setProperty ("track", trackId);
    o->setProperty ("idx", i);
    o->setProperty ("state", stateOf (i));
    session->submit (juce::var (o));
}

void LocalHeartProcessor::openPluginWindow (int i)
{
    auto& s = live[(size_t) i];
    if (s.instance == nullptr) return;
    if (s.window != nullptr) { s.window->toFront (true); return; }

    auto title = trackId + juce::String::fromUTF8 (" · ") + s.instance->getName();
    s.window = std::make_unique<HostedPluginWindow> (*s.instance, title, [this, i]
    {
        live[(size_t) i].window.reset();
        pushFullState (i); // à la fermeture, on envoie l'état complet (presets, etc.)
    });

    session->setPresence ("Plugin " + s.instance->getName() + juce::String::fromUTF8 (" · ") + trackId, trackId, false, 0, 0);
}

//==============================================================================
void LocalHeartProcessor::hostedParamChanged (int slot, int paramIndex, float value)
{
    if (applyingRemote && juce::MessageManager::existsAndIsCurrentThread()) return;
    const juce::ScopedLock sl (paramLock);
    paramOut[{ slot, paramIndex }] = value;
}

void LocalHeartProcessor::applyRemoteParam (int slot, int paramIndex, float value)
{
    auto* inst = live[(size_t) slot].instance.get();
    if (inst == nullptr) return;
    auto params = inst->getParameters();
    if (! juce::isPositiveAndBelow (paramIndex, params.size())) return;
    applyingRemote = true;
    params[paramIndex]->setValueNotifyingHost (value);
    applyingRemote = false;
}

void LocalHeartProcessor::pushAudition (const AudEv& ev)
{
    const auto scope = audFifo.write (1);
    if (scope.blockSize1 > 0) audBuf[(size_t) scope.startIndex1] = ev;
    else if (scope.blockSize2 > 0) audBuf[(size_t) scope.startIndex2] = ev;
}

void LocalHeartProcessor::auditionNote (int pitch, int velocity, float pan, float fine, float rel)
{
    pitch = juce::jlimit (0, 127, pitch);
    const int sounding = juce::jlimit (0, 127, pitch + (int) std::round (getTrack().chPitch));   // même note qu'à la lecture
    pushAudition ({ true, sounding, velocity, pan, fine });
    pendingOffs.push_back ({ juce::Time::getMillisecondCounter() + 280, pitch, sounding,
                             juce::jlimit (1, 126, juce::roundToInt (rel * 127.0f)) });
    auditionPitch = pitch;
    sendChangeMessage();
}

void LocalHeartProcessor::timerCallback()
{
    // 0) Fin des notes jouées à la souris
    const auto now = juce::Time::getMillisecondCounter();
    for (auto it = pendingOffs.begin(); it != pendingOffs.end();)
    {
        if (now >= it->at)
        {
            pushAudition ({ false, it->pitch, it->vel });
            if (auditionPitch.load() == it->key) auditionPitch = -1;
            it = pendingOffs.erase (it);
        }
        else ++it;
    }

    // Patch modulaire : envoi regroupé des mouvements de boutons
    if (patchToSend.isNotEmpty() && now - lastPatchSend > 80)
        flushPatch();
    if (needPatchRebuild.exchange (false))
    {
        lh::mod::Patch empty;
        empty.modules.clear();
        modular.setPatch (empty);         // force la reconstruction (nouvelle fréquence)
        applyPatchToEngine();
    }

    // Le salon n'a pas encore de tempo : on lui donne celui de notre FL
    if (session->getStatus() == lh::Session::Status::online && session->getSharedBpm() <= 0.0 && bpmNow.load() > 0.0)
        session->setSharedBpm (bpmNow.load());

    // 1) Paramètres touchés dans les fenêtres des plugins -> les autres
    std::map<std::pair<int, int>, float> out;
    {
        const juce::ScopedLock sl (paramLock);
        out.swap (paramOut);
    }
    for (auto& [key, v] : out)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("type", "param");
        o->setProperty ("track", trackId);
        o->setProperty ("idx", key.first);
        o->setProperty ("p", key.second);
        o->setProperty ("v", v);
        session->submit (juce::var (o));
    }

    // 2) Tempo ou fréquence changés alors qu'on dépend du son d'un autre : nouvelle demande
    if (needAvailRefresh.exchange (false))
        updateAvailability (true);
    else if (useRemote.load() && std::abs (requestedBpm - bpmNow.load()) > 0.01)
        updateAvailability();

    // 3) Rendus demandés par les autres (regroupés : on attend un court instant de calme)
    if (renderCountdown > 0 && --renderCountdown == 0)
        startPendingRender();
}

void LocalHeartProcessor::renderJob (const juce::String& forUser, double bpm, double sampleRate)
{
    lh::LoopRenderer::Request r;
    r.forUser = forUser;
    r.bpm = bpm;
    r.sampleRate = sampleRate;
    pendingJobs[forUser] = r;
    renderCountdown = 10; // ~330 ms
    dbg ("render job pour " + forUser + " bpm=" + juce::String (bpm) + " sr=" + juce::String (sampleRate));
}

void LocalHeartProcessor::startPendingRender()
{
    if (pendingJobs.empty()) return;
    if (renderer.isBusy()) { renderCountdown = 5; return; }

    auto req = pendingJobs.begin()->second;
    pendingJobs.erase (pendingJobs.begin());

    std::vector<lh::LoopRenderer::SlotSpec> specs;
    for (int i = 0; i < lh::kNumSlots; ++i)
    {
        auto* inst = live[(size_t) i].instance.get();
        if (inst == nullptr) continue;
        lh::LoopRenderer::SlotSpec s;
        s.instrument = live[(size_t) i].instrument;
        s.desc = inst->getPluginDescription();
        inst->getStateInformation (s.state);
        specs.push_back (std::move (s));
    }
    dbg ("rendu : " + juce::String ((int) specs.size()) + " plugin(s)");
    const bool useBuiltin = ! getTrack().hasInstrument();
    if (specs.empty() && ! useBuiltin) return;

    auto* snap = audioNotes.load();
    lh::NoteSnapshot notes = snap != nullptr ? *snap : lh::NoteSnapshot();

    renderer.start (req, specs, notes, useBuiltin, getTrack().patch, [this] (const lh::LoopRenderer::Request& r, juce::AudioBuffer<float>& audio,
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
            h->setProperty ("track", trackId);
            h->setProperty ("bpm", r.bpm);
            h->setProperty ("sr", r.sampleRate);
            h->setProperty ("loopBeats", loopBeats);
            h->setProperty ("frames", frames);
            session->sendBinary (juce::var (h), pcm.getData(), pcm.getSize());
            renderStatus = juce::String::fromUTF8 ("Son envoyé à ") + session->nameFor (r.forUser) + " ("
                         + juce::String (pcm.getSize() / 1024) + " Ko)";
        }
        sendChangeMessage();
        if (! pendingJobs.empty()) renderCountdown = 1;
    });
}

void LocalHeartProcessor::renderData (const juce::var& header, const char* pcm, size_t bytes)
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

    auto from = session->nameFor (header.getProperty ("from", "").toString());
    renderStatus = juce::String::fromUTF8 ("Son reçu de ") + (from.isNotEmpty() ? from : juce::String (juce::String::fromUTF8 ("l'hôte")))
                 + juce::String::fromUTF8 (" · ") + juce::String (rl->bpm, 1) + " BPM";
    sendChangeMessage();
}

void LocalHeartProcessor::rendererInfo (const juce::String& userId, const juce::String& userName)
{
    rendererName = userName;
    if (userId.isEmpty())
        renderStatus = "Personne dans le salon n'a ces plugins pour l'instant";
    else if (remoteLoop.load() == nullptr)
        renderStatus = userName + juce::String::fromUTF8 (" calcule le son pour toi…");
    sendChangeMessage();
}

//==============================================================================
void LocalHeartProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    lh::Track t = getTrack();
    for (int i = 0; i < lh::kNumSlots; ++i)
        if (t.slots[(size_t) i].used && live[(size_t) i].instance != nullptr)
        {
            t.slots[(size_t) i].state = stateOf (i);
            t.slots[(size_t) i].params.clear();
        }

    auto* o = new juce::DynamicObject();
    o->setProperty ("version", 1);
    o->setProperty ("trackId", trackId);
    o->setProperty ("track", t.toVar());
    auto json = juce::JSON::toString (juce::var (o), true);
    dest.replaceAll (json.toRawUTF8(), json.getNumBytesAsUTF8());
}

void LocalHeartProcessor::setStateInformation (const void* data, int size)
{
    auto v = juce::JSON::parse (juce::String::fromUTF8 (static_cast<const char*> (data), size));
    auto id = v.getProperty ("trackId", "").toString();
    if (id.isEmpty()) return;

    auto saved = lh::Track::fromVar (v.getProperty ("track", juce::var()));
    saved.id = id;
    trackId = id;

    // Si le salon connaît déjà cette piste (en ligne), c'est sa version qui compte.
    if (session->getStatus() == lh::Session::Status::online && session->getTrack (id) != nullptr)
        rebuildAll();
    else
        session->publishTrack (saved); // -> reset -> rebuildAll()

    sendChangeMessage();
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
