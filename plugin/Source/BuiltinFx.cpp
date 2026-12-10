#include "BuiltinFx.h"
#include "Session.h"
#include "SampleStore.h"
#include "Theme.h"

namespace lh::builtin
{
namespace
{
    juce::String u (const char* s) { return juce::String::fromUTF8 (s); }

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
        juce::AudioProcessorEditor* createEditor() override;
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

    float dbToGain (float db) { return juce::Decibels::decibelsToGain (db, -100.0f); }

    //==========================================================================
    class Eq final : public Base
    {
    public:
        explicit Eq (const Info& i) : Base (i, effectBuses())
        {
            lowF = addFloat ("lowF", "Graves (Hz)", logRange (30.0f, 600.0f), 120.0f, "Hz");
            lowG = addFloat ("lowG", "Graves (dB)", { -18.0f, 18.0f }, 0.0f, "dB");
            midF = addFloat ("midF", "Mediums (Hz)", logRange (200.0f, 8000.0f), 1000.0f, "Hz");
            midG = addFloat ("midG", "Mediums (dB)", { -18.0f, 18.0f }, 0.0f, "dB");
            midQ = addFloat ("midQ", "Largeur (Q)", logRange (0.3f, 8.0f), 0.9f);
            highF = addFloat ("highF", "Aigus (Hz)", logRange (2000.0f, 18000.0f), 8000.0f, "Hz");
            highG = addFloat ("highG", "Aigus (dB)", { -18.0f, 18.0f }, 0.0f, "dB");
        }
        void prepareToPlay (double sr, int) override { rate = sr; last = {}; for (auto& c : f) for (auto& x : c) x.reset(); }
        void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
        {
            update();
            const int n = b.getNumSamples();
            for (int ch = 0; ch < juce::jmin (2, b.getNumChannels()); ++ch)
            {
                auto* d = b.getWritePointer (ch);
                for (int i = 0; i < n; ++i)
                    d[i] = f[(size_t) ch][2].processSample (f[(size_t) ch][1].processSample (f[(size_t) ch][0].processSample (d[i])));
            }
        }
    private:
        void update()
        {
            const std::array<float, 7> now { lowF->get(), lowG->get(), midF->get(), midG->get(), midQ->get(), highF->get(), highG->get() };
            if (now == last) return;
            last = now;
            using C = juce::dsp::IIR::Coefficients<float>;
            auto lo = C::makeLowShelf (rate, now[0], 0.71f, dbToGain (now[1]));
            auto mid = C::makePeakFilter (rate, now[2], now[4], dbToGain (now[3]));
            auto hi = C::makeHighShelf (rate, juce::jmin (now[5], (float) rate * 0.45f), 0.71f, dbToGain (now[6]));
            for (auto& c : f) { c[0].coefficients = lo; c[1].coefficients = mid; c[2].coefficients = hi; }
        }
        juce::AudioParameterFloat *lowF, *lowG, *midF, *midG, *midQ, *highF, *highG;
        std::array<std::array<juce::dsp::IIR::Filter<float>, 3>, 2> f;
        std::array<float, 7> last {};
        double rate = 48000.0;
    };

