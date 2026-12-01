#pragma once
#include "PluginProcessor.h"
#include "Theme.h"

//==============================================================================
// Logo « ailes » : cliquable, les ailes battent quand la souris passe dessus
class WingsButton : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    WingsButton();
    void setTint (juce::Colour);              // version phosphore (page Sound Design)
    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    std::function<void()> onClick;
private:
    void timerCallback() override;
    juce::Image wings;
    float t = 0.0f, amount = 0.0f;
    bool hover = false;
    juce::Colour glow { juce::Colours::white };
};

//==============================================================================
// Gros bouton rond ambré du boîtier (façon Pip-Boy), étiquette gravée au-dessus
class AmberButton : public juce::Button
{
public:
    AmberButton (const juce::String& label, const juce::String& tooltip);
    void paintButton (juce::Graphics&, bool over, bool down) override;
    bool lit = true;          // éteint = bouton « off » (ex. synthé coupé)
};

//==============================================================================
// Cadran à aiguille : niveau de sortie du synthé
class OutputGauge : public juce::Component
{
public:
    void paint (juce::Graphics&) override;
    void setLevel (float);
private:
    float level = 0.0f, shown = 0.0f;
};

//==============================================================================
// Le rack : modules, potards, prises et câbles, sur l'écran à phosphore
class ModularCanvas : public juce::Component
{
public:
    ModularCanvas (LocalHeartProcessor&, lh::mod::Patch&);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

    void updateSize();
    void repaintLive();                     // scopes, vumètre, voyants (sans tout redessiner)
    bool isInteracting() const { return drag != Drag::none; }
    std::function<void (bool structural)> onChanged;

    static constexpr int moduleH = 316;

private:
    struct JackHit { int module = -1; bool output = false; int port = -1; };
    struct KnobHit { int module = -1; int param = -1; };

    juce::Rectangle<float> moduleBounds (int i) const;
    juce::Point<float> jackPos (int module, bool output, int port) const;
    juce::Rectangle<float> knobBounds (int module, int param) const;
    juce::Rectangle<float> scopeBounds (int module) const;
    JackHit jackAt (juce::Point<float>) const;
    KnobHit knobAt (juce::Point<float>) const;
    int moduleAt (juce::Point<float>) const;
    int moduleIndex (const juce::String& id) const;
    void paintModule (juce::Graphics&, int i);
    void paintDevice (juce::Graphics&, int i);          // appareils illustrés
    void paintDisplay (juce::Graphics&, int i, juce::Rectangle<float>);
    juce::Rectangle<float> displayBounds (int i) const;
    void paintKnob (juce::Graphics&, juce::Rectangle<float>, const lh::mod::ParamDef&, float value, bool hot);
    void paintJack (juce::Graphics&, juce::Point<float>, bool output, bool connected);
    void paintCable (juce::Graphics&, juce::Point<float> a, juce::Point<float> b, juce::Colour, bool ghost = false);
    juce::String valueText (const lh::mod::ParamDef&, float) const;
    float toNorm (const lh::mod::ParamDef&, float) const;
    float fromNorm (const lh::mod::ParamDef&, float) const;
    void showModuleMenu (int module);

    LocalHeartProcessor& proc;
    lh::mod::Patch& patch;

    enum class Drag { none, knob, module, cable, pan, xy } drag = Drag::none;
    KnobHit dragKnob, hoverKnob;
    float dragStartNorm = 0.0f;
    int dragModule = -1;
    juce::Point<float> dragOffset;
    JackHit cableFrom;
    juce::Point<float> cableEnd;
    int cableColour = 0;
    juce::Point<int> panStartView, panStartMouse;
};

//==============================================================================
class SoundDesignPage : public juce::Component, private juce::Timer, private juce::ChangeListener
{
public:
    explicit SoundDesignPage (LocalHeartProcessor&);
    ~SoundDesignPage() override;
    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void open();
    std::function<void()> onClose;

private:
    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void commit (bool structural);
    void showAddMenu();
    void showPresetMenu();

    LocalHeartProcessor& proc;
    lh::mod::Patch patch;
    ModularCanvas canvas;
    juce::Viewport viewport;
    WingsButton wings;
    OutputGauge gauge;
    AmberButton addBtn, presetBtn, defaultBtn, clearBtn, activeBtn, backBtn;
    juce::Rectangle<int> screen, headerArea, footerArea, buttonBar;
    juce::Image casing;
    bool remoteDirty = false;
};
