#pragma once
// LH Sampler : ce que le reste de localHeart (et les tests) peut lui demander
#include <juce_audio_processors/juce_audio_processors.h>
#include "SampleStore.h"

namespace lh::builtin
{
namespace prep
{
    /** Réglages des traitements faits à l'avance sur le sample */
    struct Settings
    {
        bool dc = false, norm = false, rev = false, pol = false, fadeStereo = false, swap = false, loop = false, stretch = false;
        float sstart = 0.0f, slen = 1.0f, fin = 0.0f, fout = 0.0f, xfade = 0.0f, trim = 0.0f, start = 0.0f;
        double timeFactor = 1.0, pitch = 0.0;      // mode « étirer » : durée x timeFactor, hauteur + pitch demi-tons
        juce::String key() const;
        bool needed() const;
    };
    /** Le sample prêt à jouer */
    struct Ready
    {
        juce::AudioBuffer<float> audio;            // stéréo
        double rate = 44100.0;
        juce::String name;
        int loopStart = 0;                         // où la boucle repart
    };
    std::shared_ptr<Ready> make (const SampleStore::Sample&, const Settings&);
    juce::AudioBuffer<float> stretchTime (const juce::AudioBuffer<float>&, double factor);
}

struct SamplerAccess
{
    virtual ~SamplerAccess() = default;
    virtual juce::String getSampleId() const = 0;
    virtual void setSample (const juce::String& id) = 0;
    virtual std::shared_ptr<const prep::Ready> ready() const = 0;
    virtual std::shared_ptr<const SampleStore::Sample> sourceSample() const = 0;
    virtual bool isPreparing() const = 0;
    virtual void prepareNow() = 0;
    virtual juce::String getTrackName() const = 0;
    virtual void setTrackName (const juce::String&) = 0;
    virtual float playPosition() const = 0;
};
/** Le sampler derrière ce plugin, ou nullptr */
SamplerAccess* asSampler (juce::AudioProcessor*);

/** La fenêtre du sampler (tests, et le channel rack pour ouvrir le bon onglet) */
struct SamplerViewAccess
{
    virtual ~SamplerViewAccess() = default;
    virtual void setTab (int) = 0;
    virtual int getTab() const = 0;
    virtual void setInsert (int) = 0;
    virtual void use (const juce::File&) = 0;
};
}
