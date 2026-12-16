#include "DrumEditorPanel.h"
#include "LookAndFeel.h"

namespace di
{

namespace
{
    struct GridChoice { const char* name; double ppq; };
    const GridChoice gridChoices[] = {
        { "1/4", 1.0 }, { "1/8", 0.5 }, { "1/8 T", 1.0 / 3.0 }, { "1/16", 0.25 }, { "1/16 T", 1.0 / 6.0 },
        { "1/32", 0.125 }, { "1/32 T", 1.0 / 12.0 }, { "1/64", 0.0625 }
    };

    struct Sig { int num, den; };
    const Sig signatures[] = { { 4, 4 }, { 3, 4 }, { 2, 4 }, { 5, 4 }, { 6, 4 }, { 7, 4 }, { 6, 8 }, { 7, 8 },
                               { 9, 8 }, { 11, 8 }, { 12, 8 }, { 13, 8 }, { 15, 16 }, { 17, 16 } };
    const int barChoices[] = { 1, 2, 4, 8, 16, 32, 64 };

    constexpr int toolbarRowH = 30, toolbarGap = 6;
}

DrumEditorPanel::DrumEditorPanel (DrumInsertProcessor& p)
    : processor (p), model (p.getEditorModel()), grid (p)
{
    addAndMakeVisible (grid);

    for (auto* b : { &gridViewButton, &pianoViewButton })
    {
        b->setClickingTogglesState (false);
        b->setRadioGroupId (1001);
        addAndMakeVisible (*b);
    }
    gridViewButton.setToggleState (true, juce::dontSendNotification);
    gridViewButton.setTooltip ("One row per drum lane - click cells to add hits (step sequencer)");
    pianoViewButton.setTooltip ("One row per MIDI note of the chosen slot");
    gridViewButton.onClick = [this]
    {
        grid.setViewMode (DrumGridComponent::ViewMode::drumGrid);
        gridViewButton.setToggleState (true, juce::dontSendNotification);
        pianoSlotBox.setEnabled (false);
    };
    pianoViewButton.onClick = [this]
    {
        grid.setViewMode (DrumGridComponent::ViewMode::pianoRoll);
        pianoViewButton.setToggleState (true, juce::dontSendNotification);
        pianoSlotBox.setEnabled (true);
    };

    for (int s = 0; s < DrumInsertProcessor::numSlots; ++s)
        pianoSlotBox.addItem ("Slot " + juce::String (s + 1), s + 1);
    pianoSlotBox.setSelectedId (1, juce::dontSendNotification);
    pianoSlotBox.setEnabled (false);
    pianoSlotBox.onChange = [this] { grid.setPianoSlot (pianoSlotBox.getSelectedId() - 1); };
    addAndMakeVisible (pianoSlotBox);

    for (int i = 0; i < (int) std::size (gridChoices); ++i)
        gridBox.addItem ("Grid " + juce::String (gridChoices[i].name), i + 1);
    gridBox.setSelectedId (4, juce::dontSendNotification);
    gridBox.onChange = [this] { grid.setGrid (gridChoices[gridBox.getSelectedId() - 1].ppq); };
    addAndMakeVisible (gridBox);

    snapButton.setToggleState (true, juce::dontSendNotification);
    snapButton.onClick = [this] { grid.setSnap (snapButton.getToggleState()); };
    addAndMakeVisible (snapButton);

    for (auto b : barChoices)
        barsBox.addItem (juce::String (b) + (b == 1 ? " bar" : " bars"), b);
    barsBox.setTooltip ("Loop length");
    barsBox.onChange = [this] { setBars (barsBox.getSelectedId()); };
    addAndMakeVisible (barsBox);

    for (int i = 0; i < (int) std::size (signatures); ++i)
        timeSigBox.addItem (juce::String (signatures[i].num) + "/" + juce::String (signatures[i].den), i + 1);
    timeSigBox.setTooltip ("Time signature of the loop");
    timeSigBox.onChange = [this]
    {
        const auto sig = signatures[timeSigBox.getSelectedId() - 1];
        model.perform ("Time signature", [sig] (DrumDocument& d, DrumMap&) { d.setTimeSignature (sig.num, sig.den); });
    };
    addAndMakeVisible (timeSigBox);

    doubleButton.setTooltip ("Double the loop length, repeating its contents");
    doubleButton.onClick = [this]
    {
        model.perform ("Double loop", [] (DrumDocument& d, DrumMap&) { edit::setLoopLength (d, d.getLength() * 2.0, true); });
    };
    addAndMakeVisible (doubleButton);

    auto setupSlider = [this] (juce::Slider& s, juce::Label& l, const juce::String& name, double min, double max, double value,
                               const juce::String& suffix)
    {
        s.setSliderStyle (juce::Slider::LinearHorizontal);
        s.setTextBoxStyle (juce::Slider::TextBoxRight, false, 44, 20);
        s.setRange (min, max, 1.0);
        s.setValue (value, juce::dontSendNotification);
        s.setTextValueSuffix (suffix);
        l.setText (name, juce::dontSendNotification);
        l.setJustificationType (juce::Justification::centredRight);
        l.setColour (juce::Label::textColourId, colours::textDim);
        addAndMakeVisible (s);
        addAndMakeVisible (l);
    };
    setupSlider (strengthSlider, strengthLabel, "Strength", 0, 100, 100, "%");
    setupSlider (swingSlider, swingLabel, "Swing", 0, 100, 0, "%");
    setupSlider (velocitySlider, velocityLabel, "New vel", 1, 127, 100, "");
    velocitySlider.onValueChange = [this] { grid.setDefaultVelocity ((int) velocitySlider.getValue()); };
    swingSlider.setTooltip ("0% = straight, 33% = triplet feel, 100% = maximum swing (applied when quantizing)");

    quantizeButton.setTooltip ("Quantize selected notes (or all notes) to the grid (Q)");
    quantizeButton.onClick = [this] { grid.quantize (strengthSlider.getValue() / 100.0, swingSlider.getValue() / 100.0); };
    addAndMakeVisible (quantizeButton);

    undoButton.onClick = [this] { grid.undo(); };
    redoButton.onClick = [this] { grid.redo(); };
    copyButton.onClick = [this] { grid.copy(); };
    pasteButton.onClick = [this] { grid.paste(); };
    duplicateButton.onClick = [this] { grid.duplicate(); };
    deleteButton.onClick = [this] { grid.deleteSelected(); };
    clearButton.onClick = [this]
    {
        model.perform ("Clear all notes", [] (DrumDocument& d, DrumMap&) { d.clear(); });
        model.clearSelection();
    };
    zoomInButton.onClick = [this] { grid.zoomBy (1.25f); };
    zoomOutButton.onClick = [this] { grid.zoomBy (0.8f); };
    mapButton.onClick = [this] { showMapMenu(); };
    pasteButton.setTooltip ("Paste at the yellow cursor (click the ruler to move it)");

    for (auto* b : { &undoButton, &redoButton, &copyButton, &pasteButton, &duplicateButton, &deleteButton, &clearButton,
                     &mapButton, &zoomInButton, &zoomOutButton })
        addAndMakeVisible (*b);

    model.addChangeListener (this);
    refreshFromModel();
}

DrumEditorPanel::~DrumEditorPanel()
{
    model.removeChangeListener (this);
}

void DrumEditorPanel::changeListenerCallback (juce::ChangeBroadcaster*)
{
    refreshFromModel();
}

void DrumEditorPanel::refreshFromModel()
{
    const auto& doc = model.getDocument();
    const auto bars = doc.getNumBars();
    barsBox.setSelectedId (std::find (std::begin (barChoices), std::end (barChoices), bars) != std::end (barChoices) ? bars : 0,
                           juce::dontSendNotification);
    if (barsBox.getSelectedId() == 0)
        barsBox.setText (juce::String (bars) + " bars", juce::dontSendNotification);

    for (int i = 0; i < (int) std::size (signatures); ++i)
        if (signatures[i].num == doc.getNumerator() && signatures[i].den == doc.getDenominator())
            timeSigBox.setSelectedId (i + 1, juce::dontSendNotification);

    undoButton.setEnabled (model.canUndo());
    redoButton.setEnabled (model.canRedo());
    undoButton.setTooltip ("Undo " + model.getUndoDescription());
    redoButton.setTooltip ("Redo " + model.getRedoDescription());
    const bool hasSel = ! model.getSelection().empty();
    copyButton.setEnabled (hasSel);
    duplicateButton.setEnabled (hasSel);
    deleteButton.setEnabled (hasSel);
    pasteButton.setEnabled (! model.getClipboard().isEmpty());
}

void DrumEditorPanel::setBars (int bars)
{
    if (bars <= 0)
        return;

    model.perform ("Loop length", [bars] (DrumDocument& d, DrumMap&) { d.setLength (bars * d.getBarLength()); });
}

void DrumEditorPanel::showMapMenu()
{
    juce::PopupMenu m, sendAll;

    for (int s = 0; s < DrumInsertProcessor::numSlots; ++s)
    {
        const auto info = processor.getRack().getSlotInfo (s);
        sendAll.addItem (100 + s, "Slot " + juce::String (s + 1) + (info.hasInstance ? " - " + info.name : juce::String()));
    }

    m.addSectionHeader ("Drum map: " + model.getMap().getName());
    m.addSubMenu ("Send all lanes to", sendAll);
    m.addItem (1, "Reset lanes to General MIDI kit (keeps notes on matching pieces)");
    m.addSeparator();
    m.addItem (2, "Export drum map to file...");
    m.addItem (3, "Import drum map from file...");
    m.addSeparator();
    m.addSectionHeader ("Per-instrument maps are in each rack slot's 'Map' menu");

    juce::Component::SafePointer<DrumEditorPanel> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (mapButton), [safe] (int r)
    {
        if (safe == nullptr || r == 0) return;
        auto& editorModel = safe->model;

        if (r >= 100)
        {
            editorModel.perform ("Send lanes to slot", [r] (DrumDocument&, DrumMap& map) { map.setAllLanesSlot (r - 100); });
            return;
        }

        if (r == 1)
        {
            editorModel.perform ("Reset drum map", [] (DrumDocument& d, DrumMap& map)
            {
                // Keep notes whose lane has a kit piece the GM kit also has; drop the rest.
                auto gm = DrumMap::generalMidiKit();
                std::map<int, int> laneFor;
                for (const auto& l : map.getLanes())
                    for (const auto& g : gm.getLanes())
                        if (l.role != DrumRole::none && l.role == g.role)
                            laneFor[l.uid] = g.uid;

                auto newDoc = d;
                newDoc.clear();
                for (auto n : d.getNotes())
                    if (auto it = laneFor.find (n.lane); it != laneFor.end())
                    {
                        n.lane = it->second;
                        newDoc.add (n);
                    }
                d = newDoc;
                map = gm;
            });
            return;
        }

        if (r == 2)
        {
            safe->chooser = std::make_unique<juce::FileChooser> ("Export drum map", juce::File(), "*.drummap");
            safe->chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                                        [safe] (const juce::FileChooser& fc)
            {
                if (safe == nullptr || fc.getResult() == juce::File()) return;
                if (auto xml = safe->model.getMap().toValueTree().createXml())
                    xml->writeTo (fc.getResult().withFileExtension ("drummap"));
            });
            return;
        }

        if (r == 3)
        {
            safe->chooser = std::make_unique<juce::FileChooser> ("Import drum map", juce::File(), "*.drummap");
            safe->chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                        [safe] (const juce::FileChooser& fc)
            {
                if (safe == nullptr || fc.getResult() == juce::File()) return;
                auto xml = juce::parseXML (fc.getResult());
                if (xml == nullptr || ! xml->hasTagName ("DRUMMAP"))
                {
                    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Import drum map",
                                                            "That file is not a Drum Insert drum map.");
                    return;
                }

                const auto imported = DrumMap::fromValueTree (juce::ValueTree::fromXml (*xml));
                safe->model.perform ("Import drum map", [&] (DrumDocument& d, DrumMap& map)
                {
                    // Notes follow their kit piece into the imported map where possible.
                    std::map<int, int> laneFor;
                    for (const auto& l : map.getLanes())
                        for (const auto& i : imported.getLanes())
                            if ((l.role != DrumRole::none && l.role == i.role) || l.name == i.name)
                            {
                                laneFor[l.uid] = i.uid;
                                break;
                            }

                    auto newDoc = d;
                    newDoc.clear();
                    for (auto n : d.getNotes())
                        if (auto it = laneFor.find (n.lane); it != laneFor.end())
                        {
                            n.lane = it->second;
                            newDoc.add (n);
                        }
                    d = newDoc;
                    map = imported;
                });
            });
        }
    });
}

