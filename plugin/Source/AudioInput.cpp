#include "AudioInput.h"
#include <juce_gui_extra/juce_gui_extra.h>
#include "Theme.h"

namespace lh
{
AudioInput::AudioInput()
{
    writerThread.startThread();
}

AudioInput::~AudioInput()
{
    close();
    dropWriter();
    writerThread.stopThread (2000);
}

juce::File AudioInput::takesFolder()
{
    auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("localHeart").getChildFile ("Prises");
    f.createDirectory();
    return f;
}

juce::String AudioInput::open (double preferredRate)
{
    juce::SharedResourcePointer<UiSettings> ui;
    juce::String type, name;
    juce::BigInteger ins;
    if (std::unique_ptr<juce::XmlElement> saved (juce::XmlDocument::parse (ui->getString ("audioIn.state"))); saved != nullptr)
    {
        type = saved->getStringAttribute ("deviceType");
        name = saved->getStringAttribute ("audioInputDeviceName");
        ins.parseString (saved->getStringAttribute ("audioDeviceInChans"), 2);
    }
    const auto err = openDevice (type, name, ins, preferredRate);
    if (! listening) { dm.addChangeListener (this); listening = true; }
    dm.addAudioCallback (this);
    if (dm.getCurrentAudioDevice() == nullptr && err.isEmpty()) return juce::String::fromUTF8 ("Aucune entrée audio trouvée");
    return err;
}

juce::String AudioInput::openDevice (const juce::String& wantedType, const juce::String& wantedName,
                                     const juce::BigInteger& inputs, double preferredRate)
{
    const auto& types = dm.getAvailableDeviceTypes();
    if (types.isEmpty()) return juce::String::fromUTF8 ("Aucun pilote audio trouvé");
    auto* type = dm.getCurrentDeviceTypeObject();
    for (auto* t : types)
    {
        if (wantedType.isNotEmpty() && t->getTypeName() == wantedType) { type = t; break; }
       #if JUCE_WINDOWS
        if (wantedType.isEmpty() && t->getTypeName().containsIgnoreCase ("Low Latency")) type = t;   // WASAPI, petits buffers
       #endif
    }
    if (type == nullptr) type = types.getFirst();
    if (initialised) type->scanForDevices();            // une carte a pu être branchée depuis
    initialised = true;
    if (type != dm.getCurrentDeviceTypeObject()) dm.setCurrentAudioDeviceType (type->getTypeName(), false);

    const auto ins = type->getDeviceNames (true), outs = type->getDeviceNames (false);
    if (ins.isEmpty()) return juce::String::fromUTF8 ("Aucune entrée audio trouvée");
    auto name = wantedName;
    if (! ins.contains (name))
    {
        name = outs[type->getDefaultDeviceIndex (false)];
        if (name.isEmpty() || ! ins.contains (name)) name = ins[juce::jlimit (0, ins.size() - 1, type->getDefaultDeviceIndex (true))];
    }
    const bool both = outs.contains (name);             // même carte en entrée et en sortie : retour direct possible

    juce::AudioDeviceManager::AudioDeviceSetup setup;
    setup.inputDeviceName = name;
    if (both) setup.outputDeviceName = name;
    setup.useDefaultInputChannels = setup.useDefaultOutputChannels = false;
    setup.inputChannels = inputs;
    if (setup.inputChannels.isZero()) setup.inputChannels.setRange (0, 2, true);
    if (both) setup.outputChannels.setRange (0, 2, true);
    if (std::unique_ptr<juce::AudioIODevice> probe (type->createDevice (setup.outputDeviceName, name)); probe != nullptr)
    {
        setup.sampleRate = probe->getCurrentSampleRate();
        setup.bufferSize = probe->getCurrentBufferSizeSamples();
        const auto rates = probe->getAvailableSampleRates();
        if (setup.sampleRate <= 0.0 && rates.contains (preferredRate)) setup.sampleRate = preferredRate;
       #if JUCE_WINDOWS
        if (setup.bufferSize <= 0 && type->getTypeName().containsIgnoreCase ("Low Latency"))
            for (int b : probe->getAvailableBufferSizes())
                if (b >= 96 && (setup.bufferSize <= 0 || b < setup.bufferSize)) setup.bufferSize = b;
       #endif
    }
    auto err = dm.setAudioDeviceSetup (setup, true);
    if (err.isNotEmpty() && both)
    {
        // La sortie est prise par un autre logiciel : l'entrée seule, le retour passera par FL
        setup.outputDeviceName = {};
        setup.outputChannels.clear();
        err = dm.setAudioDeviceSetup (setup, true);
    }
   #if JUCE_WINDOWS
    if (err.isNotEmpty() && type->getTypeName().containsIgnoreCase ("Low Latency"))
        return openDevice ("Windows Audio", wantedName, inputs, preferredRate);
   #endif
    return err;
}

juce::StringArray AudioInput::deviceNames()
{
    dm.getAvailableDeviceTypes();
    auto* type = dm.getCurrentDeviceTypeObject();
    return type != nullptr ? type->getDeviceNames (true) : juce::StringArray();
}

juce::String AudioInput::deviceName() const
{
    return dm.getAudioDeviceSetup().inputDeviceName;
}

juce::String AudioInput::useDevice (const juce::String& name)
{
    auto* type = dm.getCurrentDeviceTypeObject();
    return openDevice (type != nullptr ? type->getTypeName() : juce::String(), name, {}, 0.0);
}

void AudioInput::close()
{
    setArmed (false);
    dm.removeAudioCallback (this);
    if (listening) { dm.removeChangeListener (this); listening = false; }
    if (initialised) dm.closeAudioDevice();
    recWanted = false;
    if (writing.load()) { finished = true; writing = false; }      // ce qui est déjà enregistré est gardé
    peaks[0] = peaks[1] = 0.0f;
    activeChannels = 0;
    hasDirect = false;
}

bool AudioInput::isOpen() const
{
    return dm.getCurrentAudioDevice() != nullptr && activeChannels.load() > 0;
}

juce::String AudioInput::describe() const
{
    auto* d = dm.getCurrentAudioDevice();
    if (d == nullptr) return juce::String::fromUTF8 ("Entrée fermée");
    const auto names = d->getInputChannelNames();
    juce::StringArray on;
    const auto act = d->getActiveInputChannels();
    for (int i = 0; i < names.size(); ++i)
        if (act[i]) on.add (juce::String (i + 1));
    const double r = d->getCurrentSampleRate();
    const int b = d->getCurrentBufferSizeSamples();
    return d->getName() + juce::String::fromUTF8 (" : entrée") + (on.size() > 1 ? "s " : " ") + on.joinIntoString (" + ") + ", "
           + juce::String ((int) r) + " Hz, " + juce::String (b) + juce::String::fromUTF8 (" échantillons (")
           + juce::String (r > 0 ? b * 1000.0 / r : 0.0, 1).replaceCharacter ('.', ',') + " ms)";
}

double AudioInput::monitorLatencyMs (double hostRate, int hostBlock) const
{
    const double r = rate.load();
    if (r <= 0.0) return 0.0;
    if (isDirect()) return (inputLatency.load() + outputLatency.load()) * 1000.0 / r;
    const double in = juce::jmax (0, inputLatency.load() - deviceBlock.load()) + fifo.latency();
    return in * 1000.0 / r + (hostRate > 0.0 ? hostBlock * 1000.0 / hostRate : 0.0);
}

void AudioInput::changeListenerCallback (juce::ChangeBroadcaster*)
{
    // Carte changée dans les réglages : on rouvre sa sortie avec elle (retour direct), jamais celle d'une autre carte
    auto setup = dm.getAudioDeviceSetup();
    if (auto* type = dm.getCurrentDeviceTypeObject(); type != nullptr && setup.inputDeviceName.isNotEmpty() && ! fixing)
    {
        const auto out = type->getDeviceNames (false).contains (setup.inputDeviceName) ? setup.inputDeviceName : juce::String();
        if (setup.outputDeviceName.isNotEmpty() && setup.outputDeviceName != out)
        {
            const juce::ScopedValueSetter<bool> g (fixing, true);
            openDevice (type->getTypeName(), setup.inputDeviceName, setup.useDefaultInputChannels ? juce::BigInteger() : setup.inputChannels, 0.0);
        }
    }
    // La carte et les entrées choisies sont gardées pour la prochaine fois
    if (auto xml = dm.createStateXml())
    {
        juce::SharedResourcePointer<UiSettings> ui;
        ui->setQuiet ("audioIn.state", xml->toString (juce::XmlElement::TextFormat().singleLine()));
    }
}

void AudioInput::audioDeviceAboutToStart (juce::AudioIODevice* d)
{
    const int ch = juce::jlimit (0, 2, d->getActiveInputChannels().countNumberOfSetBits());
    const int most = juce::jmax (4096, d->getCurrentBufferSizeSamples() * 2);
    scratch.setSize (2, most, false, true, true);
    heard.setSize (2, most, false, true, true);
    rate = d->getCurrentSampleRate();
    deviceBlock = d->getCurrentBufferSizeSamples();
    inputLatency = d->getInputLatencyInSamples();
    outputLatency = d->getOutputLatencyInSamples();
    hasDirect = ! d->getActiveOutputChannels().isZero();
    slow = {};
    autoFrom = -1;
    directGain = 0.0f;
    loud = 0;
    fifo.restart();
    activeChannels = ch;
}

void AudioInput::audioDeviceStopped()
{
    activeChannels = 0;
    hasDirect = false;
    if (writing.load()) { finished = true; writing = false; }
}

int AudioInput::pickInput (int ch) const
{
    if (ch <= 1) return 0;
    if (routeInsert.load() >= 0 && routeChans.load() > 0) return routeChans.load() - 1;
    switch (chans.load())
    {
        case ch1: return 0;
        case ch2: return 1;
        case chStereo: return -1;
        default: return autoFrom;
    }
}

void AudioInput::audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut, int n,
                                                   const juce::AudioIODeviceCallbackContext&)
{
    const double nowMs = juce::Time::getMillisecondCounterHiRes();
    for (int c = 0; c < numOut; ++c) if (out[c] != nullptr) juce::FloatVectorOperations::clear (out[c], n);
    const int ch = juce::jmin (2, numIn);
    if (ch <= 0 || n > scratch.getNumSamples()) return;

    // Gain, puis vumètres (ce qui sera enregistré)
    const float g = juce::Decibels::decibelsToGain (gainDb.load(), -100.0f);
    const float fall = (float) std::pow (0.35, n / (0.1 * juce::jmax (8000.0, rate.load())));
    const float forget = (float) std::exp (-n / (4.0 * juce::jmax (8000.0, rate.load())));
    float top = 0.0f;
    for (int c = 0; c < ch; ++c)
    {
        auto* dst = scratch.getWritePointer (c);
        if (in[c] != nullptr) juce::FloatVectorOperations::multiply (dst, in[c], g, n);
        else juce::FloatVectorOperations::clear (dst, n);
        const auto mm = juce::FloatVectorOperations::findMinAndMax (dst, n);
        const float pk = juce::jmax (std::abs (mm.getStart()), std::abs (mm.getEnd()));
        peaks[(size_t) c] = juce::jmax (pk, peaks[(size_t) c].load() * fall);
        if (pk >= 0.999f) clips[(size_t) c] = true;
        slow[(size_t) c] = juce::jmax (pk, slow[(size_t) c] * forget);
        if (writing.load()) takePeak[(size_t) c] = juce::jmax (pk, takePeak[(size_t) c].load());
        top = juce::jmax (top, pk / juce::jmax (1.0e-6f, g));
    }
    if (ch == 1) peaks[1] = peaks[0].load();
    // Une seule entrée branchée (micro sur l'entrée 1 d'une carte 2 entrées) : sa voix va au centre
    if (ch == 2 && juce::jmax (slow[0], slow[1]) > 0.004f)
        autoFrom = slow[1] < slow[0] * 0.02f ? 0 : slow[0] < slow[1] * 0.02f ? 1 : -1;

    // Ce qu'on entend : en stéréo (une entrée seule va des deux côtés)
    const bool viaFl = routeInsert.load() >= 0 || (monitor.load() && ! isDirect());
    const bool direct = isDirect() && numOut > 0;
    if (viaFl || direct || directGain > 0.0f)
    {
        const int from = pickInput (ch);
        const std::array<float, 4> next = from == 0 ? std::array<float, 4> { 1.0f, 0.0f, 1.0f, 0.0f }
                                        : from == 1 ? std::array<float, 4> { 0.0f, 1.0f, 0.0f, 1.0f }
                                                    : std::array<float, 4> { 1.0f, 0.0f, 0.0f, 1.0f };
        for (int c = 0; c < 2; ++c)
        {
            const size_t k = (size_t) c * 2;
            heard.copyFromWithRamp (c, 0, scratch.getReadPointer (0), n, mix[k], next[k]);
            if (ch > 1) heard.addFromWithRamp (c, 0, scratch.getReadPointer (1), n, mix[k + 1], next[k + 1]);
        }
        mix = next;
        if (viaFl) fifo.write (heard.getReadPointer (0), heard.getReadPointer (1), n);
        const float target = direct ? 1.0f : 0.0f;
        if (direct || directGain > 0.0f)
        {
            for (int c = 0; c < juce::jmin (2, numOut); ++c)
                if (out[c] != nullptr)
                {
                    juce::FloatVectorOperations::copy (out[c], heard.getReadPointer (c), n);
                    juce::AudioBuffer<float> view (const_cast<float**> (out) + c, 1, n);
                    view.applyGainRamp (0, n, directGain, target);
                }
            directGain = target;
        }

        // Larsen : le micro reprend les enceintes et tout sature. On coupe le retour avant que ça fasse mal.
        loud = top >= 0.98f ? loud + n : juce::jmax (0, loud - n * 2);
        if (loud > (int) (0.7 * rate.load()) && monitor.load())
        {
            monitor = false;
            howl = true;
            loud = 0;
        }
    }

    // Enregistrement : la prise commence à l'instant où on entend le départ de la lecture
    // (retard de la sortie de FL + retard de l'entrée), pour tomber en place
    if (recWanted.load() && ! finished.load())
    {
        const juce::ScopedTryLock sl (writerLock);
        if (sl.isLocked() && writer != nullptr && (writing.load() || recFresh.exchange (false)))
        {
            if (! writing.load())
            {
                written = 0;
                takePeak[0] = takePeak[1] = 0.0f;
                const double outMs = hasDirect.load() && rate.load() > 0.0 ? outputLatency.load() * 1000.0 / rate.load() : hostLatencyMs.load();
                const double ms = recStartMs.load() - nowMs + outMs;
                skip = juce::jlimit (0, (int) rate.load(), juce::roundToInt (ms * 0.001 * rate.load()) + inputLatency.load());
                writing = true;
            }
            const int s = juce::jmin (skip, n);
            skip -= s;
            if (n - s > 0)
            {
                const float* ptr[2] = { scratch.getReadPointer (0, s), scratch.getReadPointer (juce::jmin (1, ch - 1), s) };
                if (writer->write (ptr, n - s)) written += n - s;
            }
        }
    }
    else if (writing.load())
    {
        finished = true;             // dans cet ordre : poll() ne jette jamais une prise en cours
        writing = false;
    }
}

