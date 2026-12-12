#include "PluginProcessor.h"
#include "BuiltinFx.h"
#include "SampleStore.h"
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
    mixer = std::make_unique<lh::MixerEngine> (*session, *library);
    flBridge = std::make_unique<lh::FlBridge> (*this);
    scratch.prepare (4096);
    syncEngines();
    session->addInstance (this);
    startTimerHz (30);
}

LocalHeartProcessor::~LocalHeartProcessor()
{
    stopTimer();
    audioInPtr = nullptr;
    audioIn.reset();
    syncing = true;
    session->removeInstance (this);
    {
        const juce::SpinLock::ScopedLockType sl (engineLock);
        audioEngines.clear();
        audioCurrent = nullptr;
    }
    current = nullptr;
    engines.clear();
    flBridge.reset();
    mixer.reset();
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
    if (! regionOn || regionStart + regionLen > playLength() + 1.0e-6) return false;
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
    mixer->prepare (sampleRate, samplesPerBlock);
}

void LocalHeartProcessor::releaseResources()
{
    for (auto& e : engines) e->releaseResources();
    mixer->release();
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
            if (auto b = pos->getBpm()) { bpm = *b; hostBpmKnown = true; }
        }
    hostBpm = bpm;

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

    // Transport de localHeart (bouton Lecture, barre d'espace) : seulement quand FL est à l'arrêt
    auto* head = getPlayHead();
    {
        const auto cmd = session->getTransportCmd();
        if (cmd.serial != transportSerial)
        {
            transportSerial = cmd.serial;
            internalPlaying = cmd.playing;
            internalPos = cmd.pos;
        }
    }
    if (playing && internalPlaying)
    {
        internalPlaying = false;                       // FL reprend la main
    }
    if (! playing && internalPlaying)
    {
        const double sb = session->getSharedBpm();
        bpm = sb > 0.0 ? sb : hostBpm.load();
        playing = true;
        ppq = internalPos;
        internalPos += n * bpm / (60.0 * currentSampleRate);
        followHead.ppq = ppq;
        followHead.bpm = bpm;
        followHead.sr = currentSampleRate;
        head = &followHead;
    }
    // Écoute en direct : FL est à l'arrêt ici, mais un autre a lancé la lecture
    else if (! playing && followOn.load())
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
    if (session->isMainInstance (this))
        session->shownPos = playing ? ppq : session->getTransportCmd().pos;

    // Enregistrement : notes jouées pendant la lecture, posées dans le pattern
    if (playing && session->isRecording() && ! midi.isEmpty())
    {
        const double bps = bpm / (60.0 * currentSampleRate);
        for (const auto m : midi)
        {
            const auto msg = m.getMessage();
            if (! msg.isNoteOnOrOff()) continue;
            const auto w = recFifo.write (1);
            const RecEv ev { msg.isNoteOn(), msg.getNoteNumber(), (int) msg.getVelocity(), ppq + m.samplePosition * bps };
            if (w.blockSize1 > 0) recBuf[(size_t) w.startIndex1] = ev;
            else if (w.blockSize2 > 0) recBuf[(size_t) w.startIndex2] = ev;
        }
    }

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

    bool inputRouted = false;
    {
        // Toutes les pistes de la room, chacune dans son insert du mixer, puis le mixer jusqu'au Master
        const juce::ScopedLock ml (mixer->lockAudio());
        mixer->begin (n);
        {
            const juce::SpinLock::ScopedLockType sl (engineLock);    // le thread message ne le tient que le temps d'un échange
            const lh::TrackEngine::Transport t { playing, ppq, bpm, head, localPlaying.load() };
            for (auto* e : audioEngines)
                e->process (mixer->input (e->getInsert()), n, t, e == audioCurrent ? midi : noMidi, scratch);
        }
        // Entrée audio branchée sur un insert (comme « Input » dans le mixer de FL)
        if (auto* ai = audioInPtr.load())
            if (const int k = ai->routeInsert.load(); k >= 0 && mixer->hasBus (k))
            {
                ai->addToInsert (mixer->input (k), n, currentSampleRate, currentBlockSize);
                inputRouted = true;
            }
        mixer->finish (buffer, n, head);
    }
    if (session->isMainInstance (this))
        renderMetronome (buffer, n, playing && session->isMetronomeOn() ? ppq : -1.0, bpm);
    // Entrée audio : REC + lecture + entrée armée = prise ; écoute ajoutée à la sortie
    if (auto* ai = audioInPtr.load())
    {
        ai->transport (playing && session->isRecording() && ai->isArmed(), ppq, juce::jmax (n, currentBlockSize), currentSampleRate);
        if (! inputRouted) ai->addMonitor (buffer, n, currentSampleRate, currentBlockSize);
    }
    renderPreview (buffer, n);
    midi.clear();
}

