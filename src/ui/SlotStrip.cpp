#include "SlotStrip.h"
#include "../core/KitLayouts.h"
#include "LookAndFeel.h"
#include "PluginWindowManager.h"

#include <map>

namespace di
{

namespace
{
    constexpr int numberW = 28, pluginW = 230, editW = 52, onW = 52, knobW = 58,
                  comboW = 108, presetW = 150, unloadW = 28, gap = 6;
}

SlotStrip::SlotStrip (DrumInsertProcessor& p, int slotIndex) : processor (p), slot (slotIndex)
{
    numberLabel.setText (juce::String (slot + 1), juce::dontSendNotification);
    numberLabel.setJustificationType (juce::Justification::centred);
    numberLabel.setFont (juce::FontOptions (18.0f, juce::Font::bold));
    addAndMakeVisible (numberLabel);

    pluginButton.setTooltip ("Choose the instrument plugin for this slot");
    pluginButton.onClick = [this] { showLoadMenu(); };
    addAndMakeVisible (pluginButton);

    editButton.setButtonText ("Edit");
    editButton.setTooltip ("Open the instrument's own window");
    editButton.onClick = [this] { processor.getWindowManager().showWindow (slot); };
    addAndMakeVisible (editButton);

    outsButton.setTooltip ("Send each of the instrument's own outputs (e.g. kick, snare, overheads) to its own Drum Insert output");
    outsButton.onClick = [this] { showOutputsMenu(); };
    addAndMakeVisible (outsButton);

    mapButton.setTooltip ("Note map for this instrument: re-read, save, add lanes");
    mapButton.onClick = [this] { showMapMenu(); };
    addAndMakeVisible (mapButton);

    unloadButton.setButtonText (juce::String::charToString (0x2715));
    unloadButton.setTooltip ("Remove the instrument from this slot");
    unloadButton.onClick = [this] { processor.getRack().unloadPlugin (slot); };
    addAndMakeVisible (unloadButton);

    enabledButton.setTooltip ("Enable / bypass this slot");
    addAndMakeVisible (enabledButton);

    for (auto* s : { &volume, &pan })
    {
        s->setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        s->setTextBoxStyle (juce::Slider::TextBoxBelow, true, knobW, 14);
        s->setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        s->setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        s->setColour (juce::Slider::textBoxTextColourId, colours::textDim);
        addAndMakeVisible (*s);
    }
    volume.setTooltip ("Slot volume (dB)");
    pan.setTooltip ("Slot pan / balance");
    volume.setDoubleClickReturnValue (true, 0.0);
    pan.setDoubleClickReturnValue (true, 0.0);

    auto& params = processor.getParameters();
    volumeAttachment = std::make_unique<SliderAttachment> (params, InstrumentRack::paramId (slot, "volume"), volume);
    panAttachment = std::make_unique<SliderAttachment> (params, InstrumentRack::paramId (slot, "pan"), pan);
    enabledAttachment = std::make_unique<ButtonAttachment> (params, InstrumentRack::paramId (slot, "enabled"), enabledButton);

    // After the attachments, which install their own text functions.
    volume.textFromValueFunction = [] (double v) { return v <= -59.9 ? juce::String ("-inf dB") : juce::String (v, 1) + " dB"; };
    pan.textFromValueFunction = [] (double v)
    {
        const auto pct = juce::roundToInt (std::abs (v) * 100.0);
        return pct == 0 ? juce::String ("C") : juce::String (pct) + (v < 0 ? " L" : " R");
    };
    volume.updateText();
    pan.updateText();

    for (int ch = 1; ch <= 16; ++ch)
        midiChannelBox.addItem ("Out Ch " + juce::String (ch), ch);
    midiChannelBox.setTooltip ("MIDI channel this instrument listens on");
    midiChannelBox.onChange = [this] { processor.getRack().setMidiChannel (slot, midiChannelBox.getSelectedId()); };

    inputModeBox.addItem ("Generator", 1 + (int) MidiInputMode::generatorOnly);
    inputModeBox.addItem ("DAW MIDI", 1 + (int) MidiInputMode::dawOnly);
    inputModeBox.addItem ("Gen + DAW", 1 + (int) MidiInputMode::generatorAndDaw);
    inputModeBox.setTooltip ("Which MIDI this instrument receives: the editor/generator, the DAW track, or both");
    inputModeBox.onChange = [this]
    {
        processor.getRack().setInputMode (slot, (MidiInputMode) (inputModeBox.getSelectedId() - 1));
    };

    dawChannelBox.addItem ("DAW In: Omni", 1);
    for (int ch = 1; ch <= 16; ++ch)
        dawChannelBox.addItem ("DAW In: Ch " + juce::String (ch), ch + 1);
    dawChannelBox.setTooltip ("Only pass DAW MIDI from this channel");
    dawChannelBox.onChange = [this] { processor.getRack().setDawInputChannel (slot, dawChannelBox.getSelectedId() - 1); };

    outputBox.addItem ("Main Out", 1 + (int) OutputRoute::mainOnly);
    outputBox.addItem ("Own Out " + juce::String (slot + 1), 1 + (int) OutputRoute::auxOnly);
    outputBox.addItem ("Main + Own", 1 + (int) OutputRoute::mainAndAux);
    outputBox.setTooltip ("Audio destination. 'Own Out' needs the DAW to enable this plugin's extra outputs.");
    outputBox.onChange = [this] { processor.getRack().setOutputRoute (slot, (OutputRoute) (outputBox.getSelectedId() - 1)); };

    presetBox.setTextWhenNothingSelected ("Presets");
    presetBox.setTextWhenNoChoicesAvailable ("No presets");
    presetBox.setTooltip ("The instrument's own programs (if it exposes any to hosts)");
    presetBox.onChange = [this]
    {
        if (auto* plugin = processor.getRack().getPluginInstance (slot))
            if (presetBox.getSelectedId() > 0 && plugin->getCurrentProgram() != presetBox.getSelectedId() - 1)
                plugin->setCurrentProgram (presetBox.getSelectedId() - 1);
    };

    for (auto* c : { &midiChannelBox, &inputModeBox, &dawChannelBox, &outputBox, &presetBox })
        addAndMakeVisible (*c);

    statusLabel.setFont (juce::FontOptions (12.0f));
    statusLabel.setColour (juce::Label::textColourId, colours::textDim);
    addAndMakeVisible (statusLabel);

    refresh();
}

SlotStrip::~SlotStrip() = default;

void SlotStrip::rebuildPresetBox (juce::AudioPluginInstance* plugin)
{
    presetSource = plugin;
    presetBox.clear (juce::dontSendNotification);

    if (plugin == nullptr || plugin->getNumPrograms() <= 1)
    {
        presetBox.setEnabled (false);
        return;
    }

    for (int i = 0; i < plugin->getNumPrograms(); ++i)
    {
        auto name = plugin->getProgramName (i);
        presetBox.addItem (name.isNotEmpty() ? name : "Program " + juce::String (i + 1), i + 1);
    }

    presetBox.setSelectedId (plugin->getCurrentProgram() + 1, juce::dontSendNotification);
    presetBox.setEnabled (true);
}

void SlotStrip::refresh()
{
    auto& rack = processor.getRack();
    const auto info = rack.getSlotInfo (slot);
    const auto& s = rack.getSlot (slot);

    if (info.isLoading)            pluginButton.setButtonText ("Loading " + info.name + "...");
    else if (info.hasInstance)     pluginButton.setButtonText (info.name);
    else if (info.isMissing)       pluginButton.setButtonText ("Missing: " + info.name);
    else                           pluginButton.setButtonText ("Empty - click to load");

    juce::String status;
    auto statusColour = colours::textDim;

    if (info.error.isNotEmpty())                   { status = info.error; statusColour = colours::accent; }
    else if (info.isMissing)                       { status = "Not installed or failed to load. Its settings are kept."; statusColour = colours::warning; }
    else if (info.isLoading)                       { status = "Loading..."; }
    else if (info.hasInstance)
    {
        status = info.formatName + (info.manufacturer.isNotEmpty() ? " - " + info.manufacturer : juce::String());
        if (info.latencySamples > 0)
            status << " - latency " << info.latencySamples << " smp";

        const auto mapInfo = processor.getSlotMapInfo (slot);
        if (mapInfo.instrumentKey.isNotEmpty())
        {
            status << "\nMap: " << mapInfo.source;
            if (! mapInfo.unmatchedLanes.isEmpty())
                status << " - " << mapInfo.unmatchedLanes.size() << " lane(s) not found";
            if (! mapInfo.verified || ! mapInfo.unmatchedLanes.isEmpty())
                statusColour = colours::warning;
        }
    }

    statusLabel.setText (status, juce::dontSendNotification);
    statusLabel.setColour (juce::Label::textColourId, statusColour);
    statusLabel.setTooltip (status);

    editButton.setEnabled (info.hasInstance);
    mapButton.setEnabled (info.hasInstance);
    outsButton.setEnabled (info.hasInstance);
    unloadButton.setEnabled (info.hasInstance || info.isMissing || info.isLoading);

    midiChannelBox.setSelectedId (s.midiChannel.load(), juce::dontSendNotification);
    inputModeBox.setSelectedId (s.inputMode.load() + 1, juce::dontSendNotification);
    dawChannelBox.setSelectedId (s.dawInputChannel.load() + 1, juce::dontSendNotification);
    outputBox.setSelectedId (s.outputRoute.load() + 1, juce::dontSendNotification);

    auto* plugin = rack.getPluginInstance (slot);
    if (plugin != presetSource || (plugin != nullptr && presetBox.getNumItems() != plugin->getNumPrograms()))
        rebuildPresetBox (plugin);

    repaint();
}

void SlotStrip::updateActivity()
{
    const auto now = processor.getMidiActivity (slot);

    if (now != lastActivity)
    {
        lastActivity = now;
        activityLevel = 1.0f;
        repaint (0, 0, numberW + 4, getHeight());
    }
    else if (activityLevel > 0.0f)
    {
        activityLevel = juce::jmax (0.0f, activityLevel - 0.15f);
        repaint (0, 0, numberW + 4, getHeight());
    }
}

void SlotStrip::showLoadMenu()
{
    auto& scan = processor.getScanManager();
    const auto instruments = scan.getInstruments();

    juce::PopupMenu menu;
    std::map<juce::String, juce::PopupMenu> byMaker;

    for (int i = 0; i < instruments.size(); ++i)
    {
        const auto& d = instruments.getReference (i);
        auto maker = d.manufacturerName.isNotEmpty() ? d.manufacturerName : juce::String ("Unknown");
        byMaker[maker].addItem (i + 1, d.name + "  (" + d.pluginFormatName + ")");
    }

    for (auto& [maker, sub] : byMaker)
        menu.addSubMenu (maker, sub);

    if (instruments.isEmpty())
        menu.addItem (-100, scan.isScanning() ? "Scanning plugins..." : "No instruments found - scan first", false, false);

    menu.addSeparator();
    menu.addItem (-1, "Scan for new plugins", ! scan.isScanning());
    menu.addItem (-2, "Rescan everything", ! scan.isScanning());

    juce::Component::SafePointer<SlotStrip> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (pluginButton),
                        [safe, instruments] (int result)
                        {
                            if (safe == nullptr || result == 0)
                                return;

                            auto& proc = safe->processor;

                            if (result == -1 || result == -2)
                            {
                                proc.getScanManager().startScan (result == -2);
                                return;
                            }

                            if (juce::isPositiveAndBelow (result - 1, instruments.size()))
                                proc.loadInstrument (safe->slot, instruments.getReference (result - 1));
                        });
}