void AudioInput::transport (bool recordNow, double ppq, int latencySamples, double hostRate)
{
    if (recordNow && ! recWanted.load())
    {
        recStartPpq = ppq;
        recStartMs = juce::Time::getMillisecondCounterHiRes();
        hostLatencyMs = hostRate > 0.0 ? latencySamples * 1000.0 / hostRate : 0.0;
        recFresh = true;
        recWanted = true;
    }
    else if (! recordNow && recWanted.load())
        recWanted = false;
}

void AudioInput::addMonitor (juce::AudioBuffer<float>& buf, int n, double hostRate, int hostBlock)
{
    if (rate.load() <= 0.0 || hostRate <= 0.0 || buf.getNumChannels() < 2) return;
    fifo.addTo (buf.getWritePointer (0), buf.getWritePointer (1), n, rate.load() / hostRate, deviceBlock.load(), hostBlock,
                ! monitor.load() || isDirect());
}

void AudioInput::addToInsert (juce::AudioBuffer<float>& buf, int n, double hostRate, int hostBlock)
{
    if (rate.load() <= 0.0 || hostRate <= 0.0 || buf.getNumChannels() < 2) return;
    fifo.addTo (buf.getWritePointer (0), buf.getWritePointer (1), n, rate.load() / hostRate, deviceBlock.load(), hostBlock);
}

