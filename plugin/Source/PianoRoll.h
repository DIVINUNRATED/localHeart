#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include <set>
#include "PluginProcessor.h"
#include "Theme.h"

//==============================================================================
// Piano roll partagé : tout le monde écrit dans les mêmes notes, on voit la souris
// des autres, on entend chaque note posée.
//
//  Souris : clic = poser / sélectionner, glisser = déplacer, bord droit = allonger,
//           clic droit sur une note = effacer, clic droit dans le vide = menu,
//           Ctrl + glisser (ou outil Sélection) = rectangle de sélection,
//           Ctrl + clic droit glissé (ou clic molette) = déplacer la vue.
//  Molette : défiler, Ctrl/Cmd + molette = zoom horizontal, Alt + molette = zoom vertical,
//            Maj + molette = défiler horizontalement.
//  Clavier : Ctrl/Cmd + A, C, X, V, B (dupliquer), Z / Y (annuler / rétablir), Q (quantize), Suppr,
//            flèches (Maj = octave), Échap, Page haut / bas (zoom), Espace (lecture), Alt + N (grille),
//            Alt + A (arpégiateur), Alt + R (randomiseur), Alt + S (strum), Alt + X (niveaux).
class SharedPianoRoll : public juce::Component,
                        public juce::DragAndDropTarget,
                        public juce::FileDragAndDropTarget
{
public:
    enum class Tool { select, draw, cut, chop, stretch };

    explicit SharedPianoRoll (LocalHeartProcessor&);

    // Géométrie / vue
    static constexpr int keysW = 70;
    int rowH = 18;               // assez haut pour lire le nom des notes
    double zoomX = 1.0;          // 1 = 4 mesures dans la largeur visible
    int fitWidth = 900;          // largeur visible (donnée par l'éditeur)
    double pxPerBeat() const;
    double patternBeats() const; // longueur du pattern en cours
    int wantedWidth() const;
    double beatToX (double b) const   { return keysW + b * pxPerBeat(); }
    double xToBeat (double x) const   { return (x - keysW) / pxPerBeat(); }
    int pitchToY (int p) const        { return (127 - p) * rowH; }
    int yToPitch (int y) const        { return juce::jlimit (0, 127, 127 - y / rowH); }
    int viewX() const;
    void updateSize();
    void zoomBy (double factor, double anchorX);
    void zoomRows (int delta, double anchorY);
    void fit();
    /** Appelé 30 fois/s : redessine seulement la tête de lecture, les souris des autres et le clavier. */
    void animate();

    // Actions
    void selectAll();
    void clearSelection()              { selection.clear(); repaint(); }
    void copySelection();
    void cutSelection();
    void paste (double atBeat);
    void pasteAtCursor();
    void deleteSelection();
    void duplicateSelection();
    void moveSelection (double dBeats, int dPitch);
    void scaleAll (double factor);
    void quantizeNotes();
    /** Outils : 0 arpégiateur, 1 randomiseur, 2 strum, 3 niveaux, 4 quantize, 5 accords, 6 transposer */
    void openTool (int which);
    void chooseScale (juce::Component* target);
    int keyRoot = 0, scaleType = 0;      // gamme affichée (0 = chromatique : rien de surligné)
    bool scaleSnap = false;              // les nouvelles notes restent dans la gamme
    bool snapOn = true;                  // Alt + N : grille magnétique
    void insertMidi (const juce::String& midiId, double atBeat);
    void importMidiFiles (const juce::StringArray& files, double atBeat, bool insert);

    bool isSelected (const juce::String& id) const { return selection.count (id) > 0; }
    bool hasSelection() const                      { return ! selection.empty(); }
    bool isDragging() const                        { return drag != Drag::none; }

    Tool tool = Tool::draw;
    double gridBeats = 0.25;
    std::function<juce::Colour (const juce::String& userId)> colourForUser;
    std::function<void()> onViewChanged;

    // Component
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMagnify (const juce::MouseEvent&, float scale) override;
    bool keyPressed (const juce::KeyPress&) override;

    // Glisser-déposer : MIDI de la bibliothèque, ou fichier .mid depuis le Finder / l'Explorateur
    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDropped (const SourceDetails&) override;
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int x, int y) override;

