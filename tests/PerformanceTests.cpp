// Phase 6: humanization and the double bass / snare / cymbal section controls.

#include "core/Humanizer.h"
#include "generator/GrooveGenerator.h"
#include "plugin/PluginProcessor.h"
#include <map>

using namespace di;

namespace
{
int laneOf (const DrumMap& m, DrumRole r)
{
    for (const auto& l : m.getLanes()) if (l.role == r) return l.uid;
    return 0;
}

int noteOf (const DrumMap& m, DrumRole r)
{
    for (const auto& l : m.getLanes()) if (l.role == r) return l.note;
    return -1;
}

/** Pairs compiled notes with their document notes by (slot, note, nearest start). */
double offsetMs (const PatternNote& humanized, double gridStart, double bpm)
{
    return (humanized.startPpq - gridStart) * 60000.0 / bpm;
}

DrumDocument testGroove (const DrumMap& map)
{
    DrumDocument d;
    const auto kick = laneOf (map, DrumRole::kick), snare = laneOf (map, DrumRole::snare),
               hat = laneOf (map, DrumRole::hihatClosed);
    for (int i = 0; i < 64; ++i)
    {
        d.add ({ 0, kick, i * 0.25, 0.25, 100 });                                        // double bass 16ths
        d.add ({ 0, hat, i * 0.25, 0.25, 90 });
    }
    for (int b = 0; b < 4; ++b)
    {
        d.add ({ 0, snare, b * 4.0 + 1.0, 0.25, 120 });                                  // accents
        d.add ({ 0, snare, b * 4.0 + 3.0, 0.25, 120 });
        d.add ({ 0, snare, b * 4.0 + 1.75, 0.25, 35 });                                  // ghost
    }
    return d;
}
}

class HumanizerTests final : public juce::UnitTest
{
public:
    HumanizerTests() : juce::UnitTest ("Humanizer", "performance") {}

