#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <cmath>

namespace lh
{
// « localHeart Keys » : petit piano électrique intégré.
// Il joue quand le slot Instrument est vide. Tout le monde l'a, donc pas besoin de rendu à distance.
class BuiltinSynth
{
public:
    BuiltinSynth()
    {
        for (int i = 0; i < 16; ++i)
            synth.addVoice (new Voice());
        synth.addSound (new Sound());
    }

    void prepare (double sampleRate)
    {
        synth.setCurrentPlaybackSampleRate (sampleRate);
    }

    /** Ajoute le son au buffer (canaux 0 et 1). */
    void render (juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midi, int numSamples)
    {
        synth.renderNextBlock (buffer, midi, 0, numSamples);
    }

    void allNotesOff() { synth.allNotesOff (0, false); }

private:
    struct Sound final : juce::SynthesiserSound
    {
        bool appliesToNote (int) override    { return true; }
        bool appliesToChannel (int) override { return true; }
    };

    struct Voice final : juce::SynthesiserVoice
    {
        Voice()
        {
            params.attack = 0.003f;
            params.decay = 1.4f;
            params.sustain = 0.22f;
            params.release = 0.35f;
        }

        bool canPlaySound (juce::SynthesiserSound* s) override { return dynamic_cast<Sound*> (s) != nullptr; }

        void startNote (int note, float velocity, juce::SynthesiserSound*, int) override
        {
            const double freq = juce::MidiMessage::getMidiNoteInHertz (note);
            delta = juce::MathConstants<double>::twoPi * freq / getSampleRate();
            phase = 0.0;
            t = 0.0;
            level = 0.18f * (0.35f + 0.65f * velocity);
            env.setSampleRate (getSampleRate());
            env.setParameters (params);
            env.noteOn();
        }

        void stopNote (float, bool allowTailOff) override
        {
            if (allowTailOff) env.noteOff();
            else { env.reset(); clearCurrentNote(); }
        }

        void pitchWheelMoved (int) override {}
        void controllerMoved (int, int) override {}

        void renderNextBlock (juce::AudioBuffer<float>& out, int start, int num) override
        {
            if (! isVoiceActive()) return;
            const double dt = 1.0 / getSampleRate();
            for (int i = start; i < start + num; ++i)
            {
                if (! env.isActive()) { clearCurrentNote(); break; }
                // Fondamentale + harmoniques qui s'éteignent vite : son de piano électrique doux
                const double bright = std::exp (-t * 4.0);
                const double s = std::sin (phase)
                               + bright * (0.45 * std::sin (2.0 * phase) + 0.18 * std::sin (3.0 * phase)
                                           + 0.06 * std::sin (7.0 * phase));
                const float v = (float) s * level * env.getNextSample();
                out.addSample (0, i, v);
                if (out.getNumChannels() > 1) out.addSample (1, i, v);
                phase += delta;
                if (phase > juce::MathConstants<double>::twoPi) phase -= juce::MathConstants<double>::twoPi;
                t += dt;
            }
        }

        juce::ADSR env;
        juce::ADSR::Parameters params;
        double phase = 0.0, delta = 0.0, t = 0.0;
        float level = 0.0f;
    };

    juce::Synthesiser synth;
};
} // namespace lh
