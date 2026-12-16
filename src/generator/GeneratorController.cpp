#include "GeneratorController.h"

namespace di
{

namespace
{
    const char* knobIds[] = { "gen_intensity", "gen_doublebass", "gen_blasts",
                              "gen_fills", "gen_complexity", "gen_ghosts",
                              "gen_cymbals", "gen_accents", "gen_variation" };
    const char* knobNames[] = { "Intensity", "Double Bass", "Blasts",
                                "Fills", "Complexity", "Ghost Notes",
                                "Cymbals", "Accents", "Variation" };
    const float knobDefaults[] = { 60, 50, 40, 50, 40, 30, 50, 60, 50 };
    const char* choiceIds[] = { "gen_style", "gen_feel", "gen_cymbal", "gen_phrase" };

    constexpr int liveDebounceMs = 60;
    constexpr int liveCommitMs = 700;
}

juce::StringArray GeneratorController::knobParameterIds()
{
    return juce::StringArray (knobIds, (int) std::size (knobIds));
}

void GeneratorController::addParameters (juce::AudioProcessorValueTreeState::ParameterLayout& layout)
{
    auto group = std::make_unique<juce::AudioProcessorParameterGroup> ("generator", "Generator", "|");

    group->addChild (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "gen_style", 1 }, "Gen Style", metalStyleNames(), 0));
    group->addChild (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "gen_feel", 1 }, "Gen Feel",
                                                                    juce::StringArray { "Auto", "Normal", "Half-time", "Double-time" }, 0));
    group->addChild (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "gen_cymbal", 1 }, "Gen Main Cymbal",
                                                                    juce::StringArray { "Auto", "Hi-hat", "Ride", "China", "Crash" }, 0));
    group->addChild (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "gen_phrase", 1 }, "Gen Phrase",
                                                                    juce::StringArray { "2 bars", "4 bars", "8 bars" }, 1));

    for (size_t i = 0; i < std::size (knobIds); ++i)
        group->addChild (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { knobIds[i], 1 }, juce::String ("Gen ") + knobNames[i],
            juce::NormalisableRange<float> (0.0f, 100.0f, 1.0f), knobDefaults[i],
            juce::AudioParameterFloatAttributes().withLabel ("%")));

    group->addChild (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "gen_live", 1 }, "Gen Live", false));
    layout.add (std::move (group));
}

GeneratorController::GeneratorController (juce::AudioProcessorValueTreeState& p, EditorModel& m, std::function<double()> b)
    : params (p), model (m), bpm (std::move (b))
{
    for (auto* id : knobIds)   params.addParameterListener (id, this);
    for (auto* id : choiceIds) params.addParameterListener (id, this);
    startTimer (30);
}

GeneratorController::~GeneratorController()
{
    for (auto* id : knobIds)   params.removeParameterListener (id, this);
    for (auto* id : choiceIds) params.removeParameterListener (id, this);
}

GeneratorSettings GeneratorController::currentSettings() const
{
    auto value = [this] (const char* id) { return (double) params.getRawParameterValue (id)->load(); };

    GeneratorSettings s;
    s.style = (MetalStyle) juce::jlimit (0, numMetalStyles - 1, (int) value ("gen_style"));
    s.feel = (GrooveFeel) juce::jlimit (0, 3, (int) value ("gen_feel"));
    s.cymbal = (CymbalChoice) juce::jlimit (0, 4, (int) value ("gen_cymbal"));
    const int phraseIndex = juce::jlimit (0, 2, (int) value ("gen_phrase"));
    s.phraseBars = phraseIndex == 0 ? 2 : (phraseIndex == 1 ? 4 : 8);
    s.seed = seed;
    s.bpm = bpm ? bpm() : 160.0;

    s.intensity = value ("gen_intensity") / 100.0;
    s.doubleBass = value ("gen_doublebass") / 100.0;
    s.blasts = value ("gen_blasts") / 100.0;
    s.fills = value ("gen_fills") / 100.0;
    s.complexity = value ("gen_complexity") / 100.0;
    s.ghostNotes = value ("gen_ghosts") / 100.0;
    s.cymbalActivity = value ("gen_cymbals") / 100.0;
    s.accents = value ("gen_accents") / 100.0;
    s.variation = value ("gen_variation") / 100.0;
    return s;
}

