#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "Theme.h"
#include "Workspace.h"
#include "Bars.h"
#include "Playlist.h"
#include "ChannelRack.h"
#include "RollPanel.h"
#include "InstrumentPanel.h"
#include "SettingsPanel.h"
#include "SoundDesign.h"
#include "MixerView.h"
#include "BrowserView.h"
#include "Cursors.h"

//==============================================================================
// Contenu de la fenêtre principale. Il vit dans l'éditeur du plugin, ou dans sa propre
// fenêtre en plein écran : il porte donc lui-même le glisser-déposer et les raccourcis.
class EditorRoot : public juce::Component,
                   public juce::DragAndDropContainer,
                   public juce::DragAndDropTarget,
                   public juce::FileDragAndDropTarget
{
public:
    std::function<void (juce::Graphics&)> onPaint, onPaintOver;
    std::function<void()> onResized;
    std::function<bool (const juce::KeyPress&)> onKey;
    std::function<bool (const juce::StringArray&)> fileInterest;
    std::function<void (const juce::StringArray&, int, int)> fileDrop;
    std::function<bool (const SourceDetails&)> dragInterest;
    std::function<void (const SourceDetails&)> dragDrop;

    void paint (juce::Graphics& g) override                       { if (onPaint) onPaint (g); }
    void paintOverChildren (juce::Graphics& g) override           { if (onPaintOver) onPaintOver (g); }
    void resized() override                                       { if (onResized) onResized(); }
    bool keyPressed (const juce::KeyPress& k) override            { return onKey != nullptr && onKey (k); }
    bool isInterestedInFileDrag (const juce::StringArray& f) override { return fileInterest != nullptr && fileInterest (f); }
    void filesDropped (const juce::StringArray& f, int x, int y) override { if (fileDrop) fileDrop (f, x, y); }
    bool isInterestedInDragSource (const SourceDetails& d) override { return dragInterest != nullptr && dragInterest (d); }
    void itemDropped (const SourceDetails& d) override            { if (dragDrop) dragDrop (d); }
};

//==============================================================================
// Fenêtre principale : barre du haut (fichier, transport, patterns…), espace de travail
// avec des fenêtres déplaçables (playlist, channel rack, piano roll, instrument, sound design,
// paramètres) et barre de collaboration en bas.
class LocalHeartEditor : public juce::AudioProcessorEditor,
                         public juce::DragAndDropTarget,
                         public juce::FileDragAndDropTarget,
                         private juce::ChangeListener,
                         private juce::Timer
{
public:
    explicit LocalHeartEditor (LocalHeartProcessor&);
    ~LocalHeartEditor() override;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int x, int y) override;
    // Ce qui est lâché depuis le Browser ailleurs que sur une fenêtre qui le prend (.lh4 : ouvrir…)
    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDropped (const SourceDetails&) override;

    // Plein écran : le contenu passe dans sa propre fenêtre, qui couvre tout l'écran
    void setFullScreen (bool);
    bool isFullScreen() const          { return fullWindow != nullptr; }
    void* hostWindowHidden = nullptr;      // fenêtre FL du plugin, cachée (et gardée en vie) pendant le plein écran
    EditorRoot& getRoot()              { return root; }
    bool handleKey (const juce::KeyPress&);

    // Accès (tests)
    Workspace& getWorkspace()          { return workspace; }
    RollPanel& getRollPanel()          { return rollPanel; }
    PlaylistView& getPlaylist()        { return playlist; }
    ChannelRackView& getChannelRack()  { return rack; }
    MixerView& getMixerView()          { return mixerView; }
    SoundDesignPage& getSoundPage()    { return soundPage; }
    BrowserView& getBrowser()          { return browserView; }
    SettingsPanel& getSettings()       { return settings; }
    RemoteCursors& getCursors()        { return cursors; }

    // Fichier
    void newProject();
    void openProject();
    void openProjectFile (const juce::File&);
    void saveProject (bool saveAs);
    void importMidi();
    void exportMidi (bool song);
    void showProjectInfo();

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void refresh();
    void applyUiSettings();
    void restyle();
    void paintGrain (juce::Graphics&);
    void showFileMenu (juce::Rectangle<int> screenArea);
public:
    void showWindow (const juce::String& id);
private:
    void addRecent (const juce::File&);
    juce::Colour colourForUser (const juce::String& id) const;

    LocalHeartProcessor& proc;
    juce::SharedResourcePointer<UiSettings> ui;
    LHLookAndFeel laf;
    EditorRoot root;
    std::unique_ptr<juce::Component> fullWindow;
    juce::TooltipWindow tooltips { &root, 600 };
    juce::Image background, texture;
    float textureCrackle = -1.0f;
    juce::String backgroundPath, themeSig;

    TopBar topBar;
    CollabBar collabBar;
    Workspace workspace;
    PlaylistView playlist;
    ChannelRackView rack;
    RollPanel rollPanel;
    InstrumentPanel instPanel;
    SoundDesignPage soundPage;
    SettingsPanel settings;
    MixerView mixerView;
    BrowserView browserView;
    PanelWindow playlistWin, rackWin, rollWin, instWin, soundWin, settingsWin, mixerWin, browserWin;
    RemoteCursors cursors { proc, root, workspace, rollPanel, playlist };     // les souris des autres, au-dessus de tout
    std::unique_ptr<juce::FileChooser> chooser;
    bool needsRefresh = false;
    int ticks = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LocalHeartEditor)
};
