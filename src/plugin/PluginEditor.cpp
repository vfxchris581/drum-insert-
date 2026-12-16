#include "PluginEditor.h"

#include <set>

namespace di
{

namespace
{
    constexpr int headerH = 56, footerH = 44, stripGap = 6, margin = 10;
}

DrumInsertEditor::DrumInsertEditor (DrumInsertProcessor& p)
    : AudioProcessorEditor (p), processor (p)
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

    for (int i = 0; i < DrumInsertProcessor::numSlots; ++i)
        rackContent.addAndMakeVisible (strips.add (new SlotStrip (processor, i)));

    rackViewport.setViewedComponent (&rackContent, false);
    rackViewport.setScrollBarsShown (true, false);
    addAndMakeVisible (rackViewport);

    importButton.setTooltip ("Play a MIDI file as a loop, synced to the DAW, through the chosen slot");
    importButton.onClick = [this] { chooseMidiLoop(); };
    addAndMakeVisible (importButton);

    clearButton.onClick = [this] { processor.setPattern (Pattern()); refreshPatternInfo(); };
    addAndMakeVisible (clearButton);

    for (int i = 0; i < DrumInsertProcessor::numSlots; ++i)
        loopTargetBox.addItem ("Loop -> Slot " + juce::String (i + 1), i + 1);
    loopTargetBox.setSelectedId (1, juce::dontSendNotification);
    addAndMakeVisible (loopTargetBox);

    patternLabel.setColour (juce::Label::textColourId, colours::textDim);
    addAndMakeVisible (patternLabel);

    processor.getRack().addChangeListener (this);
    processor.getScanManager().addChangeListener (this);
    processor.getScanManager().getKnownPlugins().addChangeListener (this);

    setResizable (true, true);
    setResizeLimits (1000, 420, 2400, 1600);
    setSize (1120, headerH + footerH + 4 * (SlotStrip::preferredHeight + stripGap) + 2 * margin);

    refreshPatternInfo();
    changeListenerCallback (nullptr);
    startTimerHz (20);
}

DrumInsertEditor::~DrumInsertEditor()
{
    processor.getRack().removeChangeListener (this);
    processor.getScanManager().removeChangeListener (this);
    processor.getScanManager().getKnownPlugins().removeChangeListener (this);
    setLookAndFeel (nullptr);
}

void DrumInsertEditor::changeListenerCallback (juce::ChangeBroadcaster*)
{
    for (auto* s : strips)
        s->refresh();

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

    const auto ppq = processor.getTransportPpq();
    transportLabel.setText (processor.isTransportPlaying()
                                ? juce::String ("Playing  |  beat ") + juce::String (ppq, 2)
                                : juce::String ("Stopped"),
                            juce::dontSendNotification);
}

void DrumInsertEditor::refreshPatternInfo()
{
    const auto pattern = processor.getPattern();

    if (pattern.getNotes().empty())
    {
        patternLabel.setText ("No loop loaded. DAW MIDI still reaches every slot set to 'DAW MIDI' or 'Gen + DAW'.",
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
                              + juce::String (pattern.getLengthPpq(), 2) + " beats -> slot " + slotNames.joinIntoString (", "),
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
    titleLabel.setBounds (header.removeFromLeft (180));
    scanButton.setBounds (header.removeFromLeft (120));
    header.removeFromLeft (10);
    transportLabel.setBounds (header.removeFromRight (220));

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
    patternLabel.setBounds (footer);

    rackViewport.setBounds (r.reduced (margin, margin));
    const auto width = rackViewport.getMaximumVisibleWidth();
    const auto stripH = SlotStrip::preferredHeight;
    rackContent.setSize (width, strips.size() * (stripH + stripGap));

    for (int i = 0; i < strips.size(); ++i)
        strips[i]->setBounds (0, i * (stripH + stripGap), width, stripH);
}

} // namespace di
