#pragma once
// Fenêtre d'un plugin hébergé, et surveillance de son état (preset chargé, sample changé…)
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <atomic>

namespace lh
{
class HostedPluginWindow final : public juce::DocumentWindow
{
public:
    HostedPluginWindow (juce::AudioPluginInstance& inst, const juce::String& title, std::function<void()> onClose)
        : DocumentWindow (title, juce::Colour (0xff1b1d22), DocumentWindow::closeButton), closeFn (std::move (onClose))
    {
        setUsingNativeTitleBar (true);
        if (auto* ed = inst.createEditorIfNeeded())
            setContentOwned (ed, true);
        else
            setContentOwned (new juce::GenericAudioProcessorEditor (inst), true);
        setResizable (false, false);
        centreWithSize (getWidth(), getHeight());
        setVisible (true);
        setAlwaysOnTop (true);
        toFront (true);
    }

    void closeButtonPressed() override
    {
        // Appelé de façon asynchrone : la fenêtre est détruite par son propriétaire.
        auto fn = closeFn;
        juce::MessageManager::callAsync ([fn] { if (fn) fn(); });
    }

private:
    std::function<void()> closeFn;
};

/** Signale qu'un plugin a changé autrement que par ses paramètres (preset, programme, sample…) */
struct StateWatcher final : public juce::AudioProcessorListener
{
    std::atomic<bool> dirty { false };
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& d) override
    {
        if (d.nonParameterStateChanged || d.programChanged) dirty = true;
    }
};
} // namespace lh
