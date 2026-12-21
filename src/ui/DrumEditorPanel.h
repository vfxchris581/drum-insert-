#pragma once

#include "DrumGridComponent.h"
#include "LibraryPanel.h"

namespace di
{

/** Toolbar + editing surface for the drum editor page. */
class DrumEditorPanel final : public juce::Component,
                              private juce::ChangeListener
{
public:
    explicit DrumEditorPanel (DrumInsertProcessor&);
    ~DrumEditorPanel() override;

    DrumGridComponent& getGrid() noexcept { return grid; }

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void refreshFromModel();
    void showMapMenu();
    void setBars (int bars);

    DrumInsertProcessor& processor;
    EditorModel& model;
    DrumGridComponent grid;

    juce::TextButton gridViewButton { "Drum Grid" }, pianoViewButton { "Piano Roll" };
    juce::ComboBox pianoSlotBox, gridBox, barsBox, timeSigBox;
    juce::ToggleButton snapButton { "Snap" }, hearButton { "Hear" };
    juce::TextButton doubleButton { "x2" }, quantizeButton { "Quantize" };
    juce::Slider strengthSlider, swingSlider, velocitySlider;
    juce::Label strengthLabel, swingLabel, velocityLabel;
    juce::TextButton undoButton { "Undo" }, redoButton { "Redo" }, copyButton { "Copy" }, pasteButton { "Paste" },
                     duplicateButton { "Duplicate" }, deleteButton { "Delete" }, clearButton { "Clear" },
                     mapButton { "Drum Map" }, zoomInButton { "+" }, zoomOutButton { "-" };

    MidiDragSource dragSource;
    std::unique_ptr<juce::FileChooser> chooser;
};

} // namespace di
