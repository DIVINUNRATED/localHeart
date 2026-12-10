#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include "Session.h"
#include "Theme.h"
#include "FlLinkPage.h"
#include "AudioPage.h"

class Workspace;
class LocalHeartProcessor;

//==============================================================================
// Paramètres (roue dentée de la barre du haut) : Apparence, Interface, Fenêtres, Raccourcis, Serveur.
// Tout est enregistré tout de suite et gardé pour la prochaine fois.
class SettingsPanel : public juce::Component, private juce::Timer
{
public:
    SettingsPanel (LocalHeartProcessor&, Workspace&);
    FlLinkPage& getFlPage()                         { return flPage; }
    AudioPage& getAudioPage()                       { return audioPage; }
    void showTab (int t)                            { setTab (t); }
    ~SettingsPanel() override;

    std::function<void (bool)> setToolbarEdit;     // « Déplacer les outils du piano roll »
    std::function<bool()> isToolbarEdit;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    static const juce::StringArray& shortcutList();
    juce::Rectangle<int> swatchRect (int slot) const;

private:
    void timerCallback() override;
    void setTab (int);
    void syncControls();
    void pickColour (int slot, juce::Rectangle<int> screenArea);
    juce::Rectangle<int> resetRect (int slot) const;
    juce::Rectangle<int> presetRect (int i) const;

    lh::Session& session;
    Workspace& workspace;
    juce::SharedResourcePointer<UiSettings> ui;
    int tab = 0, scroll = 0, hoverSlot = -1;
    std::array<juce::Rectangle<int>, 8> tabRects;
    juce::Rectangle<int> content;

    // Apparence
    juce::TextButton resetColours { u8x ("Remettre toutes les couleurs par défaut") };
    // Interface
    juce::TextButton bgChoose { "Choisir une image" }, bgClear { "Aucune" }, reorder, resetTools { u8x ("Ordre des outils par défaut") };
    juce::Slider bgOpacity, grain;
    juce::Label bgLbl, opLbl, grainLbl, toolsLbl;
    std::unique_ptr<juce::FileChooser> chooser;
    // Fenêtres
    juce::TextButton resetLayout { u8x ("Remettre les fenêtres en place") }, saveLayout { u8x ("Enregistrer la disposition…") },
                     loadLayout { "Charger" }, deleteLayout { "Supprimer" };
    juce::ComboBox layoutsBox, startupBox;
    juce::Label layoutsLbl, startupLbl;
    // Serveur
    juce::TextEditor serverEdit;
    juce::TextButton serverOk { "OK" }, serverReset { u8x ("Par défaut") }, autoBtn, pageBtn { u8x ("Page de téléchargement") };
    juce::Label serverLbl, updatesLbl;
    juce::String updateLine;
    // FL Studio
    FlLinkPage flPage;
    AudioPage audioPage;

    static juce::String u8x (const char* s) { return juce::String::fromUTF8 (s); }
};
