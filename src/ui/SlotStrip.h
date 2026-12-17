#pragma once

#include "../plugin/PluginProcessor.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace di
{

/** One row of the instrument rack: load/unload, editor, bypass, level, pan, routing, presets. */
class SlotStrip final : public juce::Component
{
public:
    SlotStrip (DrumInsertProcessor&, int slotIndex);
    ~SlotStrip() override;

    void refresh();                    // from rack change messages
    void updateActivity();             // from the editor's timer

    void paint (juce::Graphics&) override;
    void resized() override;

    static constexpr int preferredHeight = 64;

private:
    void showLoadMenu();
    void showMapMenu();
    void showOutputsMenu();
    void rebuildPresetBox (juce::AudioPluginInstance*);

    DrumInsertProcessor& processor;
    const int slot;

    juce::Label numberLabel;
    juce::TextButton pluginButton, editButton, unloadButton, mapButton { "Map" }, outsButton { "Outs" };
    juce::ToggleButton enabledButton { "On" };
    juce::Slider volume, pan;
    juce::ComboBox midiChannelBox, inputModeBox, dawChannelBox, outputBox, presetBox;
    juce::Label statusLabel;

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    std::unique_ptr<SliderAttachment> volumeAttachment, panAttachment;
    std::unique_ptr<ButtonAttachment> enabledAttachment;

    int lastActivity = 0;
    float activityLevel = 0.0f;
    juce::AudioPluginInstance* presetSource = nullptr;
};

} // namespace di