bool GeneratorController::isLive() const
{
    return params.getRawParameterValue ("gen_live")->load() > 0.5f;
}

void GeneratorController::setRange (int firstBar, int numBars)
{
    rangeFirstBar = juce::jmax (0, firstBar);
    rangeNumBars = juce::jmax (0, numBars);
    sendChangeMessage();
}

std::pair<int, int> GeneratorController::resolveRange (const DrumDocument& doc) const
{
    const auto bars = doc.getNumBars();
    if (rangeNumBars <= 0)
        return { 0, bars };

    const auto first = juce::jlimit (0, juce::jmax (0, bars - 1), rangeFirstBar);
    return { first, juce::jmax (1, juce::jmin (rangeNumBars, 256)) };
}

void GeneratorController::generate (int partsMask, const juce::String& undoName)
{
    const auto settings = currentSettings();

    model.perform (undoName, [&] (DrumDocument& d, DrumMap& m)
    {
        const auto [first, count] = resolveRange (d);
        const auto groove = GrooveGenerator::generate (settings, d.getNumerator(), d.getDenominator(), first, count, partsMask);
        writeGroove (d, m, groove, first, count, partsMask, targetSlot);
        lastPlan = groove.bars;
        lastFirstBar = first;
    });

    model.clearSelection();
    sendChangeMessage();
}

void GeneratorController::newVariation (int partsMask)
{
    seed = (int) ((juce::uint32) seed * 1103515245u + 12345u) % 1000000 + 1;
    generate (partsMask, "New variation");
}

void GeneratorController::parameterChanged (const juce::String&, float)
{
    // May arrive on the audio thread (automation): only raise a flag.
    liveDirty = true;
}

void GeneratorController::timerCallback()
{
    const auto now = juce::Time::getMillisecondCounter();

    if (now < suppressLiveUntil)
        liveDirty = false;

    if (liveDirty.exchange (false))
    {
        if (isLive())
        {
            regenerateLive();
            lastLiveChange = now;
        }
        sendChangeMessage();
    }
    else if (gestureActive && now - lastLiveChange > (juce::uint32) liveCommitMs)
    {
        model.commitGesture ("Live generator", gestureDoc, gestureMap);
        gestureActive = false;
    }

    juce::ignoreUnused (liveDebounceMs);
}

void GeneratorController::regenerateLive()
{
    if (! gestureActive)
    {
        gestureDoc = model.copyDocument();
        gestureMap = model.copyMap();
        gestureActive = true;
    }

    auto doc = gestureDoc;   // always rebuild from the state before the gesture
    auto map = gestureMap;
    const auto settings = currentSettings();
    const auto [first, count] = resolveRange (doc);
    const auto groove = GrooveGenerator::generate (settings, doc.getNumerator(), doc.getDenominator(), first, count, parts::all);
    writeGroove (doc, map, groove, first, count, parts::all, targetSlot);
    lastPlan = groove.bars;
    lastFirstBar = first;
    model.preview (doc, map);
}

void GeneratorController::flushLiveUpdates (bool endGesture)
{
    if (liveDirty.exchange (false) && isLive())
        regenerateLive();

    if (endGesture && gestureActive)
    {
        model.commitGesture ("Live generator", gestureDoc, gestureMap);
        gestureActive = false;
    }
}

juce::ValueTree GeneratorController::toValueTree() const
{
    juce::ValueTree t ("GENERATOR");
    t.setProperty ("seed", seed, nullptr);
    t.setProperty ("firstBar", rangeFirstBar, nullptr);
    t.setProperty ("numBars", rangeNumBars, nullptr);
    t.setProperty ("slot", targetSlot, nullptr);
    return t;
}

void GeneratorController::restore (const juce::ValueTree& t)
{
    if (! t.hasType ("GENERATOR"))
        return;
    seed = juce::jmax (1, (int) t.getProperty ("seed", 1));
    rangeFirstBar = juce::jmax (0, (int) t.getProperty ("firstBar", 0));
    rangeNumBars = juce::jmax (0, (int) t.getProperty ("numBars", 0));
    targetSlot = juce::jmax (0, (int) t.getProperty ("slot", 0));
    // Restoring a project sets every parameter; that must not regenerate over the saved notes.
    liveDirty = false;
    suppressLiveUntil = juce::Time::getMillisecondCounter() + 500;
    sendChangeMessage();
}

} // namespace di