void AudioInput::setArmed (bool on)
{
    armed = on;
    if (on && isOpen() && writer == nullptr && ! writing.load() && ! finished.load()) prepareWriter();
}

void AudioInput::prepareWriter()
{
    const double r = rate.load();
    const int ch = activeChannels.load();
    if (r <= 0.0 || ch <= 0) return;
    auto file = takesFolder().getNonexistentChildFile ("prise", ".wav", false);
    std::unique_ptr<juce::OutputStream> os (new juce::FileOutputStream (file));
    if (static_cast<juce::FileOutputStream*> (os.get())->failedToOpen()) return;
    auto w = juce::WavAudioFormat().createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (r).withNumChannels (ch).withBitsPerSample (24));
    if (w == nullptr) return;
    auto tw = std::make_unique<juce::AudioFormatWriter::ThreadedWriter> (w.release(), writerThread, 1 << 17);
    const juce::ScopedLock sl (writerLock);
    writer = std::move (tw);
    writerFile = file;
    writerChannels = ch;
}

void AudioInput::dropWriter()
{
    std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> w;
    {
        const juce::ScopedLock sl (writerLock);
        w = std::move (writer);
    }
    w.reset();
    if (writerFile != juce::File()) writerFile.deleteFile();
    writerFile = juce::File();
}

