#include "LoopRenderer.h"

namespace lh
{
namespace
{
    struct OfflinePlayHead final : public juce::AudioPlayHead
    {
        double ppq = 0.0, bpm = 120.0;
        juce::int64 samples = 0;

        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo p;
            p.setIsPlaying (true);
            p.setBpm (bpm);
            p.setPpqPosition (ppq);
            p.setTimeInSamples (samples);
            p.setTimeSignature (TimeSignature { 4, 4 });
            p.setPpqPositionOfLastBarStart (std::floor (ppq / 4.0) * 4.0);
            return p;
        }
    };

    using Instances = std::vector<std::unique_ptr<juce::AudioPluginInstance>>;
}

LoopRenderer::LoopRenderer (PluginLibrary& lib)
    : library (lib), alive (std::make_shared<std::atomic<bool>> (true))
{
}

LoopRenderer::~LoopRenderer()
{
    alive->store (false);
    cancel = true;
    if (worker.joinable())
        worker.join();
}

bool LoopRenderer::start (const Request& req, const std::vector<SlotSpec>& slots,
                          const NoteSnapshot& notes, bool builtinInstrument, const juce::String& patchJson, Done done)
{
    if (busy) return false;
    if (worker.joinable()) worker.join();

    const int blockSize = 512;

    // Création des instances sur le thread message (obligatoire pour beaucoup de plugins)
    auto instances = std::make_shared<Instances>();
    auto flags = std::make_shared<std::vector<bool>>();
    juce::String error;
    for (auto& s : slots)
    {
        auto inst = library.create (s.desc, req.sampleRate, blockSize, error);
        if (inst == nullptr)
        {
            juce::AudioBuffer<float> empty;
            done (req, empty, notes.loopBeats, "rendu impossible : " + s.desc.name + " (" + error + ")");
            return false;
        }
        if (s.state.getSize() > 0)
            inst->setStateInformation (s.state.getData(), (int) s.state.getSize());
        auto params = inst->getParameters();
        for (auto& [p, v] : s.params)
            if (juce::isPositiveAndBelow (p, params.size()))
                params[p]->setValue (v);
        inst->setNonRealtime (true);
        inst->prepareToPlay (req.sampleRate, blockSize);
        instances->push_back (std::move (inst));
        flags->push_back (s.instrument);
    }

    busy = true;
    cancel = false;
    auto aliveFlag = alive;
    auto* self = this;

    worker = std::thread ([self, aliveFlag, instances, flags, req, notes, done, blockSize, builtinInstrument, patchJson]
    {
        BuiltinSynth keys;
        keys.prepare (req.sampleRate);
        mod::Engine modular;
        modular.prepare (req.sampleRate);
        if (patchJson.isNotEmpty()) modular.setPatch (mod::Patch::fromJson (patchJson));
        OfflinePlayHead head;
        head.bpm = req.bpm;

        int maxCh = 2;
        for (auto& inst : *instances)
        {
            inst->setPlayHead (&head);
            maxCh = juce::jmax (maxCh, inst->getTotalNumInputChannels(), inst->getTotalNumOutputChannels());
        }

        const double samplesPerBeat = req.sampleRate * 60.0 / req.bpm;
        const int loopSamples = (int) std::round (notes.loopBeats * samplesPerBeat);
        const int total = loopSamples * 2; // 2 tours : on garde le 2e (avec les queues de reverb du 1er)

        juce::AudioBuffer<float> out (2, juce::jmax (1, loopSamples));
        out.clear();
        juce::AudioBuffer<float> work (maxCh, blockSize), instWork (maxCh, blockSize);
        juce::MidiBuffer midiCopy;
        midiCopy.ensureSize (8192);
        juce::MidiBuffer midi, noMidi;
        NoteSequencer seq;

        for (int pos = 0; pos < total && ! self->cancel; pos += blockSize)
        {
            const int n = juce::jmin (blockSize, total - pos);
            head.ppq = pos / samplesPerBeat;
            head.samples = pos;

            midi.clear();
            seq.process (&notes, true, head.ppq, req.bpm, req.sampleRate, n, midi);

            work.clear();
            // Sons intégrés : synthé (s'il est actif), sinon piano quand il n'y a aucun instrument
            modular.setTransport (true, head.ppq, req.bpm);
            if (modular.isActive())
                modular.render (work.getWritePointer (0), work.getWritePointer (1), n, midi);
            else if (builtinInstrument)
            {
                juce::AudioBuffer<float> v2 (work.getArrayOfWritePointers(), 2, n);
                keys.render (v2, midi, n);
            }
            // Instruments en parallèle
            for (size_t i = 0; i < instances->size(); ++i)
            {
                if (! (*flags)[i]) continue;
                auto& inst = (*instances)[i];
                const int ch = juce::jlimit (1, instWork.getNumChannels(), juce::jmax (inst->getTotalNumInputChannels(), inst->getTotalNumOutputChannels()));
                instWork.clear();
                juce::AudioBuffer<float> view (instWork.getArrayOfWritePointers(), ch, n);
                midiCopy.clear();
                midiCopy.addEvents (midi, 0, n, 0);
                inst->processBlock (view, midiCopy);
                work.addFrom (0, 0, instWork, 0, 0, n);
                work.addFrom (1, 0, instWork, ch > 1 ? 1 : 0, 0, n);
            }
            // Effets en série
            for (size_t i = 0; i < instances->size(); ++i)
            {
                if ((*flags)[i]) continue;
                auto& inst = (*instances)[i];
                const int ch = juce::jmax (inst->getTotalNumInputChannels(), inst->getTotalNumOutputChannels());
                juce::AudioBuffer<float> view (work.getArrayOfWritePointers(), juce::jlimit (1, work.getNumChannels(), ch), n);
                noMidi.clear();
                inst->processBlock (view, noMidi);
            }

            // Copie de la partie qui tombe dans le 2e tour
            for (int s = 0; s < n; ++s)
            {
                const int dst = pos + s - loopSamples;
                if (dst < 0 || dst >= loopSamples) continue;
                out.setSample (0, dst, work.getSample (0, s));
                out.setSample (1, dst, work.getSample (maxCh > 1 ? 1 : 0, s));
            }
        }

        for (auto& inst : *instances)
            inst->releaseResources();

        auto result = std::make_shared<juce::AudioBuffer<float>> (std::move (out));
        juce::MessageManager::callAsync ([self, aliveFlag, instances, result, req, notes, done]() mutable
        {
            instances->clear(); // destruction sur le thread message
            if (! aliveFlag->load()) return;
            self->busy = false;
            done (req, *result, notes.loopBeats, {});
        });
    });

    return true;
}
} // namespace lh
