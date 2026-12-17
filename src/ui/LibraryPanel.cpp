#include "LibraryPanel.h"
#include "LookAndFeel.h"

namespace di
{

//==============================================================================
MidiDragSource::MidiDragSource (DrumInsertProcessor& p) : processor (p)
{
    setTooltip ("Drag onto a DAW track to drop the loop there as a MIDI clip");
    setMouseCursor (juce::MouseCursor::DraggingHandCursor);
}

void MidiDragSource::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (colours::panelRaised);
    g.fillRoundedRectangle (b, 4.0f);
    g.setColour (colours::accent);
    g.drawRoundedRectangle (b, 4.0f, 1.5f);
    g.setColour (colours::text);
    g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    g.drawText (juce::String::fromUTF8 ("\xe2\xa0\xbf  Drag MIDI to DAW"), getLocalBounds(), juce::Justification::centred);
}

void MidiDragSource::mouseDown (const juce::MouseEvent&)
{
    dragStarted = false;
}

void MidiDragSource::mouseDrag (const juce::MouseEvent& e)
{
    if (dragStarted || e.getDistanceFromDragStart() < 6)
        return;

    dragStarted = true;
    const auto file = processor.writeDragMidiFile (humanized);
    if (file.existsAsFile())
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this);
}

//==============================================================================
LibraryPanel::LibraryPanel (DrumInsertProcessor& p) : processor (p), dragSource (p)
{
    for (auto* b : { &groovesTab, &presetsTab, &mapsTab })
    {
        b->setRadioGroupId (3001);
        addAndMakeVisible (*b);
    }
    groovesTab.onClick = [this] { setKind (LibraryKind::groove); };
    presetsTab.onClick = [this] { setKind (LibraryKind::preset); };
    mapsTab.onClick = [this] { setKind (LibraryKind::drumMap); };

    list.setModel (this);
    list.setRowHeight (48);
    list.setColour (juce::ListBox::backgroundColourId, colours::panel);
    list.setColour (juce::ListBox::outlineColourId, colours::outline);
    list.setOutlineThickness (1);
    addAndMakeVisible (list);

    saveButton.onClick = [this] { saveCurrent(); };
    loadButton.onClick = [this] { loadSelected(); };
    renameButton.onClick = [this] { renameSelected(); };
    deleteButton.onClick = [this] { deleteSelected(); };
    folderButton.onClick = [this]
    {
        auto folder = processor.getLibrary().getFolder (kind);
        folder.createDirectory();
        folder.revealToUser();
    };
    saveButton.setColour (juce::TextButton::buttonColourId, colours::accent);
    for (auto* b : { &saveButton, &loadButton, &renameButton, &deleteButton, &folderButton })
        addAndMakeVisible (*b);

    keepMapButton.setToggleState (true, juce::dontSendNotification);
    keepMapButton.setTooltip ("On: the groove's notes move onto your current lanes, so your instruments' note maps are kept. "
                              "Off: the groove's own drum map replaces yours.");
    addAndMakeVisible (keepMapButton);

    kindHelp.setColour (juce::Label::textColourId, colours::textDim);
    kindHelp.setFont (juce::FontOptions (12.0f));
    addAndMakeVisible (kindHelp);

    midiTitle.setText ("MIDI", juce::dontSendNotification);
    midiTitle.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    midiTitle.setColour (juce::Label::textColourId, colours::accent);
    addAndMakeVisible (midiTitle);

    exportModeBox.addItem ("On the grid", 1);
    exportModeBox.addItem ("As heard (humanized)", 2);
    exportModeBox.setSelectedId (1, juce::dontSendNotification);
    exportModeBox.onChange = [this] { dragSource.setHumanized (exportModeBox.getSelectedId() == 2); };
    for (int l : { 1, 2, 4, 8, 16 })
        loopsBox.addItem (juce::String (l) + (l == 1 ? " loop" : " loops"), l);
    loopsBox.setSelectedId (1, juce::dontSendNotification);
    for (auto* c : { &exportModeBox, &loopsBox })
        addAndMakeVisible (*c);

    exportButton.onClick = [this] { exportMidi(); };
    importButton.onClick = [this] { importMidi(); };
    addAndMakeVisible (exportButton);
    addAndMakeVisible (importButton);
    addAndMakeVisible (dragSource);

    midiHelp.setText ("Export writes one track per slot on each slot's MIDI channel, with tempo and time signature. "
                      "You can also drop .mid, groove, preset or drum map files anywhere on the plugin.",
                      juce::dontSendNotification);
    midiHelp.setFont (juce::FontOptions (12.0f));
    midiHelp.setColour (juce::Label::textColourId, colours::textDim);
    addAndMakeVisible (midiHelp);

    setKind (LibraryKind::groove);
}

