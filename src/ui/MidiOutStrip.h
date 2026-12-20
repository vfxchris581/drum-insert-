#pragma once

#include "../plugin/PluginProcessor.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace di
{

/** Rack row for Drum Insert's MIDI output: sends the drum part (from one slot's lanes or all)
    to the DAW, re-mapped for an instrument that runs elsewhere, e.g. SSD5 on another track. */
class MidiOutStrip final : public juce::Component
{
public:
    explicit MidiOutStrip (DrumInsertProcessor&);

    void refresh();
    void paint (juce::Graphics&) override;
    void resized() override;

    static constexpr int preferredHeight = 64;

private:
    void push();

    DrumInsertProcessor& processor;
    juce::Label titleLabel, statusLabel;
    juce::ToggleButton enabledButton { "Send to DAW" };
    juce::ComboBox sourceBox, layoutBox, channelBox;
    bool updating = false;
};

} // namespace di