void SlotStrip::showOutputsMenu()
{
    auto& rack = processor.getRack();
    const auto names = rack.getOutputBusNames (slot);

    juce::PopupMenu m;
    m.addSectionHeader ("Instrument outputs -> Drum Insert outputs");

    auto destName = [this] (int route)
    {
        if (route == busroute::followSlot) return juce::String ("Follow slot (") + outputBox.getText() + ")";
        if (route == busroute::off)        return juce::String ("Off");
        if (route == busroute::main)       return juce::String ("Main");
        return route <= DrumInsertProcessor::numSlots ? "Slot " + juce::String (route) + " out" : "Aux " + juce::String (route);
    };

    for (int b = 0; b < names.size(); ++b)
    {
        const auto current = rack.getBusRoute (slot, b);
        juce::PopupMenu sub;
        for (int route = busroute::followSlot; route <= numAuxOutputs; ++route)
        {
            if (route == busroute::off) sub.addSeparator();
            sub.addItem (1000 * (b + 1) + (route + 2), destName (route), true, route == current);
        }
        m.addSubMenu (names[b] + "  ->  " + destName (current), sub);
    }

    m.addSeparator();
    m.addItem (1, "Reset all to Follow slot");
    m.addItem (-1, "Extra outputs must also be enabled in your DAW", false);

    juce::Component::SafePointer<SlotStrip> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (outsButton), [safe] (int r)
    {
        if (safe == nullptr || r == 0) return;
        auto& rk = safe->processor.getRack();
        if (r == 1) { rk.resetBusRoutes (safe->slot); return; }
        const int bus = r / 1000 - 1;
        const int route = r % 1000 - 2;
        rk.setBusRoute (safe->slot, bus, route);
    });
}

