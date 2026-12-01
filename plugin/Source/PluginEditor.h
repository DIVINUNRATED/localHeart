#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "Theme.h"

//==============================================================================
// Piano roll partagé : tout le monde écrit dans les mêmes notes, on voit la souris
// des autres en direct, et on entend chaque note qu'on pose.
class SharedPianoRoll : public juce::Component
{
public:
    enum class Tool { draw, cut, chop, stretch };

    explicit SharedPianoRoll (LocalHeartProcessor&);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

    Tool tool = Tool::draw;
    double gridBeats = 0.25;
    static constexpr int rowH = 13;
    static constexpr int keysW = 66;

    double beatToX (double b) const;
    double xToBeat (double x) const;
    int pitchToY (int p) const   { return (127 - p) * rowH; }
    int yToPitch (int y) const   { return juce::jlimit (0, 127, 127 - y / rowH); }

    /** Étire (f > 1) ou compresse (f < 1) toutes les notes de la boucle. */
    void scaleAll (double factor);

    std::function<juce::Colour (const juce::String& userId)> colourForUser;

private:
    const lh::Note* noteAt (juce::Point<int>) const;
    double snap (double b) const      { return std::floor (b / gridBeats + 1.0e-9) * gridBeats; }
    double snapNear (double b) const  { return std::round (b / gridBeats) * gridBeats; }
    void sendPresence (const juce::MouseEvent*);
    void paintKeyboard (juce::Graphics&, juce::Rectangle<int> clip);
    void splitNote (const lh::Note&, double at);
    void chopNote (const lh::Note&);

    LocalHeartProcessor& proc;
    enum class Drag { none, move, resize, stretchAll, keyboard } drag = Drag::none;
    lh::Note dragNote;
    double dragOffset = 0.0, lastLen = 1.0;
    double stretchFrom = 0.0, stretchFactor = 1.0;
    juce::Point<int> hover { -1, -1 };
    int lastAuditionPitch = -1;
};

//==============================================================================
// Bouton d'outil avec icône dessinée
class ToolButton : public juce::Button
{
public:
    ToolButton (const juce::String& name, juce::Path icon);
    void paintButton (juce::Graphics&, bool over, bool down) override;
private:
    juce::Path icon;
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
    void paintBrand (juce::Graphics&, juce::Rectangle<int>);
    void paintUsers (juce::Graphics&, juce::Rectangle<int>);
    void setTool (SharedPianoRoll::Tool);
    juce::Colour colourForUser (const juce::String& id) const;

    LocalHeartProcessor& proc;
    LHLookAndFeel laf;
    juce::TooltipWindow tooltips { this, 500 };
    juce::Image logo;

    juce::TextEditor codeEdit, nameEdit, bpmEdit, trackEdit;
    juce::Label codeLbl, orLbl, nameLbl, bpmLbl, statusLbl, trackStatusLbl, scanLbl, rackTitle;
    juce::TextButton createBtn { "Creer une room" }, joinBtn { "Rejoindre" }, leaveBtn { "Quitter" },
                     copyBtn { "Copier" }, settingsBtn { "Serveur" };
    juce::TextButton scanBtn, x2Btn { juce::String::fromUTF8 ("\xc3\x97" "2") }, half2Btn { juce::String::fromUTF8 ("\xc3\xb7" "2") };
    juce::ComboBox loopBox, gridBox;
    juce::Label trackLbl, loopLbl, gridLbl;
    std::unique_ptr<ToolButton> toolDraw, toolCut, toolChop, toolStretch;

    struct SlotRow
    {
        juce::Label label, hint;
        juce::TextButton pluginBtn, editBtn { "Ouvrir" }, removeBtn { juce::String::fromUTF8 ("\xc3\x97") };
    };
    std::array<SlotRow, lh::kNumSlots> rows;

    SharedPianoRoll pianoRoll;
    juce::Viewport viewport;

    int ticks = 0;
    void showServerSettings();
    juce::Rectangle<int> roomCodeArea;
    juce::Rectangle<int> brandArea, usersArea, rulerArea, headerArea, trackBarArea, rackArea, scanBarArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LocalHeartEditor)
};
