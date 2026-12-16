#include "PluginScanManager.h"
#include "ScannerProtocol.h"

#include <condition_variable>
#include <mutex>

namespace di
{

namespace
{
    constexpr int perPluginTimeoutMs = 120000; // big sample libraries can be slow to describe

    /*  Coordinator side of the out-of-process scan (worker side: scanner/ScannerMain.cpp). */
    class ScannerProcess final : private juce::ChildProcessCoordinator
    {
    public:
        explicit ScannerProcess (const juce::File& exe)
        {
            ok = launchWorkerProcess (exe, scannerProcessUID, 10000, 0);
        }

        ~ScannerProcess() override { killWorkerProcess(); }

        bool isOk() const noexcept { return ok; }

        enum class Result { gotResult, crashed, timedOut, cancelled };

        Result scan (const juce::String& formatName, const juce::String& identifier,
                     juce::OwnedArray<juce::PluginDescription>& results,
                     const std::function<bool()>& shouldCancel)
        {
            {
                std::lock_guard lock (mutex);
                gotReply = false;
                reply.reset();
            }

            if (! sendMessageToWorker (encodeScanRequest (formatName, identifier)))
                return Result::crashed;

            const auto deadline = juce::Time::getMillisecondCounter() + (juce::uint32) perPluginTimeoutMs;

            for (;;)
            {
                if (shouldCancel())
                    return Result::cancelled;

                std::unique_lock lock (mutex);
                condition.wait_for (lock, std::chrono::milliseconds (50), [this] { return gotReply || connectionLost; });

                if (gotReply)
                {
                    if (reply != nullptr)
                        for (const auto* item : reply->getChildIterator())
                        {
                            auto desc = std::make_unique<juce::PluginDescription>();
                            if (desc->loadFromXml (*item))
                                results.add (desc.release());
                        }

                    return Result::gotResult;
                }

                if (connectionLost)
                    return Result::crashed;

                if (juce::Time::getMillisecondCounter() > deadline)
                    return Result::timedOut;
            }
        }

    private:
        void handleMessageFromWorker (const juce::MemoryBlock& mb) override
        {
            std::lock_guard lock (mutex);
            reply = juce::parseXML (mb.toString());
            gotReply = true;
            condition.notify_all();
        }

        void handleConnectionLost() override
        {
            std::lock_guard lock (mutex);
            connectionLost = true;
            condition.notify_all();
        }

        bool ok = false;
        std::mutex mutex;
        std::condition_variable condition;
        std::unique_ptr<juce::XmlElement> reply;
        bool gotReply = false;
        bool connectionLost = false;
    };

    class OutOfProcessScanner final : public juce::KnownPluginList::CustomScanner
    {
    public:
        explicit OutOfProcessScanner (juce::File exe) : executable (std::move (exe)) {}

        bool findPluginTypesFor (juce::AudioPluginFormat& format,
                                 juce::OwnedArray<juce::PluginDescription>& result,
                                 const juce::String& fileOrIdentifier) override
        {
            if (process == nullptr || ! process->isOk())
                process = std::make_unique<ScannerProcess> (executable);

            if (! process->isOk())
            {
                // Helper could not start: describe in-process rather than lose the plugin.
                format.findAllTypesForFile (result, fileOrIdentifier);
                return true;
            }

            const auto r = process->scan (format.getName(), fileOrIdentifier, result,
                                          [this] { return shouldExit(); });

            if (r == ScannerProcess::Result::gotResult || r == ScannerProcess::Result::cancelled)
                return true;

            // Crash or hang: the helper is unusable; the file gets blacklisted by KnownPluginList.
            process.reset();
            return false;
        }

        void scanFinished() override { process.reset(); }

