// Phase 5: the metal groove generator.

#include "generator/GrooveGenerator.h"
#include "generator/GeneratorController.h"
#include "plugin/PluginProcessor.h"
#include <map>
#include <set>
#include <algorithm>

using namespace di;

namespace
{
int countRole (const GeneratedGroove& g, DrumRole r, double from = 0.0, double to = 1.0e9)
{
    int n = 0;
    for (const auto& h : g.hits)
        if (h.role == r && h.start >= from - 1.0e-9 && h.start < to - 1.0e-9) ++n;
    return n;
}

int countCategory (const GeneratedGroove& g, DrumCategory c, double from, double to)
{
    int n = 0;
    for (const auto& h : g.hits)
        if (categoryOf (h.role) == c && h.start >= from - 1.0e-9 && h.start < to - 1.0e-9) ++n;
    return n;
}

juce::String fingerprint (const GeneratedGroove& g, double from, double to)
{
    juce::StringArray items;
    for (const auto& h : g.hits)
        if (h.start >= from - 1.0e-9 && h.start < to - 1.0e-9 && categoryOf (h.role) != DrumCategory::cymbal)
            items.add (toString (h.role) + "@" + juce::String (h.start - from, 4));
    items.sort (false);
    return items.joinIntoString (",");
}

bool isBlastType (BarType t)
{
    return t == BarType::traditionalBlast || t == BarType::hammerBlast || t == BarType::bombBlast || t == BarType::gravityBlast;
}
}

class GeneratorTests final : public juce::UnitTest
{
public:
    GeneratorTests() : juce::UnitTest ("Metal groove generator", "generator") {}

