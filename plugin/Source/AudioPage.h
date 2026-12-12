#pragma once
// Paramètres > AUDIO : la sortie (celle de FL, en lecture seule) et l'entrée de la carte son
// (micro, entrées analogiques) : périphérique, entrées, fréquence, buffer, vumètres, gain, écoute, enregistrement.
#include <juce_audio_utils/juce_audio_utils.h>
#include "Theme.h"

class LocalHeartProcessor;

class AudioPage : public juce::Component, private juce::Timer
{
public:
    explicit AudioPage (LocalHeartProcessor&);
    ~AudioPage() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;

    /** Ouvre / ferme l'entrée comme le bouton (tests) */
    void setInputOn (bool, bool remember = true);
    juce::ToggleButton& inputButton()           { return enable; }
    juce::ToggleButton& monitorButton()         { return monitorBtn; }
    juce::ToggleButton& armButton()             { return armBtn; }
    juce::TextButton& recordButton()            { return recBtn; }
    juce::Slider& gainSlider()                  { return gain; }
    juce::Component* deviceSelector()           { return selector.get(); }
    juce::String statusText() const;

private:
    void timerCallback() override;
    void sync();
    void layoutContent();
    juce::String hostLine() const;
    void paintContent (juce::Graphics&);
    int selectorH = 0;

    LocalHeartProcessor& proc;
    juce::SharedResourcePointer<UiSettings> ui;
    juce::Viewport view;
    struct Content : juce::Component
    {
        std::function<void (juce::Graphics&)> painter;
        void paint (juce::Graphics& g) override { if (painter) painter (g); }
    } content;
    juce::ToggleButton enable, monitorBtn, armBtn;
    juce::TextButton recBtn;
    juce::Slider gain { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    std::unique_ptr<juce::AudioDeviceSelectorComponent> selector;
    juce::Rectangle<int> hostArea, meterArea, statusArea, inputHead;
    juce::String error, lastStatus;
    std::array<float, 2> shown {};
    std::array<int, 2> clipHold {};
};