void SlotStrip::showMapMenu()
{
    const auto info = processor.getSlotMapInfo (slot);
    const auto& instrument = processor.getSlotInstrumentMap (slot);

    juce::PopupMenu m;
    m.addSectionHeader (info.instrumentName.isNotEmpty() ? info.instrumentName : juce::String ("Instrument"));
    m.addItem (-1, "Map source: " + info.source, false);
    m.addItem (-2, juce::String (info.lanesRemapped) + " lane(s) mapped, " + juce::String ((int) instrument.entries.size())
                       + " sound(s) known", false);

    if (! info.unmatchedLanes.isEmpty())
    {
        juce::PopupMenu unmatched;
        for (const auto& l : info.unmatchedLanes)
            unmatched.addItem (-3, l, false);
        m.addSubMenu ("Lanes with no matching sound (kept their note)", unmatched);
    }

    m.addSeparator();
    m.addItem (1, "Save current lanes as the map for this instrument");
    m.addItem (2, "Re-read note names from the instrument (e.g. after changing kit)");
    m.addItem (3, "Re-apply map (saved map first)");
    m.addItem (4, "Add a lane for every sound the instrument lists", ! instrument.isEmpty());
    m.addItem (5, "Forget my saved map for this instrument");

    juce::PopupMenu layouts;
    const auto& all = builtInKitLayouts();
    layouts.addItem (99999, "General MIDI", true, info.source.startsWith ("General MIDI"));
    layouts.addSeparator();
    for (const auto& vendor : kitLayoutVendors())
    {
        juce::PopupMenu sub;
        bool current = false;
        for (int i = 0; i < (int) all.size(); ++i)
            if (all[(size_t) i].vendor == vendor)
            {
                const bool ticked = info.source.endsWith (all[(size_t) i].name);
                current = current || ticked;
                sub.addItem (1000 + i, all[(size_t) i].name, true, ticked);
            }
        layouts.addSubMenu (vendor, sub, true, nullptr, current);
    }
    m.addSubMenu ("Use a built-in layout", layouts);

    juce::Component::SafePointer<SlotStrip> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (mapButton), [safe, info] (int r)
    {
        if (safe == nullptr || r <= 0) return;
        auto& proc = safe->processor;
        const auto s = safe->slot;

        switch (r)
        {
            case 1:
            {
                const auto error = proc.saveInstrumentMap (s);
                juce::AlertWindow::showMessageBoxAsync (error.isEmpty() ? juce::MessageBoxIconType::InfoIcon
                                                                        : juce::MessageBoxIconType::WarningIcon,
                                                        "Instrument map",
                                                        error.isEmpty() ? "Saved. It will be applied automatically whenever "
                                                                              + info.instrumentName + " is loaded."
                                                                        : error);
                break;
            }
            case 2: proc.reapplyInstrumentMap (s, true); break;
            case 3: proc.reapplyInstrumentMap (s, false); break;
            case 4: proc.addLanesForInstrument (s); break;
            case 99999: proc.applyKitLayout (s, {}); break;
            case 5:
                proc.getRecognizer().deleteUserMap (info.instrumentKey);
                proc.reapplyInstrumentMap (s, true);
                break;
            default:
                if (r >= 1000 && r < 1000 + (int) builtInKitLayouts().size())
                    proc.applyKitLayout (s, builtInKitLayouts()[(size_t) (r - 1000)].id);
                break;
        }
    });
}

