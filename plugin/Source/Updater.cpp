#include "Updater.h"
#include <juce_cryptography/juce_cryptography.h>
#include <string>
#include <vector>

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#else
 #include <fcntl.h>
 #include <spawn.h>
 #include <unistd.h>
 extern char** environ;
#endif

namespace lh
{
static const char* const setupName = "localHeart-Setup.exe";
static const char* const readyDir  = "pret";

//==============================================================================
static bool validVersion (const juce::String& v)
{
    auto parts = juce::StringArray::fromTokens (v, ".", {});
    if (parts.size() != 3) return false;
    for (auto& p : parts)
        if (p.isEmpty() || p.length() > 6 || ! p.containsOnly ("0123456789")) return false;
    return true;
}

bool Updater::isNewer (const juce::String& a, const juce::String& b)
{
    if (! validVersion (a) || ! validVersion (b)) return false;
    auto x = juce::StringArray::fromTokens (a, ".", {}), y = juce::StringArray::fromTokens (b, ".", {});
    for (int i = 0; i < 3; ++i)
        if (x[i].getIntValue() != y[i].getIntValue()) return x[i].getIntValue() > y[i].getIntValue();
    return false;
}

/** Compilé à la main (pas par GitHub) : on n'écrase pas le travail en cours. */
bool Updater::isDevBuild (const juce::String& v) { return ! validVersion (v) || ! isNewer (v, "0.2.0"); }

Updater::Config Updater::Config::standard()
{
    Config c;
    c.current = JucePlugin_VersionString;
    c.manifestUrl = "https://github.com/DIVINUNRATED/localHeart/releases/latest/download/version.json";
    c.filesUrl = "https://github.com/DIVINUNRATED/localHeart/releases/download/v%V%/";
   #if JUCE_WINDOWS
    c.workDir = juce::File::getSpecialLocation (juce::File::windowsLocalAppData).getChildFile ("localHeart/maj");
   #else
    c.workDir = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Application Support/localHeart/maj");
   #endif
    // .../localHeart.vst3/Contents/<architecture>/localHeart(.vst3)
    c.bundle = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory().getParentDirectory().getParentDirectory();
    c.helper = c.bundle.getChildFile ("Contents/Resources/localHeart-update.exe");
    return c;
}

//==============================================================================
Updater::Updater (Config c) : juce::Thread ("localHeart maj"), cfg (std::move (c)) {}

Updater::~Updater()
{
    signalThreadShouldExit();
    notify();
    {
        const juce::ScopedLock sl (lock);
        if (stream != nullptr) stream->cancel();
    }
    stopThread (15000);
}

void Updater::begin()
{
    if (enabled && ! isDevBuild (cfg.current) && ! isThreadRunning())
        startThread (juce::Thread::Priority::low);
}

void Updater::setEnabled (bool on)
{
    if (enabled.exchange (on) == on) return;
    if (on)
    {
        begin();
        notify();
        return;
    }
    // Le programme qui attend la fermeture de FL ne trouvera plus rien à installer
    const juce::ScopedLock sl (fileLock);
    cfg.workDir.getChildFile (setupName).deleteFile();
    cfg.workDir.getChildFile (readyDir).deleteRecursively();
    state = State::idle;
}

juce::String Updater::getNewVersion() const
{
    const juce::ScopedLock sl (lock);
    return newVersion;
}

juce::String Updater::describe() const
{
    auto u8 = [] (const char* t) { return juce::String::fromUTF8 (t); };
    if (isDevBuild (cfg.current)) return u8 ("Version de développement : pas de mise à jour automatique");
    const juce::String v = "Version " + cfg.current;
    switch (state.load())
    {
        case State::checking:    return v + u8 (" · vérification…");
        case State::upToDate:    return v + u8 (" · à jour");
        case State::downloading: return v + u8 (" · téléchargement de la ") + getNewVersion() + u8 ("…");
        case State::ready:       return v + u8 (" · la ") + getNewVersion() + u8 (" s'installe quand tu fermes FL");
        case State::manual:      return v + u8 (" · la ") + getNewVersion() + u8 (" est à installer à la main");
        case State::failed:      return v + u8 (" · vérification impossible pour l'instant");
        case State::idle:        break;
    }
    return v;
}

//==============================================================================
void Updater::run()
{
    while (! threadShouldExit())
    {
        if (enabled) check();
        // Échec (pas de réseau…) : nouvel essai dans 10 min. Sinon, toutes les 6 h.
        wait (state == State::failed ? 10 * 60 * 1000 : 6 * 60 * 60 * 1000);
    }
}

bool Updater::download (const juce::String& url, juce::OutputStream& out, juce::int64 maxBytes)
{
    juce::WebInputStream in (juce::URL (url), false);
    in.withConnectionTimeout (10000).withNumRedirectsToFollow (6).withExtraHeaders ("User-Agent: localHeart\r\nCache-Control: no-cache\r\n");
    {
        const juce::ScopedLock sl (lock);
        if (threadShouldExit()) return false;
        stream = &in;
    }
    bool ok = in.connect (nullptr) && in.getStatusCode() == 200;
    juce::int64 total = 0;
    juce::HeapBlock<char> buf (65536);
    while (ok && ! threadShouldExit() && enabled)
    {
        const int n = in.read (buf, 65536);
        if (n < 0 || in.isError()) ok = false;
        if (n <= 0) break;
        total += n;
        if (total > maxBytes || ! out.write (buf, (size_t) n)) ok = false;
    }
    {
        const juce::ScopedLock sl (lock);
        stream = nullptr;
    }
    out.flush();
    return ok && ! threadShouldExit() && enabled && total > 0;
}

void Updater::check()
{
    const auto before = state.load();
    if (before != State::ready) state = State::checking;
    // Une panne de réseau n'annule pas une mise à jour déjà prête
    auto fail = [&] { state = ! enabled ? State::idle : before == State::ready ? before : State::failed; };

    juce::MemoryOutputStream json;
    if (! download (cfg.manifestUrl, json, 64 * 1024)) return fail();
    const auto manifest = juce::JSON::parse (json.toUTF8());
    const auto version = manifest.getProperty ("version", {}).toString();
    if (! validVersion (version)) return fail();
    if (! isNewer (version, cfg.current)) { state = State::upToDate; return; }
    if (before == State::ready && version == getNewVersion()) return;

   #if JUCE_WINDOWS
    const auto entry = manifest.getProperty ("windows", {});
   #else
    const auto entry = manifest.getProperty ("mac", {});
   #endif
    const auto name = entry.getProperty ("file", {}).toString(), sha = entry.getProperty ("sha256", {}).toString().toLowerCase();
    if (name.isEmpty()) { state = before == State::ready ? before : State::upToDate; return; }   // rien pour ce système dans cette version
    if (! name.containsOnly ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-._")
        || sha.length() != 64 || ! sha.containsOnly ("0123456789abcdef")) return fail();

    {
        const juce::ScopedLock sl (lock);
        newVersion = version;
    }
    if (! canInstall()) { state = State::manual; return; }
    state = State::downloading;

    // Nom propre à ce processus : deux FL ouverts ne se marchent pas dessus
    if (! cfg.workDir.createDirectory()) return fail();
    for (auto& f : cfg.workDir.findChildFiles (juce::File::findFilesAndDirectories, false, "prepa-*;*_temp*"))   // restes d'un arrêt brutal
        if (f.getLastModificationTime() < juce::Time::getCurrentTime() - juce::RelativeTime::days (1)) f.deleteRecursively();
    juce::TemporaryFile temp (cfg.workDir.getChildFile (name));
    {
        juce::FileOutputStream out (temp.getFile());
        if (! out.openedOk() || ! download (cfg.filesUrl.replace ("%V%", version) + name, out, 200 * 1024 * 1024)) return fail();
    }
    if (juce::SHA256 (temp.getFile()).toHexString().toLowerCase() != sha) return fail();

    const juce::ScopedLock sl (fileLock);
    if (! enabled || ! prepare (temp.getFile(), version) || ! arm()) return fail();
    state = State::ready;
}

//==============================================================================
#if JUCE_WINDOWS

bool Updater::canInstall() const
{
    // L'installateur écrit toujours au même endroit : un plugin copié ailleurs resterait à l'ancienne version
    const auto common = juce::File::getSpecialLocation (juce::File::globalApplicationsDirectory).getChildFile ("Common Files/VST3");
    return cfg.helper.existsAsFile() && (cfg.quiet || cfg.bundle.isAChildOf (common));
}

bool Updater::prepare (const juce::File& downloaded, const juce::String&)
{
    const auto setup = cfg.workDir.getChildFile (setupName);
    return (! setup.exists() || setup.deleteFile()) && downloaded.moveFileTo (setup);
}

bool Updater::arm()
{
    if (armed) return true;
    // Copie : l'installateur doit pouvoir remplacer l'original
    const auto exe = cfg.workDir.getChildFile ("localHeart-update.exe");
    if (! cfg.helper.copyFileTo (exe) && ! exe.existsAsFile()) return false;   // déjà lancé par un autre FL : il fera le travail
    const auto dll = cfg.bundle.getChildFile ("Contents/x86_64-win/localHeart.vst3");
    juce::String cmd;
    cmd << exe.getFullPathName().quoted() << " " << juce::String ((juce::int64) GetCurrentProcessId())
        << " " << cfg.workDir.getChildFile (setupName).getFullPathName().quoted()
        << " " << dll.getFullPathName().quoted() << (cfg.quiet ? " --sans-question" : "");
    STARTUPINFOW si {};
    si.cb = sizeof (si);
    PROCESS_INFORMATION pi {};
    std::wstring line (cmd.toWideCharPointer());   // CreateProcessW peut modifier le texte
    if (! CreateProcessW (exe.getFullPathName().toWideCharPointer(), line.data(), nullptr, nullptr, FALSE,
                          DETACHED_PROCESS | CREATE_NEW_PROCESS_GROUP, nullptr, cfg.workDir.getFullPathName().toWideCharPointer(), &si, &pi))
        return false;
    CloseHandle (pi.hThread);
    CloseHandle (pi.hProcess);
    return armed = true;
}

#else

bool Updater::canInstall() const
{
    return (cfg.bundle.hasFileExtension ("vst3") || cfg.bundle.hasFileExtension ("component"))
        && cfg.bundle.isDirectory() && cfg.bundle.getParentDirectory().hasWriteAccess() && cfg.bundle.hasWriteAccess();
}

static bool runTool (const juce::StringArray& args)
{
    juce::ChildProcess p;
    return p.start (args, 0) && p.waitForProcessToFinish (60000) && p.getExitCode() == 0;
}

bool Updater::prepare (const juce::File& zip, const juce::String& version)
{
    const auto stage = cfg.workDir.getChildFile ("prepa-" + juce::String ((int) getpid()));
    stage.deleteRecursively();
    bool ok = runTool ({ "/usr/bin/ditto", "-x", "-k", zip.getFullPathName(), stage.getFullPathName() });
    // Chaque plugin du paquet doit être complet, intact, et bien à la version annoncée
    int found = 0;
    for (auto* n : { "localHeart.vst3", "localHeart.component" })
    {
        const auto b = stage.getChildFile (n);
        if (! b.isDirectory()) continue;
        ++found;
        ok = ok && b.getChildFile ("Contents/Info.plist").loadFileAsString().contains ("<string>" + version + "</string>")
                && runTool ({ "/usr/bin/codesign", "--verify", "--strict", b.getFullPathName() });
    }
    const auto ready = cfg.workDir.getChildFile (readyDir);
    ok = ok && found > 0 && stage.getChildFile (cfg.bundle.getFileName()).isDirectory()
            && (! ready.exists() || ready.deleteRecursively()) && stage.moveFileTo (ready);
    if (! ok) stage.deleteRecursively();
    return ok;
}

bool Updater::arm()
{
    if (armed) return true;
    // $1 = FL, $2 = dossier de travail, $3 = dossier VST3, $4 = dossier Components
    static const char* const script = R"SH(#!/bin/sh
# localHeart : installe la nouvelle version quand FL est fermé
while kill -0 "$1" 2>/dev/null; do sleep 1; done
cd "$2" || exit 1
# Un seul programme prend le paquet, même si plusieurs FL étaient ouverts
mv pret "pose-$$" 2>/dev/null || exit 0
rm -rf precedente; mkdir -p precedente
remplacer() { # nom, dossier
  [ -d "pose-$$/$1" ] && [ -d "$2/$1" ] || return 0
  mv "$2/$1" "precedente/$1" || return 1
  mv "pose-$$/$1" "$2/$1" || { rm -rf "$2/$1"; mv "precedente/$1" "$2/$1"; }
}
remplacer localHeart.vst3 "$3"
remplacer localHeart.component "$4"
rm -rf "pose-$$"
)SH";
    const auto file = cfg.workDir.getChildFile ("installer.sh");
    if (! file.replaceWithText (juce::String::fromUTF8 (script), false, false, "\n")) return false;

