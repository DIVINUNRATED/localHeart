#include "AudioPage.h"
#include "PluginProcessor.h"
#include "Icons.h"

using namespace theme;
using icons::u8;

namespace
{
    // Le choix de carte son vient de JUCE, en anglais : on le traduit
    void frenchDeviceSelector()
    {
        if (juce::LocalisedStrings::getCurrentMappings() != nullptr) return;
        const char* pairs[][2] = {
            { "Audio device type:", "Pilote :" }, { "Device:", u8"Carte son :" }, { "Input:", u8"Entrée :" }, { "Output:", "Sortie :" },
            { "Active input channels:", u8"Entrées utilisées :" }, { "Active output channels:", "Sorties utilisées :" },
            { "Sample rate:", u8"Fréquence :" }, { "Audio buffer size:", "Buffer :" }, { "Control Panel", "Panneau de la carte" },
            { "Opens the device's own control panel", u8"Ouvre le panneau de réglages de la carte son" },
            { "Reset Device", u8"Réinitialiser" }, { "Test", "Tester" }, { "none", "aucune" },
            { "(no audio input channels found)", u8"(aucune entrée trouvée)" }, { "Show advanced settings...", u8"Réglages avancés..." },
            { "Error when trying to open audio device!", u8"Impossible d'ouvrir la carte son !" },
            { "Resets the audio interface - sometimes needed after changing a device's properties in its custom control panel",
              u8"Relance la carte son (utile après un changement dans son panneau)" },
        };
        juce::String file ("language: French\ncountries: fr be ch ca\n");
        for (auto& pr : pairs)
            file << "\"" << pr[0] << "\" = \"" << juce::String::fromUTF8 (pr[1]) << "\"\n";
        juce::LocalisedStrings::setCurrentMappings (new juce::LocalisedStrings (file, false));
    }
}

AudioPage::AudioPage (LocalHeartProcessor& p) : proc (p)
{
    frenchDeviceSelector();
    view.setViewedComponent (&content, false);
    view.setScrollBarsShown (true, false);
    view.setScrollBarThickness (8);
    addAndMakeVisible (view);
    content.painter = [this] (juce::Graphics& g) { paintContent (g); };

    enable.setButtonText (u8 ("Entrée audio : micro, guitare, entrées analogiques de la carte son"));
    enable.onClick = [this] { setInputOn (enable.getToggleState()); };
    monitorBtn.setButtonText (u8 ("M'entendre (avec un casque : des enceintes feraient un larsen)"));
    monitorBtn.onClick = [this]
    {
        ui->setQuiet ("audioIn.monitor", monitorBtn.getToggleState());
        if (auto* ai = proc.findAudioInput()) ai->monitor = monitorBtn.getToggleState();
    };
    armBtn.setButtonText (u8 ("Armer : REC (touche R) + lecture enregistre l'entrée dans la playlist, partagée avec la room"));
    armBtn.onClick = [this] { if (auto* ai = proc.findAudioInput()) ai->setArmed (armBtn.getToggleState()); sync(); };
    recBtn.onClick = [this]
    {
        // Enregistrer tout de suite : arme l'entrée, allume REC et lance la lecture (si FL ne joue pas déjà)
        auto& s = proc.getSession();
        auto* ai = proc.findAudioInput();
        if (ai == nullptr || ! ai->isOpen()) return;
        if (s.isRecording() && (proc.isPlaying() || ai->isRecording()))
        {
            proc.stopRec();
            proc.stop();
        }
        else
        {
            proc.startRec();
            proc.play();
        }
        sync();
    };
    gain.setRange (-24.0, 24.0, 0.1);
    gain.setDoubleClickReturnValue (true, 0.0);
    gain.setTextValueSuffix (" dB");
    gain.setValue (ui->getString ("audioIn.gain", "0").getDoubleValue(), juce::dontSendNotification);
    gain.onValueChange = [this]
    {
        ui->setQuiet ("audioIn.gain", gain.getValue());
        if (auto* ai = proc.findAudioInput()) ai->gainDb = (float) gain.getValue();
    };
    for (auto* c : std::initializer_list<juce::Component*> { &enable, &monitorBtn, &armBtn, &recBtn, &gain })
        content.addAndMakeVisible (c);
    sync();
}

AudioPage::~AudioPage()
{
    selector.reset();
}

void AudioPage::visibilityChanged()
{
    if (isVisible()) { startTimerHz (30); sync(); }
    else stopTimer();
}

