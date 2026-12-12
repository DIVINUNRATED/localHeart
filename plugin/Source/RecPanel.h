#pragma once
// Fenêtre REC (touche R, bouton REC) : micro, niveau, retour dans le casque, et un gros bouton pour enregistrer.
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "Theme.h"

class RecPanel : public juce::Component, private juce::Timer
{
public:
    explicit RecPanel (LocalHeartProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;
    void refresh();

    /** Touche R / bouton REC : allume REC (micro ouvert et armé), ou l'éteint */
    void toggle();
    /** Gros bouton : lance la prise tout de suite, ou l'arrête */
    void recordOrStop();

    std::function<void()> onAudioSettings;

    juce::TextButton& bigButton()               { return go; }
    juce::ToggleButton& hearButton()            { return hear; }
    juce::ComboBox& deviceBox()                 { return device; }
    juce::ComboBox& inputBox()                  { return input; }
    juce::ComboBox& pathBox()                   { return path; }
    juce::Slider& gainSlider()                  { return gain; }
    /** Ligne principale (« PRÊT », « 0:12.3 »…) et message du bas */
    juce::String stateText() const;
    juce::String message() const;

private:
    void timerCallback() override;

    LocalHeartProcessor& proc;
    juce::SharedResourcePointer<UiSettings> ui;
    juce::TextButton go, more;
    juce::ToggleButton hear;
    juce::ComboBox device, input, path;
    juce::Slider gain { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    juce::Rectangle<int> lcdArea, meterArea, msgArea;
    juce::String error, warning, shownMsg, shownState, deviceSig;
    std::array<float, 2> shown {};
    std::array<int, 2> clipHold {};
    juce::uint32 silentSince = 0;
};