lh::AudioInput& LocalHeartProcessor::getAudioInput()
{
    if (audioIn == nullptr)
    {
        audioIn = std::make_unique<lh::AudioInput>();
        audioInPtr = audioIn.get();
    }
    return *audioIn;
}

//==============================================================================
// REC : bouton de la barre du haut, touche R, fenêtre REC
juce::String LocalHeartProcessor::openAudioInput()
{
    juce::SharedResourcePointer<UiSettings> ui;
    auto& ai = getAudioInput();
    ai.gainDb = ui->getString ("audioIn.gain", "0").getFloatValue();
    ai.monitor = ui->getBool ("audioIn.monitor", true);          // on s'entend, sauf si on l'a coupé
    ai.directWanted = ui->getBool ("audioIn.direct", true);
    ai.chans = juce::jlimit (0, 3, ui->getInt ("audioIn.pick", 0));
    return ai.isOpen() ? juce::String() : ai.open (getSampleRate());
}

juce::String LocalHeartProcessor::startRec()
{
    const auto err = openAudioInput();
    auto& ai = getAudioInput();
    ai.setArmed (ai.isOpen());
    session->setRecording (true);                    // les notes du clavier MIDI s'enregistrent aussi
    lastTake.clear();
    sendChangeMessage();
    return err;
}

void LocalHeartProcessor::stopRec()
{
    session->setRecording (false);
    if (auto* ai = audioInPtr.load()) ai->setArmed (false);
    sendChangeMessage();
}

