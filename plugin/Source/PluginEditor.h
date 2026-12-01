#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"

//==============================================================================
// Piano roll partagé : tout le monde écrit dans les mêmes notes, et on voit
// la souris des autres en direct.
class SharedPianoRoll : public juce::Component
{
public:
    explicit SharedPianoRoll (LocalHeartProcessor&);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

    double gridBeats = 0.25;
    static constexpr int rowH = 12;
    static constexpr int keysW = 44;

    double beatToX (double b) const;
    double xToBeat (double x) const;
    int pitchToY (int p) const   { return (127 - p) * rowH; }
    int yToPitch (int y) const   { return juce::jlimit (0, 127, 127 - y / rowH); }

private:
    const lh::Note* noteAt (juce::Point<int>) const;
    double snap (double b) const { return std::floor (b / gridBeats) * gridBeats; }
    void sendPresence (const juce::MouseEvent*);

    LocalHeartProcessor& proc;
    enum class Drag { none, move, resize } drag = Drag::none;
    lh::Note dragNote;
    double dragOffset = 0.0;
    double lastLen = 1.0;
};

//==============================================================================
class LocalHeartEditor : public juce::AudioProcessorEditor,
                         private juce::ChangeListener,
                         private juce::Timer
{
public:
    explicit LocalHeartEditor (LocalHeartProcessor&);
    ~LocalHeartEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void refresh();
    void showPluginMenu (int slot);
    void paintUsers (juce::Graphics&, juce::Rectangle<int>);
    static int GlyphW (const juce::String&);

    LocalHeartProcessor& proc;
    juce::LookAndFeel_V4 laf;

    juce::Label title;
    juce::TextEditor serverEdit, roomEdit, nameEdit, trackEdit;
    juce::Label serverLbl, roomLbl, nameLbl, trackLbl, statusLbl, trackStatusLbl, loopLbl, gridLbl, scanLbl, rackTitle;
    juce::TextButton connectBtn, scanBtn;
    juce::ComboBox loopBox, gridBox;

    struct SlotRow
    {
        juce::Label label;
        juce::TextButton pluginBtn, editBtn { "Ouvrir" }, removeBtn { "X" };
    };
    std::array<SlotRow, lh::kNumSlots> rows;

    SharedPianoRoll pianoRoll;
    juce::Viewport viewport;

    juce::Rectangle<int> usersArea, rulerArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LocalHeartEditor)
};