    //==========================================================================
    class Comp final : public Base
    {
    public:
        explicit Comp (const Info& i) : Base (i, effectBuses (true))
        {
            thr = addFloat ("thr", "Seuil", { -60.0f, 0.0f }, -18.0f, "dB");
            ratio = addFloat ("ratio", "Ratio", logRange (1.0f, 20.0f), 4.0f, ":1");
            atk = addFloat ("atk", "Attaque", logRange (0.1f, 100.0f), 10.0f, "ms");
            rel = addFloat ("rel", "Release", logRange (10.0f, 1000.0f), 120.0f, "ms");
            makeup = addFloat ("gain", "Gain", { 0.0f, 24.0f }, 0.0f, "dB");
            side = addBool ("sc", "Sidechain", false);
        }
        void prepareToPlay (double sr, int) override { rate = sr; env = 0.0f; }
        void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
        {
            const int n = b.getNumSamples();
            const bool useSc = side->get() && getBusCount (true) > 1 && getBus (true, 1)->isEnabled() && b.getNumChannels() >= 4;
            const float* keyL = useSc ? b.getReadPointer (2) : b.getReadPointer (0);
            const float* keyR = useSc ? b.getReadPointer (3) : b.getReadPointer (juce::jmin (1, b.getNumChannels() - 1));
            const float a = std::exp (-1.0f / (float) (rate * atk->get() * 0.001)), r = std::exp (-1.0f / (float) (rate * rel->get() * 0.001));
            const float t = thr->get(), slope = 1.0f - 1.0f / ratio->get(), mk = dbToGain (makeup->get());
            auto* l = b.getWritePointer (0);
            auto* rr = b.getWritePointer (juce::jmin (1, b.getNumChannels() - 1));
            float maxGr = 0.0f;
            for (int i = 0; i < n; ++i)
            {
                const float k = juce::jmax (std::abs (keyL[i]), std::abs (keyR[i]));
                env = k > env ? a * env + (1.0f - a) * k : r * env + (1.0f - r) * k;
                const float over = juce::Decibels::gainToDecibels (env, -120.0f) - t;
                const float gr = over > 0.0f ? over * slope : 0.0f;
                maxGr = juce::jmax (maxGr, gr);
                const float g = dbToGain (-gr) * mk;
                l[i] *= g;
                if (rr != l) rr[i] *= g;
            }
            reduction = maxGr;
        }
        std::atomic<float> reduction { 0.0f };
    private:
        juce::AudioParameterFloat *thr, *ratio, *atk, *rel, *makeup;
        juce::AudioParameterBool* side;
        float env = 0.0f;
        double rate = 48000.0;
    };

    //==========================================================================
    class Limiter final : public Base
    {
    public:
        explicit Limiter (const Info& i) : Base (i, effectBuses())
        {
            ceiling = addFloat ("ceil", "Plafond", { -24.0f, 0.0f }, -0.3f, "dB");
            input = addFloat ("in", "Gain d'entree", { 0.0f, 24.0f }, 0.0f, "dB");
            rel = addFloat ("rel", "Release", logRange (1.0f, 500.0f), 60.0f, "ms");
        }
        void prepareToPlay (double sr, int block) override
        {
            lim.prepare ({ sr, (juce::uint32) juce::jmax (1, block), 2 });
            lim.reset();
        }
        void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
        {
            b.applyGain (0, 0, b.getNumSamples(), dbToGain (input->get()));
            if (b.getNumChannels() > 1) b.applyGain (1, 0, b.getNumSamples(), dbToGain (input->get()));
            lim.setThreshold (ceiling->get());
            lim.setRelease (rel->get());
            juce::dsp::AudioBlock<float> blk (b.getArrayOfWritePointers(), (size_t) juce::jmin (2, b.getNumChannels()), (size_t) b.getNumSamples());
            lim.process (juce::dsp::ProcessContextReplacing<float> (blk));
        }
    private:
        juce::AudioParameterFloat *ceiling, *input, *rel;
        juce::dsp::Limiter<float> lim;
    };

    //==========================================================================
    class Reverb final : public Base
    {
    public:
        explicit Reverb (const Info& i) : Base (i, effectBuses())
        {
            size = addFloat ("size", "Taille", { 0.0f, 1.0f }, 0.6f);
            damp = addFloat ("damp", "Amorti", { 0.0f, 1.0f }, 0.45f);
            width = addFloat ("width", "Largeur", { 0.0f, 1.0f }, 1.0f);
            mix = addFloat ("mix", "Mix", { 0.0f, 1.0f }, 0.3f);
            tail = 6.0;
        }
        void prepareToPlay (double sr, int) override { rv.setSampleRate (sr); rv.reset(); }
        void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
        {
            juce::Reverb::Parameters p;
            p.roomSize = size->get();
            p.damping = damp->get();
            p.width = width->get();
            p.wetLevel = mix->get();
            p.dryLevel = 1.0f - mix->get() * 0.5f;
            rv.setParameters (p);
            if (b.getNumChannels() >= 2) rv.processStereo (b.getWritePointer (0), b.getWritePointer (1), b.getNumSamples());
            else rv.processMono (b.getWritePointer (0), b.getNumSamples());
        }
    private:
        juce::AudioParameterFloat *size, *damp, *width, *mix;
        juce::Reverb rv;
    };

