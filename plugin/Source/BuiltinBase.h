#pragma once
// Base commune des sons intégrés (réglages = paramètres partagés, état en XML)
#include <juce_audio_processors/juce_audio_processors.h>
#include "BuiltinFx.h"

namespace lh::builtin
{
inline juce::String u (const char* s) { return juce::String::fromUTF8 (s); }
inline float dbToGain (float db) { return juce::Decibels::decibelsToGain (db, -100.0f); }

    //==========================================================================
    class Base : public juce::AudioPluginInstance
    {
    public:
        Base (const Info& i, const BusesProperties& b) : AudioPluginInstance (b), info (i) {}

        void fillInPluginDescription (juce::PluginDescription& d) const override { d = describe (info); }
        const juce::String getName() const override             { return u (info.name); }
        void releaseResources() override                        {}
        double getTailLengthSeconds() const override            { return tail; }
        bool acceptsMidi() const override                       { return info.instrument; }
        bool producesMidi() const override                      { return false; }
        bool hasEditor() const override                         { return true; }
        juce::AudioProcessorEditor* createEditor() override;   // réglages génériques (un potard par paramètre)
        int getNumPrograms() override                           { return 1; }
        int getCurrentProgram() override                        { return 0; }
        void setCurrentProgram (int) override                   {}
        const juce::String getProgramName (int) override        { return {}; }
        void changeProgramName (int, const juce::String&) override {}

        bool isBusesLayoutSupported (const BusesLayout& l) const override
        {
            if (l.getMainOutputChannelSet() != juce::AudioChannelSet::stereo()) return false;
            if (! info.instrument && l.getMainInputChannelSet() != juce::AudioChannelSet::stereo()) return false;
            if (l.inputBuses.size() > 1)
            {
                const auto sc = l.getChannelSet (true, 1);
                if (! sc.isDisabled() && sc != juce::AudioChannelSet::stereo()) return false;
            }
            return true;
        }

        void getStateInformation (juce::MemoryBlock& mb) override
        {
            juce::XmlElement x ("LH");
            for (auto* p : getParameters())
                if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p))
                    x.setAttribute (r->getParameterID(), r->getValue());
            writeExtra (x);
            copyXmlToBinary (x, mb);
        }

        void setStateInformation (const void* data, int size) override
        {
            auto x = getXmlFromBinary (data, size);
            if (x == nullptr) return;
            for (auto* p : getParameters())
                if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p))
                    if (x->hasAttribute (r->getParameterID()))
                        r->setValueNotifyingHost ((float) x->getDoubleAttribute (r->getParameterID()));
            readExtra (*x);
        }

        const Info& info;

    protected:
        virtual void writeExtra (juce::XmlElement&) const {}
        virtual void readExtra (const juce::XmlElement&) {}

        juce::AudioParameterFloat* addFloat (const char* id, const juce::String& name, juce::NormalisableRange<float> r, float def, const char* unit = "")
        {
            auto* p = new juce::AudioParameterFloat (juce::ParameterID { id, 1 }, name, r, def,
                                                     juce::AudioParameterFloatAttributes().withLabel (u (unit)));
            addHostedParameter (std::unique_ptr<HostedParameter> (p));
            return p;
        }
        juce::AudioParameterChoice* addChoice (const char* id, const juce::String& name, juce::StringArray items, int def)
        {
            auto* p = new juce::AudioParameterChoice (juce::ParameterID { id, 1 }, name, items, def);
            addHostedParameter (std::unique_ptr<HostedParameter> (p));
            return p;
        }
        juce::AudioParameterBool* addBool (const char* id, const juce::String& name, bool def)
        {
            auto* p = new juce::AudioParameterBool (juce::ParameterID { id, 1 }, name, def);
            addHostedParameter (std::unique_ptr<HostedParameter> (p));
            return p;
        }
        static juce::NormalisableRange<float> logRange (float lo, float hi)
        {
            juce::NormalisableRange<float> r (lo, hi);
            r.setSkewForCentre (std::sqrt (lo * hi));
            return r;
        }
        double bpm() const
        {
            if (auto* ph = getPlayHead())
                if (auto pos = ph->getPosition())
                    if (auto b = pos->getBpm()) return juce::jlimit (20.0, 999.0, *b);
            return 120.0;
        }
        double tail = 0.0;
        static BusesProperties effectBuses (bool sidechain = false)
        {
            auto b = BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                      .withOutput ("Output", juce::AudioChannelSet::stereo(), true);
            if (sidechain) b = b.withInput ("Sidechain", juce::AudioChannelSet::stereo(), false);
            return b;
        }
    };


/** Le Sampler (Sampler.cpp) */
std::unique_ptr<juce::AudioPluginInstance> makeSampler (const Info&);
} // namespace lh::builtin