juce::File AudioInput::tidy (const juce::File& file, int from, double r)
{
    // Une entrée seule -> mono ; et au-delà de ce que la room accepte (64 Mo), en FLAC (même son, deux fois plus léger)
    const bool big = file.getSize() > (from >= 0 ? 120 : 60) * 1024 * 1024;
    if (from < 0 && ! big) return file;
    std::unique_ptr<juce::AudioFormatReader> in (juce::WavAudioFormat().createReaderFor (file.createInputStream().release(), true));
    if (in == nullptr) return file;
    const auto dst = file.getSiblingFile (file.getFileNameWithoutExtension() + (from >= 0 ? "-mono" : "-st") + (big ? ".flac" : ".wav"));
    dst.deleteFile();
    std::unique_ptr<juce::OutputStream> os (new juce::FileOutputStream (dst));
    const auto opts = juce::AudioFormatWriterOptions().withSampleRate (r).withNumChannels (from >= 0 ? 1 : (int) in->numChannels).withBitsPerSample (24);
    std::unique_ptr<juce::AudioFormatWriter> w;
    if (big) w = juce::FlacAudioFormat().createWriterFor (os, opts);
    else     w = juce::WavAudioFormat().createWriterFor (os, opts);
    if (w == nullptr) return file;
    juce::AudioBuffer<float> b ((int) in->numChannels, 1 << 15);
    for (juce::int64 p = 0; p < in->lengthInSamples; p += b.getNumSamples())
    {
        const int k = (int) juce::jmin ((juce::int64) b.getNumSamples(), in->lengthInSamples - p);
        in->read (&b, 0, k, p, true, true);
        const float* one[] = { b.getReadPointer (juce::jlimit (0, b.getNumChannels() - 1, from)) };
        if (! (from >= 0 ? w->writeFromFloatArrays (one, 1, k) : w->writeFromAudioSampleBuffer (b, 0, k))) { w.reset(); dst.deleteFile(); return file; }
    }
    w.reset();
    in.reset();
    file.deleteFile();
    return dst;
}

