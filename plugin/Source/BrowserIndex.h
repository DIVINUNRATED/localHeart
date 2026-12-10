#pragma once
// Index des fichiers du Browser : les dossiers de l'utilisateur sont parcourus en arrière-plan
// et chaque fichier est rangé (samples, audio, MIDI, presets, projets, drumkits).
#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>
#include <array>
#include <map>
#include <memory>
#include <set>

namespace lh
{
class BrowserIndex : public juce::ChangeBroadcaster, private juce::Thread
{
public:
    enum Kind { samples = 0, audio, midi, presets, projects, numKinds };

    BrowserIndex();
    ~BrowserIndex() override;

    /** Dossiers parcourus (ceux de l'utilisateur, ou ceux par défaut) */
    juce::Array<juce::File> getRoots() const;
    void setRoots (const juce::Array<juce::File>&);
    static juce::Array<juce::File> defaultRoots();
    void rescan();
    bool isScanning() const                              { return isThreadRunning(); }
    int getNumFiles() const;

    /** Rangement d'un fichier (-1 : ignoré) */
    static int kindOf (const juce::File&);

    // Lecture (thread message)
    /** Sous-dossiers de 'dir' qui contiennent des fichiers de ce genre */
    juce::Array<juce::File> subFolders (Kind, const juce::File& dir) const;
    juce::Array<juce::File> filesIn (Kind, const juce::File& dir) const;
    bool hasAny (Kind, const juce::File& dir) const;
    /** Dossiers qui ressemblent à des kits de batterie */
    juce::Array<juce::File> drumkits() const;
    /** Recherche par nom (tous genres) */
    juce::Array<juce::File> search (const juce::String&, int maxResults) const;

    // Favoris (fichiers et plugins), gardés dans les réglages de l'interface
    juce::StringArray getFavourites() const;
    bool isFavourite (const juce::String& key) const;
    void toggleFavourite (const juce::String& key);

private:
    void run() override;
    struct Data
    {
        std::array<std::map<juce::String, juce::Array<juce::File>>, numKinds> files;   // dossier -> fichiers
        std::array<std::set<juce::String>, numKinds> dirs;                             // dossiers utiles (et leurs parents)
        juce::Array<juce::File> kits;
        int count = 0;
    };
    void scanDir (const juce::File& root, const juce::File& dir, int depth, Data&);

    mutable juce::CriticalSection lock;
    std::shared_ptr<const Data> data;
    juce::Array<juce::File> roots;
};
} // namespace lh