void LocalHeartProcessor::placeTake (const lh::AudioInput::Take& t)
{
    const auto u8 = [] (const char* s) { return juce::String::fromUTF8 (s); };
    // Aucun son : on ne pose pas une piste muette, on dit quoi vérifier
    if (t.peak < 0.0008f)
    {
        lastTake = t.peak <= 0.0f
            ? u8 ("Prise vide : la carte n'envoie que du silence.\nMac : Réglages Système > Confidentialité > Micro, coche FL Studio. Sinon, vérifie l'entrée choisie.")
            : u8 ("Prise vide : presque aucun son (crête ") + juce::String (juce::roundToInt (juce::Decibels::gainToDecibels (t.peak)))
              + u8 (" dB).\nMonte le gain du micro sur la carte son (et +48V si c'est un micro statique), ou change d'entrée.");
        t.file.deleteFile();
        sendChangeMessage();
        return;
    }

    const double len = t.seconds * getTempo() / 60.0;
    const auto backTrack = trackId, backPat = session->getCurrentPattern();
    const bool song = session->isSongMode();
    double beat = displayBeatOf (t.startPpq), from = 0.0;
    beginEdit();
    if (! song)
    {
        // On chantait sur un pattern en boucle : la prise va dans la playlist, au-dessus de ce même pattern
        const double L = session->patternLength (backPat);
        bool notes = false;
        for (auto& [id, tr] : session->getTracks())
            for (auto& [nid, n] : tr.notes) notes = notes || n.pat == backPat;
        const lh::Clip* first = nullptr;
        for (auto& [id, c] : session->getClips())
            if (c.pat == backPat && c.offset < 1.0e-6 && (first == nullptr || c.start < first->start)) first = &c;
        if (first != nullptr) from = first->start;
        else if (notes)
        {
            if (! session->getClips().empty()) from = std::ceil (session->songLength() / 4.0 - 1.0e-6) * 4.0;
            int lane = 0;
            for (bool busy = true; busy && lane < 499; lane += busy ? 1 : 0)
            {
                busy = false;
                for (auto& [id, c] : session->getClips()) busy = busy || (c.lane == lane && c.start + c.len > from);
            }
            for (double at = 0.0; at < beat + len && at < 4096.0; at += L)
            {
                lh::Clip c;
                c.id = session->newId();
                c.pat = backPat;
                c.lane = lane;
                c.start = from + at;
                c.len = L;
                c.by = session->getMyId();
                setClip (c);
            }
        }
        beat += from;
    }
    // La prise devient une piste sampler « Micro », jouée par un clip à l'endroit où l'enregistrement a commencé
    int lane = 0;
    for (; lane < 499; ++lane)
    {
        bool busy = false;
        for (auto& [id, c] : session->getClips())
            if (c.lane == lane && c.start < beat + len && beat < c.start + c.len) { busy = true; break; }
        if (! busy) break;
    }
    const auto named = t.file.getSiblingFile (juce::File::createLegalFileName (newTrackName ("Micro")) + t.file.getFileExtension());
    named.deleteFile();
    juce::String err;
    bool placed = false;
    if (t.file.moveFileTo (named))
    {
        placed = addAudioClip (named, lane, beat, err).isNotEmpty();
        if (placed)
            lastTake = u8 ("Prise posée : « ") + named.getFileNameWithoutExtension() + u8 (" », piste ")
                       + juce::String (lane + 1) + ", temps " + juce::String (beat + 1.0, 2) + " (" + juce::String (t.seconds, 1) + " s)"
                       + (t.peak < 0.02f ? u8 ("\nLe son est très faible : monte le gain du micro.") : juce::String());
        else
            lastTake = u8 ("Prise perdue : ") + err;
        named.deleteFile();
    }
    else
        lastTake = u8 ("Prise perdue : fichier introuvable");
    endEdit();
    // On reste sur sa piste et son pattern ; si on était en mode PAT, on passe en SONG pour entendre la prise
    if (session->getTrack (backTrack) != nullptr) openTrack (backTrack);
    session->setCurrentPattern (backPat);
    if (placed && ! song)
    {
        if (! isHostPlaying() && ! session->getTransportCmd().playing) locate (from);
        session->setSongMode (true);
    }
    if (placed && onTakePlaced) onTakePlaced();
    sendChangeMessage();
}

void LocalHeartProcessor::renderMetronome (juce::AudioBuffer<float>& buffer, int n, double ppq, double bpm)
{
    const double bps = bpm / (60.0 * currentSampleRate);
    if (ppq < 0.0) { lastClickBeat = -1; if (click.left <= 0) return; }
    auto* l = buffer.getWritePointer (0);
    auto* r = buffer.getWritePointer (1);
    for (int i = 0; i < n; ++i)
    {
        if (ppq >= 0.0)
        {
            const auto beat = (juce::int64) std::floor (ppq + i * bps + 1.0e-9);
            if (beat != lastClickBeat)
            {
                if (lastClickBeat >= 0 || std::abs ((ppq + i * bps) - (double) beat) < 0.02)
                {
                    const bool bar = beat % 4 == 0;
                    click = { (int) (currentSampleRate * 0.035), 0.0, bar ? 1760.0 : 1320.0, bar ? 0.42f : 0.28f };
                }
                lastClickBeat = beat;
            }
        }
        if (click.left > 0)
        {
            const float env = (float) click.left / (float) (currentSampleRate * 0.035);
            const float v = click.amp * env * env * (float) std::sin (click.phase);
            click.phase += juce::MathConstants<double>::twoPi * click.freq / currentSampleRate;
            --click.left;
            l[i] += v;
            r[i] += v;
        }
    }
}

//==============================================================================
void LocalHeartProcessor::setRegion (double start, double len, bool on)
{
    start = juce::jlimit (0.0, 16384.0, start);             // la boucle peut dépasser la fin : pas de limite
    len = juce::jlimit (0.25, 4096.0, len);
    regionStart = start;
    regionLen = len;
    regionOn = on;
    for (auto& e : engines) e->rebuildNotes();       // toutes les pistes bouclent sur la même zone
    sendChangeMessage();
}

double LocalHeartProcessor::playLength() const
{
    return session->isSongMode() ? session->songLength() : session->patternLength (session->getCurrentPattern());
}

