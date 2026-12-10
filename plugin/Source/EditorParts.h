#pragma once
#include "PianoRoll.h"

//==============================================================================
// Bouton avec icône dessinée (outils)
class IconButton : public juce::Button
{
public:
    IconButton (const juce::String& tip, juce::Path icon, bool filled = false);
    void paintButton (juce::Graphics&, bool over, bool down) override;
    juce::Path icon;
    bool filled;
    juce::Colour colour { theme::ledGreen };
};

//==============================================================================
// Règle : numéros de mesure, zone de boucle (glisser pour la tracer, double-clic pour l'enlever)
class RulerBar : public juce::Component, public juce::SettableTooltipClient
{
public:
    RulerBar (LocalHeartProcessor&, SharedPianoRoll&);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMagnify (const juce::MouseEvent&, float) override;
private:
    double beatAt (int x) const;
    LocalHeartProcessor& proc;
    SharedPianoRoll& roll;
    double dragA = 0.0, dragB = 0.0;
    bool dragging = false, looping = false, panning = false;
    int panStartX = 0, panStartView = 0;
};

//==============================================================================
// Barre d'outils réorganisable (Personnaliser > Réorganiser : glisser les boutons)
class ToolbarStrip : public juce::Component
{
public:
    void setItems (std::map<juce::String, juce::Component*> items, const juce::StringArray& order);
    void setEditMode (bool);
    int requiredWidth() const;
    bool isEditMode() const { return editMode; }
    std::function<void (const juce::StringArray&)> onOrderChanged;

    void resized() override;
    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    int widthOf (const juce::String& id) const;
    int indexAt (int x) const;
    std::map<juce::String, juce::Component*> items;
    juce::StringArray order;
    bool editMode = false;
    int draggingIndex = -1;
};

//==============================================================================
// Panneau « Pistes » : toutes les pistes de la room (comme un channel rack partagé).
// Elles jouent toutes ensemble ; S = solo, M = muet (chacun les siens). Glisser une piste dans FL = ses notes en MIDI.
class TracksPanel : public juce::Component, public juce::TooltipClient, private juce::ChangeListener
{
public:
    explicit TracksPanel (LocalHeartProcessor&);
    ~TracksPanel() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    juce::String getTooltip() override;
    std::function<juce::Colour (const juce::String&)> colourForUser;
private:
    enum class Zone { none, row, solo, mute };
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    juce::StringArray names() const;
    void showMenu (const juce::String& track);
    void exportAll();
    int cellAt (juce::Point<int>) const;
    Zone zoneAt (juce::Point<int>, int& row) const;
    juce::Rectangle<int> listArea() const;
    juce::Rectangle<int> cellBounds (int i) const;
    static juce::Rectangle<int> soloBounds (juce::Rectangle<int> cell) { return { cell.getRight() - 54, cell.getCentreY() - 10, 22, 20 }; }
    static juce::Rectangle<int> muteBounds (juce::Rectangle<int> cell) { return { cell.getRight() - 28, cell.getCentreY() - 10, 22, 20 }; }
    LocalHeartProcessor& proc;
    juce::TextButton addBtn, allBtn;
    std::unique_ptr<juce::FileChooser> chooser;
    int hoverRow = -1, scroll = 0;
    Zone hoverZone = Zone::none;
    juce::String pressed;                  // piste sous la souris au clic (ouverte au relâchement, sauf si on la glisse)
    bool dragged = false;
    juce::String lastSig;
};

//==============================================================================
// Panneau « MIDI » : bibliothèque partagée de la room (importer, glisser dans le piano roll)
class MidiPanel : public juce::Component, public juce::FileDragAndDropTarget, private juce::ChangeListener
{
public:
    MidiPanel (LocalHeartProcessor&, SharedPianoRoll&);
    ~MidiPanel() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { dropHover = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override             { dropHover = false; repaint(); }
    void filesDropped (const juce::StringArray&, int, int) override;
private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    int rowAt (int y) const;
    juce::Rectangle<int> listArea() const;
    LocalHeartProcessor& proc;
    SharedPianoRoll& roll;
    juce::TextButton importBtn;
    std::unique_ptr<juce::FileChooser> chooser;
    int hoverRow = -1;
    bool dropHover = false, dragStarted = false;
    juce::String lastSig;
    static constexpr int rowH = 40;
};

//==============================================================================
// Personnaliser l'interface (couleur, arrière-plan, craquelures, disposition, outils)
class CustomizePanel : public juce::Component
{
public:
    explicit CustomizePanel (std::function<void (bool)> setToolbarEdit, bool toolbarEditing);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
private:
    juce::SharedResourcePointer<UiSettings> ui;
    juce::TextButton bgChoose { "Choisir une image" }, bgClear { "Aucune" }, rackSide, reorder, resetTools { "Remettre par defaut" };
    juce::Slider bgOpacity, crackle;
    std::unique_ptr<juce::FileChooser> chooser;
    std::function<void (bool)> setToolbarEdit;
    bool toolbarEditing;
    juce::Rectangle<int> swatchArea;
};

//==============================================================================
// Potard rapide du synthé localHeart (dans le rack, sans ouvrir le Sound Design)
class MacroKnob : public juce::Component, public juce::SettableTooltipClient
{
public:
    MacroKnob (LocalHeartProcessor&, juce::String label, lh::mod::Type moduleType, int paramIndex);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void setPatch (const lh::mod::Patch& p) { patch = p; repaint(); }
private:
    lh::mod::ModuleState* target();
    float norm (float v) const;
    float denorm (float n) const;
    LocalHeartProcessor& proc;
    juce::String label;
    lh::mod::Type type;
    int param;
    lh::mod::Patch patch;
    float startNorm = 0.0f;
};
