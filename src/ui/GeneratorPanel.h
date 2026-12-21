#pragma once

#include "../plugin/PluginProcessor.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace di
{

/** The metal groove generator page: the 3x3 knob panel, style controls and actions. */
class GeneratorPanel final : public juce::Component,
                             private juce::ChangeListener,
                             private juce::ListBoxModel
{
public:
    explicit GeneratorPanel (DrumInsertProcessor&);
    ~GeneratorPanel() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    /** Called after "Generate" so the editor can switch pages if it wants. */
    std::function<void()> onGenerated;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void refresh();
    void applyRange();
    juce::String describeBar (int bar) const;

    // Arrangement list: one row per bar of the loop, with the bar's note value.
    int getNumRows() override { return numBarsShown; }
    void paintListBoxItem (int, juce::Graphics&, int, int, bool) override {}
    juce::Component* refreshComponentForRow (int row, bool selected, juce::Component* existing) override;
    class BarRow;
    int numBarsShown = 0;

    DrumInsertProcessor& processor;
    GeneratorController& generator;

    struct Knob
    {
        juce::Slider slider;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };
    juce::OwnedArray<Knob> knobs;

    juce::Label styleLabel, feelLabel, cymbalLabel, phraseLabel, rangeLabel, slotLabel, planLabel, seedLabel, liveNote;
    juce::ComboBox styleBox, feelBox, cymbalBox, phraseBox, rangeModeBox, fromBarBox, numBarsBox, slotBox;
    juce::ToggleButton liveButton { "Live: regenerate while turning knobs" };
    juce::TextButton generateButton { "GENERATE" }, variationButton { "New Variation" },
                     kickButton { "Kick" }, snareButton { "Snare" }, cymbalsButton { "Cymbals" }, tomsButton { "Toms & Fills" };
    juce::Label regenLabel;
    juce::ListBox planView;
    juce::Label allBarsLabel, voiceLabel;
    juce::ComboBox allBarsBox, voiceBox;

    using ComboAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    std::unique_ptr<ComboAttachment> styleAttachment, feelAttachment, cymbalAttachment, phraseAttachment, voiceAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> liveAttachment;

    juce::Rectangle<int> knobArea;
};

} // namespace di