void AudioPage::setInputOn (bool on, bool remember)
{
    if (remember) ui->setQuiet ("audioIn.on", on);
    error.clear();
    if (on)
    {
        error = proc.openAudioInput();
        auto& ai = proc.getAudioInput();
        if (selector == nullptr)
        {
            selector = std::make_unique<juce::AudioDeviceSelectorComponent> (ai.getDeviceManager(), 1, 2, 0, 0, false, false, true, false);
            selector->setItemHeight (26);
            content.addAndMakeVisible (*selector);
        }
    }
    else
    {
        selector.reset();
        if (auto* ai = proc.findAudioInput()) { ai->close(); }
    }
    sync();
    layoutContent();
    repaint();
}

void AudioPage::sync()
{
    auto* ai = proc.findAudioInput();
    const bool open = ai != nullptr && ai->isOpen();
    // Micro ouvert par la fenêtre REC : la page suit
    if (open && selector == nullptr && isVisible()) { setInputOn (true, false); return; }
    if (! open && selector != nullptr && error.isEmpty() && ai != nullptr && ai->getDeviceManager().getCurrentAudioDevice() == nullptr) { selector.reset(); layoutContent(); }
    gain.setValue (ui->getString ("audioIn.gain", "0").getDoubleValue(), juce::dontSendNotification);
    enable.setToggleState (selector != nullptr, juce::dontSendNotification);
    monitorBtn.setToggleState (ai != nullptr ? ai->monitor.load() : ui->getBool ("audioIn.monitor", true), juce::dontSendNotification);
    armBtn.setToggleState (ai != nullptr && ai->isArmed(), juce::dontSendNotification);
    for (auto* c : std::initializer_list<juce::Component*> { &monitorBtn, &armBtn, &recBtn, &gain }) c->setEnabled (open);
    const bool rec = ai != nullptr && ai->isRecording();
    recBtn.setButtonText (rec ? u8 ("■  ARRÊTER L'ENREGISTREMENT") : u8 ("●  ENREGISTRER MAINTENANT"));
    recBtn.setColour (juce::TextButton::buttonColourId, rec ? juce::Colour (ledRed) : panel2);
}

juce::String AudioPage::hostLine() const
{
    const double sr = proc.getSampleRate();
    const int bs = proc.getBlockSize();
    juce::String s;
    s << juce::PluginHostType().getHostDescription() << " (" << juce::AudioProcessor::getWrapperTypeDescription (proc.wrapperType) << ") : "
      << (sr > 0 ? juce::String ((int) sr) + " Hz" : u8 ("pas encore lancé"));
    if (sr > 0 && bs > 0) s << u8 (", blocs de ") << bs << u8 (" échantillons (") << juce::String (bs * 1000.0 / sr, 1).replaceCharacter ('.', ',') << " ms)";
    s << ", " << proc.getTotalNumOutputChannels() << " sorties";
    return s;
}

juce::String AudioPage::statusText() const
{
    auto* ai = proc.findAudioInput();
    if (ai == nullptr || selector == nullptr) return u8 ("Entrée fermée.");
    if (error.isNotEmpty()) return u8 ("Erreur : ") + error;
    if (! ai->isOpen()) return u8 ("Choisis une carte son et au moins une entrée.");
    juce::String s = ai->describe();
    if (ai->monitor.load())
        s << (ai->isDirect() ? u8 ("\nRetour direct par la carte son : ") : u8 ("\nRetour par FL : "))
          << juce::roundToInt (ai->monitorLatencyMs (proc.getSampleRate(), proc.getBlockSize())) << " ms";
    if (ai->isRecording()) s << u8 ("\n●  Enregistre : ") << juce::String (ai->recordedSeconds(), 1) << " s";
    else if (ai->isArmed()) s << u8 ("\nArmé : appuie sur REC puis lecture (ou « Enregistrer maintenant »).");
    if (proc.getLastTake().isNotEmpty()) s << "\n" << proc.getLastTake();
    return s;
}

void AudioPage::timerCallback()
{
    bool dirty = false;
    if (auto* ai = proc.findAudioInput())
        for (int c = 0; c < 2; ++c)
        {
            const float l = ai->level (c);
            if (std::abs (l - shown[(size_t) c]) > 0.002f) { shown[(size_t) c] = l; dirty = true; }
            if (ai->takeClip (c)) { clipHold[(size_t) c] = 60; dirty = true; }
            else if (clipHold[(size_t) c] > 0 && --clipHold[(size_t) c] == 0) dirty = true;
        }
    if (selector != nullptr && selector->getHeight() != selectorH) layoutContent();
    const auto st = statusText();
    if (st != lastStatus) { lastStatus = st; sync(); dirty = true; }
    if (dirty) content.repaint();
}

void AudioPage::resized()
{
    view.setBounds (getLocalBounds());
    layoutContent();
}