    //==========================================================================
    class Delay final : public Base
    {
    public:
        explicit Delay (const Info& i) : Base (i, effectBuses())
        {
            time = addChoice ("time", "Temps", { "1/16", "1/8", u ("1/8 point\xc3\xa9"), "1/4", u ("1/4 point\xc3\xa9"), "1/2", u ("1/2 point\xc3\xa9"), "1 mesure" }, 3);
            fb = addFloat ("fb", "Feedback", { 0.0f, 0.95f }, 0.4f);
            tone = addFloat ("tone", "Couleur", logRange (800.0f, 20000.0f), 7000.0f, "Hz");
            mix = addFloat ("mix", "Mix", { 0.0f, 1.0f }, 0.3f);
            pingpong = addBool ("pp", "Ping-pong", false);
            tail = 8.0;
        }
        void prepareToPlay (double sr, int) override
        {
            rate = sr;
            buf.setSize (2, (int) (sr * 8.0) + 8);
            buf.clear();
            pos = 0;
            lp[0] = lp[1] = 0.0f;
        }
        void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
        {
            static const double beats[] = { 0.25, 0.5, 0.75, 1.0, 1.5, 2.0, 3.0, 4.0 };
            const int N = buf.getNumSamples();
            const int d = juce::jlimit (1, N - 2, (int) (beats[time->getIndex()] * 60.0 / bpm() * rate));
            const float f = fb->get(), m = mix->get();
            const float c = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * tone->get() / (float) rate);
            const bool pp = pingpong->get();
            const int chs = juce::jmin (2, b.getNumChannels());
            auto* L = b.getWritePointer (0);
            auto* R = b.getWritePointer (chs - 1);
            auto* dl = buf.getWritePointer (0);
            auto* dr = buf.getWritePointer (1);
            for (int i = 0; i < b.getNumSamples(); ++i)
            {
                const int rp = (pos - d + N) % N;
                float wl = dl[rp], wr = dr[rp];
                lp[0] += c * (wl - lp[0]);
                lp[1] += c * (wr - lp[1]);
                const float inL = L[i], inR = R[i];
                if (pp)
                {
                    dl[pos] = 0.5f * (inL + inR) + lp[1] * f;
                    dr[pos] = lp[0] * f;
                }
                else
                {
                    dl[pos] = inL + lp[0] * f;
                    dr[pos] = inR + lp[1] * f;
                }
                if (R != L) { L[i] = inL + m * wl; R[i] = inR + m * wr; }
                else L[i] = inL + m * 0.5f * (wl + wr);
                pos = (pos + 1) % N;
            }
        }
    private:
        juce::AudioParameterChoice* time;
        juce::AudioParameterFloat *fb, *tone, *mix;
        juce::AudioParameterBool* pingpong;
        juce::AudioBuffer<float> buf;
        int pos = 0;
        float lp[2] {};
        double rate = 48000.0;
    };

    //==========================================================================
    class Filter final : public Base
    {
    public:
        explicit Filter (const Info& i) : Base (i, effectBuses())
        {
            type = addChoice ("type", "Type", { "Passe-bas", "Passe-haut", "Passe-bande" }, 0);
            cut = addFloat ("cut", u ("Fr\xc3\xa9quence"), logRange (20.0f, 20000.0f), 2000.0f, "Hz");
            res = addFloat ("res", u ("R\xc3\xa9sonance"), logRange (0.5f, 10.0f), 0.71f);
        }
        void prepareToPlay (double sr, int block) override
        {
            f.prepare ({ sr, (juce::uint32) juce::jmax (1, block), 2 });
            f.reset();
            smooth.reset (sr, 0.02);
            smooth.setCurrentAndTargetValue (cut->get());
        }
        void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
        {
            using T = juce::dsp::StateVariableTPTFilterType;
            f.setType (type->getIndex() == 0 ? T::lowpass : type->getIndex() == 1 ? T::highpass : T::bandpass);
            f.setResonance (res->get());
            smooth.setTargetValue (cut->get());
            const int n = b.getNumSamples(), chs = juce::jmin (2, b.getNumChannels());
            for (int i = 0; i < n; ++i)
            {
                if (smooth.isSmoothing() || i == 0) f.setCutoffFrequency (juce::jmin (smooth.getNextValue(), (float) getSampleRate() * 0.45f));
                for (int ch = 0; ch < chs; ++ch)
                    b.getWritePointer (ch)[i] = f.processSample (ch, b.getReadPointer (ch)[i]);
            }
        }
    private:
        juce::AudioParameterChoice* type;
        juce::AudioParameterFloat *cut, *res;
        juce::dsp::StateVariableTPTFilter<float> f;
        juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> smooth { 2000.0f };
    };

