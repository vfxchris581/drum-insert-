#pragma once

#include "../core/MidiScheduler.h"
#include "../core/Pattern.h"
#include "../core/Retirement.h"
#include "../editor/EditorModel.h"
#include "../generator/GeneratorController.h"
#include "HumanizeParameters.h"
#include "../core/MidiExport.h"
#include "../library/Library.h"
#include "../host/InstrumentRack.h"
#include "../host/PluginScanManager.h"
#include "../host/InstrumentRecognizer.h"
#include "Diagnostics.h"
#include "../generator/FillGenerator.h"

namespace di
{

class PluginWindowManager;

class DrumInsertProcessor final : public juce::AudioProcessor,
                                  private juce::Timer
{
public:
    DrumInsertProcessor();
    ~DrumInsertProcessor() override;

    // --- juce::AudioProcessor -------------------------------------------------------------
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;
    void setNonRealtime (bool isNonRealtime) noexcept override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Drum Insert"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 10.0; } // cymbal decays of hosted kits

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // --- application API (message thread unless noted) ------------------------------------
    InstrumentRack& getRack() noexcept { return rack; }
    PluginScanManager& getScanManager() noexcept { return *scanManager; }
    juce::AudioProcessorValueTreeState& getParameters() noexcept { return parameters; }
    PluginWindowManager& getWindowManager() noexcept { return *windowManager; }
    EditorModel& getEditorModel() noexcept { return *editorModel; }
    GeneratorController& getGenerator() noexcept { return *generator; }

    /** Pushes the humanize controls to playback now (normally done on a timer). */
    void syncHumanize();
    /** Writes the current humanization into the notes (undoable) and sets Humanize to 0 so it
        is not applied twice. */
    void bakeHumanizeIntoNotes();
    double getTransportBpm() const noexcept { return transportBpm.load (std::memory_order_relaxed); }

    // --- instruments and their note maps ------------------------------------------------
    struct SlotMapInfo
    {
        juce::String instrumentKey;
        juce::String instrumentName;
        juce::String source;                 // where the note map came from
        bool verified = false;               // false: General MIDI guess, user should check
        int lanesRemapped = 0;
        juce::StringArray unmatchedLanes;
    };

    /** Loads an instrument chosen by the user and points the editor lanes for that slot at
        the notes the instrument expects (see InstrumentRecognizer). Message thread. */
    void loadInstrument (int slot, const juce::PluginDescription&, std::function<void (const juce::String&)> onDone = {});
    /** Re-applies the instrument's map (e.g. after changing kit inside the instrument). */
    void reapplyInstrumentMap (int slot, bool ignoreSavedMap);
    /** Points the slot's lanes at a built-in layout (KitLayouts.h), or General MIDI for an
        empty id. For instruments Drum Insert can't identify, e.g. a library inside Kontakt. */
    bool applyKitLayout (int slot, const juce::String& layoutId);
    /** Saves the current lanes of `slot` as the map for the instrument loaded there. */
    juce::String saveInstrumentMap (int slot);
    /** Adds an editor lane for every sound the instrument's map lists that has no lane yet. */
    int addLanesForInstrument (int slot);
    SlotMapInfo getSlotMapInfo (int slot) const;
    const InstrumentMap& getSlotInstrumentMap (int slot) const { return slotInstrumentMaps[(size_t) slot]; }
    juce::ChangeBroadcaster& getMapInfoBroadcaster() noexcept { return mapInfoBroadcaster; }
    InstrumentRecognizer& getRecognizer() noexcept { return *recognizer; }
    void setRecognizer (std::unique_ptr<InstrumentRecognizer> r) { recognizer = std::move (r); }

    // --- library, MIDI export, drag and drop -------------------------------------------
    Library& getLibrary() noexcept { return *library; }
    void setLibrary (std::unique_ptr<Library> l) { library = std::move (l); }

    juce::Result saveGroove (const juce::String& name);
    /** keepMyMap: notes move onto your current lanes (instrument mappings kept);
        otherwise the groove's own drum map replaces yours. Undoable. */
    juce::Result loadGroove (const juce::File&, bool keepMyMap);
    juce::Result savePreset (const juce::String& name);
    juce::Result loadPreset (const juce::File&);
    juce::Result saveDrumMap (const juce::String& name);
    juce::Result loadDrumMap (const juce::File&);
    /** The DAW-automatable controls a preset stores (generator, sections, humanize). */
    static bool isPresetParameter (const juce::String& paramId);

    MidiExportOptions makeExportOptions (bool humanized, int loops) const;
    juce::Result exportMidi (const juce::File&, bool humanized, int loops);
    /** Writes the loop to a temporary .mid file for dragging into the DAW. */
    juce::File writeDragMidiFile (bool humanized);
    /** Handles a file dropped on the plugin: .mid, or a library file. Returns error text. */
    juce::String importDroppedFile (const juce::File&);
    static bool canImportFile (const juce::File&);

    /** Publishes a compiled pattern to the audio engine (the editor model does this). */
    void setPattern (const Pattern&);
    Pattern getPattern() const;
    juce::String importMidiLoop (const juce::File&, int targetSlot); // returns error or empty

    /** For the UI: counts MIDI events delivered to each slot (wraps). Any thread. */
    int getMidiActivity (int slot) const noexcept { return midiActivity[(size_t) slot].load (std::memory_order_relaxed); }
    bool isTransportPlaying() const noexcept { return transportPlaying.load (std::memory_order_relaxed); }
    double getTransportPpq() const noexcept { return transportPpq.load (std::memory_order_relaxed); }

    // --- Fill generator (the "Fills" page) ---------------------------------------------------
    FillSettings getFillSettings() const { return fillSettings; }
    void setFillSettings (const FillSettings& s) { fillSettings = s; }
    /** Writes fills into the editor as one undo step; returns what was written. */
    std::vector<GeneratedFill> generateFills();

    // --- Audition -----------------------------------------------------------------------
    /** Plays one hit right now, even with the transport stopped: used when a note is clicked
        or drawn in the editor. Goes to the lane's slot, and to MIDI Out when that is on.
        Message thread only; lock-free hand-over to the audio thread. */
    void auditionLane (int laneUid, int velocity);
    void auditionSlotNote (int slot, int note, int velocity, int laneUid = 0);
    void setAuditionEnabled (bool on) noexcept { auditionEnabled = on; }
    bool isAuditionEnabled() const noexcept { return auditionEnabled; }
    static constexpr double auditionSeconds = 0.25;

    // --- MIDI output to the DAW ------------------------------------------------------------
    /** Drum Insert can also send its drum part out as MIDI, for an instrument that runs
        elsewhere in the DAW (e.g. SSD5 on another track). The notes come from one slot's lanes
        (or all slots), re-mapped to the layout the receiving instrument expects. */
    struct MidiOutSettings
    {
        bool enabled = false;
        int sourceSlot = -1;              // -1: lanes of every slot
        juce::String layoutId = "same";   // "same" (source notes), "gm", or a KitLayouts id
        int channel = 10;                 // 1..16
        bool operator== (const MidiOutSettings&) const = default;
    };
    MidiOutSettings getMidiOutSettings() const { return midiOut; }
    void setMidiOutSettings (const MidiOutSettings&);
    /** Lanes the chosen layout has no note for (they are not sent). */
    juce::StringArray getMidiOutUnmatchedLanes() const { return midiOutUnmatched; }

    // --- Diagnostics (Phase 8) -----------------------------------------------------------
    const CpuMeter& getCpuMeter() const noexcept { return cpuMeter; }
    void resetDiagnostics() noexcept { cpuMeter.reset(); nonFiniteBlocks = 0; }
    /** Blocks where a hosted instrument produced NaN/Inf; the output was muted for that block. */
    long long getNonFiniteBlocks() const noexcept { return nonFiniteBlocks.load(); }
    /** Plain-text report for support: host, audio setup, instruments, load and recent log. */
    juce::String getDiagnosticReport() const;

    static constexpr int numSlots = InstrumentRack::numSlots;
    /** Scheduler index of the virtual "slot" whose notes go to the DAW's MIDI output. */
    static constexpr int midiOutSlot = numSlots;

private:
    void timerCallback() override;
    static BusesProperties makeBuses();
    static juce::AudioProcessorValueTreeState::ParameterLayout makeParameters();

    juce::SharedResourcePointer<PluginScanManager> scanManager;
    RealtimeRetirement retirement;
    InstrumentRack rack;
    juce::AudioProcessorValueTreeState parameters;
    std::unique_ptr<PluginWindowManager> windowManager;

    RtPtr<Pattern> livePattern;
    mutable juce::CriticalSection patternLock;   // guards patternCopy (never the audio thread)
    Pattern patternCopy;
    std::unique_ptr<EditorModel> editorModel;
    std::unique_ptr<GeneratorController> generator;
    std::atomic<double> transportBpm { 120.0 };
    std::unique_ptr<InstrumentRecognizer> recognizer = std::make_unique<InstrumentRecognizer>();
    std::unique_ptr<Library> library = std::make_unique<Library>();
    std::array<SlotMapInfo, (size_t) numSlots> slotMapInfo;
    std::array<InstrumentMap, (size_t) numSlots> slotInstrumentMaps;
    juce::ChangeBroadcaster mapInfoBroadcaster;
    void applyRecognition (int slot, const InstrumentRecognizer::Result&);

    // audio thread state
    MidiScheduler scheduler;
    std::array<juce::MidiBuffer, (size_t) numSlots + 1> slotMidi;   // last one: DAW MIDI out
    juce::MidiBuffer midiOutBuffer;
    std::atomic<bool> midiOutEnabledForAudio { false };
    std::atomic<int> midiOutChannelForAudio { 10 };
    MidiOutSettings midiOut;                 // message thread
    int midiOutNoteFor (const DrumLane*, int sourceNote) const;   // -1: not sent

    struct Audition { int slot = 0, note = 0, velocity = 0; };
    static constexpr int auditionCapacity = 64;
    juce::AbstractFifo auditionFifo { auditionCapacity };
    std::array<Audition, auditionCapacity> auditionQueue {};
    struct SoundingAudition { int slot = -1, note = 0, channel = 1, samplesLeft = 0; };
    std::array<SoundingAudition, auditionCapacity> soundingAuditions {};   // audio thread
    bool auditionEnabled = true;
    FillSettings fillSettings;
    juce::StringArray midiOutUnmatched;      // message thread
    Pattern withMidiOutNotes (const Pattern&);
    std::array<juce::AudioBuffer<float>, (size_t) numAuxOutputs> auxViews;
    std::array<juce::AudioBuffer<float>*, (size_t) numAuxOutputs> auxPointers {};
    std::array<HostedInstance*, (size_t) numSlots> lastInstance {};
    std::array<bool, (size_t) numSlots> wasEnabled {};
    juce::AudioBuffer<float> mainView;
    double currentSampleRate = 44100.0;
    juce::int64 fallbackSamplePosition = 0;
    int maxChunk = 512;

    std::array<std::atomic<int>, (size_t) numSlots> midiActivity {};
    std::atomic<bool> transportPlaying { false };
    std::atomic<double> transportPpq { 0.0 };

    CpuMeter cpuMeter;
    std::atomic<long long> nonFiniteBlocks { 0 };
    std::atomic<int> preparedBlockSize { 0 };
    std::atomic<double> preparedSampleRate { 0.0 };
    // message thread: what was last written to the session log
    double loggedSampleRate = 0.0;
    int loggedBlockSize = 0;
    long long loggedOverBudget = 0, loggedNonFinite = 0;
    juce::uint32 lastLoadLogMs = 0;

    std::shared_ptr<bool> alive = std::make_shared<bool> (true);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DrumInsertProcessor)
};

} // namespace di
