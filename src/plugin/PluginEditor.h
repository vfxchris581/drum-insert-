#pragma once

#include "PluginProcessor.h"
#include "../ui/LookAndFeel.h"
#include "../ui/SlotStrip.h"
#include "../ui/DrumEditorPanel.h"
#include "../ui/GeneratorPanel.h"
#include "../ui/PerformancePanel.h"

namespace di
{

class DrumInsertEditor final : public juce::AudioProcessorEditor,
                               private juce::ChangeListener,
                               private juce::Timer
{
public:
    explicit DrumInsertEditor (DrumInsertProcessor&);
    ~DrumInsertEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void chooseMidiLoop();
    void refreshPatternInfo();
    void showPage (int page);

    DrumInsertProcessor& processor;
    DrumInsertLookAndFeel lookAndFeel;
    juce::TooltipWindow tooltips { this, 600 };

    juce::Label titleLabel, scanLabel, transportLabel, patternLabel;
    juce::TextButton scanButton { "Scan Plugins" }, importButton { "Load MIDI Loop..." }, clearButton { "Clear Loop" };
    juce::ComboBox loopTargetBox;
    double scanProgress = 0.0;
    juce::ProgressBar scanProgressBar { scanProgress };

    juce::TextButton rackTab { "Instruments" }, editorTab { "Drum Editor" }, generatorTab { "Generator" }, performanceTab { "Performance" };
    DrumEditorPanel editorPanel;
    GeneratorPanel generatorPanel;
    PerformancePanel performancePanel;
    int currentPage = 0;

    juce::Viewport rackViewport;
    juce::Component rackContent;
    juce::OwnedArray<SlotStrip> strips;

    std::unique_ptr<juce::FileChooser> fileChooser;
    bool wasScanning = false;
};

} // namespace di