    void runTest() override
    {
        beginTest ("Deterministic: same seed, same groove; new seed, different groove");
        {
            GeneratorSettings s;
            s.style = MetalStyle::death;
            const auto a = GrooveGenerator::generate (s, 4, 4, 0, 8);
            const auto b = GrooveGenerator::generate (s, 4, 4, 0, 8);
            expect (fingerprint (a, 0, 32) == fingerprint (b, 0, 32));
            s.seed = 2;
            const auto c = GrooveGenerator::generate (s, 4, 4, 0, 8);
            expect (fingerprint (a, 0, 32) != fingerprint (c, 0, 32));
        }

        beginTest ("Every style, meter and extreme setting gives a valid groove");
        {
            const int meters[][2] = { { 4, 4 }, { 3, 4 }, { 5, 4 }, { 6, 8 }, { 7, 8 }, { 9, 8 }, { 11, 8 }, { 13, 8 }, { 15, 16 }, { 7, 4 } };
            int combos = 0, problems = 0;

            for (int st = 0; st < numMetalStyles; ++st)
                for (const auto& meter : meters)
                    for (double knob : { 0.0, 0.5, 1.0 })
                        for (int feel = 0; feel < 4; ++feel)
                        {
                            GeneratorSettings s;
                            s.style = (MetalStyle) st;
                            s.feel = (GrooveFeel) feel;
                            s.seed = 7 + st;
                            s.intensity = s.doubleBass = s.blasts = s.fills = s.complexity = knob;
                            s.ghostNotes = s.cymbalActivity = s.accents = s.variation = knob;
                            s.bpm = knob > 0.9 ? 240.0 : 120.0;

                            const auto g = GrooveGenerator::generate (s, meter[0], meter[1], 0, 8);
                            const auto barLen = meter[0] * 4.0 / meter[1];
                            ++combos;

                            bool ok = (int) g.bars.size() == 8 && countCategory (g, DrumCategory::kick, 0, 8 * barLen) > 0
                                      && countCategory (g, DrumCategory::snare, 0, 8 * barLen) + countCategory (g, DrumCategory::tom, 0, 8 * barLen) > 0;
                            for (const auto& h : g.hits)
                                ok = ok && h.start >= 0.0 && h.start < 8 * barLen && h.velocity >= 1 && h.velocity <= 127 && h.length > 0.0;
                            if (! ok)
                                ++problems;
                        }

            expectEquals (problems, 0, juce::String (combos) + " combinations checked");
        }

        beginTest ("Blasts knob: off means no blast beats, full means blast sections");
        {
            for (int st = 0; st < numMetalStyles; ++st)
            {
                GeneratorSettings s;
                s.style = (MetalStyle) st;
                s.blasts = 0.0;
                for (auto& bar : GrooveGenerator::plan (s, 4, 4, 0, 64))
                    expect (! isBlastType (bar.type), toString ((MetalStyle) st));
            }

            GeneratorSettings s;
            s.style = MetalStyle::black;
            s.blasts = 1.0;
            s.intensity = 1.0;
            s.feel = GrooveFeel::doubleTime;
            int blastBars = 0;
            for (auto& bar : GrooveGenerator::plan (s, 4, 4, 0, 32))
                blastBars += isBlastType (bar.type) ? 1 : 0;
            expectGreaterThan (blastBars, 16);
        }

        beginTest ("Blast beats have the right kick/snare density");
        {
            GeneratorSettings s;
            s.style = MetalStyle::black;
            s.blasts = 1.0; s.intensity = 0.7; s.fills = 0.0; s.ghostNotes = 0.0;
            s.feel = GrooveFeel::doubleTime;
            s.bpm = 180.0;
            const auto g = GrooveGenerator::generate (s, 4, 4, 0, 16);
            int checked = 0;
            for (size_t b = 0; b < g.bars.size(); ++b)
            {
                const double from = b * 4.0, to = from + 4.0;
                switch (g.bars[b].type)
                {
                    case BarType::traditionalBlast:
                        expectGreaterOrEqual (countRole (g, DrumRole::kick, from, to), 8);
                        expectGreaterOrEqual (countRole (g, DrumRole::snare, from, to), 8);
                        ++checked; break;
                    case BarType::bombBlast:
                        expectGreaterOrEqual (countRole (g, DrumRole::kick, from, to), 16);
                        expectGreaterOrEqual (countRole (g, DrumRole::snare, from, to), 8);
                        ++checked; break;
                    case BarType::hammerBlast:
                        expectGreaterOrEqual (countRole (g, DrumRole::kick, from, to), 8);
                        ++checked; break;
                    case BarType::gravityBlast:
                        expectGreaterOrEqual (countRole (g, DrumRole::snare, from, to), 16);
                        ++checked; break;
                    default: break;
                }
            }
            expectGreaterThan (checked, 0);
        }

        beginTest ("Double bass knob drives continuous double bass");
        {
            GeneratorSettings s;
            s.style = MetalStyle::power;
            s.doubleBass = 1.0; s.intensity = 0.9; s.fills = 0.0;
            const auto g = GrooveGenerator::generate (s, 4, 4, 0, 32);
            int dbBars = 0;
            for (size_t b = 0; b < g.bars.size(); ++b)
                if (g.bars[b].type == BarType::backbeatDoubleBass)
                {
                    expectGreaterOrEqual (countRole (g, DrumRole::kick, b * 4.0, b * 4.0 + 4.0), 16, "16ths or 16th triplets");
                    ++dbBars;
                }
            expectGreaterOrEqual (dbBars, 8);

            // At 0 no style may use double bass sections, and grooves get no double bass bursts.
            for (int st = 0; st < numMetalStyles; ++st)
            {
                s.style = (MetalStyle) st;
                s.doubleBass = 0.0;
                s.blasts = 0.0;
                const auto g0 = GrooveGenerator::generate (s, 4, 4, 0, 32);
                for (size_t b = 0; b < g0.bars.size(); ++b)
                {
                    const auto t = g0.bars[b].type;
                    expect (t != BarType::backbeatDoubleBass && t != BarType::gallop && t != BarType::bombBlast, toString (s.style));
                }
            }
        }

        beginTest ("Half-time feel puts the main snare on beat 3");
        {
            GeneratorSettings s;
            s.style = MetalStyle::deathcore;
            s.feel = GrooveFeel::halfTime;
            s.ghostNotes = 0.0; s.fills = 0.0; s.complexity = 0.0;
            const auto g = GrooveGenerator::generate (s, 4, 4, 0, 8);
            for (size_t b = 0; b < g.bars.size(); ++b)
            {
                const auto t = g.bars[b].type;
                expect (t == BarType::halfTimeGroove || t == BarType::breakdown || t == BarType::doomCrawl || t == BarType::djentPolyrhythm,
                        toString (t));
                expectEquals (countRole (g, DrumRole::snare, b * 4.0 + 2.0, b * 4.0 + 2.25), 1);
                expectEquals (countRole (g, DrumRole::snare, b * 4.0 + 1.0, b * 4.0 + 1.25), 0);
            }
        }

        beginTest ("Thrash skank beat: kick on the beat, snare on the off-beat");
        {
            GeneratorSettings s;
            s.style = MetalStyle::thrash;
            s.feel = GrooveFeel::doubleTime;
            s.blasts = 0.0; s.fills = 0.0;
            bool found = false;
            for (int seed = 1; seed < 20 && ! found; ++seed)
            {
                s.seed = seed;
                const auto g = GrooveGenerator::generate (s, 4, 4, 0, 4);
                for (size_t b = 0; b < g.bars.size(); ++b)
                    if (g.bars[b].type == BarType::skank)
                    {
                        found = true;
                        for (int beat = 0; beat < 4; ++beat)
                        {
                            expectEquals (countRole (g, DrumRole::kick, b * 4.0 + beat, b * 4.0 + beat + 0.01), 1);
                            expectEquals (countRole (g, DrumRole::snare, b * 4.0 + beat + 0.5, b * 4.0 + beat + 0.51), 1);
                        }
                    }
            }
            expect (found);
        }

        beginTest ("Fills at phrase ends, crashes at phrase starts");
        {
            GeneratorSettings s;
            s.style = MetalStyle::heavy;
            s.fills = 1.0;
            s.cymbal = CymbalChoice::automatic;
            const auto g = GrooveGenerator::generate (s, 4, 4, 0, 8);
            expect (g.bars[3].fill && g.bars[7].fill);
            expect (! g.bars[1].fill && ! g.bars[4].fill);
            expectEquals (g.bars[3].fillStartPpq, 0.0, "full-bar fill at maximum");
            expectGreaterThan (countCategory (g, DrumCategory::tom, 12.0, 16.0) + countRole (g, DrumRole::snare, 12.0, 16.0), 4);
            expectEquals (countRole (g, DrumRole::crash1, 0.0, 0.01), 1);
            expectEquals (countRole (g, DrumRole::crash1, 16.0, 16.01), 1);

            s.fills = 0.0;
            for (auto& bar : GrooveGenerator::plan (s, 4, 4, 0, 16))
                expect (! bar.fill);
        }

        beginTest ("Bars within a phrase vary (not copy-paste)");
        {
            GeneratorSettings s;
            s.style = MetalStyle::groove;
            s.variation = 0.9; s.complexity = 0.7; s.ghostNotes = 0.5;
            const auto g = GrooveGenerator::generate (s, 4, 4, 0, 16);
            std::set<juce::String> distinct;
            for (int b = 0; b < 16; ++b)
                distinct.insert (fingerprint (g, b * 4.0, b * 4.0 + 4.0));
            expectGreaterOrEqual ((int) distinct.size(), 8);
        }

        beginTest ("Odd meters: 7/8 bars stay 3.5 beats long and group as 3+2+2");
        {
            GeneratorSettings s;
            s.style = MetalStyle::heavy;
            s.fills = 0.0;
            const auto g = GrooveGenerator::generate (s, 7, 8, 0, 4);
            expectWithinAbsoluteError (g.barLength, 3.5, 1.0e-9);
            for (const auto& h : g.hits)
                expect (h.start < 4 * 3.5);
            // Backbeat on the second group (3 eighths in = 1.5 beats) for heavy (no rotation).
            for (size_t b = 0; b < g.bars.size(); ++b)
                if (g.bars[b].type == BarType::backbeat || g.bars[b].type == BarType::backbeatDoubleBass)
                    expectEquals (countRole (g, DrumRole::snare, b * 3.5 + 1.5, b * 3.5 + 1.51), 1);
        }

        beginTest ("Generating a bar range reproduces the same bars as a whole-loop generation");
        {
            GeneratorSettings s;
            s.style = MetalStyle::technicalDeath;
            const auto whole = GrooveGenerator::generate (s, 4, 4, 0, 8);
            const auto part = GrooveGenerator::generate (s, 4, 4, 4, 4);
            GeneratedGroove shifted = part;
            for (auto& h : shifted.hits) h.start += 16.0;
            expect (fingerprint (whole, 16.0, 32.0) == fingerprint (shifted, 16.0, 32.0));
        }

        beginTest ("Writing into the document: parts and ranges are respected");
        {
            auto map = DrumMap::generalMidiKit();
            DrumDocument doc;
            doc.setLength (32.0);
            GeneratorSettings s;
            s.style = MetalStyle::metalcore;

            writeGroove (doc, map, GrooveGenerator::generate (s, 4, 4, 0, 8), 0, 8, parts::all, 0);
            const auto before = doc;
            auto kickNotes = [&] (const DrumDocument& d)
            {
                juce::StringArray k;
                for (const auto& n : d.getNotes())
                    if (map.findLane (n.lane)->role == DrumRole::kick) k.add (juce::String (n.start));
                return k.joinIntoString (",");
            };
            auto otherNotes = [&] (const DrumDocument& d)
            {
                juce::StringArray k;
                for (const auto& n : d.getNotes())
                    if (map.findLane (n.lane)->role != DrumRole::kick) k.add (juce::String (n.lane) + "@" + juce::String (n.start));
                return k.joinIntoString (",");
            };

            s.seed = 99;
            writeGroove (doc, map, GrooveGenerator::generate (s, 4, 4, 0, 8, parts::kick), 0, 8, parts::kick, 0);
            expect (kickNotes (doc) != kickNotes (before), "kick changed");
            expect (otherNotes (doc) == otherNotes (before), "everything else kept");

            const auto beforeRange = doc;
            writeGroove (doc, map, GrooveGenerator::generate (s, 4, 4, 2, 2), 2, 2, parts::all, 0);
            auto outside = [&] (const DrumDocument& d)
            {
                juce::StringArray k;
                for (const auto& n : d.getNotes())
                    if (n.start < 8.0 || n.start >= 16.0) k.add (juce::String (n.lane) + "@" + juce::String (n.start) + "v" + juce::String (n.velocity));
                return k.joinIntoString (",");
            };
            expect (outside (doc) == outside (beforeRange), "bars outside 3-4 untouched");
        }

        beginTest ("Missing kit pieces get lanes on the target slot");
        {
            DrumMap map;  // empty
            DrumDocument doc;
            GeneratorSettings s;
            writeGroove (doc, map, GrooveGenerator::generate (s, 4, 4, 0, 4), 0, 4, parts::all, 3);
            expectGreaterThan (map.getNumLanes(), 2);
            for (const auto& l : map.getLanes())
                expectEquals (l.slot, 3);
            expectGreaterThan ((int) doc.getNotes().size(), 20);
        }
    }
};

