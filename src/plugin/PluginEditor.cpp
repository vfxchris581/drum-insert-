#include "PluginEditor.h"

#include <set>

namespace di
{

namespace
{
    constexpr int headerH = 56, footerH = 44, stripGap = 6, margin = 10;
}

DrumInsertEditor::DrumInsertEditor (DrumInsertProcessor& p)
    : AudioProcessorEditor (p), processor (p), editorPanel (p), generatorPanel (p), fillPanel (p), performancePanel (p), libraryPanel (p)
{
    setLookAndFeel (&lookAndFeel);

    titleLabel.setText ("DRUM INSERT", juce::dontSendNotification);
    titleLabel.setFont (juce::FontOptions (22.0f, juce::Font::bold));
    titleLabel.setColour (juce::Label::textColourId, colours::accent);
    addAndMakeVisible (titleLabel);

    scanLabel.setColour (juce::Label::textColourId, colours::textDim);
    addAndMakeVisible (scanLabel);
    addChildComponent (scanProgressBar);

   #if JUCE_MAC
    scanButton.setTooltip ("Find installed VST3 and Audio Unit instruments");
   #else
    scanButton.setTooltip ("Find installed VST3 instruments");
   #endif
    scanButton.onClick = [this] { processor.getScanManager().startScan (false); };
    addAndMakeVisible (scanButton);

    transportLabel.setJustificationType (juce::Justification::centredRight);
    transportLabel.setColour (juce::Label::textColourId, colours::textDim);
    addAndMakeVisible (transportLabel);

    loadButton.setTooltip ("Audio load of Drum Insert and its instruments. Click for diagnostics and a report you can copy.");
    loadButton.onClick = [this] { showDiagnostics(); };
    addAndMakeVisible (loadButton);

    for (int i = 0; i < DrumInsertProcessor::numSlots; ++i)
        rackContent.addAndMakeVisible (strips.add (new SlotStrip (processor, i)));
    midiOutStrip = std::make_unique<MidiOutStrip> (processor);
    rackContent.addAndMakeVisible (*midiOutStrip);

    for (auto* tab : { &rackTab, &editorTab, &generatorTab, &fillsTab, &performanceTab, &libraryTab })
    {
        tab->setRadioGroupId (2001);
        addAndMakeVisible (*tab);
    }
    rackTab.onClick = [this] { showPage (0); };
    editorTab.onClick = [this] { showPage (1); };
    generatorTab.onClick = [this] { showPage (2); };
    performanceTab.onClick = [this] { showPage (3); };
    libraryTab.onClick = [this] { showPage (4); };
    fillsTab.onClick = [this] { showPage (5); };
    addChildComponent (fillPanel);
    addChildComponent (libraryPanel);
    libraryPanel.onLoaded = [this] { showPage (1); };
    addChildComponent (editorPanel);
    addChildComponent (generatorPanel);
    addChildComponent (performancePanel);

    rackViewport.setViewedComponent (&rackContent, false);
    rackViewport.setScrollBarsShown (true, false);
    addAndMakeVisible (rackViewport);

    importButton.setTooltip ("Play a MIDI file as a loop, synced to the DAW, through the chosen slot");
    importButton.onClick = [this] { chooseMidiLoop(); };
    addAndMakeVisible (importButton);

    clearButton.setButtonText ("Clear Notes");
    clearButton.onClick = [this]
    {
        processor.getEditorModel().perform ("Clear all notes", [] (DrumDocument& d, DrumMap&) { d.clear(); });
    };
    addAndMakeVisible (clearButton);

    for (int i = 0; i < DrumInsertProcessor::numSlots; ++i)
        loopTargetBox.addItem ("Loop -> Slot " + juce::String (i + 1), i + 1);
    loopTargetBox.setSelectedId (1, juce::dontSendNotification);
    addAndMakeVisible (loopTargetBox);

    patternLabel.setColour (juce::Label::textColourId, colours::textDim);
    addAndMakeVisible (patternLabel);
    processor.getEditorModel().addChangeListener (this);
    processor.getMapInfoBroadcaster().addChangeListener (this);

    processor.getRack().addChangeListener (this);
    processor.getScanManager().addChangeListener (this);
    processor.getScanManager().getKnownPlugins().addChangeListener (this);

    setResizable (true, true);
    setResizeLimits (1100, 520, 2600, 1800);
    setSize (1240, 760);

    showPage (0);
    refreshPatternInfo();
    changeListenerCallback (nullptr);
    startTimerHz (20);
}

DrumInsertEditor::~DrumInsertEditor()
{
    processor.getRack().removeChangeListener (this);
    processor.getScanManager().removeChangeListener (this);
    processor.getScanManager().getKnownPlugins().removeChangeListener (this);
    processor.getEditorModel().removeChangeListener (this);
    processor.getMapInfoBroadcaster().removeChangeListener (this);
    setLookAndFeel (nullptr);
}

void DrumInsertEditor::showPage (int page)
{
    currentPage = page;
    rackTab.setToggleState (page == 0, juce::dontSendNotification);
    editorTab.setToggleState (page == 1, juce::dontSendNotification);
    generatorTab.setToggleState (page == 2, juce::dontSendNotification);
    performanceTab.setToggleState (page == 3, juce::dontSendNotification);
    performancePanel.setVisible (page == 3);
    libraryTab.setToggleState (page == 4, juce::dontSendNotification);
    libraryPanel.setVisible (page == 4);
    rackViewport.setVisible (page == 0);
    editorPanel.setVisible (page == 1);
    generatorPanel.setVisible (page == 2);
    fillsTab.setToggleState (page == 5, juce::dontSendNotification);
    fillPanel.setVisible (page == 5);
    if (page == 1 && editorPanel.getGrid().isShowing())
        editorPanel.getGrid().grabKeyboardFocus();
}

void DrumInsertEditor::changeListenerCallback (juce::ChangeBroadcaster*)
{
    refreshPatternInfo();

    for (auto* s : strips)
        s->refresh();
    midiOutStrip->refresh();

    auto& scan = processor.getScanManager();
    const auto count = scan.getInstruments().size();
    scanLabel.setText (juce::String (count) + " instrument" + (count == 1 ? "" : "s") + " found"
                           + (scan.isUsingOutOfProcessScanner() ? "" : "  (in-process scanning)"),
                       juce::dontSendNotification);
}

void DrumInsertEditor::timerCallback()
{
    for (auto* s : strips)
        s->updateActivity();

    auto& scan = processor.getScanManager();
    const bool scanning = scan.isScanning();

    if (scanning)
    {
        scanProgress = scan.getProgress();
        scanLabel.setText ("Scanning: " + juce::File (scan.getCurrentlyScanning()).getFileName(), juce::dontSendNotification);
    }
    else if (wasScanning)
    {
        changeListenerCallback (nullptr);
    }

    if (scanning != wasScanning)
    {
        scanProgressBar.setVisible (scanning);
        scanButton.setEnabled (! scanning);
        wasScanning = scanning;
        resized();
    }

    {
        const auto& cpu = processor.getCpuMeter();
        const auto load = cpu.getAverage() * 100.0;
        const auto overloads = cpu.getOverBudgetBlocks() + processor.getNonFiniteBlocks();
        loadButton.setButtonText ("Load " + juce::String (juce::roundToInt (load)) + "%"
                                  + (overloads > 0 ? "  !" + juce::String (overloads) : juce::String()));
        loadButton.setColour (juce::TextButton::textColourOffId,
                              overloads > 0 || load > 70.0 ? juce::Colours::orange : colours::textDim);
    }

    const auto ppq = processor.getTransportPpq();
    transportLabel.setText (processor.isTransportPlaying()
                                ? juce::String ("Playing  |  beat ") + juce::String (ppq, 2)
                                : juce::String ("Stopped"),
                            juce::dontSendNotification);
}

void DrumInsertEditor::refreshPatternInfo()
{
    const auto pattern = processor.getPattern();
    const auto& doc = processor.getEditorModel().getDocument();

    if (pattern.getNotes().empty())
    {
        patternLabel.setText ("No notes yet: draw them in the Drum Editor or load a MIDI loop. DAW MIDI still reaches slots set to 'DAW MIDI' or 'Gen + DAW'.",
                              juce::dontSendNotification);
        return;
    }

    std::set<int> usedSlots;
    for (const auto& n : pattern.getNotes())
        usedSlots.insert (n.slot + 1);

    juce::StringArray slotNames;
    for (auto s : usedSlots)
        slotNames.add (juce::String (s));

    patternLabel.setText ("Loop: " + juce::String ((int) pattern.getNotes().size()) + " notes, "
                              + juce::String (doc.getNumBars()) + " bars of " + juce::String (doc.getNumerator()) + "/"
                              + juce::String (doc.getDenominator()) + " -> slot " + slotNames.joinIntoString (", "),
                          juce::dontSendNotification);
}

void DrumInsertEditor::chooseMidiLoop()
{
    fileChooser = std::make_unique<juce::FileChooser> ("Choose a MIDI loop", juce::File(), "*.mid;*.midi");

    juce::Component::SafePointer<DrumInsertEditor> safe (this);
    fileChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [safe] (const juce::FileChooser& chooser)
                              {
                                  if (safe == nullptr || chooser.getResult() == juce::File())
                                      return;

                                  const auto error = safe->processor.importMidiLoop (chooser.getResult(),
                                                                                     safe->loopTargetBox.getSelectedId() - 1);
                                  if (error.isNotEmpty())
                                      juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                                                                              "MIDI import", error);
                                  safe->refreshPatternInfo();
                              });
}

