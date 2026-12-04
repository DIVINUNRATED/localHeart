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
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void refresh();
    /** Menu du rack : instruments (+ sons localHeart) ou effets. replaceSlot >= 0 : remplace ce plugin. */
    void showRackMenu (bool instrument, int replaceSlot, juce::Component* target);
    void layoutRack();
    void paintRackContent (juce::Graphics&);
    void showServerSettings();
    void showCustomize();
    void toggleLock();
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
    juce::Label codeLbl, orLbl, modeLbl, nameLbl, bpmLbl, statusLbl, trackStatusLbl, scanLbl, rackTitle;
    juce::TextButton createBtn, joinBtn, leaveBtn, copyBtn, settingsBtn, customizeBtn, liveBtn, lockBtn;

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

    // Liste du rack (défile) : instruments en parallèle, effets en série
    struct RackContent : juce::Component
    {
        std::function<void (juce::Graphics&)> painter;
        void paint (juce::Graphics& g) override { if (painter) painter (g); }
    } rackContent;
    juce::Viewport rackView;
    juce::Label instTitle, fxTitle, builtinHint;
    juce::TextButton addInstBtn, addFxBtn, builtinBtn, builtinOpen { "Ouvrir" }, builtinRemove;
    juce::String rackLayoutSig;
    juce::Rectangle<int> noFxArea;
    // Pip-Boy : onglets en haut, barre d'état en bas
    juce::Rectangle<int> tabBarArea, statusBarArea;
    std::array<juce::Rectangle<int>, 3> tabRects;   // PISTES, MIDI, SOUND DESIGN
    juce::Image logoGreen;
    void paintTabs (juce::Graphics&);
    void paintStatusBar (juce::Graphics&);
    juce::Rectangle<int> updateArea;                // « nouvelle version prête », vide sinon
    juce::String updateText() const;
    int sideTab = 0;

    SharedPianoRoll pianoRoll;
    RollViewport viewport;
    RulerBar ruler;
    EventLane lane;
    int laneHeight = 0;      // hauteur choisie à la souris (0 = automatique)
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
    juce::Rectangle<int> roomCodeArea, brandArea, usersArea, headerArea, trackBarArea, rackArea, scanBarArea, sideArea, workArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LocalHeartEditor)
};