    //==========================================================================
    class Chorus final : public Base
    {
    public:
        explicit Chorus (const Info& i) : Base (i, effectBuses())
        {
            rate = addFloat ("rate", "Vitesse", logRange (0.05f, 8.0f), 0.8f, "Hz");
            depth = addFloat ("depth", "Profondeur", { 0.0f, 1.0f }, 0.4f);
            fb = addFloat ("fb", "Feedback", { -0.9f, 0.9f }, 0.0f);
            mix = addFloat ("mix", "Mix", { 0.0f, 1.0f }, 0.5f);
        }
        void prepareToPlay (double sr, int block) override { ch.prepare ({ sr, (juce::uint32) juce::jmax (1, block), 2 }); ch.reset(); }
        void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
        {
            ch.setRate (rate->get());
            ch.setDepth (depth->get());
            ch.setFeedback (fb->get());
            ch.setMix (mix->get());
            ch.setCentreDelay (7.0f);
            juce::dsp::AudioBlock<float> blk (b.getArrayOfWritePointers(), (size_t) juce::jmin (2, b.getNumChannels()), (size_t) b.getNumSamples());
            ch.process (juce::dsp::ProcessContextReplacing<float> (blk));
        }
    private:
        juce::AudioParameterFloat *rate, *depth, *fb, *mix;
        juce::dsp::Chorus<float> ch;
    };

    //==========================================================================
    class Saturation final : public Base
    {
    public:
        explicit Saturation (const Info& i) : Base (i, effectBuses())
        {
            drive = addFloat ("drive", "Drive", { 0.0f, 36.0f }, 12.0f, "dB");
            mix = addFloat ("mix", "Mix", { 0.0f, 1.0f }, 1.0f);
            out = addFloat ("out", "Sortie", { -24.0f, 6.0f }, -6.0f, "dB");
        }
        void prepareToPlay (double, int) override {}
        void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
        {
            const float g = dbToGain (drive->get()), m = mix->get(), o = dbToGain (out->get());
            for (int ch = 0; ch < juce::jmin (2, b.getNumChannels()); ++ch)
            {
                auto* d = b.getWritePointer (ch);
                for (int i = 0; i < b.getNumSamples(); ++i)
                    d[i] = o * ((1.0f - m) * d[i] + m * std::tanh (g * d[i]));
            }
        }
    private:
        juce::AudioParameterFloat *drive, *mix, *out;
    };

    //==========================================================================
    class Utility final : public Base
    {
    public:
        explicit Utility (const Info& i) : Base (i, effectBuses())
        {
            gain = addFloat ("gain", "Gain", { -36.0f, 24.0f }, 0.0f, "dB");
            pan = addFloat ("pan", "Pan", { -1.0f, 1.0f }, 0.0f);
            width = addFloat ("width", u ("Largeur st\xc3\xa9r\xc3\xa9o"), { 0.0f, 2.0f }, 1.0f);
            phase = addBool ("phase", "Inverser la phase", false);
        }
        void prepareToPlay (double, int) override {}
        void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
        {
            if (b.getNumChannels() < 2) return;
            const float g = dbToGain (gain->get()) * (phase->get() ? -1.0f : 1.0f), w = width->get(), p = pan->get();
            const float gl = g * std::cos ((p + 1.0f) * juce::MathConstants<float>::pi * 0.25f) * 1.414f;
            const float gr = g * std::sin ((p + 1.0f) * juce::MathConstants<float>::pi * 0.25f) * 1.414f;
            auto* l = b.getWritePointer (0);
            auto* r = b.getWritePointer (1);
            for (int i = 0; i < b.getNumSamples(); ++i)
            {
                const float m = 0.5f * (l[i] + r[i]), s = 0.5f * (l[i] - r[i]) * w;
                l[i] = (m + s) * gl;
                r[i] = (m - s) * gr;
            }
        }
    private:
        juce::AudioParameterFloat *gain, *pan, *width;
        juce::AudioParameterBool* phase;
    };