bool DrumInsertEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (const auto& f : files)
        if (DrumInsertProcessor::canImportFile (juce::File (f)))
            return true;
    return false;
}

void DrumInsertEditor::filesDropped (const juce::StringArray& files, int, int)
{
    dropHighlight = false;
    repaint();

    for (const auto& path : files)
    {
        const juce::File f (path);
        if (! DrumInsertProcessor::canImportFile (f))
            continue;

        const auto error = processor.importDroppedFile (f);
        if (error.isNotEmpty())
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Drop " + f.getFileName(), error);
        else if (! f.hasFileExtension ("dipreset"))
            showPage (1);
        libraryPanel.refresh();
        break;   // one file at a time
    }
}

namespace
{
    class DiagnosticsView final : public juce::Component, private juce::Timer
    {
    public:
        explicit DiagnosticsView (DrumInsertProcessor& p) : processor (p)
        {
            text.setMultiLine (true);
            text.setReadOnly (true);
            text.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 13.0f, juce::Font::plain));
            addAndMakeVisible (text);

            copyButton.onClick = [this]
            {
                juce::SystemClipboard::copyTextToClipboard (processor.getDiagnosticReport());
                copyButton.setButtonText ("Copied");
            };
            resetButton.onClick = [this] { processor.resetDiagnostics(); refresh(); };
            logButton.onClick = [] { DiagnosticsLog::getFile().revealToUser(); };
            for (auto* b : { &copyButton, &resetButton, &logButton })
                addAndMakeVisible (*b);

