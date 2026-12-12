#include "RecPanel.h"
#include "Icons.h"

using namespace theme;
using icons::u8;

RecPanel::RecPanel (LocalHeartProcessor& p) : proc (p)
{
    go.onClick = [this] { recordOrStop(); };
    hear.setButtonText (u8 ("M'entendre"));
    hear.setTooltip (u8 ("Le micro dans le casque. Avec des enceintes, coupe-le : ça siffle (larsen)."));
    hear.onClick = [this]
    {
        ui->setQuiet ("audioIn.monitor", hear.getToggleState());
        if (auto* ai = proc.findAudioInput()) ai->monitor = hear.getToggleState();
        warning.clear();
        refresh();
    };
    path.addItem (u8 ("Direct : le plus rapide"), 1);
    path.addItem (u8 ("Par FL : avec le mixer"), 2);
    path.setTooltip (u8 ("Direct : la carte son te renvoie ta voix elle-même, sans attendre FL.\nPar FL : ta voix passe par localHeart (et ses effets si l'entrée est branchée sur un insert du mixer), avec un peu plus de retard."));
    path.onChange = [this]
    {
        ui->setQuiet ("audioIn.direct", path.getSelectedId() == 1);
        if (auto* ai = proc.findAudioInput()) ai->directWanted = path.getSelectedId() == 1;
        refresh();
    };
    device.setTextWhenNothingSelected (u8 ("Carte son"));
    device.setTooltip (u8 ("Le micro ou la carte son à enregistrer"));
    device.onChange = [this]
    {
        auto* ai = proc.findAudioInput();
        if (ai == nullptr || device.getText() == ai->deviceName() || device.getText().isEmpty()) return;
        error = ai->useDevice (device.getText());
        refresh();
    };
    input.addItem (u8 ("Automatique"), 1);
    input.addItem (u8 ("Entrée 1"), 2);
    input.addItem (u8 ("Entrée 2"), 3);
    input.addItem (u8 ("1 + 2 stéréo"), 4);
    input.setTooltip (u8 ("Automatique : si une seule entrée reçoit du son, elle est mise au centre (des deux côtés)"));
    input.onChange = [this]
    {
        ui->setQuiet ("audioIn.pick", input.getSelectedId() - 1);
        if (auto* ai = proc.findAudioInput()) ai->chans = input.getSelectedId() - 1;
    };
    gain.setRange (-24.0, 24.0, 0.1);
    gain.setDoubleClickReturnValue (true, 0.0);
    gain.setTextValueSuffix (" dB");
    gain.onValueChange = [this]
    {
        ui->setQuiet ("audioIn.gain", gain.getValue());
        if (auto* ai = proc.findAudioInput()) ai->gainDb = (float) gain.getValue();
    };
    more.setButtonText (u8 ("Réglages de la carte son…"));
    more.onClick = [this] { if (onAudioSettings) onAudioSettings(); };
    for (auto* c : std::initializer_list<juce::Component*> { &go, &hear, &device, &input, &path, &gain, &more })
        addAndMakeVisible (c);
    refresh();
}

void RecPanel::visibilityChanged()
{
    if (isVisible()) { startTimerHz (30); refresh(); }
    else stopTimer();
}

void RecPanel::toggle()
{
    auto& s = proc.getSession();
    error.clear();
    warning.clear();
    silentSince = 0;
    if (s.isRecording()) proc.stopRec();
    else error = proc.startRec();
    refresh();
}

void RecPanel::recordOrStop()
{
    auto* ai = proc.findAudioInput();
    const bool rec = ai != nullptr && ai->isRecording();
    if (rec)
    {
        proc.stopRec();
        if (! proc.isHostPlaying()) proc.stop();
    }
    else
    {
        if (! proc.getSession().isRecording() || ai == nullptr || ! ai->isArmed()) { warning.clear(); silentSince = 0; error = proc.startRec(); }
        if (error.isEmpty() && ! proc.isPlaying()) proc.play();
    }
    refresh();
}

juce::String RecPanel::stateText() const
{
    auto* ai = proc.findAudioInput();
    if (ai == nullptr || ! ai->isOpen()) return u8 ("MICRO FERMÉ");
    if (ai->isRecording())
    {
        const double t = ai->recordedSeconds();
        return "REC  " + juce::String ((int) t / 60) + ":" + juce::String ((int) t % 60).paddedLeft ('0', 2) + "." + juce::String ((int) (t * 10.0) % 10);
    }
    if (proc.getSession().isRecording() && ai->isArmed()) return proc.isPlaying() ? u8 ("…") : u8 ("PRÊT : ESPACE");
    return u8 ("REC ÉTEINT");
}

