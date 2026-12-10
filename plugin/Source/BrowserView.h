#pragma once
// Browser (Alt+F8) : projet en cours, favoris, plugins, instruments, effets, samples, drumkits,
// audio, MIDI, presets, projets. Clic = écouter, double-clic = prendre, glisser = poser où on veut
// (channel rack, mixer, playlist, piano roll, fenêtre principale).
#include "PluginProcessor.h"
#include "BrowserIndex.h"
#include "Theme.h"

class BrowserView : public juce::Component, private juce::ChangeListener, private juce::Timer
{
public:
    explicit BrowserView (LocalHeartProcessor&);
    ~BrowserView() override;

    // Ce que la fenêtre principale fait pour nous
    std::function<void (const juce::File&)> onOpenProject;
    std::function<void (const juce::File&)> onImportMidi;
    std::function<void (const juce::PluginDescription&)> onAddEffect;
    std::function<void (const juce::File&)> onApplyPreset;
    std::function<void (const juce::String& window)> onShowWindow;

    void paint (juce::Graphics&) override;
    void resized() override;
    void lookAndFeelChanged() override;

    // Accès (tests)
    juce::TreeView& getTree()                     { return tree; }
    void setSearch (const juce::String&);
    void rebuild();
    /** Ouvre une catégorie par son nom (« SAMPLES »…) et renvoie son élément */
    juce::TreeViewItem* openCategory (const juce::String& name);
    /** Ce que fait le double-clic sur un fichier, un plugin, un pattern */
    void activateFile (const juce::File&);
    void activatePlugin (const juce::PluginDescription&);

    class Item;

private:
    friend class Item;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void styleTree();
    void showMainMenu();
    void addFolder();
    void itemMenu (Item&);
    void fillCategory (Item&);
    void fillFolder (Item&);
    juce::String projectSignature() const;

    LocalHeartProcessor& proc;
    juce::SharedResourcePointer<lh::BrowserIndex> index;
    juce::TextEditor search;
    juce::TextButton addBtn { "+" }, menuBtn;
    juce::TreeView tree;
    std::unique_ptr<juce::TreeViewItem> root;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::String lastProjectSig, lastSearch;
    int lastPluginCount = -1;
    juce::Rectangle<int> statusArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BrowserView)
};