            refresh();
            startTimer (1000);
            setSize (640, 460);
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (10);
            auto buttons = r.removeFromBottom (30);
            copyButton.setBounds (buttons.removeFromLeft (150));
            buttons.removeFromLeft (8);
            resetButton.setBounds (buttons.removeFromLeft (130));
            buttons.removeFromLeft (8);
            logButton.setBounds (buttons.removeFromLeft (150));
            r.removeFromBottom (8);
            text.setBounds (r);
        }

    private:
        void timerCallback() override { refresh(); }
        void refresh()
        {
            const auto scroll = text.getCaretPosition();
            text.setText (processor.getDiagnosticReport(), false);
            text.setCaretPosition (scroll);
        }

        DrumInsertProcessor& processor;
        juce::TextEditor text;
        juce::TextButton copyButton { "Copy report" }, resetButton { "Reset counters" }, logButton { "Show log file" };
    };
}

void DrumInsertEditor::showDiagnostics()
{
    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (new DiagnosticsView (processor));
    options.dialogTitle = "Drum Insert diagnostics";
    options.dialogBackgroundColour = colours::background;
    options.componentToCentreAround = this;
    options.useNativeTitleBar = false;
    options.resizable = true;
    options.launchAsync();
}

void DrumInsertEditor::paintOverChildren (juce::Graphics& g)
{
    if (! dropHighlight)
        return;
    g.setColour (colours::accent.withAlpha (0.12f));
    g.fillRect (getLocalBounds());
    g.setColour (colours::accent);
    g.drawRect (getLocalBounds(), 3);
    g.setFont (juce::FontOptions (22.0f, juce::Font::bold));
    g.drawText ("Drop to load", getLocalBounds(), juce::Justification::centred);
}

