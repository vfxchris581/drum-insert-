#pragma once

#include "PluginProcessor.h"
#include "../ui/LookAndFeel.h"
#include "../ui/SlotStrip.h"
#include "../ui/MidiOutStrip.h"
#include "../ui/FillPanel.h"
#include "../ui/DrumEditorPanel.h"
#include "../ui/GeneratorPanel.h"
#include "../ui/PerformancePanel.h"
#include "../ui/LibraryPanel.h"

namespace di
{

class DrumInsertEditor final : public juce::AudioProcessorEditor,
                               public juce::FileDragAndDropTarget,
                               public juce::DragAndDropContainer,
                               private juce::ChangeListener,
                               private juce::Timer
{
public:
    explicit DrumInsertEditor (DrumInsertProcessor&);
    ~DrumInsertEditor() override;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { dropHighlight = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { dropHighlight = false; repaint(); }
    void filesDropped (const juce::StringArray&, int, int) override;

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
    juce::TextButton loadButton { "Load 0%" };
    void showDiagnostics();
    juce::TextButton scanButton { "Scan Plugins" }, importButton { "Load MIDI Loop..." }, clearButton { "Clear Loop" };
    juce::ComboBox loopTargetBox;
    double scanProgress = 0.0;
    juce::ProgressBar scanProgressBar { scanProgress };

    juce::TextButton rackTab { "Instruments" }, editorTab { "Drum Editor" }, generatorTab { "Generator" }, fillsTab { "Fills" }, performanceTab { "Performance" }, libraryTab { "Library" };
    DrumEditorPanel editorPanel;
    GeneratorPanel generatorPanel;
    FillPanel fillPanel;
    PerformancePanel performancePanel;
    LibraryPanel libraryPanel;
    bool dropHighlight = false;
    int currentPage = 0;

    juce::Viewport rackViewport;
    juce::Component rackContent;
    juce::OwnedArray<SlotStrip> strips;
    std::unique_ptr<MidiOutStrip> midiOutStrip;

    std::unique_ptr<juce::FileChooser> fileChooser;
    bool wasScanning = false;
};

} // namespace di
