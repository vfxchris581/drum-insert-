#pragma once

#include "../plugin/PluginProcessor.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace di
{

/** The "Fills" page: a generator that writes only drum fills, with its own options and a live
    preview of the fill before anything is written. */
class FillPanel final : public juce::Component
{
public:
    explicit FillPanel (DrumInsertProcessor&);

    void paint (juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override { if (isVisible()) updatePreview(); }

    /** Called after fills were written, so the editor can show them. */
    std::function<void()> onGenerated;

    /** Settings shown in the controls (for tests). */
    FillSettings currentSettings() const;
    void generate();
    void newVariation();
    juce::String getSummary() const { return summary.getText(); }

    class Preview final : public juce::Component
    {
    public:
        void setFill (const GeneratedFill*, double barLength, double beatLength);
        void paint (juce::Graphics&) override;
    private:
        std::vector<GeneratedHit> hits;
        double start = 0.0, end = 1.0, beat = 1.0, loopEnd = 0.0;
        bool hasFill = false;
    };

private:
    void pushSettings();
    void updatePreview();

    DrumInsertProcessor& processor;

    struct Choice
    {
        juce::Label label;
        juce::ComboBox box;
    };
    Choice type, length, subdivision, toms, direction, dynamics, kickUnder, ending, placement, replace, slot;

    struct Knob
    {
        juce::Slider slider;
        juce::Label label;
    };
    Knob density, intensity, flams;

    juce::ToggleButton differentButton { "Different fill each time" };
    juce::TextButton generateButton { "GENERATE FILLS" }, variationButton { "New Variation" };
    juce::Label previewLabel, summary;
    Preview preview;
    bool updating = false;
};

} // namespace di