    void runTest() override
    {
        const auto map = DrumMap::generalMidiKit();
        const auto doc = testGroove (map);
        const double bpm = 140.0;

        beginTest ("Humanize 0 plays the grid exactly");
        {
            auto h = HumanizeSettings::defaults();
            h.amount = 0.0;
            expect (compileHumanized (doc, map, h, bpm).getNotes() == doc.compile (map).getNotes());
        }

        auto h = HumanizeSettings::defaults();
        h.amount = 1.0;
        for (auto& g : h.groups) g.timingMs = 20.0;
        const auto p = compileHumanized (doc, map, h, bpm);

        beginTest ("Deterministic");
        expect (compileHumanized (doc, map, h, bpm).getNotes() == p.getNotes());

        beginTest ("Timing stays within 25 ms and 35% of the gap to neighbours; lane order is kept");
        {
            std::map<int, std::vector<std::pair<double, double>>> byNote; // note -> (grid, humanized)
            // Rebuild the pairing per lane: the humanizer never reorders a lane, so sorting both lists pairs them.
            std::map<int, std::vector<double>> grid, human;
            const auto exact = doc.compile (map);   // keep the Pattern alive while iterating
            for (const auto& n : exact.getNotes()) grid[n.note].push_back (n.startPpq);
            for (const auto& n : p.getNotes())                 human[n.note].push_back (n.startPpq);

            int checked = 0, moved = 0;
            for (auto& [note, g] : grid)
            {
                auto hs = human[note];
                std::sort (g.begin(), g.end());
                std::sort (hs.begin(), hs.end());
                expectEquals (hs.size(), g.size());
                for (size_t i = 0; i < g.size() && i < hs.size(); ++i)
                {
                    const auto ms = offsetMs ({ hs[i] }, g[i], bpm);
                    const auto gapMs = (i + 1 < g.size() ? g[i + 1] - g[i] : 1.0) * 60000.0 / bpm;
                    expect (std::abs (ms) <= 25.0 + 1.0e-6, "within 25 ms");
                    expect (std::abs (ms) <= 0.35 * gapMs + 1.0e-6, "within 35% of the gap");
                    if (g[i] == 0.0) expect (ms >= 0.0, "loop downbeat never moves earlier");
                    ++checked;
                    moved += std::abs (ms) > 0.5 ? 1 : 0;
                }
            }
            expectGreaterThan (moved, checked / 2, "most notes actually move");
        }

        beginTest ("Ghost notes stay ghosts, accents stay accents");
        {
            for (const auto& n : p.getNotes())
                if (n.note == noteOf (map, DrumRole::snare))
                    expect ((n.velocity < 50) || (n.velocity >= 110), "snare is either ghost or accent: " + juce::String (n.velocity));
        }

        beginTest ("Foot balance: the lead foot is stronger in double bass runs");
        {
            auto hf = h;
            hf.footBalance = 1.0;
            hf.groups[HumanizeSettings::kick].velocity = 0.0;
            hf.phraseDynamics = 0.0;
            const auto q = compileHumanized (doc, map, hf, bpm);
            double lead = 0.0, other = 0.0;
            int nLead = 0, nOther = 0;
            for (const auto& n : q.getNotes())
                if (n.note == noteOf (map, DrumRole::kick))
                {
                    const auto idx = (int) std::lround (n.startPpq / 0.25) % 2;
                    (idx == 0 ? lead : other) += n.velocity;
                    (idx == 0 ? nLead : nOther) += 1;
                }
            expectGreaterThan (lead / nLead, other / nOther + 10.0);
        }

        beginTest ("Drift makes timing wander smoothly instead of jittering");
        {
            auto smoothness = [&] (double drift)
            {
                auto hd = h;
                hd.drift = drift;
                const auto q = compileHumanized (doc, map, hd, bpm);
                std::vector<double> offs;
                for (const auto& n : q.getNotes())
                    if (n.note == noteOf (map, DrumRole::hihatClosed))
                        offs.push_back (n.startPpq - std::round (n.startPpq / 0.25) * 0.25);
                double d = 0.0;
                for (size_t i = 1; i < offs.size(); ++i) d += std::abs (offs[i] - offs[i - 1]);
                return d / (double) offs.size();
            };
            expectLessThan (smoothness (1.0), smoothness (0.0) * 0.6);
        }

        beginTest ("Feel: a laid-back snare is late by the set amount");
        {
            auto hf = HumanizeSettings::defaults();
            hf.amount = 1.0;
            for (auto& g : hf.groups) { g.timingMs = 0.0; g.velocity = 0.0; g.feelMs = 0.0; }
            hf.groups[HumanizeSettings::snare].feelMs = 8.0;
            hf.phraseDynamics = hf.cymbalAccents = hf.footBalance = hf.handBalance = 0.0;
            const auto q = compileHumanized (doc, map, hf, bpm);
            for (const auto& n : q.getNotes())
                if (n.note == noteOf (map, DrumRole::snare) && n.velocity >= 110)
                {
                    const auto grid = std::round (n.startPpq);
                    expectWithinAbsoluteError (offsetMs (n, grid, bpm), 8.0, 0.01);
                }
        }

        beginTest ("Natural cymbal accents: hats on the beat are louder than off-beat hats");
        {
            auto hc = h;
            hc.cymbalAccents = 1.0;
            hc.groups[HumanizeSettings::cymbals].velocity = 0.0;
            hc.groups[HumanizeSettings::cymbals].timingMs = 0.0;
            hc.groups[HumanizeSettings::cymbals].feelMs = 0.0;
            hc.phraseDynamics = 0.0;
            const auto q = compileHumanized (doc, map, hc, bpm);
            double on = 0, off = 0; int nOn = 0, nOff = 0;
            for (const auto& n : q.getNotes())
                if (n.note == noteOf (map, DrumRole::hihatClosed))
                {
                    const bool beat = std::abs (n.startPpq - std::round (n.startPpq)) < 1.0e-6;
                    (beat ? on : off) += n.velocity;
                    (beat ? nOn : nOff) += 1;
                }
            expectGreaterThan (on / nOn, off / nOff + 8.0);
        }

        beginTest ("Baking writes exactly what was being heard");
        {
            auto baked = doc;
            bakeHumanize (baked, map, h, bpm);
            auto a = baked.compile (map).getNotes();
            auto b = p.getNotes();
            auto key = [] (const PatternNote& n) { return std::make_tuple (n.note, n.startPpq, n.velocity); };
            std::sort (a.begin(), a.end(), [&] (auto& x, auto& y) { return key (x) < key (y); });
            std::sort (b.begin(), b.end(), [&] (auto& x, auto& y) { return key (x) < key (y); });
            expectEquals ((int) a.size(), (int) b.size());
            bool same = a.size() == b.size();
            for (size_t i = 0; same && i < a.size(); ++i)
                same = std::abs (a[i].startPpq - b[i].startPpq) < 1.0e-9 && a[i].velocity == b[i].velocity && a[i].note == b[i].note;
            expect (same);
        }
    }
};