LibraryPanel::~LibraryPanel()
{
    list.setModel (nullptr);
}

void LibraryPanel::setKind (LibraryKind k)
{
    kind = k;
    groovesTab.setToggleState (k == LibraryKind::groove, juce::dontSendNotification);
    presetsTab.setToggleState (k == LibraryKind::preset, juce::dontSendNotification);
    mapsTab.setToggleState (k == LibraryKind::drumMap, juce::dontSendNotification);
    keepMapButton.setVisible (k == LibraryKind::groove);

    switch (k)
    {
        case LibraryKind::groove:  kindHelp.setText ("Grooves: the whole loop (notes, lanes, time signature).", juce::dontSendNotification); break;
        case LibraryKind::preset:  kindHelp.setText ("Presets: every Generator, section and Humanize setting.", juce::dontSendNotification); break;
        case LibraryKind::drumMap: kindHelp.setText ("Drum maps: lanes with their names, notes, slots and kit pieces.", juce::dontSendNotification); break;
    }
    refresh();
}

void LibraryPanel::refresh()
{
    items = processor.getLibrary().list (kind);
    list.updateContent();
    list.repaint();
    updateButtons();
}

const LibraryItem* LibraryPanel::selectedItem() const
{
    const auto row = list.getSelectedRow();
    return juce::isPositiveAndBelow (row, items.size()) ? &items.getReference (row) : nullptr;
}

void LibraryPanel::updateButtons()
{
    const bool sel = selectedItem() != nullptr;
    loadButton.setEnabled (sel);
    renameButton.setEnabled (sel);
    deleteButton.setEnabled (sel);
}

void LibraryPanel::paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected)
{
    if (! juce::isPositiveAndBelow (row, items.size()))
        return;

    const auto& item = items.getReference (row);
    if (selected)
    {
        g.setColour (colours::accent.withAlpha (0.35f));
        g.fillRect (0, 0, w, h);
    }
    g.setColour (colours::text);
    g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
    g.drawText (item.name, 10, 4, w - 20, h / 2 - 2, juce::Justification::bottomLeft, true);
    g.setColour (colours::textDim);
    g.setFont (juce::FontOptions (12.0f));
    g.drawText (item.detail + "   -   " + item.modified.formatted ("%d %b %Y %H:%M"), 10, h / 2 + 3, w - 20, h / 2 - 6,
                juce::Justification::topLeft, true);
    g.setColour (colours::outline);
    g.drawHorizontalLine (h - 1, 0.0f, (float) w);
}

void LibraryPanel::showResult (const juce::Result& r, const juce::String& title)
{
    if (r.failed())
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, title, r.getErrorMessage());
}

void LibraryPanel::saveCurrent()
{
    auto* w = new juce::AlertWindow ("Save to library", "Name:", juce::MessageBoxIconType::NoIcon);
    w->addTextEditor ("name", {});
    w->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));

    juce::Component::SafePointer<LibraryPanel> safe (this);
    w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, w] (int result)
    {
        if (safe == nullptr || result != 1)
            return;

        const auto name = w->getTextEditorContents ("name").trim();
        auto doSave = [safe, name]
        {
            if (safe == nullptr) return;
            auto& proc = safe->processor;
            juce::Result r = juce::Result::ok();
            switch (safe->kind)
            {
                case LibraryKind::groove:  r = proc.saveGroove (name); break;
                case LibraryKind::preset:  r = proc.savePreset (name); break;
                case LibraryKind::drumMap: r = proc.saveDrumMap (name); break;
            }
            safe->showResult (r, "Save");
            safe->refresh();
        };

        if (safe->processor.getLibrary().exists (safe->kind, name))
        {
            juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "Replace?",
                                                "\"" + name + "\" already exists. Replace it?", "Replace", "Cancel", nullptr,
                                                juce::ModalCallbackFunction::create ([doSave] (int ok) { if (ok) doSave(); }));
            return;
        }
        doSave();
    }), true);
}

void LibraryPanel::loadSelected()
{
    const auto* item = selectedItem();
    if (item == nullptr)
        return;

    juce::Result r = juce::Result::ok();
    switch (kind)
    {
        case LibraryKind::groove:  r = processor.loadGroove (item->file, keepMapButton.getToggleState()); break;
        case LibraryKind::preset:  r = processor.loadPreset (item->file); break;
        case LibraryKind::drumMap: r = processor.loadDrumMap (item->file); break;
    }
    showResult (r, "Load");
    if (r.wasOk() && kind != LibraryKind::preset && onLoaded)
        onLoaded();
}