private:
    const lh::Note* noteAt (juce::Point<int>) const;
    double snapGrid() const           { return snapOn ? gridBeats : 1.0 / 96.0; }
    double snap (double b) const      { return std::floor (b / snapGrid() + 1.0e-9) * snapGrid(); }
    double snapNear (double b) const  { return std::round (b / snapGrid()) * snapGrid(); }
    std::vector<lh::Note> targetNotes() const;          // sélection, sinon tout le pattern
    bool inKeyboard (int x) const     { return x < viewX() + keysW; }
    void sendPresence (const juce::MouseEvent*);
    void paintKeyboard (juce::Graphics&, juce::Rectangle<int> clip);
    void splitNote (const lh::Note&, double at);
    void chopNote (const lh::Note&);
    void showContextMenu (double beat);
    juce::Viewport* viewport() const  { return findParentComponentOfClass<juce::Viewport>(); }

    LocalHeartProcessor& proc;
    std::set<juce::String> selection;
    static std::vector<lh::Note>& clipboard();

    enum class Drag { none, move, resize, stretchAll, keyboard, marquee, pan, erase } drag = Drag::none;
    bool erasedSomething = false;
    void repaintNote (const lh::Note&);
    lh::Note dragNote;
    std::map<juce::String, lh::Note> dragOriginals;   // notes sélectionnées au début du glisser
    double dragStartBeat = 0.0, dragOffset = 0.0, lastLen = 1.0;
    int dragStartPitch = 0;
    double lastDB = 0.0; int lastDP = 0;
    double stretchFrom = 0.0, stretchFactor = 1.0;
    juce::Rectangle<int> marquee;
    juce::Point<int> panStartView, panStartMouse;
    juce::Point<int> hover { -1, -1 };
    int lastAuditionPitch = -1;
    int lastPlayX = -1000, lastKeyLit = -2, lastHoverKey = -1;
    bool lastPlaying = false, editOpen = false;
    std::map<juce::String, juce::Rectangle<int>> lastCursorRects;
};

//==============================================================================
// Piste de contrôle sous le piano roll (comme le « Control » de FL) :
// propriétés des notes (vélocité, pan, release, pitch fin, répétition)
// et contrôles de la piste (pan, volume, pitch).
class EventLane : public juce::Component
{
public:
    enum class Prop { vel, pan, rel, fine, rep, chPan, chVol, chPitch };

    EventLane (LocalHeartProcessor&, SharedPianoRoll&);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

    Prop prop = Prop::vel;

    /** Bord du haut tiré à la souris : nouvelle hauteur voulue (0 = hauteur par défaut). done = souris relâchée. */
    std::function<void (int height, bool done)> onResize;

    // Géométrie (aussi utilisée par le banc de test)
    static constexpr int gripH = 9;                       // poignée de redimensionnement, en haut
    int noteX (const lh::Note&) const;
    int noteY (const lh::Note& n) const   { return normToY (noteNorm (n)); }
    int normToY (float n) const;

private:
    // resize : hauteur de la piste ; channel : valeur de piste ;
    // grab : on tient une ou plusieurs notes ; paint : on dessine les valeurs en balayant
    enum class Drag { none, resize, channel, grab, paint } drag = Drag::none;

    void showMenu();
    bool isChannel() const   { return prop == Prop::chPan || prop == Prop::chVol || prop == Prop::chPitch; }
    bool centered() const    { return prop == Prop::pan || prop == Prop::fine || prop == Prop::chPan || prop == Prop::chPitch; }
    float noteNorm (const lh::Note&) const;
    void setNoteNorm (lh::Note&, float) const;
    float channelNorm() const;
    void setChannelNorm (float);
    float defaultNorm() const;
    juce::String valueText (float norm) const;
    juce::String propName() const;
    juce::Rectangle<int> plotArea() const;
    float yToNorm (int y) const;

    juce::String headAt (juce::Point<int>) const;                       // poignée ronde sous la souris
    std::vector<juce::String> notesAt (juce::Point<int>) const;         // notes visées par la souris
    void apply (const std::vector<std::pair<juce::String, float>>&);    // écrit les valeurs (et fait entendre)
    void paintStroke (juce::Point<int> from, juce::Point<int> to);

    LocalHeartProcessor& proc;
    SharedPianoRoll& roll;
    juce::Point<int> hover { -1, -1 }, last;
    std::vector<std::pair<juce::String, float>> grabbed;                // notes tenues et leur valeur de départ
    bool grabbedGroup = false;
    float grabNorm = 0.0f;
    int resizeStartH = 0, resizeStartY = 0;
    juce::uint32 lastAudition = 0;
    bool editOpen = false;
};

//==============================================================================
// Viewport qui prévient quand la vue bouge (clavier fixe, règle)
class RollViewport : public juce::Viewport
{
public:
    std::function<void()> onMoved;
    void visibleAreaChanged (const juce::Rectangle<int>&) override { if (onMoved) onMoved(); }
};
