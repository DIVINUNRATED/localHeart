#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "EditorParts.h"

//==============================================================================
// Fenêtre « Instrument et effets » de la piste ouverte : piano intégré (sans instrument),
// instruments en parallèle, effets en série, scan des plugins.
class InstrumentPanel : public juce::Component
{
public:
    explicit InstrumentPanel (LocalHeartProcessor&);

    /** Menu des plugins. instrument : instruments ou effets. replaceSlot >= 0 : remplace */
    void showRackMenu (bool instrument, int replaceSlot, juce::Component* target);
    void refresh();
    void restyle();
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void layoutRack();
    void paintRackContent (juce::Graphics&);

    LocalHeartProcessor& proc;
    struct SlotRow
    {
        juce::Label label, hint;
        juce::TextButton pluginBtn, editBtn { "Ouvrir" }, removeBtn;
    };
    std::array<SlotRow, lh::kNumSlots> rows;
    struct RackContent : juce::Component
    {
        std::function<void (juce::Graphics&)> painter;
        void paint (juce::Graphics& g) override { if (painter) painter (g); }
    } rackContent;
    juce::Viewport rackView;
    juce::Label titleLbl, instTitle, fxTitle, builtinHint, scanLbl;
    juce::TextButton addInstBtn, addFxBtn, builtinBtn, scanBtn;
    juce::String rackLayoutSig;
    juce::Rectangle<int> noFxArea, scanBarArea;
};