void SlotStrip::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (colours::panel);
    g.fillRoundedRectangle (bounds, 6.0f);
    g.setColour (colours::outline);
    g.drawRoundedRectangle (bounds, 6.0f, 1.0f);

    // MIDI activity LED under the slot number
    const auto led = juce::Rectangle<float> (8.0f, 8.0f).withCentre ({ numberW * 0.5f + 4.0f, getHeight() - 14.0f });
    g.setColour (colours::outline);
    g.fillEllipse (led);
    if (activityLevel > 0.0f)
    {
        g.setColour (colours::ok.withAlpha (activityLevel));
        g.fillEllipse (led);
    }
}

void SlotStrip::resized()
{
    auto r = getLocalBounds().reduced (6, 4);

    auto numberArea = r.removeFromLeft (numberW);
    numberLabel.setBounds (numberArea.removeFromTop (numberArea.getHeight() - 18));
    r.removeFromLeft (gap);

    auto pluginArea = r.removeFromLeft (pluginW);
    pluginButton.setBounds (pluginArea.removeFromTop (30));
    statusLabel.setBounds (pluginArea);
    r.removeFromLeft (gap);

    unloadButton.setBounds (r.removeFromRight (unloadW).withSizeKeepingCentre (unloadW, 26));
    r.removeFromRight (gap);
    mapButton.setBounds (r.removeFromRight (52).withSizeKeepingCentre (52, 26));
    r.removeFromRight (gap);
    outsButton.setBounds (r.removeFromRight (52).withSizeKeepingCentre (52, 26));
    r.removeFromRight (gap);

    auto buttonCol = r.removeFromLeft (editW);
    editButton.setBounds (buttonCol.removeFromTop (26));
    buttonCol.removeFromTop (4);
    enabledButton.setBounds (buttonCol.removeFromTop (24));
    r.removeFromLeft (gap);

    volume.setBounds (r.removeFromLeft (knobW));
    pan.setBounds (r.removeFromLeft (knobW));
    r.removeFromLeft (gap);

    auto col1 = r.removeFromLeft (comboW);
    midiChannelBox.setBounds (col1.removeFromTop (26));
    col1.removeFromTop (4);
    inputModeBox.setBounds (col1.removeFromTop (26));
    r.removeFromLeft (gap);

    auto col2 = r.removeFromLeft (comboW + 10);
    dawChannelBox.setBounds (col2.removeFromTop (26));
    col2.removeFromTop (4);
    outputBox.setBounds (col2.removeFromTop (26));
    r.removeFromLeft (gap);

    presetBox.setBounds (r.removeFromLeft (juce::jmin (presetW, r.getWidth())).withSizeKeepingCentre (juce::jmin (presetW, r.getWidth()), 26));
}

} // namespace di
