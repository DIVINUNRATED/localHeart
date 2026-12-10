// Ce qu'on fait entrer dans le projet depuis le Browser ou le Finder : instruments, samples,
// sons longs (clips audio de la playlist), et l'écoute d'un fichier avant de le prendre.
#include "PluginProcessor.h"
#include "BuiltinFx.h"
#include "SampleStore.h"

namespace
{
juce::AudioFormatManager& formats()
{
    // Initialisé une seule fois, même si deux threads arrivent en même temps
    static juce::AudioFormatManager& fm = [] () -> juce::AudioFormatManager&
    {
        static juce::AudioFormatManager m;
        m.registerBasicFormats();
        return m;
    }();
    return fm;
}
} // namespace

juce::String LocalHeartProcessor::newTrackName (const juce::String& base) const
{
    auto b = base.trim().substring (0, 40);
    if (b.isEmpty()) b = "Piste";
    auto taken = [this] (const juce::String& n) { auto* t = session->getTrack (n); return t != nullptr && (t->hasContent() || n == trackId); };
    if (! taken (b)) return b;
    for (int i = 2; i < 1000; ++i)
        if (! taken (b + " " + juce::String (i))) return b + " " + juce::String (i);
    return b + " " + juce::String (juce::Random::getSystemRandom().nextInt (100000));
}

juce::String LocalHeartProcessor::addInstrumentTrack (const juce::PluginDescription& d)
{
    const auto name = newTrackName (d.name);
    openTrack (name);
    addPlugin (d);
    return name;
}

juce::String LocalHeartProcessor::addSampleTrack (const juce::File& file, juce::String& error)
{
    const auto id = session->getSamples().addFile (file, error);
    if (id.isEmpty()) return {};
    const auto name = newTrackName (file.getFileNameWithoutExtension());
    openTrack (name);
    auto t = getTrack();
    const int slot = t.nextFreeSlot();
    if (slot < 0) { error = juce::String::fromUTF8 ("Le rack de la piste est plein."); return {}; }
    auto& s = t.slots[(size_t) slot];
    s.used = true;
    s.plugin = lh::PluginLibrary::describe (lh::builtin::describe (*lh::builtin::find ("sampler")));
    s.state = lh::builtin::samplerStateFor (id, 60, true);     // comme dans FL : le son entier, même sur un pas court
    s.by = session->getMyId();
    session->publishTrack (t);
    tracksChanged();
    return name;
}

bool LocalHeartProcessor::setTrackSample (const juce::String& track, const juce::File& file, juce::String& error)
{
    auto* t = session->getTrack (track);
    if (t == nullptr) return false;
    for (int i = 0; i < lh::kNumSlots; ++i)
    {
        const auto& s = t->slots[(size_t) i];
        if (! s.used || s.plugin.getProperty ("format", "").toString() != lh::builtin::formatName
            || s.plugin.getProperty ("file", "").toString() != "lh:sampler") continue;
        const auto id = session->getSamples().addFile (file, error);
        if (id.isEmpty()) return false;
        auto copy = *t;
        copy.slots[(size_t) i].state = lh::builtin::samplerStateFor (id, 60, true);
        session->publishTrack (copy);
        tracksChanged();
        return true;
    }
    return false;
}

double LocalHeartProcessor::fileBeats (const juce::File& f) const
{
    std::unique_ptr<juce::AudioFormatReader> r (formats().createReaderFor (f));
    if (r == nullptr || r->sampleRate <= 0.0) return 0.0;
    return (double) r->lengthInSamples / r->sampleRate * getTempo() / 60.0;
}

juce::String LocalHeartProcessor::addAudioClip (const juce::File& file, int lane, double beat, juce::String& error)
{
    const double beats = fileBeats (file);
    if (beats <= 0.0) { error = juce::String::fromUTF8 ("Fichier audio illisible."); return {}; }
    beginEdit();
    const auto track = addSampleTrack (file, error);
    if (track.isEmpty()) { endEdit(); return {}; }
    // Un pattern qui joue le son en entier, posé dans la playlist
    const auto pat = session->addPattern();
    if (auto* p = session->findPattern (pat))
    {
        auto q = *p;
        q.name = track;
        session->setPattern (q);
    }
    session->setCurrentPattern (pat);
    lh::Note n;
    n.id = session->newId();
    n.pitch = 60;
    n.start = 0.0;
    n.len = beats;
    n.vel = 100;
    n.by = session->getMyId();
    setNote (n);
    lh::Clip c;
    c.id = session->newId();
    c.pat = pat;
    c.lane = juce::jlimit (0, 499, lane);
    c.start = juce::jmax (0.0, beat);
    c.len = juce::jmax (beats, session->patternLength (pat));
    c.by = session->getMyId();
    setClip (c);
    endEdit();
    return pat;
}

//==============================================================================
void LocalHeartProcessor::previewFile (const juce::File& f)
{
    if (f == previewPath && isPreviewing()) { stopPreview(); return; }
    stopPreview();
    previewPath = f;
    const int gen = ++previewGen;
    const double maxSec = 45.0;
    juce::WeakReference<LocalHeartProcessor> weak (this);
    previewPool.addJob ([weak, f, gen, maxSec]
    {
        auto p = std::make_shared<Preview>();
        if (std::unique_ptr<juce::AudioFormatReader> r (formats().createReaderFor (f)); r != nullptr && r->sampleRate > 0.0)
        {
            const auto len = (int) juce::jmin ((juce::int64) (maxSec * r->sampleRate), r->lengthInSamples);
            p->audio.setSize (2, juce::jmax (1, len));
            r->read (&p->audio, 0, len, 0, true, true);
            p->rate = r->sampleRate;
        }
        else return;
        juce::MessageManager::callAsync ([weak, p, gen]
        {
            auto* self = weak.get();
            if (self == nullptr || gen != self->previewGen.load()) return;
            const juce::SpinLock::ScopedLockType sl (self->previewLock);
            self->preview = p;
            self->previewPos = 0.0;
            self->previewDone = false;
        });
    });
}

void LocalHeartProcessor::stopPreview()
{
    ++previewGen;
    std::shared_ptr<Preview> old;
    {
        const juce::SpinLock::ScopedLockType sl (previewLock);
        old = std::move (preview);
        preview.reset();
    }
    previewPath = juce::File();
}

bool LocalHeartProcessor::isPreviewing() const
{
    return preview != nullptr && ! previewDone.load();
}

void LocalHeartProcessor::renderPreview (juce::AudioBuffer<float>& buffer, int n)
{
    const juce::SpinLock::ScopedTryLockType tl (previewLock);
    if (! tl.isLocked() || preview == nullptr || previewDone.load()) return;
    const auto& a = preview->audio;
    const int len = a.getNumSamples();
    const double step = preview->rate / juce::jmax (1.0, currentSampleRate);
    auto* l = a.getReadPointer (0);
    auto* r = a.getReadPointer (juce::jmin (1, a.getNumChannels() - 1));
    auto* ol = buffer.getWritePointer (0);
    auto* orr = buffer.getWritePointer (1);
    for (int i = 0; i < n; ++i)
    {
        const int i0 = (int) previewPos;
        if (i0 + 1 >= len) { previewDone = true; break; }
        const float fr = (float) (previewPos - i0);
        ol[i] += 0.8f * (l[i0] + fr * (l[i0 + 1] - l[i0]));
        orr[i] += 0.8f * (r[i0] + fr * (r[i0 + 1] - r[i0]));
        previewPos += step;
    }
}