juce::String RecPanel::message() const
{
    auto* ai = proc.findAudioInput();
    if (error.isNotEmpty()) return u8 ("Erreur : ") + error;
    if (ai == nullptr || ! ai->isOpen()) return u8 ("Appuie sur R : le micro s'ouvre, puis Espace lance la lecture et l'enregistrement.");
    if (warning.isNotEmpty()) return warning;
    if (! ai->isRecording() && proc.getLastTake().isNotEmpty()) return proc.getLastTake();
    juce::String m;
    if (ai->monitor.load() || ai->routeInsert.load() >= 0)
    {
        const double ms = ai->monitorLatencyMs (proc.getSampleRate(), proc.getBlockSize());
        m << u8 ("Retour ") << (ai->isDirect() ? u8 ("direct") : u8 ("par FL")) << " : " << juce::roundToInt (ms) << " ms de retard.";
        if (ms > 12.0) m << u8 (" Pour moins : baisse le buffer dans FL (Options > Audio, 128 ou moins)");
        if (ms > 12.0) m << u8 (", ou le bouton Direct Monitor de ta carte si elle en a un (0 ms).");
    }
    else m << u8 ("Retour coupé : tu ne t'entends pas dans le casque.");
    return m;
}

void RecPanel::refresh()
{
    auto* ai = proc.findAudioInput();
    const bool open = ai != nullptr && ai->isOpen();
    const bool rec = ai != nullptr && ai->isRecording();
    go.setButtonText (rec ? u8 ("■  ARRÊTER") : open ? u8 ("●  ENREGISTRER") : u8 ("●  OUVRIR LE MICRO ET ENREGISTRER"));
    go.setColour (juce::TextButton::buttonColourId, rec ? juce::Colour (ledRed) : panel2);
    hear.setToggleState (ai != nullptr && open ? ai->monitor.load() : ui->getBool ("audioIn.monitor", true), juce::dontSendNotification);
    const bool direct = ui->getBool ("audioIn.direct", true);
    const bool can = ! open || (ai->canBeDirect() && ai->routeInsert.load() < 0);
    path.setItemEnabled (1, can);
    path.setSelectedId (direct && can ? 1 : 2, juce::dontSendNotification);
    path.setEnabled (can && hear.getToggleState());
    input.setSelectedId (juce::jlimit (0, 3, ui->getInt ("audioIn.pick", 0)) + 1, juce::dontSendNotification);
    input.setEnabled (! open || ai->numChannels() > 1);
    if (! gain.isMouseButtonDown()) gain.setValue (ui->getString ("audioIn.gain", "0").getDoubleValue(), juce::dontSendNotification);
    device.setEnabled (open && ! rec);
    if (open)
    {
        const auto names = ai->deviceNames();
        if (const auto sig = names.joinIntoString ("|"); sig != deviceSig)
        {
            deviceSig = sig;
            device.clear (juce::dontSendNotification);
            for (int i = 0; i < names.size(); ++i) device.addItem (names[i], i + 1);
        }
        device.setSelectedId (names.indexOf (ai->deviceName()) + 1, juce::dontSendNotification);
    }
    repaint();
}

void RecPanel::timerCallback()
{
    bool dirty = false;
    auto* ai = proc.findAudioInput();
    if (ai != nullptr)
    {
        for (int c = 0; c < 2; ++c)
        {
            const float l = ai->isOpen() ? ai->level (c) : 0.0f;
            if (std::abs (l - shown[(size_t) c]) > 0.002f) { shown[(size_t) c] = l; dirty = true; }
            if (ai->takeClip (c)) { clipHold[(size_t) c] = 60; dirty = true; }
            else if (clipHold[(size_t) c] > 0 && --clipHold[(size_t) c] == 0) dirty = true;
        }
        if (ai->takeHowl())
        {
            warning = u8 ("Larsen : le micro reprenait les enceintes, j'ai coupé le retour. Mets un casque, puis recoche « M'entendre ».");
            hear.setToggleState (false, juce::dontSendNotification);
        }
        // Rien n'arrive pendant qu'on enregistre : on le dit tout de suite, pas à la fin de la prise
        const auto now = juce::Time::getMillisecondCounter();
        if (! ai->isRecording() || juce::jmax (ai->level (0), ai->level (1)) > 0.003f)
        {
            if (silentSince != 0 && warning.startsWith (u8 ("Aucun son"))) warning.clear();
            silentSince = 0;
        }
        else if (silentSince == 0) silentSince = now;
        else if (now - silentSince > 1500 && warning.isEmpty())
            warning = u8 ("Aucun son ne rentre : monte le gain du micro sur la carte, ou choisis une autre entrée.");
    }
    const auto st = stateText(), ms = message();
    if (st != shownState || ms != shownMsg)
    {
        const bool big = st.substring (0, 3) != shownState.substring (0, 3) || ms != shownMsg;
        shownState = st;
        shownMsg = ms;
        if (big) refresh(); else repaint (lcdArea);
    }
    if (dirty) repaint (meterArea);
}

