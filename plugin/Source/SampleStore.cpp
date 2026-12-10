#include "SampleStore.h"
#include "Session.h"
#include <juce_cryptography/juce_cryptography.h>

namespace lh
{
namespace
{
    juce::File cacheDirectory()
    {
       #if JUCE_MAC
        auto d = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Application Support/localHeart/Samples");
       #else
        auto d = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("localHeart/Samples");
       #endif
        if (const auto env = juce::SystemStats::getEnvironmentVariable ("LOCALHEART_SAMPLES", {}); env.isNotEmpty())
            d = juce::File (env);
        d.createDirectory();
        return d;
    }
}

SampleStore::SampleStore (Session& s) : session (s), dir (cacheDirectory())
{
    formats.registerBasicFormats();
}

SampleStore::~SampleStore()
{
    pool.removeAllJobs (true, 4000);
}

bool SampleStore::isAudioFile (const juce::File& f)
{
    return f.hasFileExtension ("wav;aif;aiff;flac;ogg;mp3;m4a;wma");
}

juce::String SampleStore::validId (const juce::String& id)
{
    const auto hash = id.upToFirstOccurrenceOf (".", false, false);
    const auto ext = id.fromFirstOccurrenceOf (".", false, false);
    if (hash.length() < 16 || hash.length() > 64 || ! hash.containsOnly ("0123456789abcdef")) return {};
    if (ext.length() < 2 || ext.length() > 5 || ! ext.containsOnly ("abcdefghijklmnopqrstuvwxyz0123456789")) return {};
    return id;
}

juce::File SampleStore::fileFor (const juce::String& id) const
{
    return validId (id).isEmpty() ? juce::File() : dir.getChildFile (id);
}

juce::String SampleStore::nameOf (const juce::String& id) const
{
    {
        const juce::ScopedLock sl (lock);
        if (auto it = decoded.find (id); it != decoded.end()) return it->second->name;
    }
    const auto side = dir.getChildFile (id + ".name");
    return side.existsAsFile() ? side.loadFileAsString() : id;
}

juce::String SampleStore::addFile (const juce::File& file, juce::String& error)
{
    if (! file.existsAsFile()) { error = juce::String::fromUTF8 ("Fichier introuvable"); return {}; }
    if (file.getSize() > 64 * 1024 * 1024) { error = juce::String::fromUTF8 ("Fichier trop gros (64 Mo au plus)"); return {}; }
    {
        std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (file));
        if (r == nullptr) { error = juce::String::fromUTF8 ("Format audio non reconnu"); return {}; }
    }
    juce::MemoryBlock mb;
    if (! file.loadFileAsData (mb)) { error = "Lecture impossible"; return {}; }
    const auto ext = file.getFileExtension().substring (1).toLowerCase().retainCharacters ("abcdefghijklmnopqrstuvwxyz0123456789").substring (0, 5);
    const auto id = juce::MD5 (mb).toHexString().substring (0, 32) + "." + (ext.length() >= 2 ? ext : juce::String ("wav"));
    const auto dst = fileFor (id);
    if (! dst.existsAsFile()) dst.replaceWithData (mb.getData(), mb.getSize());
    dir.getChildFile (id + ".name").replaceWithText (file.getFileNameWithoutExtension());
    upload (id);
    startDecode (id);
    return id;
}

std::shared_ptr<const SampleStore::Sample> SampleStore::get (const juce::String& id)
{
    if (validId (id).isEmpty()) return nullptr;
    {
        const juce::ScopedLock sl (lock);
        if (auto it = decoded.find (id); it != decoded.end()) return it->second;
        if (decoding.count (id) > 0 || failed.count (id) > 0) return nullptr;
    }
    if (hasFile (id))
        startDecode (id);
    else if (juce::MessageManager::existsAndIsCurrentThread())
    {
        const juce::ScopedLock sl (lock);
        if (requested.insert (id).second)
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("t", "sample_get");
            o->setProperty ("id", id);
            session.sendMessage (juce::var (o));
        }
    }
    return nullptr;
}

void SampleStore::startDecode (const juce::String& id)
{
    {
        const juce::ScopedLock sl (lock);
        if (decoded.count (id) > 0 || ! decoding.insert (id).second) return;
    }
    const auto file = fileFor (id);
    const auto name = nameOf (id);
    juce::WeakReference<SampleStore> safe (this);
    pool.addJob ([this, safe, file, id, name]
    {
        auto s = std::make_shared<Sample>();
        s->id = id;
        s->name = name;
        bool ok = false;
        {
            juce::AudioFormatManager fm;
            fm.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (file));
            if (r != nullptr && r->lengthInSamples > 0 && r->lengthInSamples < (juce::int64) 48000 * 60 * 20)
            {
                const int n = (int) r->lengthInSamples;
                s->sampleRate = r->sampleRate > 0 ? r->sampleRate : 44100.0;
                s->audio.setSize (2, n);
                r->read (&s->audio, 0, n, 0, true, true);
                if (r->numChannels == 1) s->audio.copyFrom (1, 0, s->audio, 0, 0, n);
                ok = true;
            }
        }
        juce::MessageManager::callAsync ([safe, id, s, ok]
        {
            if (safe == nullptr) return;
            {
                const juce::ScopedLock sl (safe->lock);
                safe->decoding.erase (id);
                if (ok) safe->decoded[id] = s;
                else safe->failed.insert (id);
            }
            {
                const juce::ScopedLock wl (safe->watchLock);
                for (auto& [k, fn] : safe->watchers) fn();
            }
            safe->sendChangeMessage();
        });
    });
}

void SampleStore::upload (const juce::String& id)
{
    juce::MemoryBlock mb;
    if (! fileFor (id).loadFileAsData (mb)) return;
    auto* h = new juce::DynamicObject();
    h->setProperty ("t", "sample_put");
    h->setProperty ("id", id);
    h->setProperty ("name", nameOf (id));
    session.sendBinary (juce::var (h), mb.getData(), mb.getSize());
}

void SampleStore::received (const juce::var& header, const char* data, size_t bytes)
{
    const auto id = validId (header.getProperty ("id", "").toString());
    if (id.isEmpty() || bytes == 0) return;
    // le contenu doit correspondre à son empreinte
    if (juce::MD5 (data, bytes).toHexString().substring (0, 32) != id.upToFirstOccurrenceOf (".", false, false)) return;
    fileFor (id).replaceWithData (data, bytes);
    dir.getChildFile (id + ".name").replaceWithText (header.getProperty ("name", id).toString());
    {
        const juce::ScopedLock sl (lock);
        requested.erase (id);
        failed.erase (id);
    }
    startDecode (id);
}

void SampleStore::wanted (const juce::String& id)
{
    if (hasFile (validId (id))) upload (id);
}

int SampleStore::watch (std::function<void()> fn)
{
    const juce::ScopedLock wl (watchLock);
    watchers[nextWatch] = std::move (fn);
    return nextWatch++;
}

void SampleStore::unwatch (int token)
{
    const juce::ScopedLock wl (watchLock);
    watchers.erase (token);
}

void SampleStore::online()
{
    std::set<juce::String> again;
    {
        const juce::ScopedLock sl (lock);
        again = std::exchange (requested, {});
    }
    for (auto& id : again) get (id);
}
} // namespace lh
