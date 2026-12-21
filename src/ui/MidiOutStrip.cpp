#include "MidiOutStrip.h"
#include "../core/KitLayouts.h"
#include "LookAndFeel.h"

namespace di
{

namespace
{
    // Layout box item ids: 1 = same notes, 2 = General MIDI, 10+i = builtInKitLayouts()[i]
    constexpr int sameId = 1, gmId = 2, kitBase = 10;
}

MidiOutStrip::MidiOutStrip (DrumInsertProcessor& p) : processor (p)
{
    titleLabel.setText ("MIDI Out", juce::dontSendNotification);
    titleLabel.setFont (juce::FontOptions (15.0f, juce::Font::bold));
    addAndMakeVisible (titleLabel);

    enabledButton.setTooltip ("Send the drum part to the DAW as MIDI, for an instrument on another track "
                              "or after Drum Insert in the same track (e.g. SSD5).");
    enabledButton.onClick = [this] { push(); };
    addAndMakeVisible (enabledButton);

    sourceBox.setTooltip ("Which lanes to send: the lanes of one slot (the same part that slot plays) or every slot.");
    sourceBox.onChange = [this] { push(); };
    addAndMakeVisible (sourceBox);

    layoutBox.setTooltip ("Note layout of the instrument receiving the MIDI. Each lane is sent on the note "
                          "that instrument uses for that drum.");
    layoutBox.addItem ("Same notes as the slot", sameId);
    layoutBox.addItem ("General MIDI", gmId);
    const auto& kits = builtInKitLayouts();
    for (const auto& vendor : kitLayoutVendors())
    {
        layoutBox.addSectionHeading (vendor);
        for (int i = 0; i < (int) kits.size(); ++i)
            if (kits[(size_t) i].vendor == vendor)
                layoutBox.addItem (kits[(size_t) i].name, kitBase + i);
    }
    layoutBox.onChange = [this] { push(); };
    addAndMakeVisible (layoutBox);

    for (int c = 1; c <= 16; ++c)
        channelBox.addItem ("Ch " + juce::String (c), c);
    channelBox.setTooltip ("MIDI channel of the output notes (SSD5 listens on all channels by default).");
    channelBox.onChange = [this] { push(); };
    addAndMakeVisible (channelBox);

    statusLabel.setColour (juce::Label::textColourId, colours::textDim);
    statusLabel.setFont (juce::FontOptions (12.5f));
    addAndMakeVisible (statusLabel);

    refresh();
}

void MidiOutStrip::refresh()
{
    const juce::ScopedValueSetter<bool> svs (updating, true);
    const auto s = processor.getMidiOutSettings();

    sourceBox.clear (juce::dontSendNotification);
    sourceBox.addItem ("All slots", 1);
    for (int i = 0; i < DrumInsertProcessor::numSlots; ++i)
    {
        const auto info = processor.getRack().getSlotInfo (i);
        sourceBox.addItem ("Same part as slot " + juce::String (i + 1)
                               + (info.hasInstance ? " (" + info.name + ")" : juce::String()),
                           i + 2);
    }
    sourceBox.setSelectedId (s.sourceSlot + 2, juce::dontSendNotification);

    int layoutId = sameId;
    if (s.layoutId == "gm")
        layoutId = gmId;
    const auto& kits = builtInKitLayouts();
    for (int i = 0; i < (int) kits.size(); ++i)
        if (kits[(size_t) i].id == s.layoutId)
            layoutId = kitBase + i;
    layoutBox.setSelectedId (layoutId, juce::dontSendNotification);
    channelBox.setSelectedId (s.channel, juce::dontSendNotification);
    enabledButton.setToggleState (s.enabled, juce::dontSendNotification);

    for (auto* c : std::initializer_list<juce::Component*> { &sourceBox, &layoutBox, &channelBox })
        c->setEnabled (s.enabled);

    juce::String status;
    if (! s.enabled)
        status = "Off. Turn on to drive an instrument outside Drum Insert (route this track's MIDI to it).";
    else if (const auto missing = processor.getMidiOutUnmatchedLanes(); ! missing.isEmpty())
        status = "Not sent (no note in this layout): " + missing.joinIntoString (", ");
    else
        status = "Sending on channel " + juce::String (s.channel) + ".";
    statusLabel.setText (status, juce::dontSendNotification);
    repaint();
}

void MidiOutStrip::push()
{
    if (updating)
        return;

    auto s = processor.getMidiOutSettings();
    s.enabled = enabledButton.getToggleState();
    s.sourceSlot = juce::jmax (1, sourceBox.getSelectedId()) - 2;
    s.channel = juce::jmax (1, channelBox.getSelectedId());

    const auto id = layoutBox.getSelectedId();
    if (id == gmId)
        s.layoutId = "gm";
    else if (id >= kitBase && id - kitBase < (int) builtInKitLayouts().size())
        s.layoutId = builtInKitLayouts()[(size_t) (id - kitBase)].id;
    else
        s.layoutId = "same";

    processor.setMidiOutSettings (s);
    refresh();
}

void MidiOutStrip::paint (juce::Graphics& g)
{
    g.setColour (colours::panel);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 6.0f);
    g.setColour (enabledButton.getToggleState() ? colours::ok.withAlpha (0.6f) : colours::outline);
    g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 6.0f, 1.0f);
}

void MidiOutStrip::resized()
{
    auto r = getLocalBounds().reduced (10, 6);
    auto top = r.removeFromTop (28);
    titleLabel.setBounds (top.removeFromLeft (90));
    enabledButton.setBounds (top.removeFromLeft (120));
    top.removeFromLeft (8);
    sourceBox.setBounds (top.removeFromLeft (juce::jmin (300, top.getWidth() / 3)).reduced (0, 2));
    top.removeFromLeft (8);
    channelBox.setBounds (top.removeFromRight (80).reduced (0, 2));
    top.removeFromRight (8);
    layoutBox.setBounds (top.reduced (0, 2));
    statusLabel.setBounds (r);
}

} // namespace di
