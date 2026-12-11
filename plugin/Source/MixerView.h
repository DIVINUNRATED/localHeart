#pragma once
// Fenêtre Mixer (F9), comme celle de FL : échelle dB, le Master, puis les inserts numérotés en tranches
// (voyant, solo, nom vertical, pan, séparation stéréo, polarité, gauche / droite, fader, VU-mètre,
// flèche de routage et niveau d'envoi). Les tranches vides au bout sont les inserts pas encore utilisés :
// un clic les crée. À droite, l'insert choisi : entrée audio, 10 emplacements d'effets (et plus),
// égaliseur 3 bandes, envois, pistes qui y arrivent. Tout est partagé avec la room (sauf l'entrée audio).
#include "PluginProcessor.h"
#include "Theme.h"

class MixerView : public juce::Component,
                  public juce::DragAndDropTarget,
                  public juce::FileDragAndDropTarget,
                  public juce::TooltipClient,
                  private juce::ChangeListener,
                  private juce::Timer,
                  private juce::ScrollBar::Listener
{
public:
    explicit MixerView (LocalHeartProcessor&);
    ~MixerView() override;

    int getSelected() const                  { return selected; }
    void select (int idx);

    static constexpr int stripW = 50, scaleW = 28, masterW = 100, fxW = 270, headH = 24, slotH = 23, barH = 12;

    // Géométrie (aussi pour les tests)
    juce::Rectangle<int> stripBounds (int idx) const;
    juce::Rectangle<int> faderBounds (int idx) const;
    juce::Rectangle<int> meterBounds (int idx) const;
    juce::Rectangle<int> panBounds (int idx) const;
    juce::Rectangle<int> muteBounds (int idx) const;
    juce::Rectangle<int> soloBounds (int idx) const;
    juce::Rectangle<int> routeBounds (int idx) const;
    juce::Rectangle<int> sendKnobBounds (int idx) const;
    juce::Rectangle<int> sepBounds (int idx) const;
    juce::Rectangle<int> phaseBounds (int idx) const;
    juce::Rectangle<int> swapBounds (int idx) const;
    juce::Rectangle<int> nameBounds (int idx) const;
    /** Tranche à la place 'pos' (1 = premier insert), qu'il existe ou pas */
    juce::Rectangle<int> positionBounds (int pos) const;
    /** Première tranche vide (cliquer : un insert de plus) */
    juce::Rectangle<int> addBounds() const;
    int totalStrips() const;                         // tranches montrées (inserts + vides), sans le Master
    juce::Rectangle<int> inputBounds() const;
    juce::Rectangle<int> eqGraphBounds() const;
    juce::Rectangle<int> eqKnobBounds (int band, int which) const;   // which : 0 gain, 1 fréquence, 2 largeur
    juce::Point<int> eqHandle (int band) const;
    juce::Rectangle<int> slotBounds (int pos) const;
    juce::Rectangle<int> slotLedBounds (int pos) const   { return slotBounds (pos).removeFromLeft (20); }
    juce::Rectangle<int> slotWetBounds (int pos) const   { return slotBounds (pos).removeFromRight (26); }
    float faderValueAt (int idx, int y) const;
    int faderY (int idx, float value) const;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    juce::String getTooltip() override;

    // Glisser-déposer depuis le Browser : un effet sur un emplacement ou sur une tranche
    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragMove (const SourceDetails&) override;
    void itemDragExit (const SourceDetails&) override;
    void itemDropped (const SourceDetails&) override;
    /** Charge un effet là où il est lâché ; false si ce n'est pas au-dessus d'un insert */
    bool dropEffect (const juce::PluginDescription&, juce::Point<int>);
    /** Effet dans le premier emplacement libre de l'insert choisi */
    bool addEffectToSelected (const juce::PluginDescription&);
    /** Preset (.lhfx…) : sur l'effet visé, sinon sur l'effet du même nom de l'insert choisi, sinon dans un emplacement libre */
    bool applyPresetFile (const juce::File&, int pos = -1);
    /** Preset de FL (.fst) : le plugin (ou toute la chaîne d'un preset de mixer) avec son réglage.
        pos >= 0 : à partir de cet emplacement ; sinon dans les emplacements libres. Renvoie le nombre d'effets chargés. */
    int applyFst (const juce::File&, int pos = -1, bool quiet = false);

    // Fichiers glissés depuis le Finder / l'Explorateur (presets .fst de FL, .fxp, .vstpreset…)
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragMove (const juce::StringArray&, int x, int y) override;
    void fileDragExit (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int x, int y) override;

    /** Menus (utilisés aussi par les tests) */
    void showSlotMenu (int pos);
    void showInsertMenu (int idx);
    void showInputMenu();
    /** Entrée audio de l'insert : -1 aucune, 0 entrées 1 + 2, 1 entrée 1, 2 entrée 2 (chez toi seulement) */
    void setInput (int idx, int mode);
    /** Crée les inserts jusqu'à la place 'pos' ; renvoie le dernier créé (ou -1) */
    int createUpTo (int pos);

    std::function<void()> onOpenAudioInput, onAudioSettings;

private:
    enum class Zone { none, head, pan, sep, phase, swap, mute, solo, fader, meter, route, routeLevel, add, addRoute,
                      fxHead, input, slotLed, slotName, slotWet, moreSlots, eqBand, eqKnob,
                      sendLevel, sendSc, sendDel, sendAdd, trackRow, trackAdd };
    struct Hit { Zone zone = Zone::none; int idx = -1, pos = -1; juce::String track; };
    Hit hitTest (juce::Point<int>) const;

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void scrollBarMoved (juce::ScrollBar*, double) override;
    void updateScroll();

    void paintStrip (juce::Graphics&, int idx, juce::Rectangle<int>, int number);
    void paintScale (juce::Graphics&);
    void paintFxColumn (juce::Graphics&);
    void paintEq (juce::Graphics&, const lh::Insert&);
    void paintKnob (juce::Graphics&, juce::Rectangle<int>, float norm, bool centred, juce::Colour, bool hot = false);
    juce::String inputText() const;
    int eqY() const;
    int eqXOf (float hz) const;
    int eqYOf (float db) const;
    float eqFreqAt (int x) const;
    float eqGainAt (int y) const;
    int fxContentHeight() const;
    void setEq (int idx, int band, int which, float value);
    juce::Colour insertColour (int idx) const;
    juce::Rectangle<int> stripsArea() const  { return { 0, 0, getWidth() - fxW, getHeight() - barH }; }
    juce::Rectangle<int> fxArea() const      { return { getWidth() - fxW, 0, fxW, getHeight() }; }
    int shownSlots() const;
    std::vector<int> sendTargets() const;            // envois de l'insert choisi, dans l'ordre
    juce::StringArray tracksOf (int idx) const;
    int sectionY (int which) const;                  // 0 = envois, 1 = pistes
    void edit (int idx, const std::function<void (lh::Insert&)>&);
    void renameInsert (int idx);
    void showFxChoice (int idx, int slot, juce::Rectangle<int> screenArea);
    void showSendMenu (int to);
    void showAddSendMenu();
    void showAddTrackMenu();
    void savePreset (int idx, int slot);
    void loadPreset (int idx, int slot);

    LocalHeartProcessor& proc;
    lh::Session& session;
    lh::MixerEngine& mixer;
    int selected = 0;
    juce::ScrollBar hbar { false };
    int scrollX = 0, fxScroll = 0;
    bool showAll = false;

    // Glisser
    Hit drag;
    float dragStart = 0.0f;
    juce::Point<int> downPos;
    bool dragging = false, editOpen = false;
    int dropPos = -1;                                 // insertion d'un insert / d'un effet
    juce::Point<int> dndPos { -1, -1 };
    Hit hover;

    // VU-mètres
    struct Meter { float level[2] {}, hold[2] {}; double holdAt[2] {}; };
    std::array<Meter, lh::kMaxInserts> meters;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::SharedResourcePointer<UiSettings> ui;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixerView)
};
