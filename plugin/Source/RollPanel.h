#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "PianoRoll.h"
#include "EditorParts.h"

//==============================================================================
// Fenêtre « Piano roll » : barre d'outils, règle, notes, piste Control.
// La poignée MIDI se glisse vers FL (le pattern en cours de cette piste devient un clip MIDI).
class RollPanel : public juce::Component
{
public:
    explicit RollPanel (LocalHeartProcessor&);
    ~RollPanel() override;

    SharedPianoRoll roll;
    RulerBar ruler;
    int lastRulerX = -1000;
    EventLane lane;
    RollViewport viewport;
    ToolbarStrip toolbar;

    void setTool (SharedPianoRoll::Tool);
    void setToolbarEditMode (bool on)      { toolbar.setEditMode (on); }
    bool isToolbarEditMode() const          { return toolbar.isEditMode(); }
    void applyToolOrder();
    void centreOnNotes();
    void refresh();
    void animate();
    void restyle();

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct DragHandle : juce::Component, juce::SettableTooltipClient
    {
        std::function<void()> onDragOut;
        bool started = false;
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override { started = false; }
        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (! started && e.getDistanceFromDragStart() > 6) { started = true; if (onDragOut) onDragOut(); }
        }
    } dragHandle;

    void exportDrag();
    juce::String notesSignature() const;

    LocalHeartProcessor& proc;
    juce::SharedResourcePointer<UiSettings> ui;
    juce::Label trackLbl, statusLbl;
    juce::ComboBox gridBox;
    juce::TextButton scaleBtn, toolsBtn;
    std::map<juce::String, juce::Component*> toolItems;
    std::unique_ptr<IconButton> toolSelect, toolDraw, toolCut, toolChop, toolStretch, loopBtn, zoomInBtn, zoomOutBtn, fitBtn, snapBtn;
    juce::TextButton x2Btn, half2Btn;
    int laneHeight = 0;
    juce::String lastSig;
    static constexpr int barH = 40;
};
