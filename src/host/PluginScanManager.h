#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace di
{

/*  The list of installed instrument plugins, shared by every Drum Insert instance in the
    process. Scans run on a background thread and, when the DrumInsertScanner helper is
    found inside our bundle, each plugin file is opened in that separate process so a
    crashing or hanging plugin cannot take the DAW down. */
class PluginScanManager : private juce::Thread,
                          public juce::ChangeBroadcaster
{
public:
    PluginScanManager();
    ~PluginScanManager() override;

    juce::AudioPluginFormatManager& getFormatManager() noexcept { return formatManager; }
    juce::KnownPluginList& getKnownPlugins() noexcept { return knownPlugins; }

    /** Instruments only, sorted by manufacturer then name. Message thread. */
    juce::Array<juce::PluginDescription> getInstruments() const;

    void startScan (bool rescanEverything);
    void cancelScan();
    bool isScanning() const noexcept { return isThreadRunning(); }
    float getProgress() const noexcept { return progress.load(); }
    juce::String getCurrentlyScanning() const;
    bool isUsingOutOfProcessScanner() const noexcept { return scannerExecutable.existsAsFile(); }

    /** Extra folders the user added, in addition to each format's default locations. */
    juce::StringArray getExtraSearchFolders() const;
    void setExtraSearchFolders (const juce::StringArray&);

    /** Tests / custom installs: use this helper executable for out-of-process scanning. */
    void setScannerExecutable (const juce::File&);

    /** Location of the helper executable inside our bundle (may not exist). */
    static juce::File findScannerExecutable();
    static juce::File getSettingsDirectory();

    /** Used by tests and by restore: describe a plugin file directly (in-process). */
    juce::OwnedArray<juce::PluginDescription> describeFile (const juce::String& fileOrIdentifier);

private:
    void run() override;
    void loadCache();
    void saveCache();
    void removeSelfFromList();

    juce::AudioPluginFormatManager formatManager;
    juce::KnownPluginList knownPlugins;
    juce::File scannerExecutable;

    std::atomic<float> progress { 0.0f };
    std::atomic<bool> rescanAll { false };
    mutable juce::CriticalSection statusLock;
    juce::String currentFile;
    juce::StringArray extraFolders;
};

} // namespace di
