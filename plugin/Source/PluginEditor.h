#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "Theme.h"
#include "PianoRoll.h"
#include "EditorParts.h"
#include "SoundDesign.h"

class LocalHeartEditor : public juce::AudioProcessorEditor,
                         public juce::DragAndDropContainer,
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
    void showServerSettings();
    void showCustomize();
    void paintBrand (juce::Graphics&, juce::Rectangle<int>);
    void paintUsers (juce::Graphics&, juce::Rectangle<int>);
    void setTool (SharedPianoRoll::Tool);
    void setSideTab (int);
    void applyUiSettings();
    juce::Colour colourForUser (const juce::String& id) const;

    LocalHeartProcessor& proc;
    juce::SharedResourcePointer<UiSettings> ui;
    LHLookAndFeel laf;
    juce::TooltipWindow tooltips { this, 600 };
    juce::Image logo, texture, background;
    float textureCrackle = -1.0f;
    juce::String backgroundPath;

    // En-tête
    juce::TextEditor codeEdit, nameEdit, bpmEdit, trackEdit;
    juce::Label codeLbl, orLbl, nameLbl, bpmLbl, statusLbl, trackStatusLbl, scanLbl, rackTitle;
    juce::TextButton createBtn, joinBtn, leaveBtn, copyBtn, settingsBtn, customizeBtn;

    // Barre de piste
    juce::Label trackLbl, loopLbl, gridLbl;
    juce::ComboBox loopBox, gridBox;
    ToolbarStrip toolbar;
    std::map<juce::String, juce::Component*> toolItems;
    std::unique_ptr<IconButton> toolSelect, toolDraw, toolCut, toolChop, toolStretch, loopBtn, zoomInBtn, zoomOutBtn, fitBtn;
    juce::TextButton x2Btn, half2Btn;

    // Rack + panneau latéral
    struct SlotRow
    {
        juce::Label label, hint;
        juce::TextButton pluginBtn, editBtn { "Ouvrir" }, removeBtn;
    };
    std::array<SlotRow, lh::kNumSlots> rows;
    juce::TextButton scanBtn, tabTracks, tabMidi;
    int sideTab = 0;

    SharedPianoRoll pianoRoll;
    RollViewport viewport;
    RulerBar ruler;
    EventLane lane;
    juce::String notesSignature;   // pour ne redessiner le piano roll que si les notes ont changé
    juce::String computeNotesSignature();
    TracksPanel tracksPanel;
    MidiPanel midiPanel;
    WingsButton wingsBtn;
    std::array<std::unique_ptr<MacroKnob>, 4> macros;
    bool synthOn = false;
    SoundDesignPage soundPage;

    // Optimisation : décor (modules + ombres) dessiné une seule fois dans une image
    juce::Image chrome;
    bool chromeDirty = true, needsRefresh = false;

    int ticks = 0;
    juce::Rectangle<int> roomCodeArea, brandArea, usersArea, headerArea, trackBarArea, rackArea, scanBarArea, sideArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LocalHeartEditor)
};
