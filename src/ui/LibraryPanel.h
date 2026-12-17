#pragma once

#include "../plugin/PluginProcessor.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace di
{

/** Drag this into a DAW track to drop the current loop there as a MIDI clip. */
class MidiDragSource final : public juce::Component,
                             public juce::SettableTooltipClient
{
public:
    explicit MidiDragSource (DrumInsertProcessor&);
    void setHumanized (bool h) { humanized = h; }

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;

private:
    DrumInsertProcessor& processor;
    bool humanized = false, dragStarted = false;
};

/** Library page: grooves, presets and drum maps, plus MIDI export / import. */
class LibraryPanel final : public juce::Component,
                           private juce::ListBoxModel
{
public:
    explicit LibraryPanel (DrumInsertProcessor&);
    ~LibraryPanel() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override { if (isVisible()) refresh(); }

    void refresh();
    std::function<void()> onLoaded;   // e.g. switch to the editor page

private:
    int getNumRows() override { return items.size(); }
    void paintListBoxItem (int row, juce::Graphics&, int w, int h, bool selected) override;
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override { loadSelected(); }
    void selectedRowsChanged (int) override { updateButtons(); }

    void setKind (LibraryKind);
    void saveCurrent();
    void loadSelected();
    void renameSelected();
    void deleteSelected();
    void exportMidi();
    void importMidi();
    void updateButtons();
    void showResult (const juce::Result&, const juce::String& title);
    const LibraryItem* selectedItem() const;

    DrumInsertProcessor& processor;
    LibraryKind kind = LibraryKind::groove;
    juce::Array<LibraryItem> items;

    juce::TextButton groovesTab { "Grooves" }, presetsTab { "Presets" }, mapsTab { "Drum Maps" };
    juce::ListBox list;
    juce::TextButton saveButton { "Save current..." }, loadButton { "Load" }, renameButton { "Rename..." },
                     deleteButton { "Delete" }, folderButton { "Show folder" };
    juce::ToggleButton keepMapButton { "Keep my drum map (instrument mappings)" };
    juce::Label kindHelp;

    juce::Label midiTitle, midiHelp;
    juce::ComboBox exportModeBox, loopsBox;
    juce::TextButton exportButton { "Export MIDI file..." }, importButton { "Import MIDI file..." };
    MidiDragSource dragSource;

    std::unique_ptr<juce::FileChooser> chooser;
};

} // namespace di
