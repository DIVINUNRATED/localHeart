#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <cmath>
#include "NoteSequencer.h"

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
            synth.addVoice (new Voice (synth.pan));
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
        explicit Voice (const float& p) : panRef (p)
        {
            params.attack = 0.003f;
            params.decay = 1.4f;
            params.sustain = 0.22f;
            params.release = 0.35f;
        }

        bool canPlaySound (juce::SynthesiserSound* s) override { return dynamic_cast<Sound*> (s) != nullptr; }

        void startNote (int note, float velocity, juce::SynthesiserSound*, int wheel) override
        {
            // pitch fin (molette de pitch : ±2 demi-tons) et pan de la note
            const double bend = (wheel - 8192) / 8192.0 * 2.0;
            const double freq = juce::MidiMessage::getMidiNoteInHertz (note) * std::pow (2.0, bend / 12.0);
            const float pn = juce::jlimit (-1.0f, 1.0f, panRef);
            gainL = std::cos ((pn + 1.0f) * juce::MathConstants<float>::pi * 0.25f) * 1.414f;
            gainR = std::sin ((pn + 1.0f) * juce::MathConstants<float>::pi * 0.25f) * 1.414f;
            delta = juce::MathConstants<double>::twoPi * freq / getSampleRate();
            phase = 0.0;
            t = 0.0;
            released = false;
            level = 0.18f * (0.35f + 0.65f * velocity);
            env.setSampleRate (getSampleRate());
            env.setParameters (params);
            env.noteOn();
        }

        void stopNote (float releaseVel, bool allowTailOff) override
        {
            // Contrôle « Release » de la note : plus haut = la note traîne plus longtemps
            if (allowTailOff && released) return;      // déjà en train de s'éteindre
            released = true;
            auto rp = params;
            rp.release = params.release * releaseScale (releaseVel);
            env.setParameters (rp);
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
                out.addSample (0, i, v * gainL);
                if (out.getNumChannels() > 1) out.addSample (1, i, v * gainR);
                phase += delta;
                if (phase > juce::MathConstants<double>::twoPi) phase -= juce::MathConstants<double>::twoPi;
                t += dt;
            }
        }

        juce::ADSR env;
        juce::ADSR::Parameters params;
        double phase = 0.0, delta = 0.0, t = 0.0;
        float level = 0.0f, gainL = 1.0f, gainR = 1.0f;
        const float& panRef;
        bool released = false;
    };

    // Synthé qui retient le dernier pan (CC 10) pour les nouvelles notes
    struct PanSynth final : juce::Synthesiser
    {
        float pan = 0.0f;
        void handleController (int ch, int cc, int value) override
        {
            if (cc == 10) pan = (value - 64) / 63.0f;
            juce::Synthesiser::handleController (ch, cc, value);
        }
    };
    PanSynth synth;
};
} // namespace lh