    const auto plugins = cfg.bundle.getParentDirectory().getParentDirectory();
    const juce::StringArray args { "/bin/sh", file.getFullPathName(), juce::String ((int) getpid()), cfg.workDir.getFullPathName(),
                                   plugins.getChildFile ("VST3").getFullPathName(), plugins.getChildFile ("Components").getFullPathName() };
    std::vector<char*> argv;
    for (auto& a : args) argv.push_back (const_cast<char*> (a.toRawUTF8()));
    argv.push_back (nullptr);

    // Session à part, sans hériter des fichiers de FL : il survit à sa fermeture
    posix_spawnattr_t attr;
    posix_spawnattr_init (&attr);
    posix_spawnattr_setflags (&attr, (short) (POSIX_SPAWN_SETSID | POSIX_SPAWN_CLOEXEC_DEFAULT));
    posix_spawn_file_actions_t files;
    posix_spawn_file_actions_init (&files);
    posix_spawn_file_actions_addopen (&files, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_addopen (&files, 1, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addopen (&files, 2, "/dev/null", O_WRONLY, 0);
    pid_t pid = 0;
    armed = posix_spawn (&pid, "/bin/sh", &files, &attr, argv.data(), environ) == 0;
    posix_spawn_file_actions_destroy (&files);
    posix_spawnattr_destroy (&attr);
    return armed;
}

#endif
} // namespace lh
