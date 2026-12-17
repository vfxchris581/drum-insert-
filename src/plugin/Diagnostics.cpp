#include "Diagnostics.h"
#include "../host/PluginScanManager.h"

namespace di
{

namespace
{
    constexpr juce::int64 maxLogBytes = 512 * 1024;

    struct LogFile
    {
        juce::CriticalSection lock;
    };
}

juce::File DiagnosticsLog::getFile()
{
    return PluginScanManager::getSettingsDirectory().getChildFile ("DrumInsert.log");
}

void DiagnosticsLog::write (const juce::String& message)
{
    static juce::CriticalSection lock;
    const juce::ScopedLock sl (lock);

    const auto file = getFile();

    // Keep the log small: when it grows past the limit, keep only its second half.
    if (file.getSize() > maxLogBytes)
    {
        const auto text = file.loadFileAsString();
        file.replaceWithText (text.substring (text.length() / 2).fromFirstOccurrenceOf ("\n", false, false));
    }

    file.appendText (juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H:%M:%S  ") + message + "\n");
}

juce::StringArray DiagnosticsLog::tail (int lines)
{
    auto all = juce::StringArray::fromLines (getFile().loadFileAsString());
    all.removeEmptyStrings();
    if (all.size() > lines)
        all.removeRange (0, all.size() - lines);
    return all;
}

} // namespace di
