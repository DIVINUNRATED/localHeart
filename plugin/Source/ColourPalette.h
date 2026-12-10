#pragma once
// Palette de couleurs : nuancier (12 teintes x 7 tons + gris), couleurs récentes, et couleur sur mesure
// (carré saturation / luminosité, bande de teinte, code #RRGGBB). Chaque choix s'applique tout de suite.
#include <juce_gui_extra/juce_gui_extra.h>
#include "Theme.h"

class ColourPalette : public juce::Component
{
public:
    /** onPick reçoit la couleur choisie ; une couleur transparente (0) veut dire « automatique » */
    ColourPalette (juce::Colour current, std::function<void (juce::Colour)> onPick, bool offerAuto, bool liveDrag = true);

    /** Ouvre la palette dans une bulle, à côté de 'target' (ou de la zone écran donnée) */
    /** shared : couleur partagée avec la room -> en glissant, on n'envoie qu'au lâcher */
    static void show (juce::Colour current, std::function<void (juce::Colour)> onPick, juce::Component& target,
                      bool offerAuto = false, juce::Rectangle<int> screenArea = {}, bool shared = false);

    static const std::vector<juce::Colour>& swatches();       // le nuancier, dans l'ordre affiché
    juce::Colour getCurrent() const                          { return current; }
    juce::Rectangle<int> swatchBounds (int i) const;          // tests
    juce::Rectangle<int> recentBounds (int i) const;
    juce::Rectangle<int> squareBounds() const                 { return square; }
    juce::Rectangle<int> hueBounds() const                    { return hueBar; }
    juce::Rectangle<int> autoBounds() const                   { return autoBtn; }
    juce::TextEditor& hexEditor()                             { return hex; }

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

private:
    void pick (juce::Colour c, bool remember);
    void dragAt (juce::Point<int>);
    juce::StringArray recent() const;
    void remember (juce::Colour);

    juce::Colour current, original;
    float hue = 0.0f, sat = 0.0f, bri = 1.0f;
    std::function<void (juce::Colour)> onPick;
    bool offerAuto, liveDrag;
    juce::SharedResourcePointer<UiSettings> ui;
    juce::TextEditor hex;
    juce::Rectangle<int> grid, recentRow, square, hueBar, preview, autoBtn;
    juce::Image squareImg;
    float squareHue = -1.0f;
    enum class Drag { none, square, hue } drag = Drag::none;
    int hoverSwatch = -1, hoverRecent = -1;
    static constexpr int cols = 12, cell = 22;
};