double LocalHeartProcessor::getDisplayBeat() const
{
    return displayBeatOf (isPlaying() ? ppqNow.load() : session->getTransportCmd().pos);
}

double LocalHeartProcessor::displayBeatOf (double ppq) const
{
    if (regionOn)
        return regionStart + std::fmod (std::fmod (ppq, regionLen) + regionLen, regionLen);
    const double L = playLength();
    return std::fmod (std::fmod (ppq, L) + L, L);
}

double LocalHeartProcessor::getTempo() const
{
    const double sb = session->getSharedBpm();
    return sb > 0.0 ? sb : (isHostPlaying() ? bpmNow.load() : hostBpm.load());
}

void LocalHeartProcessor::play()
{
    if (isHostPlaying()) return;                      // FL joue : c'est lui qui mène
    const auto cmd = session->getTransportCmd();
    session->transport (true, cmd.pos);
}

void LocalHeartProcessor::pause()
{
    if (isHostPlaying() || ! session->getTransportCmd().playing) return;
    session->transport (false, getDisplayBeat());
}

void LocalHeartProcessor::stop()
{
    if (isHostPlaying()) return;
    if (followOn.load() && ! session->getTransportCmd().playing) liveTransport (followFrom, false, 0.0, 0.0);
    session->transport (false, regionOn ? regionStart : session->getStartMarker());
}

void LocalHeartProcessor::locate (double beat)
{
    beat = juce::jmax (0.0, beat);
    session->setStartMarker (beat);
    if (isHostPlaying()) return;
    session->transport (session->getTransportCmd().playing, beat);
}

double LocalHeartProcessor::patternBeat() const
{
    const double b = getDisplayBeat();
    if (! session->isSongMode()) return b;
    const auto pat = session->getCurrentPattern();
    for (auto& [id, c] : session->getClips())
        if (c.pat == pat && b >= c.start && b < c.start + c.len) return b - c.start + c.offset;
    return -1.0;
}

void LocalHeartProcessor::locatePattern (double b)
{
    if (session->isSongMode())
    {
        // En mode song : on va à cet endroit dans le clip de ce pattern le plus proche de la tête
        const auto pat = session->getCurrentPattern();
        const double now = getDisplayBeat();
        const lh::Clip* best = nullptr;
        auto dist = [now] (const lh::Clip& c) { return now < c.start ? c.start - now : now >= c.start + c.len ? now - c.start - c.len : 0.0; };
        for (auto& [id, c] : session->getClips())
            if (c.pat == pat && (best == nullptr || dist (c) < dist (*best))) best = &c;
        if (best != nullptr && b >= best->offset && b < best->offset + best->len) { locate (best->start + b - best->offset); return; }
        session->setSongMode (false);
    }
    locate (b);
}

void LocalHeartProcessor::insertNotes (const std::vector<lh::Note>& notes, double offset, double)
{
    // Le pattern s'allonge tout seul : rien n'est coupé
    beginEdit();
    for (auto n : notes)
    {
        n.start += offset;
        n.id = session->newId();
        n.by = session->getMyId();
        n.pat = session->getCurrentPattern();
        setNote (n);
    }
    endEdit();
}

const std::map<juce::String, lh::Note>& LocalHeartProcessor::patternNotes()
{
    auto& t = getTrack();
    const auto key = trackId + "|" + session->getCurrentPattern();
    if (t.rev != patCacheRev || key != patCacheKey)
    {
        patCache.clear();
        for (auto& [id, n] : t.notes)
            if (n.pat == session->getCurrentPattern()) patCache.emplace (id, n);
        patCacheRev = t.rev;
        patCacheKey = key;
    }
    return patCache;
}

//==============================================================================
// Annuler / rétablir
void LocalHeartProcessor::beginEdit()
{
    if (editDepth++ == 0) closeStep();
}

void LocalHeartProcessor::endEdit()
{
    if (editDepth > 0 && --editDepth == 0) closeStep();
}

void LocalHeartProcessor::closeStep()
{
    if (openStep.empty()) return;
    undoSteps.push_back (std::move (openStep));
    openStep.clear();
    if (undoSteps.size() > 200) undoSteps.erase (undoSteps.begin());
}

