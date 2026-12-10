#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include "Theme.h"

//==============================================================================
// Fenêtre intérieure (comme celles de FL) : barre de titre pour la déplacer, bords pour la
// redimensionner, croix pour la fermer. Double-clic sur le titre = plein écran / retour.
class PanelWindow : public juce::Component
{
public:
    PanelWindow (const juce::String& id, const juce::String& title, juce::Component& content);

    const juce::String id;
    juce::String title;
    juce::Component& content;
    /** Composants posés dans la barre de titre (à droite du titre) */
    juce::Component* titleExtras = nullptr;
    int titleExtrasWidth = 0;

    static constexpr int titleH = 28;
    std::function<void()> onClose;          // la croix
    std::function<void()> onActivated;      // clic dans la fenêtre
    std::function<void()> onMoved;          // déplacée / redimensionnée par l'utilisateur

    bool isMaximised() const                { return maximised; }
    void setMaximised (bool);
    juce::Rectangle<int> getNormalBounds() const { return maximised ? normalBounds : getBounds(); }
    void setNormalBounds (juce::Rectangle<int>);
    bool isActive() const                   { return active; }
    void setActive (bool a)                 { if (a != active) { active = a; repaint(); } }

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

private:
    enum Edge { none = 0, left = 1, right = 2, top = 4, bottom = 8, move = 16 };
    int edgeAt (juce::Point<int>) const;
    juce::Rectangle<int> closeBox() const   { return { getWidth() - titleH, 0, titleH, titleH }; }
    int dragEdges = none;
    juce::Rectangle<int> dragStart, normalBounds;
    bool maximised = false, active = false, closeHover = false;
};

//==============================================================================
// Espace de travail : les fenêtres flottent dedans, leur place est gardée (Réglages de l'interface).
class Workspace : public juce::Component
{
public:
    Workspace();
    ~Workspace() override;

    /** defaultArea : place par défaut, en fractions de l'espace (0..1) */
    void addPanel (PanelWindow&, juce::Rectangle<float> defaultArea, bool openByDefault);
    void show (const juce::String& id, bool shouldShow = true);
    void toggle (const juce::String& id)               { show (id, ! isOpen (id)); }
    bool isOpen (const juce::String& id) const;
    PanelWindow* find (const juce::String& id) const;
    void bringToFront (PanelWindow&);
    /** Remet les fenêtres à leur place par défaut */
    void resetLayout();
    /** Dispositions enregistrées sous un nom */
    juce::StringArray savedLayouts() const;
    void saveLayoutAs (const juce::String& name);
    void loadLayoutNamed (const juce::String& name);
    void deleteLayoutNamed (const juce::String& name);

    std::function<void()> onPanelsChanged;            // une fenêtre ouverte / fermée
    std::function<void (juce::Graphics&)> paintBackground;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Entry { PanelWindow* w; juce::Rectangle<float> def; bool openDef; };
    std::vector<Entry> panels;
    juce::SharedResourcePointer<UiSettings> ui;
    bool loaded = false;
    juce::Rectangle<int> lastSize;

    juce::var layoutToVar() const;
    void applyLayout (const juce::var&);
    void saveLayout();
    juce::Rectangle<int> toPixels (juce::Rectangle<float>) const;
    void clampInside (PanelWindow&);
};