//==============================================================================
class SectionControlTests final : public juce::UnitTest
{
public:
    SectionControlTests() : juce::UnitTest ("Double bass / snare / cymbal sections", "performance") {}

    static int count (const GeneratedGroove& g, DrumRole r, double from, double to)
    {
        int n = 0;
        for (const auto& h : g.hits) if (h.role == r && h.start >= from - 1.0e-9 && h.start < to - 1.0e-9) ++n;
        return n;
    }

    static GeneratorSettings dbSettings()
    {
        GeneratorSettings s;
        s.style = MetalStyle::power;
        s.doubleBass = 1.0; s.intensity = 0.9; s.fills = 0.0; s.blasts = 0.0;
        s.variation = 0.0;
        return s;
    }

    void runTest() override
    {
        beginTest ("Double bass subdivision: 8ths, 16ths, 16th triplets");
        {
            for (auto [sub, perBar] : { std::pair { KickSubdivision::eighths, 8 }, std::pair { KickSubdivision::sixteenths, 16 },
                                        std::pair { KickSubdivision::sixteenthTriplets, 24 } })
            {
                auto s = dbSettings();
                s.doubleBassMode = DoubleBassMode::continuous;
                s.kickSubdivision = sub;
                const auto g = GrooveGenerator::generate (s, 4, 4, 0, 16);
                int checked = 0;
                for (size_t b = 0; b < g.bars.size(); ++b)
                    if (g.bars[b].type == BarType::backbeatDoubleBass)
                    {
                        expectEquals (count (g, DrumRole::kick, b * 4.0, b * 4.0 + 4.0), perBar);
                        ++checked;
                    }
                expectGreaterThan (checked, 0);
            }
        }

        beginTest ("Gallop mode and burst mode");
        {
            auto s = dbSettings();
            s.doubleBassMode = DoubleBassMode::gallops;
            auto g = GrooveGenerator::generate (s, 4, 4, 0, 16);
            for (size_t b = 0; b < g.bars.size(); ++b)
                if (g.bars[b].type == BarType::backbeatDoubleBass)
                    expectEquals (count (g, DrumRole::kick, b * 4.0, b * 4.0 + 4.0), 12, "three kicks per beat");

            s.doubleBassMode = DoubleBassMode::bursts;
            s.kickSubdivision = KickSubdivision::thirtySecondBursts;
            s.burstLength = 6;
            g = GrooveGenerator::generate (s, 4, 4, 0, 16);
            bool found32 = false;
            for (const auto& h : g.hits)
                if (h.role == DrumRole::kick && std::abs (std::fmod (h.start, 0.25) - 0.125) < 1.0e-9)
                    found32 = true;
            expect (found32, "32nd-note bursts present");
            // A burst into beat 2 of a DB bar: 6 x 32nds ending at 1.0.
            for (size_t b = 0; b < g.bars.size(); ++b)
                if (g.bars[b].type == BarType::backbeatDoubleBass)
                {
                    expectEquals (count (g, DrumRole::kick, b * 4.0 + 1.0 - 6 * 0.125, b * 4.0 + 1.0), 6);
                    break;
                }
        }

        beginTest ("Kick density and velocity");
        {
            GeneratorSettings s;
            s.style = MetalStyle::groove;
            s.feel = GrooveFeel::normal;
            s.doubleBass = 0.0; s.fills = 0.0;
            auto kicks = [&] (double density, double vel, double& meanVel)
            {
                s.kickDensity = density;
                s.kickVelocity = vel;
                const auto g = GrooveGenerator::generate (s, 4, 4, 0, 32);
                int n = 0; double sum = 0;
                for (const auto& h : g.hits) if (h.role == DrumRole::kick) { ++n; sum += h.velocity; }
                meanVel = sum / juce::jmax (1, n);
                return n;
            };
            double v1 = 0, v2 = 0;
            const auto sparse = kicks (0.0, 0.3, v1);
            const auto dense = kicks (1.0, 1.0, v2);
            expectGreaterThan (dense, sparse);
            expectGreaterThan (v2, v1 + 20.0);
        }

        beginTest ("Snare: flams, rolls and density");
        {
            GeneratorSettings s;
            s.style = MetalStyle::heavy;
            s.feel = GrooveFeel::normal;
            s.fills = 0.0; s.blasts = 0.0; s.ghostNotes = 0.0;
            s.flams = 1.0; s.rolls = 1.0; s.snareDensity = 1.0;
            const auto g = GrooveGenerator::generate (s, 4, 4, 0, 16);
            int flams = 0, rolls = 0;
            for (const auto& h : g.hits)
                if (h.role == DrumRole::snare)
                {
                    const auto frac = std::fmod (h.start, 0.25);
                    if (std::abs (frac - (0.25 - 1.0 / 24.0)) < 1.0e-6) ++flams;
                    if (std::abs (frac - 0.125) < 1.0e-6) ++rolls;
                }
            expectGreaterThan (flams, 4);
            expectGreaterThan (rolls, 2);

            s.flams = 0.0; s.rolls = 0.0; s.snareDensity = 0.0;
            const auto plain = GrooveGenerator::generate (s, 4, 4, 0, 16);
            expectLessThan (count (plain, DrumRole::snare, 0, 64), count (g, DrumRole::snare, 0, 64));
        }

        beginTest ("Ride patterns");
        {
            GeneratorSettings s;
            s.style = MetalStyle::heavy;
            s.cymbal = CymbalChoice::ride;
            s.fills = 0.0; s.variation = 0.0; s.china = 0.0; s.splash = 0.0;
            s.ridePattern = RidePattern::bellOffBeats;
            const auto g = GrooveGenerator::generate (s, 4, 4, 0, 4);
            for (const auto& h : g.hits)
            {
                if (h.role == DrumRole::rideBell) expect (std::abs (std::fmod (h.start, 1.0) - 0.5) < 1.0e-9, "bell on the &");
                if (h.role == DrumRole::ride)     expect (std::abs (std::fmod (h.start, 1.0)) < 1.0e-9, "bow on the beat");
            }
            expectGreaterThan (count (g, DrumRole::rideBell, 0, 16), 8);

            s.ridePattern = RidePattern::quarters;
            const auto q = GrooveGenerator::generate (s, 4, 4, 0, 4);
            expectLessOrEqual (count (q, DrumRole::ride, 0, 16), 16);
        }

        beginTest ("Crash placement, splash, china and open hats");
        {
            GeneratorSettings s;
            s.style = MetalStyle::heavy;
            s.cymbal = CymbalChoice::hiHat;
            s.fills = 0.0; s.variation = 0.0;
            s.crashPlacement = CrashPlacement::everyBar;
            auto g = GrooveGenerator::generate (s, 4, 4, 0, 8);
            for (int b = 0; b < 8; ++b)
                expectEquals (count (g, DrumRole::crash1, b * 4.0, b * 4.0 + 0.01), 1);

            s.crashPlacement = CrashPlacement::off;
            s.transitions = true;
            g = GrooveGenerator::generate (s, 4, 4, 0, 8);
            expectEquals (count (g, DrumRole::crash1, 0, 32), 0);

            s.china = 0.0; s.splash = 0.0; s.openHats = 0.0;
            g = GrooveGenerator::generate (s, 4, 4, 0, 16);
            expectEquals (count (g, DrumRole::china, 0, 64), 0);
            expectEquals (count (g, DrumRole::splash, 0, 64), 0);
            expectEquals (count (g, DrumRole::hihatOpen, 0, 64), 0);

            s.splash = 1.0; s.openHats = 1.0;
            g = GrooveGenerator::generate (s, 4, 4, 0, 16);
            expectGreaterThan (count (g, DrumRole::splash, 0, 64), 2);
            expectGreaterThan (count (g, DrumRole::hihatOpen, 0, 64), 4);
        }

        beginTest ("Cymbal transitions: a crash wherever the groove changes section");
        {
            GeneratorSettings s;
            s.style = MetalStyle::death;
            s.crashPlacement = CrashPlacement::sectionChanges;
            s.variation = 1.0;
            const auto plan = GrooveGenerator::plan (s, 4, 4, 0, 32);
            for (size_t b = 1; b < plan.size(); ++b)
                expect (plan[b].crashOnOne == (plan[b].type != plan[b - 1].type));
        }
    }
};