void RecPanel::resized()
{
    auto r = getLocalBounds().reduced (14, 10);
    lcdArea = r.removeFromTop (46);
    r.removeFromTop (8);
    go.setBounds (r.removeFromTop (40));
    r.removeFromTop (10);
    meterArea = r.removeFromTop (34);
    r.removeFromTop (8);
    auto row = [&r] { auto x = r.removeFromTop (26); r.removeFromTop (6); return x; };
    auto g = row(); g.removeFromLeft (62); gain.setBounds (g);
    auto d = row(); d.removeFromLeft (62);
    input.setBounds (d.removeFromRight (juce::jmin (150, d.getWidth() / 2))); d.removeFromRight (6); device.setBounds (d);
    auto h = row(); hear.setBounds (h.removeFromLeft (juce::jmin (150, h.getWidth() / 2))); h.removeFromLeft (6); path.setBounds (h);
    more.setBounds (r.removeFromBottom (26));
    r.removeFromBottom (6);
    msgArea = r;
}

void RecPanel::paint (juce::Graphics& g)
{
    auto* ai = proc.findAudioInput();
    const bool rec = ai != nullptr && ai->isRecording();
    lcd (g, lcdArea.toFloat());
    led (g, { (float) lcdArea.getX() + 20.0f, (float) lcdArea.getCentreY() }, 6.0f, juce::Colour (ledRed), rec || proc.getSession().isRecording());
    lcdText (g, stateText(), lcdArea.withTrimmedLeft (34), 30.0f, juce::Justification::centred, rec ? juce::Colour (ledRed) : lcdGreen);

    auto m = meterArea;
    g.setFont (font (11.0f));
    const int nch = ai != nullptr ? juce::jmax (1, ai->numChannels()) : 1;
    for (int c = 0; c < 2; ++c)
    {
        auto row = m.removeFromTop (14);
        m.removeFromTop (5);
        g.setColour (c < nch ? text : faint);
        g.drawText (nch > 1 ? juce::String (c + 1) : c == 0 ? juce::String ("IN") : juce::String(), row.removeFromLeft (20), juce::Justification::centredLeft);
        const float db = juce::Decibels::gainToDecibels (shown[(size_t) c], -60.0f);
        auto num = row.removeFromLeft (42);
        g.setColour (dim);
        if (c < nch) g.drawText (db <= -59.5f ? juce::String ("-inf") : juce::String (juce::roundToInt (db)) + " dB", num, juce::Justification::centredLeft);
        auto box = row.removeFromRight (14).reduced (1);
        g.setColour (clipHold[(size_t) c] > 0 ? juce::Colour (ledRed) : recessCol);
        g.fillRect (box);
        g.setColour (faint);
        g.drawRect (box, 1);
        row.removeFromRight (5);
        g.setColour (recessCol);
        g.fillRect (row);
        auto fill = row.reduced (1).toFloat();
        g.setGradientFill (juce::ColourGradient::horizontal (text.withAlpha (0.7f), fill.getX(), juce::Colour (ledRed), fill.getRight()));
        g.fillRect (fill.withWidth (fill.getWidth() * juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f)));
        g.setColour (faint);
        g.drawRect (row, 1);
    }
    g.setColour (dim);
    g.setFont (caps (12.0f));
    g.drawText ("GAIN", 14, gain.getY(), 60, gain.getHeight(), juce::Justification::centredLeft);
    g.drawText ("MICRO", 14, device.getY(), 60, device.getHeight(), juce::Justification::centredLeft);
    g.setColour (warning.isNotEmpty() || error.isNotEmpty() ? warn : text);
    g.setFont (font (12.5f));
    g.drawFittedText (message(), msgArea, juce::Justification::topLeft, 5, 0.85f);
}
