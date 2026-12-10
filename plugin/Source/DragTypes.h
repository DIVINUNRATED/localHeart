#pragma once
// Ce qu'on fait glisser à l'intérieur de localHeart (Browser -> channel rack, mixer, playlist, piano roll)
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginLibrary.h"

namespace lh::dnd
{
inline juce::String plugin (const juce::PluginDescription& d)
{
    return "lhplug:" + juce::JSON::toString (PluginLibrary::describe (d), true);
}
inline juce::String file (const juce::File& f)        { return "lhfile:" + f.getFullPathName(); }
inline juce::String pattern (const juce::String& id)  { return "lhpat:" + id; }

/** Le plugin glissé (false si ce n'est pas un plugin connu ici) */
inline bool pluginOf (const juce::var& description, PluginLibrary& lib, juce::PluginDescription& out)
{
    const auto s = description.toString();
    if (! s.startsWith ("lhplug:")) return false;
    return lib.findMatch (juce::JSON::parse (s.substring (7)), out);
}
inline juce::File fileOf (const juce::var& description)
{
    const auto s = description.toString();
    return s.startsWith ("lhfile:") ? juce::File (s.substring (7)) : juce::File();
}
inline juce::String patternOf (const juce::var& description)
{
    const auto s = description.toString();
    return s.startsWith ("lhpat:") ? s.substring (6) : juce::String();
}
} // namespace lh::dnd
