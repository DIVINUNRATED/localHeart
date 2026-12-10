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
    juce::String err;
    if (! initialised)
    {
        std::unique_ptr<juce::XmlElement> saved (juce::XmlDocument::parse (ui->getString ("audioIn.state")));
        err = dm.initialise (2, 0, saved.get(), true);
        initialised = true;
        if (saved == nullptr && preferredRate > 0.0)
        {
            auto setup = dm.getAudioDeviceSetup();
            if (auto* d = dm.getCurrentAudioDevice(); d != nullptr && d->getAvailableSampleRates().contains (preferredRate))
            {
                setup.sampleRate = preferredRate;
                err = dm.setAudioDeviceSetup (setup, true);
            }
        }
    }
    else
        dm.restartLastAudioDevice();
    if (! listening) { dm.addChangeListener (this); listening = true; }
    dm.addAudioCallback (this);
    if (dm.getCurrentAudioDevice() == nullptr && err.isEmpty()) err = juce::String::fromUTF8 ("Aucune entrée audio trouvée");
    return err;
}

void AudioInput::close()
{
    dm.removeAudioCallback (this);
    if (listening) { dm.removeChangeListener (this); listening = false; }
    if (initialised) dm.closeAudioDevice();
    recWanted = false;
    writing = false;
    peaks[0] = peaks[1] = 0.0f;
    activeChannels = 0;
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

void AudioInput::changeListenerCallback (juce::ChangeBroadcaster*)
{
    // Chaque réglage changé (carte, entrées, fréquence, buffer) est gardé pour la prochaine fois
    if (auto xml = dm.createStateXml())
    {
        juce::SharedResourcePointer<UiSettings> ui;
        ui->setQuiet ("audioIn.state", xml->toString (juce::XmlElement::TextFormat().singleLine()));
    }
}

void AudioInput::audioDeviceAboutToStart (juce::AudioIODevice* d)
{
    const int ch = juce::jlimit (0, 2, d->getActiveInputChannels().countNumberOfSetBits());
    scratch.setSize (2, juce::jmax (4096, d->getCurrentBufferSizeSamples() * 2), false, true, true);
    rate = d->getCurrentSampleRate();
    inputLatency = d->getInputLatencyInSamples();
    fifo.reset();
    activeChannels = ch;
}

void AudioInput::audioDeviceStopped()
{
    activeChannels = 0;
    if (writing.load()) { writing = false; finished = true; }
}

void AudioInput::audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut, int n,
                                                   const juce::AudioIODeviceCallbackContext&)
{
    for (int c = 0; c < numOut; ++c) if (out[c] != nullptr) juce::FloatVectorOperations::clear (out[c], n);
    const int ch = juce::jmin (2, numIn);
    if (ch <= 0 || n > scratch.getNumSamples()) return;

    // Gain, puis vumètres (ce qui sera enregistré)
    const float g = juce::Decibels::decibelsToGain (gainDb.load(), -100.0f);
    for (int c = 0; c < ch; ++c)
    {
        auto* dst = scratch.getWritePointer (c);
        if (in[c] != nullptr) juce::FloatVectorOperations::multiply (dst, in[c], g, n);
        else juce::FloatVectorOperations::clear (dst, n);
        const auto mm = juce::FloatVectorOperations::findMinAndMax (dst, n);
        const float pk = juce::jmax (std::abs (mm.getStart()), std::abs (mm.getEnd()));
        peaks[(size_t) c] = juce::jmax (pk, peaks[(size_t) c].load() * 0.92f);
        if (pk >= 0.999f) clips[(size_t) c] = true;
    }
    if (ch == 1) peaks[1] = peaks[0].load();

    // Écoute : en stéréo (une entrée mono va des deux côtés)
    if (monitor.load() || routeInsert.load() >= 0)
    {
        const auto w = fifo.write (juce::jmin (n, fifo.getFreeSpace()));
        auto put = [&] (int start, int size, int from)
        {
            for (int c = 0; c < 2; ++c)
                if (size > 0) fifoBuf.copyFrom (c, start, scratch, juce::jmin (c, ch - 1), from, size);
        };
        put (w.startIndex1, w.blockSize1, 0);
        put (w.startIndex2, w.blockSize2, w.blockSize1);
    }

    // Enregistrement : on saute la latence (entrée + sortie de FL) pour que la prise tombe en place
    if (recWanted.load() && ! finished.load())
    {
        const juce::ScopedTryLock sl (writerLock);
        if (sl.isLocked() && writer != nullptr)
        {
            if (! writing.load())
            {
                writing = true;
                written = 0;
                skip = inputLatency.load() + hostLatency.load();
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
        writing = false;
        finished = true;
    }
}

void AudioInput::transport (bool recordNow, double ppq, int latencySamples)
{
    if (recordNow && ! recWanted.load())
    {
        recStartPpq = ppq;
        hostLatency = latencySamples;
        recWanted = true;
    }
    else if (! recordNow && recWanted.load())
        recWanted = false;
}

void AudioInput::addMonitor (juce::AudioBuffer<float>& buf, int n, double hostRate)
{
    if (! monitor.load() || std::abs (rate.load() - hostRate) > 1.0) { fifo.reset(); return; }
    // Pas plus de 2 blocs d'avance : sinon on rattrape (les deux horloges dérivent un peu)
    if (fifo.getNumReady() > n * 3) { auto skipR = fifo.read (fifo.getNumReady() - n); juce::ignoreUnused (skipR); }
    const auto r = fifo.read (juce::jmin (n, fifo.getNumReady()));
    for (int c = 0; c < juce::jmin (2, buf.getNumChannels()); ++c)
    {
        if (r.blockSize1 > 0) buf.addFrom (c, 0, fifoBuf, c, r.startIndex1, r.blockSize1);
        if (r.blockSize2 > 0) buf.addFrom (c, r.blockSize1, fifoBuf, c, r.startIndex2, r.blockSize2);
    }
}

void AudioInput::addToInsert (juce::AudioBuffer<float>& buf, int n, double hostRate)
{
    if (std::abs (rate.load() - hostRate) > 1.0) { fifo.reset(); return; }
    if (fifo.getNumReady() > n * 3) { auto skipR = fifo.read (fifo.getNumReady() - n); juce::ignoreUnused (skipR); }
    const auto r = fifo.read (juce::jmin (n, fifo.getNumReady()));
    const int mode = routeChans.load();
    for (int c = 0; c < juce::jmin (2, buf.getNumChannels()); ++c)
    {
        const int from = mode == 1 ? 0 : mode == 2 ? 1 : c;
        if (r.blockSize1 > 0) buf.addFrom (c, 0, fifoBuf, from, r.startIndex1, r.blockSize1);
        if (r.blockSize2 > 0) buf.addFrom (c, r.blockSize1, fifoBuf, from, r.startIndex2, r.blockSize2);
    }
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

bool AudioInput::poll (Take& take)
{
    bool ready = false;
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
            take = { writerFile, recStartPpq.load(), (double) written.load() / r };
            ready = true;
        }
        else
            writerFile.deleteFile();
        writerFile = juce::File();
        written = 0;
        finished = false;
    }
    const bool want = armed.load() && isOpen();
    if (want && writer == nullptr && ! writing.load()) prepareWriter();
    else if (! want && writer != nullptr && ! writing.load()) dropWriter();
    return ready;
}
}
