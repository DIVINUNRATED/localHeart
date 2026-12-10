#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include <set>
#include "PluginProcessor.h"
#include "Theme.h"

//==============================================================================
// Channel rack (comme FL) : un instrument par ligne, avec voyant (muet), pan, volume, nom
// et le séquenceur pas à pas du pattern en cours. Si le pattern contient des notes « libres »
// (mélodie), la ligne montre un aperçu du piano roll à la place des pas.
//
//  Voyant : clic = muet, clic droit / Ctrl + clic = solo.  Nom : clic = choisir l'instrument
//  (le piano roll l'édite), double-clic = ouvrir son interface, clic droit = menu, glisser vers FL = MIDI.
//  Pas : clic = poser / enlever (en glissant on peint), clic droit = enlever.
class ChannelRackView : public juce::Component,
                        public juce::DragAndDropTarget,
                        public juce::FileDragAndDropTarget,
                        private juce::ChangeListener
{
public:
    explicit ChannelRackView (LocalHeartProcessor&);
    ~ChannelRackView() override;

    std::function<void (const juce::String& track)> onOpenPianoRoll;
    std::function<void (const juce::String& track)> onOpenInstrument;   // double-clic sur le nom
    std::function<void (juce::Component* target)> onAddChannel;         // bouton +
    std::function<void (int insert)> onOpenMixer;                       // case de l'insert : voir dans le mixer
    std::function<juce::Colour (const juce::String& userId)> colourForUser;

    static constexpr int rowH = 34, ledX = 8, knobW = 26, nameW = 150, stepsX = ledX + 18 + knobW * 2 + 8 + nameW + 8;
    juce::StringArray channels() const;
    juce::Rectangle<int> stepBounds (int row, int step) const;
    int stepsPerRow() const;
    static constexpr int stepPitch = 60;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    // Depuis le Browser : instrument = nouvelle piste ; son = nouvelle piste sampler
    // (ou nouveau sample si on le lâche sur une piste sampler)
    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragMove (const SourceDetails&) override;
    void itemDragExit (const SourceDetails&) override;
    void itemDropped (const SourceDetails&) override;
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragMove (const juce::StringArray&, int x, int y) override;
    void fileDragExit (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int x, int y) override;
    /** Pose un son ou un instrument à cet endroit ; renvoie le nom de la piste touchée */
    juce::String dropAt (const juce::File&, const juce::PluginDescription*, juce::Point<int>);

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    enum class Zone { none, led, pan, vol, name, insert, steps, preview, add };
    static constexpr int insertW = 28;
    juce::Rectangle<int> insertBox (int row) const;
    void insertMenu (const juce::String& track);
    Zone zoneAt (juce::Point<int>, int& row, int& step) const;
    juce::Rectangle<int> rowBounds (int row) const     { return { 0, headerH + row * rowH - scroll, getWidth(), rowH }; }
    juce::Rectangle<int> addBounds() const;
    bool isStepPattern (const lh::Track&) const;
    const lh::Note* stepNote (const lh::Track&, int step) const;
    void toggleStep (const juce::String& track, int step, bool on);
    void channelMenu (const juce::String& track);
    void exportDrag (const juce::String& track);
    juce::Colour channelColour (const lh::Track&, int index) const;
    void paintKnob (juce::Graphics&, juce::Rectangle<int>, float norm, bool centred, juce::Colour);

    LocalHeartProcessor& proc;
    static constexpr int headerH = 26;
    int scroll = 0;
    juce::Point<int> hover { -1, -1 };
    Zone dragZone = Zone::none;
    juce::String dragTrack;
    float dragStartValue = 0.0f;
    bool paintOn = true, dragged = false;
    std::set<int> painted;
    juce::String lastSig;
    int dropRow = -2;              // ligne survolée pendant un glisser (-1 : nouvelle piste)
};