void DrumInsertEditor::paint (juce::Graphics& g)
{
    g.fillAll (colours::background);
    g.setColour (colours::panel);
    g.fillRect (getLocalBounds().removeFromTop (headerH));
    g.fillRect (getLocalBounds().removeFromBottom (footerH));
    g.setColour (colours::outline);
    g.drawHorizontalLine (headerH, 0.0f, (float) getWidth());
    g.drawHorizontalLine (getHeight() - footerH, 0.0f, (float) getWidth());
}

void DrumInsertEditor::resized()
{
    auto r = getLocalBounds();

    auto header = r.removeFromTop (headerH).reduced (margin, 10);
    titleLabel.setBounds (header.removeFromLeft (150));
    for (auto* tab : { &rackTab, &editorTab, &generatorTab, &fillsTab, &performanceTab, &libraryTab })
    {
        tab->setBounds (header.removeFromLeft (tab == &fillsTab ? 72 : 104));
        header.removeFromLeft (4);
    }
    header.removeFromLeft (12);
    scanButton.setBounds (header.removeFromLeft (112));
    header.removeFromLeft (10);
    transportLabel.setBounds (header.removeFromRight (160));

    if (scanProgressBar.isVisible())
    {
        scanProgressBar.setBounds (header.removeFromLeft (160).reduced (0, 6));
        header.removeFromLeft (8);
    }
    scanLabel.setBounds (header);

    auto footer = r.removeFromBottom (footerH).reduced (margin, 8);
    importButton.setBounds (footer.removeFromLeft (140));
    footer.removeFromLeft (6);
    loopTargetBox.setBounds (footer.removeFromLeft (140));
    footer.removeFromLeft (6);
    clearButton.setBounds (footer.removeFromLeft (100));
    footer.removeFromLeft (10);
    loadButton.setBounds (footer.removeFromRight (96));
    footer.removeFromRight (8);
    patternLabel.setBounds (footer);

    editorPanel.setBounds (r);
    generatorPanel.setBounds (r);
    fillPanel.setBounds (r);
    performancePanel.setBounds (r);
    libraryPanel.setBounds (r);
    rackViewport.setBounds (r.reduced (margin, margin));
    const auto width = rackViewport.getMaximumVisibleWidth();
    const auto stripH = SlotStrip::preferredHeight;
    rackContent.setSize (width, strips.size() * (stripH + stripGap) + MidiOutStrip::preferredHeight);

    for (int i = 0; i < strips.size(); ++i)
        strips[i]->setBounds (0, i * (stripH + stripGap), width, stripH);
    midiOutStrip->setBounds (0, strips.size() * (stripH + stripGap), width, MidiOutStrip::preferredHeight);
}

} // namespace di