    //==========================================================================
    // Sampler : joue un sample partagé avec la room, transposé selon la note
    class Sampler final : public Base
    {
    public:
        explicit Sampler (const Info& i)
            : Base (i, BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true))
        {
            root = new juce::AudioParameterInt (juce::ParameterID { "root", 1 }, u ("Note de base"), 0, 127, 60);
            addHostedParameter (std::unique_ptr<HostedParameter> (root));
            gain = addFloat ("gain", "Volume", { -36.0f, 12.0f }, 0.0f, "dB");
            atk = addFloat ("atk", "Attaque", logRange (0.5f, 2000.0f), 1.0f, "ms");
            rel = addFloat ("rel", "Release", logRange (5.0f, 5000.0f), 120.0f, "ms");
            oneShot = addBool ("one", u ("One-shot (joue tout le sample)"), false);
            tune = addFloat ("tune", "Accordage", { -24.0f, 24.0f }, 0.0f, "demi-tons");
            // un sample qui arrive (téléchargé ou décodé) : on le prend
            watchToken = session->getSamples().watch ([this] { if (getSampleId().isNotEmpty() && currentSample() == nullptr) refresh(); });
        }
        ~Sampler() override
        {
            session->getSamples().unwatch (watchToken);
        }

        juce::String getSampleId() const                 { const juce::ScopedLock sl (idLock); return sampleId; }
        void setSample (const juce::String& id)
        {
            {
                const juce::ScopedLock sl (idLock);
                if (id == sampleId) return;
                sampleId = id;
            }
            refresh();
            updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
        }
        std::shared_ptr<const SampleStore::Sample> currentSample() const { const juce::ScopedLock sl (idLock); return sample; }