void AudioPage::layoutContent()
{
    const int w = juce::jmax (300, view.getWidth() - 10);
    auto r = juce::Rectangle<int> (0, 0, w, 10000);
    r.removeFromTop (18);                                // « SORTIE »
    hostArea = r.removeFromTop (44);
    r.removeFromTop (12);
    inputHead = r.removeFromTop (18);                    // « ENTRÉE »
    enable.setBounds (r.removeFromTop (28));
    r.removeFromTop (6);
    if (selector != nullptr)
    {
        selector->setBounds (r.getX(), r.getY(), w, selector->getHeight() > 0 ? selector->getHeight() : 200);
        selectorH = selector->getHeight();
        r.removeFromTop (selectorH + 6);
    }
    meterArea = r.removeFromTop (44);
    r.removeFromTop (6);
    auto g = r.removeFromTop (28);
    g.removeFromLeft (110);
    gain.setBounds (g);
    r.removeFromTop (6);
    monitorBtn.setBounds (r.removeFromTop (28));
    armBtn.setBounds (r.removeFromTop (28));
    r.removeFromTop (6);
    recBtn.setBounds (r.removeFromTop (32).withWidth (juce::jmin (300, w)));
    r.removeFromTop (8);
    statusArea = r.removeFromTop (84);
    content.setSize (w, statusArea.getBottom() + 10);
}

void AudioPage::paint (juce::Graphics&) {}

void AudioPage::paintContent (juce::Graphics& g)
{
    auto hostR = hostArea;
    auto head = [&] (const juce::String& t, juce::Rectangle<int> r)
    {
        g.setColour (dim);
        g.setFont (caps (12.0f));
        g.drawText (t, r, juce::Justification::centredLeft);
    };
    head (u8 ("SORTIE : CELLE DE FL STUDIO"), { 0, 0, hostR.getWidth(), 18 });
    g.setColour (text);
    g.setFont (font (13.0f));
    g.drawFittedText (hostLine(), hostR.removeFromTop (20), juce::Justification::centredLeft, 1, 0.8f);
    g.setColour (dim);
    g.setFont (font (12.0f));
    g.drawFittedText (u8 ("Carte son, fréquence et buffer de la sortie se règlent dans FL : Options > Audio settings."),
                      hostR, juce::Justification::centredLeft, 1, 0.8f);
    head (u8 ("ENTRÉE (ENREGISTRER)"), inputHead);

    // Vumètres : un par entrée, échelle en dB, témoin rouge quand ça sature
    auto m = meterArea;
    g.setFont (font (11.0f));
    auto* ai = proc.findAudioInput();
    const int nch = ai != nullptr ? juce::jmax (1, ai->numChannels()) : 1;
    for (int c = 0; c < 2; ++c)
    {
        auto row = m.removeFromTop (18);
        m.removeFromTop (4);
        g.setColour (c < nch ? text : faint);
        g.drawText (c == 0 ? (nch > 1 ? "G" : "IN") : "D", row.removeFromLeft (24), juce::Justification::centredLeft);
        auto led = row.removeFromRight (18).reduced (3);
        g.setColour (clipHold[(size_t) c] > 0 ? juce::Colour (ledRed) : recessCol);
        g.fillRect (led);
        g.setColour (faint);
        g.drawRect (led, 1);
        row.removeFromRight (6);
        auto bar = row.withTrimmedLeft (86);
        g.setColour (recessCol);
        g.fillRect (bar);
        const float db = juce::Decibels::gainToDecibels (shown[(size_t) c], -60.0f);
        const float frac = juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
        auto fill = bar.reduced (1).toFloat();
        fill = fill.withWidth (fill.getWidth() * frac);
        g.setGradientFill (juce::ColourGradient::horizontal (text.withAlpha (0.7f), (float) bar.getX(), juce::Colour (ledRed), (float) bar.getRight()));
        g.fillRect (fill);
        for (int d : { -48, -36, -24, -12, -6, 0 })
        {
            const int x = bar.getX() + (int) (bar.getWidth() * (d + 60) / 60.0f);
            g.setColour (lineSoft);
            g.drawVerticalLine (x, (float) bar.getY(), (float) bar.getBottom());
        }
        g.setColour (faint);
        g.drawRect (bar, 1);
        if (c == 0)
        {
            g.setColour (dim);
            g.drawText (juce::String (db, 1) + " dB", row.withWidth (80).withX (row.getX() - 2), juce::Justification::centredLeft);
        }
    }
    g.setColour (dim);
    g.setFont (font (12.0f));
    g.drawText ("GAIN", gain.getBounds().withX (0).withWidth (100), juce::Justification::centredLeft);

    g.setColour (rollBgAlt);
    g.fillRect (statusArea);
    g.setColour (faint);
    g.drawRect (statusArea, 1);
    g.setColour (ai != nullptr && ai->isRecording() ? juce::Colour (ledRed) : text);
    g.setFont (font (12.5f));
    g.drawFittedText (statusText(), statusArea.reduced (8, 6), juce::Justification::topLeft, 5, 0.85f);
}