bool AudioInput::poll (Take& take)
{
    bool ready = false;
    const bool busy = writing.load();                // lu avant « finished »
    if (finished.load())
    {
        std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> w;
        {
            const juce::ScopedLock sl (writerLock);
            w = std::move (writer);
        }
        w.reset();                                   // vide ce qui reste et ferme le fichier
        const double r = rate.load();
        if (written.load() > 0 && r > 0.0)
        {
            const float p0 = takePeak[0].load(), p1 = takePeak[1].load();
            int from = -1;
            if (writerChannels == 2)
            {
                const int c = chans.load();
                from = c == ch1 ? 0 : c == ch2 ? 1 : c == chStereo ? -1 : p1 < p0 * 0.02f ? 0 : p0 < p1 * 0.02f ? 1 : -1;
            }
            const float peak = from == 0 ? p0 : from == 1 ? p1 : juce::jmax (p0, p1);
            take = { tidy (writerFile, from, r), recStartPpq.load(), (double) written.load() / r, peak };
            ready = true;
        }
        else
            writerFile.deleteFile();
        writerFile = juce::File();
        written = 0;
        finished = false;
    }
    const bool want = armed.load() && isOpen();
    if (want && writer == nullptr && ! busy) prepareWriter();
    else if (! want && writer != nullptr && ! busy && ! ready && ! finished.load()) dropWriter();
    return ready;
}
}
