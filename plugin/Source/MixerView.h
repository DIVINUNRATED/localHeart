#pragma once
// Fenêtre Mixer (F9) : le Master et les inserts en tranches (nom, couleur, pan, mute, solo, fader,
// VU-mètre, routage), et à droite les effets de l'insert choisi (10 emplacements et plus),
// ses envois et les pistes qui y arrivent. Tout est partagé avec la room.
#include "PluginProcessor.h"
#include "Theme.h"

class MixerView : public juce::Component,
                  public juce::DragAndDropTarget,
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

    static constexpr int stripW = 78, masterW = 92, fxW = 270, headH = 24, slotH = 23, barH = 12;

    // Géométrie (aussi pour les tests)
    juce::Rectangle<int> stripBounds (int idx) const;
    juce::Rectangle<int> faderBounds (int idx) const;
    juce::Rectangle<int> meterBounds (int idx) const;
    juce::Rectangle<int> panBounds (int idx) const;
    juce::Rectangle<int> muteBounds (int idx) const;
    juce::Rectangle<int> soloBounds (int idx) const;
    juce::Rectangle<int> routeBounds (int idx) const;
    juce::Rectangle<int> addBounds() const;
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

    /** Menus (utilisés aussi par les tests) */
    void showSlotMenu (int pos);
    void showInsertMenu (int idx);

private:
    enum class Zone { none, head, pan, mute, solo, fader, meter, route, routeLevel, add,
                      fxHead, slotLed, slotName, slotWet, moreSlots, sendLevel, sendSc, sendDel, sendAdd, trackRow, trackAdd };
    struct Hit { Zone zone = Zone::none; int idx = -1, pos = -1; juce::String track; };
    Hit hitTest (juce::Point<int>) const;

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void scrollBarMoved (juce::ScrollBar*, double) override;
    void updateScroll();

    void paintStrip (juce::Graphics&, int idx);
    void paintFxColumn (juce::Graphics&);
    void paintKnob (juce::Graphics&, juce::Rectangle<int>, float norm, bool centred, juce::Colour);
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

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixerView)
};
