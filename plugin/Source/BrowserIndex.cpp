#include "BrowserIndex.h"
#include <juce_gui_extra/juce_gui_extra.h>
#include "Theme.h"

namespace lh
{
namespace
{
    constexpr int maxFiles = 40000, maxDepth = 7;

    bool looksLikeKit (const juce::String& name)
    {
        const auto n = name.toLowerCase();
        for (auto* w : { "kit", "drum", "perc", "kick", "snare", "hat", "clap", "808", "909", "batterie" })
            if (n.contains (w)) return true;
        return false;
    }
}

BrowserIndex::BrowserIndex() : juce::Thread ("localHeart browser")
{
    juce::SharedResourcePointer<UiSettings> ui;
    const auto saved = juce::StringArray::fromLines (ui->getString ("browserFolders"));
    for (auto& s : saved)
        if (s.trim().isNotEmpty()) roots.add (juce::File (s.trim()));
    if (roots.isEmpty()) roots = defaultRoots();
    data = std::make_shared<Data>();
    if (juce::SystemStats::getEnvironmentVariable ("LOCALHEART_BROWSER", {}).isNotEmpty())
        roots = { juce::File (juce::SystemStats::getEnvironmentVariable ("LOCALHEART_BROWSER", {})) };
    startThread (juce::Thread::Priority::low);
}

BrowserIndex::~BrowserIndex()
{
    stopThread (4000);
}

juce::Array<juce::File> BrowserIndex::defaultRoots()
{
    juce::Array<juce::File> r;
    auto add = [&] (const juce::File& f) { if (f.isDirectory()) r.addIfNotAlreadyThere (f); };
    const auto docs = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    add (docs.getChildFile ("localHeart"));
   #if JUCE_MAC
    add (juce::File ("/Applications/FL Studio 2026.app/Contents/Resources/FL/Data/Patches/Packs"));
    add (juce::File ("/Applications/FL Studio 2025.app/Contents/Resources/FL/Data/Patches/Packs"));
    add (juce::File ("/Applications/FL Studio 2024.app/Contents/Resources/FL/Data/Patches/Packs"));
   #elif JUCE_WINDOWS
    for (auto* v : { "FL Studio 2026", "FL Studio 2025", "FL Studio 2024", "FL Studio 21" })
        add (juce::File ("C:\\Program Files\\Image-Line").getChildFile (v).getChildFile ("Data\\Patches\\Packs"));
   #endif
    add (docs.getChildFile ("Image-Line").getChildFile ("FL Studio").getChildFile ("Projects"));
    add (juce::File::getSpecialLocation (juce::File::userMusicDirectory));
    add (juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile ("Downloads"));
    return r;
}

juce::Array<juce::File> BrowserIndex::getRoots() const
{
    const juce::ScopedLock sl (lock);
    return roots;
}

void BrowserIndex::setRoots (const juce::Array<juce::File>& r)
{
    {
        const juce::ScopedLock sl (lock);
        roots = r;
    }
    juce::StringArray lines;
    for (auto& f : r) lines.add (f.getFullPathName());
    juce::SharedResourcePointer<UiSettings> ui;
    ui->setQuiet ("browserFolders", lines.joinIntoString ("\n"));
    rescan();
}

void BrowserIndex::rescan()
{
    stopThread (4000);
    startThread (juce::Thread::Priority::low);
}

int BrowserIndex::getNumFiles() const
{
    const juce::ScopedLock sl (lock);
    return data->count;
}

int BrowserIndex::kindOf (const juce::File& f)
{
    const auto ext = f.getFileExtension().toLowerCase();
    if (ext == ".mid" || ext == ".midi") return midi;
    if (ext == ".lh4" || ext == ".flp") return projects;
    if (ext == ".lhfx" || ext == ".fxp" || ext == ".fxb" || ext == ".vstpreset" || ext == ".aupreset" || ext == ".fst") return presets;
    if (ext == ".mp3" || ext == ".m4a" || ext == ".aac" || ext == ".ogg") return audio;
    if (ext == ".wav" || ext == ".aif" || ext == ".aiff" || ext == ".flac")
        return f.getSize() > 2 * 1024 * 1024 ? audio : samples;      // plus de ~10 s : un morceau, pas un son
    return -1;
}

void BrowserIndex::scanDir (const juce::File& root, const juce::File& dir, int depth, Data& d)
{
    if (threadShouldExit() || depth > maxDepth || d.count >= maxFiles) return;
    bool kitAdded = false;
    for (const auto& e : juce::RangedDirectoryIterator (dir, false, "*", juce::File::findFilesAndDirectories | juce::File::ignoreHiddenFiles))
    {
        if (threadShouldExit() || d.count >= maxFiles) return;
        const auto f = e.getFile();
        if (e.isDirectory())
        {
            const auto n = f.getFileName();
            if (n.endsWithIgnoreCase (".app") || n.endsWithIgnoreCase (".vst3") || n.endsWithIgnoreCase (".component") || n == "node_modules"
                || n.startsWith (".") || n.endsWithIgnoreCase (" - samples"))
                continue;
            scanDir (root, f, depth + 1, d);
            continue;
        }
        const int k = kindOf (f);
        if (k < 0) continue;
        d.files[(size_t) k][dir.getFullPathName()].add (f);
        ++d.count;
        for (auto p = dir; ; p = p.getParentDirectory())
        {
            if (! d.dirs[(size_t) k].insert (p.getFullPathName()).second) break;
            if (p == root || p.getParentDirectory() == p) break;
        }
        if (k == samples && ! kitAdded && (looksLikeKit (dir.getFileName()) || looksLikeKit (dir.getParentDirectory().getFileName())) && dir != root)
        {
            d.kits.addIfNotAlreadyThere (dir);
            kitAdded = true;
        }
    }
}

void BrowserIndex::run()
{
    auto d = std::make_shared<Data>();
    for (auto& r : getRoots())
        if (r.isDirectory()) scanDir (r, r, 0, *d);
    if (threadShouldExit()) return;
    for (auto& m : d->files)
        for (auto& [dir, list] : m)
            list.sort();
    d->kits.sort();
    {
        const juce::ScopedLock sl (lock);
        data = d;
    }
    sendChangeMessage();
}

juce::Array<juce::File> BrowserIndex::subFolders (Kind k, const juce::File& dir) const
{
    std::shared_ptr<const Data> d;
    { const juce::ScopedLock sl (lock); d = data; }
    juce::Array<juce::File> out;
    const auto prefix = dir.getFullPathName() + juce::File::getSeparatorString();
    for (auto it = d->dirs[(size_t) k].lower_bound (prefix); it != d->dirs[(size_t) k].end() && it->startsWith (prefix); ++it)
        if (! it->substring (prefix.length()).containsChar (juce::File::getSeparatorChar())) out.add (juce::File (*it));
    return out;
}

juce::Array<juce::File> BrowserIndex::filesIn (Kind k, const juce::File& dir) const
{
    std::shared_ptr<const Data> d;
    { const juce::ScopedLock sl (lock); d = data; }
    auto it = d->files[(size_t) k].find (dir.getFullPathName());
    return it != d->files[(size_t) k].end() ? it->second : juce::Array<juce::File>();
}

bool BrowserIndex::hasAny (Kind k, const juce::File& dir) const
{
    const juce::ScopedLock sl (lock);
    return data->dirs[(size_t) k].count (dir.getFullPathName()) > 0;
}

juce::Array<juce::File> BrowserIndex::drumkits() const
{
    const juce::ScopedLock sl (lock);
    return data->kits;
}

juce::Array<juce::File> BrowserIndex::search (const juce::String& text, int maxResults) const
{
    std::shared_ptr<const Data> d;
    { const juce::ScopedLock sl (lock); d = data; }
    juce::Array<juce::File> out;
    const auto words = juce::StringArray::fromTokens (text.toLowerCase(), " ", {});
    for (auto& m : d->files)
        for (auto& [dir, list] : m)
            for (auto& f : list)
            {
                const auto n = f.getFileName().toLowerCase();
                bool all = true;
                for (auto& w : words) if (w.isNotEmpty() && ! n.contains (w)) { all = false; break; }
                if (all) out.add (f);
                if (out.size() >= maxResults) return out;
            }
    return out;
}

juce::StringArray BrowserIndex::getFavourites() const
{
    juce::SharedResourcePointer<UiSettings> ui;
    auto l = juce::StringArray::fromLines (ui->getString ("browserFavs"));
    l.removeEmptyStrings();
    return l;
}

bool BrowserIndex::isFavourite (const juce::String& key) const { return getFavourites().contains (key); }

void BrowserIndex::toggleFavourite (const juce::String& key)
{
    auto l = getFavourites();
    if (l.contains (key)) l.removeString (key);
    else l.add (key);
    juce::SharedResourcePointer<UiSettings> ui;
    ui->setQuiet ("browserFavs", l.joinIntoString ("\n"));
    sendChangeMessage();
}
} // namespace lh