void DrumEditorPanel::paint (juce::Graphics& g)
{
    g.setColour (colours::panel);
    g.fillRect (getLocalBounds().removeFromTop (2 * toolbarRowH + 3 * toolbarGap));
}

void DrumEditorPanel::resized()
{
    auto r = getLocalBounds();
    auto toolbar = r.removeFromTop (2 * toolbarRowH + 3 * toolbarGap).reduced (toolbarGap, toolbarGap);

    auto row1 = toolbar.removeFromTop (toolbarRowH);
    toolbar.removeFromTop (toolbarGap);
    auto row2 = toolbar.removeFromTop (toolbarRowH);

    auto place = [] (juce::Rectangle<int>& row, juce::Component& c, int w, int gapAfter = 6)
    {
        c.setBounds (row.removeFromLeft (w));
        row.removeFromLeft (gapAfter);
    };

    place (row1, gridViewButton, 92, 2);
    place (row1, pianoViewButton, 92);
    place (row1, pianoSlotBox, 86, 16);
    place (row1, gridBox, 104);
    place (row1, snapButton, 64, 16);
    place (row1, barsBox, 90);
    place (row1, timeSigBox, 72);
    place (row1, doubleButton, 38, 16);
    place (row1, velocityLabel, 58, 2);
    place (row1, velocitySlider, 150, 16);
    place (row1, zoomOutButton, 30, 2);
    place (row1, zoomInButton, 30);

    place (row2, quantizeButton, 82);
    place (row2, strengthLabel, 58, 2);
    place (row2, strengthSlider, 140, 8);
    place (row2, swingLabel, 46, 2);
    place (row2, swingSlider, 140, 16);
    place (row2, undoButton, 56, 2);
    place (row2, redoButton, 56, 12);
    place (row2, copyButton, 56, 2);
    place (row2, pasteButton, 56, 2);
    place (row2, duplicateButton, 84, 2);
    place (row2, deleteButton, 64, 12);
    place (row2, clearButton, 60, 12);
    place (row2, mapButton, 90);

    grid.setBounds (r);
}

} // namespace di