        void prepareToPlay (double sr, int) override { rate = sr; for (auto& v : voices) v.active = false; }
        void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer& midi) override
        {
            b.clear();
            const SampleStore::Sample* s = audioSample.load();
            if (s != lastSample) { for (auto& v : voices) v.active = false; lastSample = s; }
            int at = 0;
            for (const auto m : midi)
            {
                render (b, at, m.samplePosition, s);
                at = m.samplePosition;
                const auto msg = m.getMessage();
                if (msg.isNoteOn())
                {
                    startVoice (msg.getNoteNumber(), msg.getFloatVelocity(), s);
                }
                else if (msg.isNoteOff())
                {
                    if (! oneShot->get())
                        for (auto& v : voices)
                            if (v.active && v.note == msg.getNoteNumber()) v.releasing = true;
                }
                else if (msg.isAllNotesOff() || msg.isAllSoundOff())
                {
                    for (auto& v : voices) v.releasing = true;
                }
            }
            render (b, at, b.getNumSamples(), s);
        }

    private:
        struct Voice { bool active = false, releasing = false; int note = 60; double pos = 0.0, step = 1.0; float vel = 1.0f, env = 0.0f; };

        void startVoice (int note, float vel, const SampleStore::Sample* s)
        {
            if (s == nullptr) return;
            Voice* v = nullptr;
            for (auto& x : voices) if (! x.active) { v = &x; break; }
            if (v == nullptr) { v = &voices[0]; for (auto& x : voices) if (x.pos > v->pos) v = &x; }
            v->active = true;
            v->releasing = false;
            v->note = note;
            v->pos = 0.0;
            v->step = std::pow (2.0, (note - root->get() + tune->get()) / 12.0) * s->sampleRate / rate;
            v->vel = vel;
            v->env = 0.0f;
        }

        void render (juce::AudioBuffer<float>& b, int from, int to, const SampleStore::Sample* s)
        {
            if (s == nullptr || to <= from) return;
            const int N = s->audio.getNumSamples();
            const auto* sl = s->audio.getReadPointer (0);
            const auto* sr = s->audio.getReadPointer (1);
            const float g = dbToGain (gain->get());
            const float up = 1.0f / juce::jmax (1.0f, (float) (rate * atk->get() * 0.001));
            const float down = std::exp (-1.0f / juce::jmax (1.0f, (float) (rate * rel->get() * 0.001)));
            auto* L = b.getWritePointer (0);
            auto* R = b.getWritePointer (1);
            for (auto& v : voices)
            {
                if (! v.active) continue;
                for (int i = from; i < to; ++i)
                {
                    const int i0 = (int) v.pos;
                    if (i0 >= N - 1) { v.active = false; break; }
                    const float f = (float) (v.pos - i0);
                    if (v.releasing) { v.env *= down; if (v.env < 1.0e-4f) { v.active = false; break; } }
                    else v.env = juce::jmin (1.0f, v.env + up);
                    const float a = g * v.vel * v.env;
                    L[i] += a * (sl[i0] + f * (sl[i0 + 1] - sl[i0]));
                    R[i] += a * (sr[i0] + f * (sr[i0 + 1] - sr[i0]));
                    v.pos += v.step;
                }
            }
        }

        void refresh()
        {
            auto s = session->getSamples().get (getSampleId());
            const juce::ScopedLock sl (idLock);
            sample = s;
            if (s != nullptr) keep.push_back (s);
            while (keep.size() > 4) keep.erase (keep.begin());
            audioSample = s.get();
        }
        void writeExtra (juce::XmlElement& x) const override { x.setAttribute ("sample", getSampleId()); }
        void readExtra (const juce::XmlElement& x) override
        {
            {
                const juce::ScopedLock sl (idLock);
                sampleId = SampleStore::validId (x.getStringAttribute ("sample"));
            }
            refresh();
        }

        juce::SharedResourcePointer<Session> session;
        juce::AudioParameterInt* root;
        juce::AudioParameterFloat *gain, *atk, *rel, *tune;
        juce::AudioParameterBool* oneShot;
        juce::CriticalSection idLock;
        juce::String sampleId;
        std::shared_ptr<const SampleStore::Sample> sample;
        std::vector<std::shared_ptr<const SampleStore::Sample>> keep;
        std::atomic<const SampleStore::Sample*> audioSample { nullptr };
        const SampleStore::Sample* lastSample = nullptr;
        std::array<Voice, 24> voices;
        double rate = 48000.0;
        int watchToken = 0;

        friend class SamplerView;
    };

    //==========================================================================
    // Interface des sons intégrés : un potard par réglage, aux couleurs de localHeart
    class BuiltinEditor : public juce::AudioProcessorEditor
    {
    public:
        explicit BuiltinEditor (Base& p) : AudioProcessorEditor (p), proc (p)
        {
            setLookAndFeel (&laf);
            for (auto* param : p.getParameters())
            {
                auto* r = dynamic_cast<juce::RangedAudioParameter*> (param);
                if (r == nullptr) continue;
                auto c = std::make_unique<Control>();
                c->label.setText (r->getName (40), juce::dontSendNotification);
                c->label.setJustificationType (juce::Justification::centred);
                c->label.setFont (juce::FontOptions (12.0f));
                addAndMakeVisible (c->label);
                if (auto* ch = dynamic_cast<juce::AudioParameterChoice*> (r))
                {
                    c->combo = std::make_unique<juce::ComboBox>();
                    c->combo->addItemList (ch->choices, 1);
                    addAndMakeVisible (*c->combo);
                    c->comboAtt = std::make_unique<juce::ComboBoxParameterAttachment> (*ch, *c->combo);
                }
                else if (auto* bp = dynamic_cast<juce::AudioParameterBool*> (r))
                {
                    c->toggle = std::make_unique<juce::ToggleButton> ("");
                    addAndMakeVisible (*c->toggle);
                    c->toggleAtt = std::make_unique<juce::ButtonParameterAttachment> (*bp, *c->toggle);
                }
                else
                {
                    c->knob = std::make_unique<juce::Slider> (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow);
                    c->knob->setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 18);
                    c->knob->setColour (juce::Slider::rotarySliderFillColourId, theme::text);
                    c->knob->setColour (juce::Slider::rotarySliderOutlineColourId, theme::lineSoft);
                    c->knob->setColour (juce::Slider::thumbColourId, theme::ivory);
                    c->knob->setColour (juce::Slider::textBoxTextColourId, theme::text);
                    c->knob->setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
                    addAndMakeVisible (*c->knob);
                    c->knobAtt = std::make_unique<juce::SliderParameterAttachment> (*r, *c->knob);
                    c->knob->setDoubleClickReturnValue (true, r->convertFrom0to1 (r->getDefaultValue()));
                }
                controls.push_back (std::move (c));
            }
            setSize (juce::jmax (300, columns() * 104 + 20), 44 + rows() * 118 + 16);
        }
        int columns() const { return juce::jmin (5, juce::jmax (1, (int) controls.size())); }
        int rows() const    { return ((int) controls.size() + columns() - 1) / columns(); }
        ~BuiltinEditor() override { setLookAndFeel (nullptr); }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (theme::bg);
            g.setColour (theme::text);
            g.setFont (juce::FontOptions (16.0f, juce::Font::bold));
            g.drawText (proc.getName().toUpperCase(), 14, 8, getWidth() - 28, 22, juce::Justification::centredLeft);
            g.setColour (theme::faint);
            g.drawHorizontalLine (34, 10.0f, (float) getWidth() - 10.0f);
        }
        void resized() override
        {
            const int cols = juce::jmin (5, juce::jmax (1, (int) controls.size()));
            const int w = (getWidth() - 20) / cols;
            for (size_t i = 0; i < controls.size(); ++i)
            {
                auto cell = juce::Rectangle<int> (10 + (int) (i % (size_t) cols) * w, top() + (int) (i / (size_t) cols) * 118, w, 112).reduced (4);
                auto& c = *controls[i];
                c.label.setBounds (cell.removeFromTop (18));
                if (c.knob) c.knob->setBounds (cell);
                if (c.combo) c.combo->setBounds (cell.withSizeKeepingCentre (cell.getWidth(), 26));
                if (c.toggle) c.toggle->setBounds (cell.withSizeKeepingCentre (26, 26));
            }
        }
    protected:
        virtual int top() const { return 44; }
        Base& proc;
        LHLookAndFeel laf;
    private:
        struct Control
        {
            juce::Label label;
            std::unique_ptr<juce::Slider> knob;
            std::unique_ptr<juce::ComboBox> combo;
            std::unique_ptr<juce::ToggleButton> toggle;
            std::unique_ptr<juce::SliderParameterAttachment> knobAtt;
            std::unique_ptr<juce::ComboBoxParameterAttachment> comboAtt;
            std::unique_ptr<juce::ButtonParameterAttachment> toggleAtt;
        };
        std::vector<std::unique_ptr<Control>> controls;
    };

    // Sampler : forme d'onde, nom, bouton pour charger (ou glisser un fichier dessus)
    class SamplerView final : public BuiltinEditor, public juce::FileDragAndDropTarget, private juce::Timer
    {
    public:
        explicit SamplerView (Sampler& s) : BuiltinEditor (s), sampler (s)
        {
            load.setButtonText ("Charger un sample...");
            load.onClick = [this] { choose(); };
            addAndMakeVisible (load);
            setSize (juce::jmax (getWidth(), 560), top() + rows() * 118 + 16);
            startTimerHz (4);
        }
        void paint (juce::Graphics& g) override
        {
            BuiltinEditor::paint (g);
            auto r = wave();
            g.setColour (theme::recessCol);
            g.fillRoundedRectangle (r.toFloat(), 4.0f);
            g.setColour (theme::faint);
            g.drawRoundedRectangle (r.toFloat(), 4.0f, 1.0f);
            auto s = sampler.currentSample();
            const auto id = sampler.getSampleId();
            g.setFont (juce::FontOptions (13.0f));
            if (s == nullptr)
            {
                g.setColour (theme::dim);
                g.drawText (id.isEmpty() ? juce::String::fromUTF8 ("Glisse un fichier audio ici, ou « Charger un sample… »")
                                         : juce::String::fromUTF8 ("Sample en route depuis la room…"),
                            r, juce::Justification::centred);
                return;
            }
            const int N = s->audio.getNumSamples();
            const float mid = (float) r.getCentreY(), h = r.getHeight() * 0.45f;
            g.setColour (theme::text);
            for (int x = 0; x < r.getWidth(); ++x)
            {
                const int a = (int) ((juce::int64) x * N / r.getWidth()), e = juce::jmax (a + 1, (int) ((juce::int64) (x + 1) * N / r.getWidth()));
                auto range = s->audio.findMinMax (0, a, juce::jmin (e, N) - a);
                g.drawVerticalLine (r.getX() + x, mid - range.getEnd() * h, mid - range.getStart() * h + 1.0f);
            }
            g.setColour (theme::ivory);
            g.drawText (s->name + "  " + juce::String (s->seconds(), 2) + " s", r.reduced (6, 4), juce::Justification::topLeft);
        }
        void resized() override
        {
            BuiltinEditor::resized();
            load.setBounds (getWidth() - 170, 8, 156, 22);
        }
        bool isInterestedInFileDrag (const juce::StringArray& f) override { return f.size() == 1 && SampleStore::isAudioFile (juce::File (f[0])); }
        void filesDropped (const juce::StringArray& f, int, int) override { use (juce::File (f[0])); }
    private:
        int top() const override { return 150; }
        juce::Rectangle<int> wave() const { return { 12, 42, getWidth() - 24, 100 }; }
        void timerCallback() override { repaint (wave()); }
        void choose()
        {
            chooser = std::make_unique<juce::FileChooser> ("Sample", juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                  [this] (const juce::FileChooser& fc) { if (fc.getResult().existsAsFile()) use (fc.getResult()); });
        }
        void use (const juce::File& f)
        {
            juce::String err;
            const auto id = sampler.session->getSamples().addFile (f, err);
            if (id.isEmpty()) { juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "localHeart", err); return; }
            sampler.setSample (id);
            repaint();
        }
        Sampler& sampler;
        juce::TextButton load;
        std::unique_ptr<juce::FileChooser> chooser;
    };

    juce::AudioProcessorEditor* Base::createEditor()
    {
        if (auto* s = dynamic_cast<Sampler*> (this)) return new SamplerView (*s);
        return new BuiltinEditor (*this);
    }

    juce::uint32 hashId (const char* id)
    {
        juce::uint32 h = 2166136261u;
        for (auto* c = id; *c != 0; ++c) h = (h ^ (juce::uint8) *c) * 16777619u;
        return h & 0x7fffffff;
    }
}