//==============================================================================
class GeneratorControllerTests final : public juce::UnitTest
{
public:
    GeneratorControllerTests() : juce::UnitTest ("Generator controls and live regeneration", "generator") {}

    void runTest() override
    {
        DrumInsertProcessor proc;
        auto& gen = proc.getGenerator();
        auto& model = proc.getEditorModel();
        auto& params = proc.getParameters();

        auto setParam = [&] (const char* id, float value)
        {
            auto* p = params.getParameter (id);
            p->setValueNotifyingHost (p->convertTo0to1 (value));
        };

        beginTest ("Generate writes into the editor and the engine as one undo step");
        {
            gen.generate();
            expectGreaterThan ((int) model.getDocument().getNotes().size(), 40);
            expectEquals ((int) proc.getPattern().getNotes().size(), (int) model.getDocument().getNotes().size());
            expectEquals ((int) gen.getLastPlan().size(), model.getDocument().getNumBars());
            model.undo();
            expectEquals ((int) model.getDocument().getNotes().size(), 0);
            model.redo();
        }

        beginTest ("Knob values reach the generator");
        {
            setParam ("gen_style", 6.0f);       // Black
            setParam ("gen_intensity", 100.0f);
            setParam ("gen_blasts", 0.0f);
            const auto s = gen.currentSettings();
            expect (s.style == MetalStyle::black);
            expectWithinAbsoluteError (s.intensity, 1.0, 1.0e-6);
            expectWithinAbsoluteError (s.blasts, 0.0, 1.0e-6);
        }

        beginTest ("Live: turning a knob regenerates immediately; the gesture is one undo step");
        {
            gen.generate();
            const auto steps = model.getUndoDescription();
            const auto before = model.copyDocument();

            setParam ("gen_live", 1.0f);
            for (float v = 10.0f; v <= 100.0f; v += 10.0f)
            {
                setParam ("gen_doublebass", v);
                gen.flushLiveUpdates (false);
            }
            gen.flushLiveUpdates (true);

            expect (! (model.getDocument() == before), "groove changed live");
            expectEquals (model.getUndoDescription(), juce::String ("Live generator"));
            model.undo();
            expect (model.getDocument() == before || model.getUndoDescription() == steps);
            setParam ("gen_live", 0.0f);
        }

        beginTest ("Without Live, knobs do not touch the notes");
        {
            const auto before = model.copyDocument();
            setParam ("gen_fills", 3.0f);
            gen.flushLiveUpdates();
            expect (model.getDocument() == before);
        }

        beginTest ("Seed, range and slot are saved with the project; restoring does not regenerate");
        {
            gen.setSeed (4242);
            gen.setRange (2, 2);
            gen.setTargetSlot (1);
            setParam ("gen_live", 1.0f);
            juce::MemoryBlock state;
            proc.getStateInformation (state);

            DrumInsertProcessor other;
            other.setStateInformation (state.getData(), (int) state.getSize());
            other.getGenerator().flushLiveUpdates();
            expectEquals (other.getGenerator().getSeed(), 4242);
            expectEquals (other.getGenerator().getRangeFirstBar(), 2);
            expectEquals (other.getGenerator().getRangeNumBars(), 2);
            expectEquals (other.getGenerator().getTargetSlot(), 1);
            expect (other.getEditorModel().getDocument() == model.getDocument(), "saved notes are kept exactly");
            setParam ("gen_live", 0.0f);
        }

        beginTest ("Regenerating one part keeps the others");
        {
            gen.setRange (0, 0);
            gen.generate();
            auto notesOf = [&] (int partMask)
            {
                juce::StringArray k;
                for (const auto& n : model.getDocument().getNotes())
                    if (auto* l = model.getMap().findLane (n.lane); l != nullptr && (partOf (l->role) & partMask) != 0)
                        k.add (juce::String (n.lane) + "@" + juce::String (n.start) + "v" + juce::String (n.velocity));
                return k.joinIntoString (",");
            };
            const auto snareBefore = notesOf (parts::snare);
            const auto kickBefore = notesOf (parts::kick);
            gen.newVariation (parts::cymbals);
            expectEquals (notesOf (parts::snare), snareBefore);
            expectEquals (notesOf (parts::kick), kickBefore);
        }
    }
};