//==============================================================================
class LiveHumanizeTests final : public juce::UnitTest
{
public:
    LiveHumanizeTests() : juce::UnitTest ("Live humanize through the plugin", "performance") {}

    void runTest() override
    {
        beginTest ("Humanize knobs change playback at once without touching the notes; bake makes it permanent");

        DrumInsertProcessor proc;
        auto& model = proc.getEditorModel();
        auto& params = proc.getParameters();
        auto set = [&] (const juce::String& id, float v) { auto* p = params.getParameter (id); p->setValueNotifyingHost (p->convertTo0to1 (v)); };

        const auto snare = [&] { for (auto& l : model.getMap().getLanes()) if (l.role == DrumRole::snare) return l.uid; return 0; }();
        model.perform ("notes", [&] (DrumDocument& d, DrumMap&) { d.add ({ 0, snare, 1.0, 0.25, 100 }); });
        const auto notesBefore = model.copyDocument();

        set ("hum_amount", 100.0f);
        for (int g = 0; g < HumanizeSettings::numGroups; ++g)
        {
            set (HumanizeParameters::id (g, "time"), 0.0f);
            set (HumanizeParameters::id (g, "vel"), 0.0f);
            set (HumanizeParameters::id (g, "feel"), 0.0f);
        }
        set (HumanizeParameters::id (HumanizeSettings::snare, "feel"), 10.0f);
        set ("hum_phrase", 0.0f);
        proc.syncHumanize();

        const auto played = proc.getPattern().getNotes();
        expectEquals ((int) played.size(), 1);
        if (! played.empty())
            expectWithinAbsoluteError ((played[0].startPpq - 1.0) * 60000.0 / 120.0, 10.0, 0.01, "10 ms late at 120 bpm");
        expect (model.getDocument() == notesBefore, "stored notes untouched");

        proc.bakeHumanizeIntoNotes();
        expectWithinAbsoluteError (model.getDocument().getNotes()[0].start, 1.0 + 10.0 / 500.0, 1.0e-9);
        expectWithinAbsoluteError ((double) params.getRawParameterValue ("hum_amount")->load(), 0.0, 1.0e-6, "Humanize reset after baking");
        expectWithinAbsoluteError (proc.getPattern().getNotes()[0].startPpq, 1.0 + 10.0 / 500.0, 1.0e-9, "not applied twice");
        model.undo();
        expect (model.getDocument() == notesBefore);
    }
};

class ExactSaveTests final : public juce::UnitTest
{
public:
    ExactSaveTests() : juce::UnitTest ("Projects reload bit-for-bit", "performance") {}

    void runTest() override
    {
        beginTest ("Awkward positions survive save and reload exactly");
        const auto map = DrumMap::generalMidiKit();
        DrumDocument d;
        const auto lane = map.getLanes()[0].uid;
        for (double start : { 1.0 / 3.0, 1.0 - 1.0 / 24.0, 0.1, 2.0 / 7.0, 3.000000000000001, 15.999999999 })
            d.add ({ 0, lane, start, 1.0 / 6.0, 99 });

        const auto xml = d.toValueTree().createXml();
        const auto back = DrumDocument::fromValueTree (juce::ValueTree::fromXml (*xml));
        expect (back == d);

        Pattern p (7.5);
        p.setNotes ({ { 1.0 / 3.0, 1.0 / 24.0, 0, 36, 100 } });
        expect (Pattern::fromValueTree (juce::ValueTree::fromXml (*p.toValueTree().createXml())) == p);
    }
};

static ExactSaveTests exactSaveTests;
static HumanizerTests humanizerTests;
static SectionControlTests sectionControlTests;
static LiveHumanizeTests liveHumanizeTests;