void LocalHeartProcessor::record (const juce::String& key, const juce::var& undoOp, const juce::var& redoOp)
{
    if (applyingUndo) return;
    redoSteps.clear();
    for (auto& c : openStep)
        if (c.key == key) { c.redoOp = redoOp; return; }   // même élément dans la même étape : on garde l'état de départ
    openStep.push_back ({ key, undoOp, redoOp });
    if (editDepth == 0)
        juce::MessageManager::callAsync ([safe = juce::WeakReference<LocalHeartProcessor> (this)]
        {
            if (safe != nullptr && safe->editDepth == 0) safe->closeStep();
        });
}

bool LocalHeartProcessor::undo()
{
    closeStep();
    if (undoSteps.empty()) return false;
    auto step = std::move (undoSteps.back());
    undoSteps.pop_back();
    const juce::ScopedValueSetter<bool> g (applyingUndo, true);
    for (auto it = step.rbegin(); it != step.rend(); ++it) session->submit (it->undoOp);
    redoSteps.push_back (std::move (step));
    sendChangeMessage();
    return true;
}

bool LocalHeartProcessor::redo()
{
    closeStep();
    if (redoSteps.empty()) return false;
    auto step = std::move (redoSteps.back());
    redoSteps.pop_back();
    const juce::ScopedValueSetter<bool> g (applyingUndo, true);
    for (auto& c : step) session->submit (c.redoOp);
    undoSteps.push_back (std::move (step));
    sendChangeMessage();
    return true;
}

void LocalHeartProcessor::setClip (const lh::Clip& c)
{
    auto mk = [] (const lh::Clip* clip, const juce::String& id)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("type", clip != nullptr ? "clip_set" : "clip_del");
        if (clip != nullptr) o->setProperty ("clip", clip->toVar());
        else o->setProperty ("id", id);
        return juce::var (o);
    };
    auto& clips = session->getClips();
    auto it = clips.find (c.id);
    record ("C|" + c.id, mk (it != clips.end() ? &it->second : nullptr, c.id), mk (&c, c.id));
    session->setClip (c);
}

void LocalHeartProcessor::deleteClip (const juce::String& id)
{
    auto& clips = session->getClips();
    auto it = clips.find (id);
    if (it == clips.end()) return;
    auto* u = new juce::DynamicObject(); u->setProperty ("type", "clip_set"); u->setProperty ("clip", it->second.toVar());
    auto* r = new juce::DynamicObject(); r->setProperty ("type", "clip_del"); r->setProperty ("id", id);
    record ("C|" + id, juce::var (u), juce::var (r));
    session->deleteClip (id);
}