void LibraryPanel::renameSelected()
{
    const auto* item = selectedItem();
    if (item == nullptr)
        return;

    auto* w = new juce::AlertWindow ("Rename", "New name:", juce::MessageBoxIconType::NoIcon);
    w->addTextEditor ("name", item->name);
    w->addButton ("Rename", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    const auto file = item->file;

    juce::Component::SafePointer<LibraryPanel> safe (this);
    w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, w, file] (int result)
    {
        if (safe == nullptr || result != 1) return;
        safe->showResult (safe->processor.getLibrary().rename (file, w->getTextEditorContents ("name")), "Rename");
        safe->refresh();
    }), true);
}

void LibraryPanel::deleteSelected()
{
    const auto* item = selectedItem();
    if (item == nullptr)
        return;

    const auto file = item->file;
    const auto name = item->name;
    juce::Component::SafePointer<LibraryPanel> safe (this);
    juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "Delete?",
                                        "Move \"" + name + "\" to the trash?", "Delete", "Cancel", nullptr,
                                        juce::ModalCallbackFunction::create ([safe, file] (int ok)
    {
        if (safe == nullptr || ! ok) return;
        safe->processor.getLibrary().remove (file);
        safe->refresh();
    }));
}

void LibraryPanel::exportMidi()
{
    chooser = std::make_unique<juce::FileChooser> ("Export MIDI", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                                                                      .getChildFile ("Drum Insert Groove.mid"), "*.mid");
    juce::Component::SafePointer<LibraryPanel> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                          [safe] (const juce::FileChooser& fc)
    {
        if (safe == nullptr || fc.getResult() == juce::File()) return;
        safe->showResult (safe->processor.exportMidi (fc.getResult().withFileExtension ("mid"),
                                                      safe->exportModeBox.getSelectedId() == 2,
                                                      safe->loopsBox.getSelectedId()), "Export MIDI");
    });
}

void LibraryPanel::importMidi()
{
    chooser = std::make_unique<juce::FileChooser> ("Import MIDI", juce::File(), "*.mid;*.midi");
    juce::Component::SafePointer<LibraryPanel> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [safe] (const juce::FileChooser& fc)
    {
        if (safe == nullptr || fc.getResult() == juce::File()) return;
        const auto error = safe->processor.importDroppedFile (fc.getResult());
        if (error.isNotEmpty())
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Import MIDI", error);
        else if (safe->onLoaded)
            safe->onLoaded();
    });
}

void LibraryPanel::paint (juce::Graphics& g)
{
    g.fillAll (colours::background);
}

void LibraryPanel::resized()
{
    auto r = getLocalBounds().reduced (14);

    auto right = r.removeFromRight (360);
    r.removeFromRight (14);

    auto tabs = r.removeFromTop (32);
    const int tw = tabs.getWidth() / 3;
    groovesTab.setBounds (tabs.removeFromLeft (tw).reduced (2, 0));
    presetsTab.setBounds (tabs.removeFromLeft (tw).reduced (2, 0));
    mapsTab.setBounds (tabs.reduced (2, 0));
    r.removeFromTop (6);
    kindHelp.setBounds (r.removeFromTop (20));
    r.removeFromTop (4);
    list.setBounds (r);

    auto row = [&right] (int h) { auto x = right.removeFromTop (h); right.removeFromTop (8); return x; };
    saveButton.setBounds (row (36));
    loadButton.setBounds (row (32));
    keepMapButton.setBounds (row (26));
    auto line = row (30);
    renameButton.setBounds (line.removeFromLeft (line.getWidth() / 3 - 4));
    line.removeFromLeft (6);
    deleteButton.setBounds (line.removeFromLeft (line.getWidth() / 2 - 3));
    line.removeFromLeft (6);
    folderButton.setBounds (line);

    right.removeFromTop (20);
    midiTitle.setBounds (row (20));
    line = row (30);
    exportModeBox.setBounds (line.removeFromLeft (line.getWidth() * 3 / 5));
    line.removeFromLeft (6);
    loopsBox.setBounds (line);
    exportButton.setBounds (row (32));
    importButton.setBounds (row (32));
    dragSource.setBounds (row (44));
    midiHelp.setBounds (row (60));
}

} // namespace di