const std::vector<Info>& list()
{
    static const std::vector<Info> l {
        { "sampler", "LH Sampler", true, "Sampler" },
        { "eq", "LH Egaliseur", false, "EQ" },
        { "comp", "LH Compresseur", false, "Dynamique" },
        { "limit", "LH Limiteur", false, "Dynamique" },
        { "reverb", "LH Reverb", false, "Espace" },
        { "delay", "LH Delay", false, "Espace" },
        { "filter", "LH Filtre", false, "Filtre" },
        { "chorus", "LH Chorus", false, "Modulation" },
        { "sat", "LH Saturation", false, "Distorsion" },
        { "util", "LH Gain et stereo", false, "Utilitaire" },
    };
    return l;
}

const Info* find (const juce::String& id)
{
    const auto key = id.fromFirstOccurrenceOf ("lh:", false, false).isNotEmpty() ? id.fromFirstOccurrenceOf ("lh:", false, false) : id;
    for (auto& i : list()) if (key == i.id) return &i;
    return nullptr;
}

juce::PluginDescription describe (const Info& i)
{
    juce::PluginDescription d;
    d.name = u (i.name);
    d.descriptiveName = d.name;
    d.pluginFormatName = formatName;
    d.manufacturerName = "localHeart";
    d.category = u (i.category);
    d.fileOrIdentifier = juce::String ("lh:") + i.id;
    d.uniqueId = d.deprecatedUid = (int) hashId (i.id);
    d.isInstrument = i.instrument;
    d.numInputChannels = i.instrument ? 0 : 2;
    d.numOutputChannels = 2;
    d.version = "1.0";
    return d;
}