void LocalHeartProcessor::takeRecorded()
{
    const int ready = recFifo.getNumReady();
    if (ready == 0) return;
    const auto rd = recFifo.read (ready);
    std::vector<RecEv> evs;
    for (int i = 0; i < rd.blockSize1; ++i) evs.push_back (recBuf[(size_t) (rd.startIndex1 + i)]);
    for (int i = 0; i < rd.blockSize2; ++i) evs.push_back (recBuf[(size_t) (rd.startIndex2 + i)]);

    // Position dans le pattern : en mode Song, dans le clip du pattern en cours sous la tête de lecture
    auto where = [this] (double ppq, double& beat)
    {
        if (! session->isSongMode())
        {
            const double L = session->patternLength (session->getCurrentPattern());
            beat = regionOn ? regionStart + std::fmod (ppq, regionLen) : std::fmod (ppq, L);
            return true;
        }
        const double S = session->songLength();
        const double pos = regionOn ? regionStart + std::fmod (ppq, regionLen) : std::fmod (ppq, S);
        for (auto& [id, c] : session->getClips())
            if (c.pat == session->getCurrentPattern() && pos >= c.start && pos < c.start + c.len)
            {
                beat = pos - c.start + c.offset;
                return true;
            }
        return false;
    };

    for (auto& e : evs)
    {
        double b = 0.0;
        if (! where (e.beat, b)) continue;
        if (e.on) { recHeld[e.pitch] = { b, e.vel }; continue; }
        auto it = recHeld.find (e.pitch);
        if (it == recHeld.end()) continue;
        lh::Note n;
        n.id = session->newId();
        n.by = session->getMyId();
        n.pitch = e.pitch;
        n.start = it->second.first;
        n.vel = juce::jlimit (1, 127, it->second.second);
        n.len = b > n.start ? b - n.start : 0.25;
        n.len = juce::jmax (1.0 / 32.0, n.len);
        recHeld.erase (it);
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

void LocalHeartProcessor::setChannelOf (const juce::String& track, float vol, float pan, float pitch, juce::int64 colour)
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("type", "chan_set");
    o->setProperty ("track", track);
    o->setProperty ("vol", vol);
    o->setProperty ("pan", pan);
    o->setProperty ("pitch", pitch);
    if (colour >= 0) o->setProperty ("col", colour);
    session->submit (juce::var (o));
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

void LocalHeartProcessor::setNote (const lh::Note& note)
{
    auto n = note;
    auto& notes = getTrack().notes;
    auto it = notes.find (n.id);
    if (it == notes.end()) n.pat = session->getCurrentPattern();   // nouvelle note : dans le pattern en cours
    else n.pat = it->second.pat;

    auto mk = [this] (const lh::Note* x, const juce::String& id)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("type", x != nullptr ? "note_set" : "note_del");
        o->setProperty ("track", trackId);
        if (x != nullptr) o->setProperty ("note", x->toVar());
        else o->setProperty ("id", id);
        return juce::var (o);
    };
    record ("n|" + trackId + "|" + n.id, mk (it != notes.end() ? &it->second : nullptr, n.id), mk (&n, n.id));
    session->submit (mk (&n, n.id));
}

void LocalHeartProcessor::deleteNote (const juce::String& noteId)
{
    auto& notes = getTrack().notes;
    auto it = notes.find (noteId);
    if (it == notes.end()) return;
    auto* u = new juce::DynamicObject();
    u->setProperty ("type", "note_set"); u->setProperty ("track", trackId); u->setProperty ("note", it->second.toVar());
    auto* o = new juce::DynamicObject();
    o->setProperty ("type", "note_del");
    o->setProperty ("track", trackId);
    o->setProperty ("id", noteId);
    record ("n|" + trackId + "|" + noteId, juce::var (u), juce::var (o));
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

void LocalHeartProcessor::sendLiveNow()
{
    sendMidiLive();
    sendTransportLive();
    for (auto& e : engines) e->sendStream();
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
    // Le retard ajouté suit les à-coups réels du réseau (avant : 45 ms pour tout le monde). Une note cliquée seule part de suite.
    c.jitter = juce::jlimit (4.0, 120.0, juce::jmax (now - sent - c.offset, c.jitter * 0.98));
    const double delay = d.hasProperty ("hit") ? 0.0 : juce::jlimit (0.0, 400.0, sent + c.offset + c.jitter * 1.15 - now);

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
    if (audioIn != nullptr)
        if (lh::AudioInput::Take t; audioIn->poll (t))
        {
            // Lecture arrêtée : REC s'éteint, la prochaine lecture fait écouter la prise au lieu d'en refaire une
            if (! isPlaying() && session->isRecording()) stopRec();
            placeTake (t);
        }
    if (auditionPitch >= 0 && now >= auditionEnd) auditionPitch = -1;

    syncEngines();
    if (session->isSongMode() != lastSongMode)
    {
        lastSongMode = session->isSongMode();                  // pattern <-> song : la boucle ne veut plus rien dire
        if (regionOn) setRegion (regionStart, regionLen, false);
    }
    // Une note d'une autre piste allonge le pattern : toutes les pistes bouclent sur la nouvelle longueur
    if (const double L = playLength(); std::abs (L - lastPlayLength) > 1.0e-9)
    {
        lastPlayLength = L;
        for (auto& e : engines) e->trackChanged ({ lh::ChangeKind::song });
    }
    takeRecorded();

    // Tempo changé dans FL (champ tempo de FL) : localHeart le prend, et la room avec.
    // Le sens inverse (tempo changé dans localHeart -> FL) passe par le script FL (FlBridge).
    if (session->isMainInstance (this) && hostBpmKnown.load() && lh::FlBridge::option ("flTempo"))
    {
        const double hb = hostBpm.load();
        if (lastHostBpm <= 0.0) lastHostBpm = hb;
        else if (std::abs (hb - lastHostBpm) > 1.0e-3)
        {
            lastHostBpm = hb;
            // FL vient d'appliquer un tempo que localHeart lui a demandé : ce n'est pas un réglage de l'utilisateur
            if (! flBridge->sentRecently (hb) && std::abs (hb - getTempo()) > 1.0e-3 && hb >= 20.0 && hb <= 999.0)
                session->setSharedBpm (hb);
        }
    }

    // Le salon n'a pas encore de tempo : on lui donne celui de notre FL
    if (session->getStatus() == lh::Session::Status::online && session->getSharedBpm() <= 0.0 && bpmNow.load() > 0.0)
        session->setSharedBpm (bpmNow.load());

    // Piste qui a son channel dans FL (même nom) : c'est FL qui la joue pendant sa lecture
    const bool flPlays = lh::FlBridge::option ("flPlays");
    for (auto& e : engines) e->flLinked = flPlays && flBridge->isLinked (e->getTrackId());
    for (auto& e : engines) e->tick();
    mixer->tick();

    sendLiveNow();
    // Quelqu'un écoute : notes et son partent 100 fois par seconde au lieu de 30
    if (const bool fast = session->someoneListening(); fast != liveFlush.isTimerRunning())
        fast ? liveFlush.startTimer (10) : liveFlush.stopTimer();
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
    o->setProperty ("song", session->songToVar());              // patterns + playlist
    if (session->isMainInstance (this))
    {
        auto mx = session->mixerToVar();
        mixer->captureStates (mx);
        o->setProperty ("mixer", mx);                           // mixer (inserts, envois, effets)
    }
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
    // Patterns et playlist : seulement si la session n'en a pas déjà (la room a la priorité)
    if (auto song = v.getProperty ("song", juce::var()); song.isObject() && session->isSongEmpty())
        session->loadSong (song);
    if (auto mx = v.getProperty ("mixer", juce::var()); mx.isObject() && session->isMixerEmpty())
        session->loadMixer (mx);
    tracksChanged();
}

//==============================================================================
// Projet .lh4 : toutes les pistes (notes, plugins et leurs réglages), patterns, playlist, tempo
juce::var LocalHeartProcessor::projectToVar()
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("format", "localHeart-project");
    o->setProperty ("version", 1);
    o->setProperty ("bpm", getTempo());
    o->setProperty ("savedBy", session->getName());
    o->setProperty ("savedAt", juce::Time::getCurrentTime().toISO8601 (true));
    juce::Array<juce::var> tracks, muted;
    for (auto& [id, t] : session->getTracks())
    {
        if (! t.hasContent()) continue;
        lh::Track copy = t;
        for (auto& e : engines)                       // réglages des plugins ouverts chez nous
            if (e->track().id == id) e->captureStates (copy);
        tracks.add (copy.toVar());
    }
    for (auto& m : session->getMuted()) muted.add (m);
    o->setProperty ("tracks", tracks);
    o->setProperty ("muted", muted);
    o->setProperty ("song", session->songToVar());
    auto mx = session->mixerToVar();
    mixer->captureStates (mx);
    o->setProperty ("mixer", mx);
    return juce::var (o);
}

juce::StringArray LocalHeartProcessor::samplesUsedIn (const juce::var& project)
{
    juce::StringArray ids;
    auto scanSlot = [&] (const juce::var& plugin, const juce::String& state)
    {
        if (plugin.getProperty ("format", "").toString() != lh::builtin::formatName) return;
        const auto id = lh::builtin::sampleOfState (state);
        if (id.isNotEmpty()) ids.addIfNotAlreadyThere (id);
    };
    if (auto* arr = project.getProperty ("tracks", juce::var()).getArray())
        for (auto& tv : *arr)
        {
            const auto t = lh::Track::fromVar (tv);
            for (auto& s : t.slots) if (s.used) scanSlot (s.plugin, s.state);
        }
    if (auto* clips = project.getProperty ("song", juce::var()).getProperty ("clips", juce::var()).getDynamicObject())
        for (auto& c : clips->getProperties())
            if (const auto a = c.value.getProperty ("audio", "").toString(); a.isNotEmpty()) ids.addIfNotAlreadyThere (a);
    return ids;
}

juce::File LocalHeartProcessor::samplesFolderFor (const juce::File& project)
{
    return project.getSiblingFile (project.getFileNameWithoutExtension() + " - samples");
}

bool LocalHeartProcessor::saveProject (const juce::File& f)
{
    const auto json = juce::JSON::toString (projectToVar(), false);
    f.getParentDirectory().createDirectory();
    juce::TemporaryFile tmp (f);
    if (! tmp.getFile().replaceWithText (json, false, false, "\n")) return false;
    if (! tmp.overwriteTargetFileWithTemporary()) return false;
    // Les samples du projet sont copiés à côté : le projet s'ouvre aussi sur un autre ordinateur
    const auto ids = samplesUsedIn (juce::JSON::parse (json));
    if (! ids.isEmpty())
    {
        const auto dir = samplesFolderFor (f);
        dir.createDirectory();
        auto& store = session->getSamples();
        for (auto& id : ids)
            if (store.hasFile (id) && ! dir.getChildFile (id).existsAsFile())
                store.fileFor (id).copyFileTo (dir.getChildFile (id));
    }
    projectFile = f;
    sendChangeMessage();
    return true;
}

juce::String LocalHeartProcessor::loadProject (const juce::File& f)
{
    const auto v = juce::JSON::parse (f.loadFileAsString());
    if (v.getProperty ("format", "").toString() != "localHeart-project") return juce::String::fromUTF8 ("Ce fichier n'est pas un projet localHeart (.lh4).");
    auto* arr = v.getProperty ("tracks", juce::var()).getArray();
    if (arr == nullptr) return juce::String::fromUTF8 ("Projet abîmé : pas de pistes.");

    // Samples : ceux qu'on n'a pas sont pris dans le dossier à côté du projet
    {
        auto& store = session->getSamples();
        const auto dir = samplesFolderFor (f);
        for (auto& id : samplesUsedIn (v))
            if (! store.hasFile (id) && dir.getChildFile (id).existsAsFile())
            {
                juce::String err;
                store.addFile (dir.getChildFile (id), err);
            }
    }
    // Le projet remplace celui de la room (pour tout le monde)
    session->loadSong (v.getProperty ("song", juce::var()));
    session->loadMixer (v.getProperty ("mixer", juce::var()));
    juce::StringArray keep;
    for (auto& tv : *arr) keep.add (tv.getProperty ("id", "").toString());
    juce::StringArray existing;
    for (auto& [id, t] : session->getTracks()) existing.add (id);
    for (auto& id : existing) session->deleteTrack (id);
    juce::StringArray missing;
    for (auto& tv : *arr)
    {
        auto t = lh::Track::fromVar (tv);
        if (t.id.isEmpty()) continue;
        session->publishTrack (t);
        for (auto& sl : t.slots)
            if (sl.used)
            {
                juce::PluginDescription d;
                if (! library->findMatch (sl.plugin, d)) missing.addIfNotAlreadyThere (sl.pluginName());
            }
    }
    if (auto* m = v.getProperty ("muted", juce::var()).getArray())
        for (auto& id : *m) session->setMuted (id.toString(), true);
    if (const double bpm = (double) v.getProperty ("bpm", 0.0); bpm >= 20.0 && session->getStatus() == lh::Session::Status::online)
        session->setSharedBpm (bpm);
    if (! keep.isEmpty() && ! keep.contains (trackId)) openTrack (keep[0]);
    projectFile = f;
    tracksChanged();
    sendChangeMessage();
    if (! missing.isEmpty())
        return juce::String::fromUTF8 ("Projet ouvert. Plugins absents chez toi (le son viendra d'un autre participant s'il les a) : ")
               + missing.joinIntoString (", ");
    return {};
}

void LocalHeartProcessor::newProject()
{
    juce::StringArray existing;
    for (auto& [id, t] : session->getTracks()) existing.add (id);
    for (auto& id : existing) session->deleteTrack (id);
    auto* empty = new juce::DynamicObject();
    session->loadSong (juce::var (empty));
    session->loadMixer (juce::var (new juce::DynamicObject()));
    projectFile = juce::File();
    openTrack ("Piste 1");
    tracksChanged();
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
