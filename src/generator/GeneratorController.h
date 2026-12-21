#pragma once

#include "GrooveGenerator.h"
#include "../editor/EditorModel.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace di
{

/*  Connects the generator to the plugin: its controls are DAW-automatable parameters, and
    results are written into the editor document (so everything stays editable).

    With "Live" on, moving any generator control regenerates the groove while the DAW
    keeps playing. The changes are heard at once; a whole knob gesture becomes a single
    undo step once the control has been still for a moment. Live regeneration rewrites
    the generated range, replacing hand edits there (the UI says so). */
class GeneratorController : private juce::Timer,
                            private juce::AudioProcessorValueTreeState::Listener,
                            public juce::ChangeBroadcaster
{
public:
    GeneratorController (juce::AudioProcessorValueTreeState&, EditorModel&, std::function<double()> currentBpm);
    ~GeneratorController() override;

    static void addParameters (juce::AudioProcessorValueTreeState::ParameterLayout&);
    static juce::StringArray knobParameterIds();

    GeneratorSettings currentSettings() const;

    /** Message thread. Writes a new groove (or just some parts of it) as one undo step. */
    void generate (int partsMask = parts::all, const juce::String& undoName = "Generate groove");
    void newVariation (int partsMask = parts::all);   // new seed, then generate

    int getSeed() const noexcept { return seed; }
    void setSeed (int s) { seed = juce::jmax (1, s); sendChangeMessage(); }

    /** Bars to generate into: firstBar from 0; numBars 0 = the whole loop. */
    void setRange (int firstBar, int numBars);
    int getRangeFirstBar() const noexcept { return rangeFirstBar; }
    int getRangeNumBars() const noexcept { return rangeNumBars; }

    /** Which slot's lanes receive the generated notes (when several slots have a kit piece). */
    void setTargetSlot (int slot) { targetSlot = juce::jmax (0, slot); sendChangeMessage(); }
    int getTargetSlot() const noexcept { return targetSlot; }

    /** Note value each bar is built on (bar counted from the start of the loop). Changing it
        regenerates at once when Live is on; otherwise it applies at the next Generate. */
    BarSubdivision getBarSubdivision (int bar) const;
    void setBarSubdivision (int bar, BarSubdivision);
    void setAllBarSubdivisions (BarSubdivision);
    juce::String getBarSubdivisionsText() const;            // compact form for projects and presets
    void setBarSubdivisionsText (const juce::String&);
    static constexpr int maxSubdivisionBars = 256;

    const std::vector<BarPlan>& getLastPlan() const noexcept { return lastPlan; }
    int getLastFirstBar() const noexcept { return lastFirstBar; }

    bool isLive() const;

    juce::ValueTree toValueTree() const;
    void restore (const juce::ValueTree&);

    /** For tests: run pending live work now (normally done on a timer). With `endGesture`
        the live gesture is closed as one undo step (normally after the knob rests). */
    void flushLiveUpdates (bool endGesture = true);

private:
    void parameterChanged (const juce::String&, float) override;
    void timerCallback() override;
    void regenerateLive();
    std::pair<int, int> resolveRange (const DrumDocument&) const;

    juce::AudioProcessorValueTreeState& params;
    EditorModel& model;
    std::function<double()> bpm;

    int seed = 1;
    int rangeFirstBar = 0, rangeNumBars = 0;
    int targetSlot = 0;
    std::vector<BarSubdivision> barSubdivisions;
    std::vector<BarPlan> lastPlan;
    int lastFirstBar = 0;

    std::atomic<bool> liveDirty { false };
    bool gestureActive = false;
    DrumDocument gestureDoc;
    DrumMap gestureMap;
    juce::uint32 lastLiveChange = 0;
    juce::uint32 suppressLiveUntil = 0;
};

} // namespace di
