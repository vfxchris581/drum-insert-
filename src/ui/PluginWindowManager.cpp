#include "PluginWindowManager.h"

namespace di
{

class PluginWindowManager::Window final : public juce::DocumentWindow
{
public:
    Window (PluginWindowManager& o, int slotIndex, juce::AudioPluginInstance& plugin, juce::Point<int> position)
        : DocumentWindow ("Slot " + juce::String (slotIndex + 1) + " - " + plugin.getName(),
                          juce::Colour (0xff1b1d21), DocumentWindow::closeButton | DocumentWindow::minimiseButton),
          owner (o), slot (slotIndex)
    {
        setUsingNativeTitleBar (true);

        juce::AudioProcessorEditor* editor = plugin.hasEditor() ? plugin.createEditorAndMakeActive() : nullptr;
        if (editor == nullptr)
            editor = new juce::GenericAudioProcessorEditor (plugin);

        setContentOwned (editor, true);
        setResizable (editor->isResizable(), false);

        if (position.x > 0 || position.y > 0)
            setTopLeftPosition (position);
        else
            centreWithSize (getWidth(), getHeight());

        setVisible (true);
        toFront (true);
    }

    ~Window() override { clearContentComponent(); }

    void closeButtonPressed() override
    {
        owner.closeWindow (slot); // deletes this; nothing may follow
    }

private:
    PluginWindowManager& owner;
    int slot;
};

PluginWindowManager::PluginWindowManager (InstrumentRack& r) : rack (r) {}

PluginWindowManager::~PluginWindowManager() { closeAll(); }

void PluginWindowManager::showWindow (int slot)
{
    JUCE_ASSERT_MESSAGE_THREAD

    if (auto& w = windows[(size_t) slot])
    {
        w->toFront (true);
        return;
    }

    if (auto* plugin = rack.getPluginInstance (slot))
        windows[(size_t) slot] = std::make_unique<Window> (*this, slot, *plugin, lastPositions[(size_t) slot]);
}

void PluginWindowManager::closeWindow (int slot)
{
    JUCE_ASSERT_MESSAGE_THREAD

    if (auto& w = windows[(size_t) slot])
    {
        lastPositions[(size_t) slot] = w->getPosition();
        w.reset();
    }
}

void PluginWindowManager::closeAll()
{
    for (int i = 0; i < (int) windows.size(); ++i)
        closeWindow (i);
}

bool PluginWindowManager::isOpen (int slot) const
{
    return windows[(size_t) slot] != nullptr;
}

} // namespace di
