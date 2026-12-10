#pragma once
// Paramètres > FL STUDIO : le lien avec le projet FL (tempo, patterns, pas), son état et son mode d'emploi.
#include <juce_gui_extra/juce_gui_extra.h>
#include "Theme.h"

class LocalHeartProcessor;

class FlLinkPage : public juce::Component, private juce::Timer
{
public:
    explicit FlLinkPage (LocalHeartProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;

    /** Lignes d'état telles qu'affichées (tests) */
    juce::StringArray statusLines() const;

private:
    void timerCallback() override;
    void sync();

    LocalHeartProcessor& proc;
    juce::SharedResourcePointer<UiSettings> ui;
    struct Option { const char* key; juce::ToggleButton btn; };
    std::array<Option, 5> options {{ { "flLink", {} }, { "flTempo", {} }, { "flPatterns", {} }, { "flSteps", {} }, { "flPlays", {} } }};
    juce::TextButton openFolder;
    juce::String lastSig;
    juce::Rectangle<int> statusArea, helpArea;
};
