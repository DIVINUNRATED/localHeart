#include "FlLinkPage.h"
#include "PluginProcessor.h"
#include "Icons.h"

using namespace theme;
using icons::u8;

FlLinkPage::FlLinkPage (LocalHeartProcessor& p) : proc (p)
{
    const char* labels[] = {
        "Lien avancé par script (facultatif : demande un réglage dans FL)",
        "Tempo : celui de localHeart va dans FL",
        "Patterns : créés, nommés, colorés et choisis dans FL comme ici",
        "Notes : en pas dans le channel FL qui a le nom de la piste",
        "Pendant la lecture de FL, une piste liée est jouée par FL (localHeart la coupe chez toi)",
    };
    for (size_t i = 0; i < options.size(); ++i)
    {
        auto& o = options[i];
        o.btn.setButtonText (u8 (labels[i]));
        o.btn.setToggleState (lh::FlBridge::option (o.key), juce::dontSendNotification);
        const juce::String key (o.key);
        o.btn.onClick = [this, key, &o] { ui->setQuiet (key, o.btn.getToggleState()); proc.getFlBridge().syncNow(); sync(); };
        addAndMakeVisible (o.btn);
    }
    openFolder.setButtonText (u8 ("Ouvrir le dossier du script"));
    openFolder.onClick = [] { lh::FlBridge::folder().revealToUser(); };
    addAndMakeVisible (openFolder);
}

void FlLinkPage::visibilityChanged()
{
    if (isVisible()) { startTimerHz (2); sync(); }
    else stopTimer();
}

void FlLinkPage::timerCallback() { sync(); }

void FlLinkPage::sync()
{
    for (auto& o : options) o.btn.setToggleState (lh::FlBridge::option (o.key), juce::dontSendNotification);
    const bool on = options[0].btn.getToggleState();
    for (size_t i = 1; i < options.size(); ++i) options[i].btn.setEnabled (on);
    const auto sig = statusLines().joinIntoString ("\n");
    if (sig != lastSig) { lastSig = sig; repaint(); }
}

juce::StringArray FlLinkPage::statusLines() const
{
    const auto st = proc.getFlBridge().getStatus();
    juce::StringArray l;
    if (! st.enabled)
    {
        l.add (u8 ("✓ Rien à régler : localHeart suit la lecture, la position et le tempo de FL tout seul."));
        if (proc.knowsHostBpm())
            l.add (u8 ("Tempo de FL : ") + juce::String (proc.getHostBpm(), 2) + u8 (" BPM, tempo de localHeart : ") + juce::String (proc.getTempo(), 2) + " BPM");
        l.add (u8 ("Si les deux tempos diffèrent, « FL » s'affiche sous le BPM en haut : clic = prendre celui de FL."));
        return l;
    }
    if (! st.flFound) { l.add (u8 ("✗ FL Studio n'a pas encore été lancé sur cet ordinateur (pas de dossier de réglages).")); return l; }
    l.add (st.scriptInstalled ? u8 ("✓ Script « localHeart » installé dans FL") : u8 ("✗ Script pas encore installé"));
   #if JUCE_MAC
    l.add (st.portOpen ? u8 ("✓ Entrée MIDI « localHeart » ouverte (créée par le plugin)") : u8 ("✗ Entrée MIDI « localHeart » pas ouverte"));
   #else
    l.add (st.portOpen ? u8 ("✓ Port loopMIDI « localHeart » trouvé") : u8 ("✗ Pas de port MIDI « localHeart » (loopMIDI, voir plus bas)"));
   #endif
    if (st.alive)
    {
        l.add (u8 ("✓ FL répond : tempo ") + juce::String (st.flTempo, 2) + ", " + juce::String (st.flPatternCount) + u8 (" pattern(s), ")
               + juce::String (st.channels.size()) + " channel(s)");
        l.add (st.linked.isEmpty() ? u8 ("Aucune piste liée : aucun channel de FL ne porte le nom d'une piste.")
                                   : u8 ("Pistes liées (même nom dans FL) : ") + st.linked.joinIntoString (", "));
    }
    else
        l.add (u8 ("✗ FL ne répond pas encore : le script n'est pas activé dans FL (voir plus bas)."));
    for (auto& e : st.errors) l.add (u8 ("Erreur dans FL : ") + e);
    return l;
}

void FlLinkPage::resized()
{
    auto r = getLocalBounds();
    for (auto& o : options) { o.btn.setBounds (r.removeFromTop (28)); r.removeFromTop (2); }
    r.removeFromTop (10);
    statusArea = r.removeFromTop (130);
    r.removeFromTop (8);
    openFolder.setBounds (r.removeFromBottom (30).withWidth (260));
    r.removeFromBottom (8);
    helpArea = r;
}

void FlLinkPage::paint (juce::Graphics& g)
{
    g.setColour (rollBgAlt);
    g.fillRect (statusArea);
    g.setColour (faint);
    g.drawRect (statusArea, 1);
    auto s = statusArea.reduced (10, 8);
    g.setFont (font (13.0f));
    for (auto& line : statusLines())
    {
        g.setColour (line.startsWith (u8 ("✗")) ? juce::Colour (ledRed) : text);
        g.drawFittedText (line, s.removeFromTop (20), juce::Justification::centredLeft, 1, 0.8f);
    }

    juce::String help;
    if (! lh::FlBridge::option ("flLink"))
        help << u8 ("Le lien avancé recopie aussi les patterns et les notes dans le projet FL. Il passe par un script que FL oblige à "
                    "activer une fois à la main dans ses réglages MIDI. Sans lui tout marche : tes pistes jouent dans FL par localHeart.\n\n");
    else
    {
   #if JUCE_MAC
    help << u8 ("ACTIVER LE SCRIPT (une fois) : dans FL, Options > MIDI settings. Dans « Input », choisis « localHeart », "
                "mets « Controller type » sur « localHeart (user) » et clique « Enable ». FL le garde ensuite.\n\n");
   #else
    help << u8 ("ACTIVER LE SCRIPT (une fois) : installe loopMIDI (gratuit), crée un port nommé « localHeart », puis dans FL : "
                "Options > MIDI settings, « Input » : « localHeart », « Controller type » : « localHeart (user) », « Enable ».\n\n");
   #endif
    help << u8 ("CRÉER LE CHANNEL DANS FL : FL ne laisse pas un script ajouter un channel. Glisse le nom de la piste "
                "depuis le channel rack de localHeart vers celui de FL : pour une piste sampler, c'est son son qui part "
                "(FL crée le channel avec le même nom) ; sinon, un fichier MIDI. Le lien se fait tout seul ensuite, "
                "et les notes posées ici apparaissent en pas dans le pattern FL.");
    }
    g.setColour (dim);
    g.setFont (font (12.5f));
    g.drawFittedText (help, helpArea, juce::Justification::topLeft, 14, 0.9f);
}