bool isBuiltin (const juce::PluginDescription& d)
{
    return d.pluginFormatName == formatName;
}

std::unique_ptr<juce::AudioPluginInstance> create (const juce::String& id)
{
    auto* i = find (id);
    if (i == nullptr) return nullptr;
    const juce::String k (i->id);
    if (k == "sampler") return std::make_unique<Sampler> (*i);
    if (k == "eq") return std::make_unique<Eq> (*i);
    if (k == "comp") return std::make_unique<Comp> (*i);
    if (k == "limit") return std::make_unique<Limiter> (*i);
    if (k == "reverb") return std::make_unique<Reverb> (*i);
    if (k == "delay") return std::make_unique<Delay> (*i);
    if (k == "filter") return std::make_unique<Filter> (*i);
    if (k == "chorus") return std::make_unique<Chorus> (*i);
    if (k == "sat") return std::make_unique<Saturation> (*i);
    if (k == "util") return std::make_unique<Utility> (*i);
    return nullptr;
}

juce::String sampleOfState (const juce::String& base64State)
{
    juce::MemoryBlock mb;
    if (! mb.fromBase64Encoding (base64State)) return {};
    auto x = juce::AudioProcessor::getXmlFromBinary (mb.getData(), (int) mb.getSize());
    return x != nullptr ? SampleStore::validId (x->getStringAttribute ("sample")) : juce::String();
}

juce::String samplerStateFor (const juce::String& sampleId, int rootNote, bool oneShot)
{
    juce::XmlElement x ("LH");
    x.setAttribute ("root", juce::jlimit (0, 127, rootNote) / 127.0);
    x.setAttribute ("one", oneShot ? 1.0 : 0.0);
    x.setAttribute ("sample", sampleId);
    juce::MemoryBlock mb;
    juce::AudioProcessor::copyXmlToBinary (x, mb);
    return mb.toBase64Encoding();
}
} // namespace lh::builtin
