#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <functional>
#include <map>
#include <thread>
#include "NoteSequencer.h"
#include "PluginLibrary.h"
#include "BuiltinSynth.h"
#include "Modular.h"

namespace lh
{
// Calcule hors temps réel la boucle d'une piste (instrument + effets), pour l'envoyer
// à un participant qui n'a pas les plugins. Les instances utilisées sont des copies :
// le rendu ne touche pas à ce que tu entends toi.
class LoopRenderer
{
public:
    struct Request { juce::String forUser; double bpm = 120.0, sampleRate = 48000.0; juce::var priv, play; };
    struct SlotSpec { juce::PluginDescription desc; juce::MemoryBlock state; bool instrument = false; std::map<int, float> params; };
    using Done = std::function<void (const Request&, juce::AudioBuffer<float>&, double loopBeats, const juce::String& error)>;

    explicit LoopRenderer (PluginLibrary& lib);
    ~LoopRenderer();

    bool isBusy() const { return busy; }

    /** A appeler sur le thread message. 'done' est rappelé sur le thread message. */
    bool start (const Request&, const std::vector<SlotSpec>&, const NoteSnapshot&, bool builtinInstrument, const juce::String& patchJson, Done done);

private:
    PluginLibrary& library;
    std::thread worker;
    std::atomic<bool> busy { false }, cancel { false };
    std::shared_ptr<std::atomic<bool>> alive;
};
} // namespace lh
