// DrumInsertScanner: a helper process that opens one plugin file at a time on behalf of the
// Drum Insert plugin. If a third-party plugin crashes or hangs while being described, only
// this process dies and the DAW keeps running.

#include <juce_audio_processors/juce_audio_processors.h>
#include "../src/host/ScannerProtocol.h"

#include <mutex>
#include <queue>

namespace
{
class ScannerWorker final : private juce::ChildProcessWorker,
                            private juce::AsyncUpdater
{
public:
    ScannerWorker() { juce::addDefaultFormatsToManager (formatManager); }

    bool connect (const juce::String& commandLine)
    {
        return initialiseFromCommandLine (commandLine, di::scannerProcessUID, 0);
    }

private:
    void handleMessageFromCoordinator (const juce::MemoryBlock& mb) override
    {
        if (mb.isEmpty())
            return;

        {
            const std::lock_guard lock (mutex);
            requests.push (mb);
        }

        // Plugins must be described on the message thread.
        triggerAsyncUpdate();
    }

    void handleConnectionLost() override
    {
        juce::JUCEApplicationBase::quit();
    }

    void handleAsyncUpdate() override
    {
        for (;;)
        {
            juce::MemoryBlock request;
            {
                const std::lock_guard lock (mutex);
                if (requests.empty())
                    return;
                request = requests.front();
                requests.pop();
            }

            juce::String formatName, identifier;
            di::decodeScanRequest (request, formatName, identifier);

            juce::OwnedArray<juce::PluginDescription> results;

            for (auto* format : formatManager.getFormats())
                if (format->getName() == formatName)
                    format->findAllTypesForFile (results, identifier);

            juce::XmlElement xml ("LIST");
            for (auto* d : results)
                xml.addChildElement (d->createXml().release());

            const auto text = xml.toString();
            sendMessageToCoordinator ({ text.toRawUTF8(), text.getNumBytesAsUTF8() });
        }
    }

    std::mutex mutex;
    std::queue<juce::MemoryBlock> requests;
    juce::AudioPluginFormatManager formatManager;
};

class ScannerApp final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "DrumInsertScanner"; }
    const juce::String getApplicationVersion() override { return DRUM_INSERT_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override { return true; }

    void initialise (const juce::String& commandLine) override
    {
        worker = std::make_unique<ScannerWorker>();

        if (! worker->connect (commandLine))
        {
            // Launched by hand: nothing to do.
            setApplicationReturnValue (1);
            quit();
        }
    }

    void shutdown() override { worker.reset(); }
    void systemRequestedQuit() override { quit(); }
    void anotherInstanceStarted (const juce::String&) override {}

private:
    std::unique_ptr<ScannerWorker> worker;
};
} // namespace

START_JUCE_APPLICATION (ScannerApp)
