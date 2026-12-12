#include "FlBridge.h"
#include "PluginProcessor.h"
#include "Theme.h"
#include "BinaryData.h"

namespace lh
{
namespace
{
    // Le script lit le fichier sans préciser d'encodage (FL ne le permet pas) : on n'écrit que de l'ASCII
    juce::String asciiJson (const juce::var& v)
    {
        const auto s = juce::JSON::toString (v, true);
        juce::String out;
        out.preallocateBytes (s.getNumBytesAsUTF8() + 16);
        for (auto p = s.getCharPointer(); ! p.isEmpty(); )
        {
            const auto c = p.getAndAdvance();
            if (c < 128) { out += (juce::juce_wchar) c; continue; }
            auto hex = [&] (unsigned int u) { out << "\\u" << juce::String::toHexString ((int) u).paddedLeft ('0', 4); };
            if (c > 0xffff) { const auto x = (unsigned int) c - 0x10000; hex (0xd800 + (x >> 10)); hex (0xdc00 + (x & 0x3ff)); }
            else hex ((unsigned int) c);
        }
        return out;
    }

    int rgb (juce::Colour c) { return (int) (c.getARGB() & 0xffffff); }
}

FlBridge::FlBridge (LocalHeartProcessor& p) : proc (p)
{
    startTimer (250);
}

FlBridge::~FlBridge()
{
    stopTimer();
}

juce::File FlBridge::folder()
{
    const auto env = juce::SystemStats::getEnvironmentVariable ("LOCALHEART_FL_DIR", {});
    if (env.isNotEmpty()) return juce::File (env);
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
               .getChildFile ("Image-Line").getChildFile ("FL Studio").getChildFile ("Settings")
               .getChildFile ("Hardware").getChildFile ("localHeart");
}

bool FlBridge::option (const char* key)
{
    juce::SharedResourcePointer<UiSettings> ui;
    if (juce::StringRef (key) == juce::StringRef ("flLink"))
    {
        static const bool used = folder().getChildFile ("from-fl.json").existsAsFile();
        return ui->getBool (key, used);
    }
    return ui->getBool (key, true);
}

void FlBridge::removeUnused()
{
    // Versions d'avant : le script était posé d'office dans FL. S'il n'a jamais servi, on retire nos deux fichiers.
    const auto dir = folder();
    if (! dir.isDirectory() || dir.getChildFile ("from-fl.json").existsAsFile()) return;
    dir.getChildFile ("device_localHeart.py").deleteFile();
    dir.getChildFile ("to-fl.json").deleteFile();
    if (dir.getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 0) dir.deleteFile();
}

bool FlBridge::installScript()
{
    const auto dir = folder();
    // FL jamais lancé ici (pas de dossier de réglages) : rien à faire
    if (juce::SystemStats::getEnvironmentVariable ("LOCALHEART_FL_DIR", {}).isEmpty()
        && ! dir.getParentDirectory().getParentDirectory().isDirectory())
        return false;
    if (! dir.createDirectory()) return false;
    auto path = dir.getFullPathName().replaceCharacter ('\\', '/');
    path = path.replace ("\"", "\\\"");
    const auto script = juce::String::fromUTF8 (BinaryData::device_localHeart_py, BinaryData::device_localHeart_pySize)
                            .replace ("@@FOLDER@@", path);
    const auto file = dir.getChildFile ("device_localHeart.py");
    if (file.loadFileAsString() == script) return true;
    return file.replaceWithText (script, false, false, "\n");
}

void FlBridge::openPort()
{
   #if JUCE_MAC
    if (port == nullptr) port = juce::MidiOutput::createNewDevice ("localHeart");
   #endif
}

juce::String FlBridge::buildWanted (juce::var& out) const
{
    auto& s = proc.getSession();
    auto* o = new juce::DynamicObject();
    out = juce::var (o);
    o->setProperty ("version", 1);
    o->setProperty ("bpm", proc.getTempo());
    o->setProperty ("tempoOn", option ("flTempo"));
    o->setProperty ("patternsOn", option ("flPatterns"));
    o->setProperty ("stepsOn", option ("flSteps"));

    const auto list = s.patternList();
    juce::Array<juce::var> pats;
    std::map<juce::String, int> number;
    for (int i = 0; i < (int) list.size(); ++i)
    {
        auto* p = list[(size_t) i];
        number[p->id] = i + 1;
        auto* po = new juce::DynamicObject();
        po->setProperty ("name", p->name);
        po->setProperty ("color", rgb (s.patternColour (p->id)));
        po->setProperty ("beats", (int) std::ceil (s.patternLength (p->id) - 1.0e-6));
        pats.add (juce::var (po));
        if (p->id == s.getCurrentPattern()) o->setProperty ("current", i + 1);
    }
    o->setProperty ("patterns", pats);

    // Les notes de chaque piste en pas de 1/16, pattern par pattern : [pas, hauteur, vélocité]
    juce::Array<juce::var> tracks;
    for (auto& [id, t] : s.getTracks())
    {
        if (! t.hasContent()) continue;
        auto* to = new juce::DynamicObject();
        auto* steps = new juce::DynamicObject();
        auto* lens = new juce::DynamicObject();
        for (auto* p : list)
        {
            const int len = juce::jlimit (16, 1024, (int) std::round (s.patternLength (p->id) * 4.0));
            std::map<int, std::array<int, 2>> on;
            for (auto& [nid, n] : t.notes)
            {
                if (n.pat != p->id) continue;
                const int st = (int) std::round (n.start * 4.0);
                if (st < 0 || st >= len) continue;
                on[st] = { n.pitch, n.vel };
            }
            juce::Array<juce::var> arr;
            for (auto& [st, pv] : on) arr.add (juce::Array<juce::var> { st, pv[0], pv[1] });
            const auto key = juce::String (number[p->id]);
            steps->setProperty (key, arr);
            lens->setProperty (key, len);
        }
        to->setProperty ("name", id);
        to->setProperty ("steps", juce::var (steps));
        to->setProperty ("len", juce::var (lens));
        tracks.add (juce::var (to));
    }
    o->setProperty ("tracks", tracks);
    return asciiJson (out);
}

juce::var FlBridge::wanted() const
{
    juce::var v;
    buildWanted (v);
    return v;
}

void FlBridge::syncNow()
{
    timerCallback();
}

void FlBridge::timerCallback()
{
    // Un seul plugin parle à FL : celui qui mène (le premier ouvert)
    active = proc.getSession().isMainInstance (&proc) && option ("flLink");
    {
        const juce::ScopedLock sl (lock);
        status.enabled = option ("flLink");
    }
    if (! active)
    {
        port.reset();
        lastBody.clear();
        {
            const juce::ScopedLock sl (lock);
            status.alive = false;
            linkedLower.clear();
        }
        if (! std::exchange (cleaned, true) && ! option ("flLink") && proc.getSession().isMainInstance (&proc)) removeUnused();
        return;
    }
    cleaned = false;
    if (! installScript())
    {
        const juce::ScopedLock sl (lock);
        status.flFound = false;
        return;
    }
    openPort();
    readStatus();

    // FL a changé de tempo (réglé dans FL) : localHeart suit
    {
        double flTempo = 0.0;
        bool caughtUp = false;
        {
            const juce::ScopedLock sl (lock);
            flTempo = status.alive ? status.flTempo : 0.0;
            caughtUp = status.applied == seq;
        }
        if (caughtUp && flTempo > 10.0 && lastSentBpm > 0.0 && std::abs (flTempo - lastSentBpm) > 1.0e-3
            && option ("flTempo") && std::abs (flTempo - proc.getTempo()) > 1.0e-3)
        {
            proc.getSession().setSharedBpm (flTempo);
            lastSentBpm = flTempo;
        }
    }

    juce::var v;
    auto body = buildWanted (v);
    if (body != lastBody)
    {
        lastBody = body;
        ++seq;
        lastSentBpm = proc.getTempo();
        {
            const auto now = juce::Time::getMillisecondCounter();
            sentTempos.erase (std::remove_if (sentTempos.begin(), sentTempos.end(),
                                              [now] (const auto& e) { return now - e.second > 8000; }), sentTempos.end());
            sentTempos.push_back ({ lastSentBpm, now });
        }
        v.getDynamicObject()->setProperty ("seq", seq);
        const auto dir = folder();
        const auto tmp = dir.getChildFile ("to-fl.tmp");
        if (tmp.replaceWithText (asciiJson (v), false, false, "\n"))
            tmp.moveFileTo (dir.getChildFile ("to-fl.json"));
        const juce::ScopedLock sl (lock);
        status.sent = seq;
    }
}

void FlBridge::readStatus()
{
    const auto f = folder().getChildFile ("from-fl.json");
    const auto j = juce::JSON::parse (f.loadFileAsString());
    const juce::ScopedLock sl (lock);
    status.flFound = true;
    status.scriptInstalled = folder().getChildFile ("device_localHeart.py").existsAsFile();
   #if JUCE_MAC
    status.portOpen = port != nullptr;
   #else
    status.portOpen = false;
    for (auto& d : juce::MidiInput::getAvailableDevices())
        if (d.name.containsIgnoreCase ("localHeart")) status.portOpen = true;
   #endif
    if (! j.isObject()) { status.alive = false; return; }
    const double t = (double) j.getProperty ("time", 0.0);
    status.secondsSinceSeen = (double) juce::Time::currentTimeMillis() / 1000.0 - t;
    status.alive = t > 0.0 && status.secondsSinceSeen < 5.0;
    status.flTempo = (double) j.getProperty ("tempo", 0.0);
    status.applied = (int) j.getProperty ("applied", -1);
    status.flPattern = (int) j.getProperty ("pattern", 0);
    status.flPatternCount = (int) j.getProperty ("patternCount", 0);
    status.channels.clear();
    status.linked.clear();
    status.errors.clear();
    if (auto* a = j.getProperty ("channels", {}).getArray()) for (auto& x : *a) status.channels.add (x.toString());
    if (auto* a = j.getProperty ("errors", {}).getArray()) for (auto& x : *a) status.errors.add (x.toString());
    linkedLower.clear();
    if (status.alive)
        if (auto* a = j.getProperty ("linked", {}).getArray())
            for (auto& x : *a) { status.linked.add (x.toString()); linkedLower.insert (x.toString().toLowerCase()); }
}

FlBridge::Status FlBridge::getStatus() const
{
    const juce::ScopedLock sl (lock);
    return status;
}

bool FlBridge::sentRecently (double bpm) const
{
    const auto now = juce::Time::getMillisecondCounter();
    for (auto& e : sentTempos)
        if (now - e.second < 8000 && std::abs (e.first - bpm) < 1.0e-3) return true;
    return false;
}

bool FlBridge::isLinked (const juce::String& track) const
{
    const juce::ScopedLock sl (lock);
    return active && linkedLower.count (track.toLowerCase()) > 0;
}
}
