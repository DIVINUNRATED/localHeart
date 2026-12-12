#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "Theme.h"

//==============================================================================
// Barre du haut (comme celle de FL) : menu Fichier, réglages, transport, mode PAT / SONG,
// tempo, métronome, choix du pattern, compteur de position, boutons des fenêtres.
class TopBar : public juce::Component, public juce::TooltipClient
{
public:
    explicit TopBar (LocalHeartProcessor&);

    struct WindowButton { juce::String id, tip; juce::Path icon; };
    std::vector<WindowButton> windows;
    std::function<bool (const juce::String&)> isWindowOpen;
    std::function<void (const juce::String&)> toggleWindow;
    std::function<void (juce::Rectangle<int> screenArea)> onFileMenu;
    std::function<void()> onSettings;
    std::function<void()> onFullScreen;
    std::function<void()> onRec;
    std::function<bool()> isFullScreen;

    /** Appelé 30 fois / s : compteur, voyants */
    void animate();
    void refresh();
    void restyle();

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    juce::String getTooltip() override;

    juce::TextEditor& bpmField()       { return bpmEdit; }
    /** Rappel « FL 130 » sous le BPM (vide si FL est au même tempo) */
    juce::Rectangle<int> flTempoButton() const { for (auto& h : hits) if (h.item == flBpm) return h.r; return {}; }
    static constexpr int height = 46;
    juce::Rectangle<int> fullScreenButton() const { for (auto& h : hits) if (h.item == full) return h.r; return {}; }

private:
    enum Item { none, file, settings, play, stop, rec, pat, song, metro, flBpm, patPrev, patName, patNext, patAdd, counter, win, full };
    struct Hit { Item item; int index; juce::Rectangle<int> r; };
    std::vector<Hit> hits;
    const Hit* hitAt (juce::Point<int>) const;
    void patternMenu();
    void applyBpm();

    LocalHeartProcessor& proc;
    // Champ du tempo : Espace valide et lance la lecture, Échap annule
    struct BpmField final : juce::TextEditor
    {
        std::function<void()> onSpace;
        bool keyPressed (const juce::KeyPress& k) override
        {
            if (k.getKeyCode() == juce::KeyPress::spaceKey) { if (onSpace) onSpace(); return true; }
            return juce::TextEditor::keyPressed (k);
        }
    } bpmEdit;
    juce::Point<int> hover { -1, -1 };
    juce::String lastCounter, lastSig;
    bool showTime = false;
    // FL est à un autre tempo : petit rappel cliquable sous le BPM (« FL 130 »)
    bool flDiffers() const;
    juce::Rectangle<int> bpmArea;
    bool flShown = false;
    void layoutBpm();
};

//==============================================================================
// Barre du bas : collaboration (pseudo, room, LIVE / LOCK IN, qui est là, état, mise à jour)
class CollabBar : public juce::Component
{
public:
    explicit CollabBar (LocalHeartProcessor&);
    std::function<juce::Colour (const juce::String&)> colourForUser;
    std::function<void()> onUpdateClicked;

    void refresh();
    void restyle();
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

    static constexpr int height = 44;

private:
    void toggleLock();
    juce::String updateText() const;
    LocalHeartProcessor& proc;
    juce::TextEditor nameEdit, codeEdit;
    juce::TextButton createBtn, joinBtn, copyBtn, leaveBtn, liveBtn, lockBtn;
    juce::Label statusLbl;
    juce::Rectangle<int> codeArea, usersArea, updateArea, ledArea;
    juce::String sig;
};
