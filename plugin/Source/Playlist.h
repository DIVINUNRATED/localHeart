#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include <set>
#include "PluginProcessor.h"
#include "Theme.h"

//==============================================================================
// Playlist (arrangement) comme dans FL : à gauche la liste des patterns (à glisser dans la
// playlist), puis les pistes et leurs clips. Les clips montrent les notes de leur pattern.
//
//  Souris : crayon = poser le pattern en cours / déplacer / allonger par le bord droit,
//           pinceau = poser à la suite en glissant, ciseaux = couper un clip, gomme = effacer,
//           clic droit = effacer, Ctrl + glisser = sélectionner, Maj + glisser = copier.
//           Double-clic sur un clip = l'ouvrir dans le piano roll.
//  Règle : clic = placer la lecture, glisser = boucler une zone, double-clic = plus de boucle.
//  Molette : défiler, Ctrl + molette = zoom, Alt + molette = hauteur des pistes.
class PlaylistView : public juce::Component,
                     public juce::FileDragAndDropTarget,
                     public juce::DragAndDropTarget,
                     public juce::TooltipClient,
                     private juce::ScrollBar::Listener
{
public:
    explicit PlaylistView (LocalHeartProcessor&);
    ~PlaylistView() override;
    juce::String getTooltip() override;

    enum class Tool { draw, paint, cut, erase, select };
    void setTool (Tool);
    Tool getTool() const                    { return tool; }
    double snapBeats = 1.0;                 // 0 = sans grille
    bool snapOn = true;
    std::function<void (const juce::String& patternId)> onOpenPattern;   // double-clic sur un clip
    std::function<juce::Colour (const juce::String& userId)> colourForUser;

    /** Appelé 30 fois/s : tête de lecture */
    void animate();
    void zoomBy (double factor);
    void selectAll();
    void deleteSelection();
    void duplicateSelection();
    void copySelection();
    void paste();
    bool hasSelection() const               { return ! selection.empty(); }

    // Géométrie (aussi utilisée par le banc de test)
    static constexpr int pickerW = 150, headerW = 118, toolbarH = 34, rulerH = 24;
    int laneH = 38;
    double pxPerBeat = 16.0;
    double scrollBeats = 0.0;
    int scrollY = 0;
    juce::Rectangle<int> gridArea() const;
    double xToBeat (int x) const            { return scrollBeats + (x - gridArea().getX()) / pxPerBeat; }
    int beatToX (double b) const            { return gridArea().getX() + (int) std::lround ((b - scrollBeats) * pxPerBeat); }
    int laneAt (int y) const                { return juce::jmax (0, (y - gridArea().getY() + scrollY) / laneH); }
    int laneY (int lane) const              { return gridArea().getY() + lane * laneH - scrollY; }
    int numLanes() const;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMagnify (const juce::MouseEvent&, float) override;
    bool keyPressed (const juce::KeyPress&) override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int x, int y) override;
    // Depuis le Browser : pattern -> clip, son -> clip audio, MIDI -> nouveau pattern
    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragMove (const SourceDetails&) override;
    void itemDragExit (const SourceDetails&) override;
    void itemDropped (const SourceDetails&) override;
    /** Clip audio posé à cet endroit (piste sampler + pattern) */
    juce::String dropAudio (const juce::File&, juce::Point<int>);

private:
    void scrollBarMoved (juce::ScrollBar*, double) override;
    void updateScrollBars();
    double snap (double b) const;
    double snapFloor (double b) const;
    const lh::Clip* clipAt (juce::Point<int>) const;
    juce::Rectangle<int> clipBounds (const lh::Clip&) const;
    int patternRowAt (juce::Point<int>) const;
    juce::Rectangle<int> pickerRow (int i) const;
    juce::Rectangle<int> addPatternBox() const;
    void paintToolbar (juce::Graphics&, juce::Rectangle<int>);
    void paintPicker (juce::Graphics&, juce::Rectangle<int>);
    void paintHeaders (juce::Graphics&, juce::Rectangle<int>);
    void paintRuler (juce::Graphics&, juce::Rectangle<int>);
    void paintGrid (juce::Graphics&, juce::Rectangle<int>);
    void paintClip (juce::Graphics&, const lh::Clip&, juce::Rectangle<int>, bool selected);
    void patternMenu (const juce::String& patternId);
    void clipMenu (const lh::Clip&);
    void laneMenu (int lane);
    void renamePattern (const juce::String& id);
    void renameLane (int lane);
    juce::String placeClip (const juce::String& pat, int lane, double start);
    void cutClip (const lh::Clip&, double at);
    void colourMenu (std::function<void (juce::uint32)> apply, juce::Component* target, juce::Colour current = {});
    juce::Rectangle<int> toolButton (int i) const;
    int toolAt (juce::Point<int>) const;

    struct Preview
    {
        juce::uint64 rev = 0; int lo = 127, hi = 0; double len = 4.0; std::vector<std::array<double, 3>> notes;
        juce::String soloTrack;              // une seule note, d'une seule piste : peut-être un clip audio
    };
    const Preview& previewFor (const juce::String& pat);
    std::map<juce::String, Preview> previews;
    /** Crêtes d'un sample (une valeur pour 256 échantillons), pour dessiner les clips audio */
    const std::vector<float>* peaksOf (const juce::String& sampleId, double& sampleRate);
    std::map<juce::String, std::pair<double, std::vector<float>>> peaks;
    int waitingPeaks = 0;                  // sample pas encore décodé : on redessine bientôt
    bool paintWaveform (juce::Graphics&, const lh::Clip&, const Preview&, juce::Rectangle<int> area, juce::Colour);

    LocalHeartProcessor& proc;
    juce::ScrollBar hbar { false }, vbar { true };
    Tool tool = Tool::draw;
    std::set<juce::String> selection;
    static std::vector<lh::Clip>& clipboard();

    enum class Drag { none, move, resize, paint, erase, marquee, pickerDrag, ruler, rulerLoop, pan } drag = Drag::none;
    std::map<juce::String, lh::Clip> dragOriginals;
    juce::String dragClip, dragPattern;
    double dragStartBeat = 0.0, dragGrab = 0.0, paintNext = 0.0, rulerA = 0.0, rulerB = 0.0;
    int dragStartLane = 0, paintLane = 0;
    bool copying = false;
    juce::Rectangle<int> marquee;
    juce::Point<int> hover { -1, -1 }, panStartMouse;
    juce::String dndPattern;                // pattern glissé depuis le Browser
    double panStartBeats = 0.0;
    int panStartY = 0;
    int lastPlayX = -1000;
};
