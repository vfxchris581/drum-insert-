#include "InstrumentRecognizer.h"
#include "../core/KitLayouts.h"
#include "PluginScanManager.h"

namespace di
{

InstrumentRecognizer::InstrumentRecognizer (juce::File mapsFolder)
    : folder (mapsFolder != juce::File() ? mapsFolder
                                          : PluginScanManager::getSettingsDirectory().getChildFile ("InstrumentMaps"))
{
}

juce::String InstrumentRecognizer::keyFor (const juce::PluginDescription& d)
{
    // Same instrument in VST3 and AU should share a map: leave the format out.
    auto key = (d.manufacturerName + " " + d.name).toLowerCase().retainCharacters ("abcdefghijklmnopqrstuvwxyz0123456789 ");
    return key.trim().replaceCharacter (' ', '-');
}

juce::String InstrumentRecognizer::displayNameFor (const juce::PluginDescription& d)
{
    return d.manufacturerName.isNotEmpty() ? d.name + " (" + d.manufacturerName + ")" : d.name;
}

juce::File InstrumentRecognizer::fileFor (const juce::String& instrumentKey) const
{
    return folder.getChildFile (juce::File::createLegalFileName (instrumentKey) + ".xml");
}

bool InstrumentRecognizer::saveUserMap (const juce::String& instrumentKey, const InstrumentMap& map) const
{
    if (instrumentKey.isEmpty() || map.isEmpty() || ! folder.createDirectory())
        return false;

    auto xml = map.toValueTree().createXml();
    juce::TemporaryFile temp (fileFor (instrumentKey));
    return xml != nullptr && xml->writeTo (temp.getFile()) && temp.overwriteTargetFileWithTemporary();
}

bool InstrumentRecognizer::deleteUserMap (const juce::String& instrumentKey) const
{
    return fileFor (instrumentKey).deleteFile();
}

std::optional<InstrumentMap> InstrumentRecognizer::loadUserMap (const juce::String& instrumentKey) const
{
    if (auto xml = juce::parseXML (fileFor (instrumentKey)))
    {
        auto map = InstrumentMap::fromValueTree (juce::ValueTree::fromXml (*xml));
        if (! map.isEmpty())
            return map;
    }
    return std::nullopt;
}

InstrumentMap InstrumentRecognizer::readReportedNames (juce::AudioPluginInstance& plugin, const juce::String& displayName)
{
    InstrumentMap map;
    map.instrumentName = displayName;
    map.source = InstrumentMap::Source::reportedByPlugin;

    for (int note = 0; note < 128; ++note)
    {
        const auto name = plugin.getNameForMidiNoteNumber (note, 1);

        if (! name.has_value() || name->trim().isEmpty())
            continue;

        map.entries.push_back ({ note, name->trim(), inferDrumRole (*name) });
    }

    return map;
}

InstrumentRecognizer::Result InstrumentRecognizer::recognise (juce::AudioPluginInstance& plugin,
                                                              const juce::PluginDescription& description) const
{
    Result r;
    r.instrumentKey = keyFor (description);
    r.displayName = displayNameFor (description);

    if (auto saved = loadUserMap (r.instrumentKey))
    {
        r.map = *saved;
        r.map.source = InstrumentMap::Source::savedByUser;
        r.map.instrumentName = r.displayName;
        return r;
    }

    // A layout built into Drum Insert for this exact instrument (copied from its own mapping
    // page) is more reliable than names some instruments report only partially.
    if (auto* layout = findKitLayoutForPlugin (description.name, description.manufacturerName))
    {
        r.map = layout->toInstrumentMap (r.displayName);
        return r;
    }

    auto reported = readReportedNames (plugin, r.displayName);

    // Only trust reported names if they actually identify kit pieces.
    const auto recognisable = std::count_if (reported.entries.begin(), reported.entries.end(),
                                             [] (const InstrumentMap::Entry& e) { return e.role != DrumRole::none; });
    if (recognisable > 0)
    {
        r.map = std::move (reported);
        return r;
    }

    r.map = InstrumentMap::generalMidi (r.displayName);
    return r;
}

} // namespace di
