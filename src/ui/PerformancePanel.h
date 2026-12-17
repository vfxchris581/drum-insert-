#pragma once

#include "../plugin/PluginProcessor.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace di
{

/** Phase 6 page: dedicated Double Bass, Snare and Cymbal sections (they shape the generator,
    each part independently) and per-instrument Humanize (applied live at playback). */
class PerformancePanel final : public juce::Component
{
public:
    explicit PerformancePanel (DrumInsertProcessor&);
    ~PerformancePanel() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Knob
    {
        juce::Slider slider;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };
    struct Choice
    {
        juce::ComboBox box;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> attachment;
    };
    struct Section
    {
        juce::String title;
        juce::Rectangle<int> bounds;
        juce::Array<Knob*> knobs;
        juce::Array<Choice*> choices;
    };

    Knob* addKnob (Section&, const juce::String& paramId, const juce::String& label, bool small = false);
    Choice* addChoice (Section&, const juce::String& paramId, const juce::String& label);
    void layoutSection (Section&, int knobColumns, int choiceHeight);

    DrumInsertProcessor& processor;
    juce::OwnedArray<Knob> knobs;
    juce::OwnedArray<Choice> choices;
    Section kick, snare, cymbals, humanize;

    juce::ToggleButton transitionsButton { "Crash on section changes" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> transitionsAttachment;
    juce::TextButton kickRegen { "New kick variation" }, snareRegen { "New snare variation" },
                     cymbalRegen { "New cymbal variation" }, bakeButton { "Bake humanize into notes" };
    juce::Label humanizeNote, liveNote;
    Knob* humanizeMaster = nullptr;
    juce::Array<Knob*> humanizeGrid, humanizeExtras;
};

} // namespace di
