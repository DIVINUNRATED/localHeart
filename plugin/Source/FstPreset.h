#pragma once
// Presets de FL Studio (.fst) : un plugin (preset de plugin) ou toute une chaîne d'effets (preset de mixer).
// On y lit quel plugin c'est et son état, pour le charger dans localHeart :
//  - VST3 et Audio Unit de l'ordinateur (enveloppés dans le « Fruity Wrapper » de FL) : le plugin et son réglage ;
//  - effets natifs de FL (Fruity Reeverb 2, Fruity Delay 3…) : l'effet localHeart qui fait la même chose,
//    avec ses réglages par défaut (leur réglage n'existe que dans FL).
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginLibrary.h"

namespace lh::fst
{
struct Plugin
{
    juce::String internalName;      // « Fruity Wrapper » ou nom d'un plugin natif de FL
    juce::String displayName;       // nom donné dans FL (souvent celui du plugin)
    juce::String name, vendor, path;
    int kind = 0;                   // 7 = VST3, 9 = Audio Unit, 10 = VST2 (records du Fruity Wrapper)
    juce::MemoryBlock id;           // VST3 : identifiant de classe ; AU : fabricant, type, sous-type
    juce::MemoryBlock component, controller;   // VST3 : états du composant et du contrôleur
    juce::MemoryBlock auState;      // AU : la propriété ClassInfo (plist)
    juce::MemoryBlock vst2Chunk;    // VST2 : chunk (pas hébergé par localHeart)

    bool isWrapper() const          { return internalName.equalsIgnoreCase ("Fruity Wrapper"); }
    bool hasState() const           { return ! component.isEmpty() || ! auState.isEmpty(); }
    juce::String title() const
    {
        if (displayName.isNotEmpty()) return displayName;
        if (name.startsWithIgnoreCase ("WaveShell")) return "Plugin Waves (" + name + ")";
        return name.isNotEmpty() ? name : internalName;
    }
};

/** Les plugins du fichier (vide si ce n'est pas un .fst lisible) */
std::vector<Plugin> read (const juce::File&);
std::vector<Plugin> read (const juce::MemoryBlock&);

/** Identifiant JUCE (uniqueId) du VST3 décrit dans le .fst */
int vst3UniqueId (const Plugin&);
/** « type,sous-type,fabricant » de l'Audio Unit décrit dans le .fst */
juce::String auCodes (const Plugin&);

struct Match
{
    juce::PluginDescription desc;
    bool exact = false;             // le même plugin (sinon : effet localHeart équivalent)
    juce::MemoryBlock state;        // état au format attendu par ce plugin (vide : réglages par défaut)
};
/** Le plugin installé ici qui correspond (ou l'effet localHeart le plus proche). false : rien. */
bool resolve (const Plugin&, const PluginLibrary&, Match&);

/** Effet localHeart qui remplace un effet natif de FL (id de builtin::list(), vide si aucun) */
juce::String builtinFor (const juce::String& flPluginName);
} // namespace lh::fst