    private:
        juce::File executable;
        std::unique_ptr<ScannerProcess> process;
    };
}

//==============================================================================
PluginScanManager::PluginScanManager()
    : juce::Thread ("Drum Insert plugin scan")
{
    juce::addDefaultFormatsToManager (formatManager);
    setScannerExecutable (findScannerExecutable());
    loadCache();
}

void PluginScanManager::setScannerExecutable (const juce::File& exe)
{
    jassert (! isThreadRunning());
    scannerExecutable = exe;

    if (scannerExecutable.existsAsFile())
        knownPlugins.setCustomScanner (std::make_unique<OutOfProcessScanner> (scannerExecutable));
    else
        knownPlugins.setCustomScanner (nullptr);
}

PluginScanManager::~PluginScanManager()
{
    stopThread (10000);
}

juce::File PluginScanManager::getSettingsDirectory()
{
    auto dir = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                   #if JUCE_MAC
                   .getChildFile ("Application Support")
                   #endif
                   .getChildFile ("DrumInsert");
    dir.createDirectory();
    return dir;
}

juce::File PluginScanManager::findScannerExecutable()
{
    // <bundle>/Contents/<arch or MacOS>/<binary>  ->  <bundle>/Contents/Resources/...
    const auto binary = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
    const auto resources = binary.getParentDirectory().getParentDirectory().getChildFile ("Resources");

   #if JUCE_MAC
    return resources.getChildFile ("DrumInsertScanner.app/Contents/MacOS/DrumInsertScanner");
   #elif JUCE_WINDOWS
    return resources.getChildFile ("DrumInsertScanner.exe");
   #else
    return resources.getChildFile ("DrumInsertScanner");
   #endif
}

void PluginScanManager::loadCache()
{
    const auto file = getSettingsDirectory().getChildFile ("KnownPlugins.xml");

    if (auto xml = juce::parseXML (file))
    {
        knownPlugins.recreateFromXml (*xml);

        if (auto* folders = xml->getChildByName ("EXTRAFOLDERS"))
            extraFolders = juce::StringArray::fromLines (folders->getAllSubText().trim());
    }

    extraFolders.removeEmptyStrings();
    removeSelfFromList();
}

void PluginScanManager::saveCache()
{
    auto xml = knownPlugins.createXml();

    if (xml == nullptr)
        return;

    {
        const juce::ScopedLock sl (statusLock);
        xml->createNewChildElement ("EXTRAFOLDERS")->addTextElement (extraFolders.joinIntoString ("\n"));
    }

    const auto file = getSettingsDirectory().getChildFile ("KnownPlugins.xml");
    juce::TemporaryFile temp (file);

    if (xml->writeTo (temp.getFile()))
        temp.overwriteTargetFileWithTemporary();
}

void PluginScanManager::removeSelfFromList()
{
    for (const auto& t : knownPlugins.getTypes())
        if (t.name == "Drum Insert" && t.manufacturerName == "vfxchris581")
            knownPlugins.removeType (t);
}

juce::Array<juce::PluginDescription> PluginScanManager::getInstruments() const
{
    juce::Array<juce::PluginDescription> result;

    for (const auto& t : knownPlugins.getTypes())
        if (t.isInstrument)
            result.add (t);

    std::sort (result.begin(), result.end(), [] (const auto& a, const auto& b)
               {
                   const auto m = a.manufacturerName.compareIgnoreCase (b.manufacturerName);
                   return m != 0 ? m < 0 : a.name.compareIgnoreCase (b.name) < 0;
               });
    return result;
}

void PluginScanManager::startScan (bool rescanEverything)
{
    if (isThreadRunning())
        return;

    rescanAll = rescanEverything;
    progress = 0.0f;
    startThread (juce::Thread::Priority::low);
}

void PluginScanManager::cancelScan()
{
    signalThreadShouldExit();
}

juce::String PluginScanManager::getCurrentlyScanning() const
{
    const juce::ScopedLock sl (statusLock);
    return currentFile;
}

juce::StringArray PluginScanManager::getExtraSearchFolders() const
{
    const juce::ScopedLock sl (statusLock);
    return extraFolders;
}

void PluginScanManager::setExtraSearchFolders (const juce::StringArray& folders)
{
    {
        const juce::ScopedLock sl (statusLock);
        extraFolders = folders;
        extraFolders.removeEmptyStrings();
    }
    saveCache();
}

juce::OwnedArray<juce::PluginDescription> PluginScanManager::describeFile (const juce::String& fileOrIdentifier)
{
    juce::OwnedArray<juce::PluginDescription> found;

    for (auto* format : formatManager.getFormats())
        if (format->fileMightContainThisPluginType (fileOrIdentifier))
            knownPlugins.scanAndAddFile (fileOrIdentifier, false, found, *format);

    removeSelfFromList();
    return found;
}

void PluginScanManager::run()
{
    const auto deadMansPedal = getSettingsDirectory().getChildFile ("ScanInProgress.txt");
    const auto ownBundle = juce::File::getSpecialLocation (juce::File::currentExecutableFile)
                               .getParentDirectory().getParentDirectory().getParentDirectory();

    if (rescanAll.load())
        knownPlugins.clearBlacklistedFiles();

    const auto formats = formatManager.getFormats();

    for (int f = 0; f < formats.size() && ! threadShouldExit(); ++f)
    {
        auto* format = formats[f];
        auto searchPath = format->getDefaultLocationsToSearch();

        for (const auto& folder : getExtraSearchFolders())
            searchPath.addIfNotAlreadyThere (juce::File (folder));

        searchPath.removeRedundantPaths();

        juce::PluginDirectoryScanner scanner (knownPlugins, *format, searchPath, true, deadMansPedal, true);
        juce::String name;

        for (;;)
        {
            if (threadShouldExit())
                break;

            const auto next = scanner.getNextPluginFileThatWillBeScanned();

            {
                const juce::ScopedLock sl (statusLock);
                currentFile = next;
            }

            const auto skipSelf = juce::File::isAbsolutePath (next)
                                      && (juce::File (next) == ownBundle
                                          || juce::File (next).getFileNameWithoutExtension() == "Drum Insert");

            const auto more = skipSelf ? scanner.skipNextFile() : scanner.scanNextFile (! rescanAll.load(), name);

            progress = (float) (f + scanner.getProgress()) / (float) juce::jmax (1, formats.size());

            if (! more)
                break;
        }
    }

    removeSelfFromList();
    knownPlugins.scanFinished();
    saveCache();

    {
        const juce::ScopedLock sl (statusLock);
        currentFile.clear();
    }

    progress = 1.0f;
    sendChangeMessage();
}

} // namespace di
