#pragma once
#include <juce_core/juce_core.h>
#include <atomic>
#include <memory>

namespace lh
{
/** Mise à jour automatique.
    Le plugin regarde la dernière version publiée sur GitHub, la télécharge en arrière-plan et vérifie le fichier.
    Un plugin ne peut pas être remplacé pendant que FL l'utilise : un petit programme à part attend que FL soit fermé,
    puis installe (Mac : remplacement direct ; Windows : l'installateur, qui demande l'autorisation). */
class Updater final : private juce::Thread
{
public:
    enum class State { idle, checking, upToDate, downloading, ready, manual, failed };

    struct Config
    {
        juce::String current;          // version installée
        juce::String manifestUrl;      // version.json de la dernière version
        juce::String filesUrl;         // dossier des fichiers ; %V% = numéro de version
        juce::File   workDir;          // téléchargement et préparation
        juce::File   bundle;           // le plugin installé (localHeart.vst3 ou localHeart.component)
        juce::File   helper;           // Windows : localHeart-update.exe
        bool         quiet = false;    // tests : sans question avant l'installateur
        static Config standard();
    };

    explicit Updater (Config);
    ~Updater() override;

    /** Première ouverture du plugin : lance la vérification (puis toutes les 6 h). Sans effet si c'est déjà fait. */
    void begin();
    /** Coupe ou remet les mises à jour automatiques. Couper annule aussi celle qui attendait la fermeture de FL. */
    void setEnabled (bool);

    State        getState() const      { return state.load(); }
    juce::String getNewVersion() const;
    juce::String getCurrent() const    { return cfg.current; }
    /** Phrase courte pour l'interface. */
    juce::String describe() const;

    static bool isNewer (const juce::String& candidate, const juce::String& current);
    static bool isDevBuild (const juce::String& version);

    static constexpr const char* releasePage = "https://github.com/DIVINUNRATED/localHeart/releases/latest";

private:
    void run() override;
    void check();
    bool download (const juce::String& url, juce::OutputStream&, juce::int64 maxBytes);
    bool prepare (const juce::File& downloaded, const juce::String& version);
    bool canInstall() const;
    bool arm();

    Config cfg;
    std::atomic<State> state { State::idle };
    std::atomic<bool> enabled { true };
    bool armed = false;
    juce::CriticalSection lock;        // newVersion, stream (jamais gardé longtemps : l'interface s'en sert)
    juce::CriticalSection fileLock;    // fichiers prêts à installer
    juce::String newVersion;
    juce::WebInputStream* stream = nullptr;

    JUCE_DECLARE_NON_COPYABLE (Updater)
};
} // namespace lh
