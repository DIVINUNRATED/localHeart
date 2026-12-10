#pragma once
// Effets et instruments intégrés à localHeart : tout le monde les a, ils ne manquent jamais.
// Ce sont de vrais « plugins » (format « localHeart ») : ils vont dans le rack d'une piste
// comme dans les emplacements d'effets du mixer, avec leurs réglages partagés.
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

namespace lh::builtin
{
constexpr const char* formatName = "localHeart";

struct Info
{
    const char* id;
    const char* name;      // UTF-8
    bool instrument;
    const char* category;
};

const std::vector<Info>& list();
const Info* find (const juce::String& id);
juce::PluginDescription describe (const Info&);
bool isBuiltin (const juce::PluginDescription&);
/** Nouvelle instance ("eq", "comp", "sampler"…) ; nullptr si inconnu */
std::unique_ptr<juce::AudioPluginInstance> create (const juce::String& id);

/** Sampler : l'empreinte du sample qu'il joue (lue dans son état), vide sinon */
juce::String sampleOfState (const juce::String& base64State);
/** État d'un Sampler qui joue ce sample */
juce::String samplerStateFor (const juce::String& sampleId, int rootNote = 60, bool oneShot = false);
} // namespace lh::builtin
