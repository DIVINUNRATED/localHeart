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

//==============================================================================
// Fenêtre principale : barre du haut (fichier, transport, patterns…), espace de travail
// avec des fenêtres déplaçables (playlist, channel rack, piano roll, instrument, sound design,
// paramètres) et barre de collaboration en bas.
class LocalHeartEditor : public juce::AudioProcessorEditor,
                         public juce::DragAndDropContainer,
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
    bool keyPressed (const juce::KeyPress&) override;
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int x, int y) override;
    // Ce qui est lâché depuis le Browser ailleurs que sur une fenêtre qui le prend (.lh4 : ouvrir…)
    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDropped (const SourceDetails&) override;

    // Accès (tests)
    Workspace& getWorkspace()          { return workspace; }
    RollPanel& getRollPanel()          { return rollPanel; }
    PlaylistView& getPlaylist()        { return playlist; }
    ChannelRackView& getChannelRack()  { return rack; }
    MixerView& getMixerView()          { return mixerView; }
    BrowserView& getBrowser()          { return browserView; }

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
    void showFileMenu (juce::Rectangle<int> screenArea);
public:
    void showWindow (const juce::String& id);
private:
    void addRecent (const juce::File&);
    juce::Colour colourForUser (const juce::String& id) const;

    LocalHeartProcessor& proc;
    juce::SharedResourcePointer<UiSettings> ui;
    LHLookAndFeel laf;
    juce::TooltipWindow tooltips { this, 600 };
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
    std::unique_ptr<juce::FileChooser> chooser;
    bool needsRefresh = false;
    int ticks = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LocalHeartEditor)
};