//==============================================================================
class BarSubdivisionTests final : public juce::UnitTest
{
public:
    BarSubdivisionTests() : juce::UnitTest ("Note value per bar", "subdivisions") {}

    /** Distinct start positions in a bar, relative to its start. */
    static std::vector<double> onsets (const GeneratedGroove& g, int bar, int roleMask = parts::all)
    {
        std::vector<double> v;
        const auto from = bar * g.barLength;
        for (const auto& h : g.hits)
            if ((partOf (h.role) & roleMask) != 0 && h.start >= from - 1.0e-9 && h.start < from + g.barLength - 1.0e-9)
                v.push_back (h.start - from);
        std::sort (v.begin(), v.end());
        v.erase (std::unique (v.begin(), v.end(), [] (double a, double b) { return std::abs (a - b) < 1.0e-9; }), v.end());
        return v;
    }

    static GeneratorSettings all (BarSubdivision v)
    {
        GeneratorSettings s;
        s.barSubdivisions.assign (16, v);
        return s;
    }

    void runTest() override
    {
        using S = BarSubdivision;

        beginTest ("Notes per 4/4 bar match standard notation");
        {
            const std::pair<S, int> expected[] = {
                { S::whole, 1 }, { S::half, 2 }, { S::quarter, 4 }, { S::eighth, 8 }, { S::sixteenth, 16 }, { S::thirtySecond, 32 },
                { S::halfTriplet, 3 }, { S::quarterTriplet, 6 }, { S::eighthTriplet, 12 }, { S::sixteenthTriplet, 24 },
                { S::quintuplet, 20 }, { S::septuplet, 28 }, { S::dottedQuarter, 3 }, { S::dottedEighth, 6 } };
            expectEquals ((int) std::size (expected), numBarSubdivisions - 1);

            for (const auto& [value, count] : expected)
                for (int style = 0; style < numMetalStyles; ++style)
                    for (int seed = 1; seed <= 3; ++seed)
                    {
                        auto s = all (value);
                        s.style = (MetalStyle) style;
                        s.seed = seed;
                        const auto g = GrooveGenerator::generate (s, 4, 4, 0, 4);
                        for (int bar = 0; bar < 4; ++bar)
                        {
                            const auto on = onsets (g, bar);
                            expectEquals ((int) on.size(), count, toString (value) + ", " + metalStyleNames()[style]);
                            for (size_t k = 0; k < on.size(); ++k)
                                expectWithinAbsoluteError (on[k], (double) k * noteLength (value), 1.0e-9);
                        }
                    }
        }

        beginTest ("Every meter, extreme knob and voice: on the grid, inside the bar, no doubled hits");
        {
            int offGrid = 0, outside = 0, doubled = 0, incomplete = 0;
            for (int v = 1; v < numBarSubdivisions; ++v)
                for (auto meter : { std::pair<int, int> { 3, 4 }, { 5, 4 }, { 6, 8 }, { 7, 8 }, { 11, 8 }, { 15, 16 } })
                    for (double knob : { 0.0, 1.0 })
                        for (int voice = 0; voice <= 4; ++voice)
                        {
                            auto s = all ((S) v);
                            s.style = (MetalStyle) (v % numMetalStyles);
                            s.intensity = s.doubleBass = s.blasts = s.fills = s.complexity = s.ghostNotes = s.cymbalActivity = s.variation = knob;
                            s.subdivisionVoice = (SubdivisionVoice) voice;
                            const auto g = GrooveGenerator::generate (s, meter.first, meter.second, 0, 4);
                            const auto d = noteLength ((S) v);
                            std::set<std::pair<int, long long>> seen;
                            for (const auto& h : g.hits)
                            {
                                if (h.start < -1.0e-9 || h.start >= 4 * g.barLength - 1.0e-9) ++outside;
                                const auto inBar = h.start - std::floor (h.start / g.barLength + 1.0e-9) * g.barLength;
                                if (std::abs (inBar / d - std::round (inBar / d)) > 1.0e-6) ++offGrid;
                                if (! seen.insert ({ (int) h.role, std::llround (h.start * 1.0e6) }).second) ++doubled;
                            }
                            for (int bar = 0; bar < 4; ++bar)
                                if ((int) onsets (g, bar).size() != (int) std::ceil (g.barLength / d - 1.0e-6)) ++incomplete;
                        }
            expectEquals (offGrid, 0);
            expectEquals (outside, 0);
            expectEquals (doubled, 0);
            expectEquals (incomplete, 0);
        }

        beginTest ("Each bar has its own value; Auto bars are exactly what they were before");
        {
            GeneratorSettings s;
            s.style = MetalStyle::black;
            s.fills = 0.0;
            const auto plain = GrooveGenerator::generate (s, 4, 4, 0, 4);
            s.barSubdivisions = { S::automatic, S::eighthTriplet, S::automatic, S::quintuplet };
            const auto g = GrooveGenerator::generate (s, 4, 4, 0, 4);
            expectEquals (fingerprint (g, 0, 4), fingerprint (plain, 0, 4));
            expectEquals ((int) onsets (g, 1).size(), 12);
            expectEquals (fingerprint (g, 8, 12), fingerprint (plain, 8, 12));
            expectEquals ((int) onsets (g, 3).size(), 20);
            expect (g.bars[1].subdivision == S::eighthTriplet && g.bars[2].subdivision == S::automatic);

            // Bars are counted from the loop start, also when only a range is generated.
            const auto part = GrooveGenerator::generate (s, 4, 4, 3, 1);
            expectEquals ((int) onsets (part, 0).size(), 20);
        }

        beginTest ("Played by: that voice plays every note; the backbeat stays");
        {
            auto s = all (S::sixteenth);
            s.style = MetalStyle::heavy;
            s.blasts = s.fills = 0.0;
            s.feel = GrooveFeel::normal;
            const std::pair<SubdivisionVoice, int> voices[] = { { SubdivisionVoice::kick, parts::kick },
                { SubdivisionVoice::cymbals, parts::cymbals }, { SubdivisionVoice::snare, parts::snare },
                { SubdivisionVoice::kickAndCymbals, parts::kick }, { SubdivisionVoice::kickAndCymbals, parts::cymbals } };
            for (const auto& [voice, mask] : voices)
            {
                s.subdivisionVoice = voice;
                const auto g = GrooveGenerator::generate (s, 4, 4, 0, 1);
                expectEquals ((int) onsets (g, 0, mask).size(), 16);
                expect (countRole (g, DrumRole::snare, 1.0, 1.1) == 1 && countRole (g, DrumRole::snare, 3.0, 3.1) == 1, "snare on 2 and 4");
            }
            s.subdivisionVoice = SubdivisionVoice::automatic;
            s.doubleBass = 0.0;
            expectLessThan ((int) onsets (GrooveGenerator::generate (s, 4, 4, 0, 1), 0, parts::kick).size(), 16,
                            "Double bass knob at 0 still means no double bass");
        }

        beginTest ("Controller: Live applies a change at once, otherwise it waits for Generate; saved in projects and presets");
        {
            DrumInsertProcessor proc;
            auto& gen = proc.getGenerator();
            auto& doc = proc.getEditorModel();
            gen.generate();
            const auto before = doc.copyDocument();
            gen.setBarSubdivision (1, S::eighthTriplet);
            gen.flushLiveUpdates();
            expect (doc.getDocument() == before, "Live off: notes untouched");

            proc.getParameters().getParameter ("gen_live")->setValueNotifyingHost (1.0f);
            gen.setBarSubdivision (1, S::septuplet);
            gen.flushLiveUpdates();
            std::set<long long> starts;
            for (const auto& n : doc.getDocument().getNotes())
                if (n.start >= 4.0 - 1.0e-9 && n.start < 8.0 - 1.0e-9)
                    starts.insert (std::llround (n.start * 1.0e6));
            expectEquals ((int) starts.size(), 28, "bar 2 is septuplets in the editor");
            doc.undo();
            expect (doc.getDocument() == before, "one undo step");

            juce::MemoryBlock state;
            proc.getStateInformation (state);
            DrumInsertProcessor other;
            other.setStateInformation (state.getData(), (int) state.getSize());
            expect (other.getGenerator().getBarSubdivision (1) == S::septuplet);
            expect (other.getGenerator().getBarSubdivision (0) == S::automatic);
            other.getGenerator().flushLiveUpdates();
            expect (other.getEditorModel().getDocument() == doc.getDocument(), "opening a project never regenerates");

            gen.setAllBarSubdivisions (S::quarter);
            expect (gen.getBarSubdivision (0) == S::quarter && gen.getBarSubdivision (200) == S::quarter);
            gen.setBarSubdivisionsText ("3,99,-1,x,14");
            expect (gen.getBarSubdivision (0) == S::quarter && gen.getBarSubdivision (1) == S::automatic
                    && gen.getBarSubdivision (2) == S::automatic && gen.getBarSubdivision (4) == S::dottedEighth, "bad saved values fall back to Auto");
        }
    }
};

static BarSubdivisionTests barSubdivisionTests;
static GeneratorTests generatorTests;
static GeneratorControllerTests generatorControllerTests;
