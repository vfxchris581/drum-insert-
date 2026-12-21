// The "Fills" page: a generator that writes only drum fills.

#include "plugin/PluginProcessor.h"
#include "ui/FillPanel.h"
#include <set>

using namespace di;

class FillTests final : public juce::UnitTest
{
public:
    FillTests() : juce::UnitTest ("Fill generator", "fills") {}

    static std::set<DrumRole> rolesIn (const GeneratedFill& f, bool insideOnly = true)
    {
        std::set<DrumRole> r;
        for (const auto& h : f.hits)
            if (! insideOnly || (h.start >= f.start - 1.0e-9 && h.start < f.end - 1.0e-9))
                r.insert (h.role);
        return r;
    }

    void runTest() override
    {
        beginTest ("Every fill type, length and subdivision: hits stay inside the fill, the landing hit is on the next downbeat");
        for (int t = 0; t < numFillTypes; ++t)
            for (int len = 0; len <= 4; ++len)
                for (int sub = 0; sub <= 4; ++sub)
                {
                    FillSettings s;
                    s.type = (FillType) t;
                    s.length = (FillLength) len;
                    s.subdivision = (FillSubdivision) sub;
                    s.placement = FillPlacement::every4Bars;
                    s.seed = 3 + t;
                    const auto fills = FillGenerator::generate (s, 4, 4, 8);
                    expectEquals ((int) fills.size(), 2);
                    for (const auto& f : fills)
                    {
                        expect (f.type != FillType::automatic);
                        int inside = 0;
                        bool landing = false;
                        for (const auto& h : f.hits)
                        {
                            expect (h.velocity >= 1 && h.velocity <= 127);
                            expect (h.length > 0.0);
                            if (h.start >= f.start - 1.0e-9 && h.start < f.end - 1.0e-9) ++inside;
                            else landing = landing || ((h.role == DrumRole::crash1 || h.role == DrumRole::kick)
                                                       && std::abs (h.start - (f.end >= 32.0 - 1.0e-9 ? 0.0 : f.end)) < 1.0e-9);
                        }
                        expectGreaterThan (inside, 0, toString (f.type));
                        expect (landing, "crash + kick lands on 1 after " + toString (f.type));
                    }
                }

        beginTest ("Placement and length: where the fills go");
        {
            FillSettings s;
            s.length = FillLength::twoBeats;
            s.placement = FillPlacement::every4Bars;
            auto fills = FillGenerator::generate (s, 4, 4, 16);
            expectEquals ((int) fills.size(), 4);
            expectEquals (fills[0].start, 14.0);
            expectEquals (fills[0].end, 16.0);
            expectEquals (fills[3].end, 64.0);

            s.placement = FillPlacement::lastBar;
            s.length = FillLength::oneBar;
            fills = FillGenerator::generate (s, 7, 8, 4);     // 7/8: bar = 3.5 quarter notes
            expectEquals ((int) fills.size(), 1);
            expectEquals (fills[0].start, 10.5);
            expectEquals (fills[0].end, 14.0);

            s.placement = FillPlacement::everyBar;
            s.length = FillLength::twoBars;                    // can't be longer than the spacing
            fills = FillGenerator::generate (s, 4, 4, 4);
            expectEquals ((int) fills.size(), 4);
            expectEquals (fills[1].end - fills[1].start, 4.0);
        }

        beginTest ("Tom run: only the chosen number of toms, in the chosen direction");
        {
            FillSettings s;
            s.type = FillType::tomRun;
            s.length = FillLength::oneBar;
            s.density = 1.0;
            s.kickUnder = KickUnder::none;
            s.ending = FillEnding::none;
            s.placement = FillPlacement::lastBar;
            for (int toms = 2; toms <= 5; ++toms)
            {
                s.toms = toms;
                const auto f = FillGenerator::generate (s, 4, 4, 1)[0];
                expectEquals ((int) rolesIn (f).size(), toms);
                expectEquals ((int) f.hits.size(), 16, "every 16th played at full density");
                expect (f.hits.front().role == DrumRole::tom1, "high to low starts on the high tom");
                expect (f.hits.back().role == (toms == 2 || toms == 3 ? DrumRole::floorTom1 : DrumRole::floorTom2));
            }
            s.direction = TomDirection::lowToHigh;
            const auto up = FillGenerator::generate (s, 4, 4, 1)[0];
            expect (up.hits.front().role == DrumRole::floorTom2 && up.hits.back().role == DrumRole::tom1);
        }

        beginTest ("Subdivision sets the spacing; density thins the fill");
        {
            FillSettings s;
            s.type = FillType::tomRun;
            s.length = FillLength::oneBar;
            s.kickUnder = KickUnder::none;
            s.ending = FillEnding::none;
            s.placement = FillPlacement::lastBar;
            s.density = 1.0;
            const std::pair<FillSubdivision, int> cases[] = { { FillSubdivision::eighths, 8 }, { FillSubdivision::sixteenths, 16 },
                                                               { FillSubdivision::sixteenthTriplets, 24 }, { FillSubdivision::thirtySeconds, 32 } };
            for (auto [sub, count] : cases)
            {
                s.subdivision = sub;
                expectEquals ((int) FillGenerator::generate (s, 4, 4, 1)[0].hits.size(), count);
            }
            s.subdivision = FillSubdivision::sixteenths;
            s.density = 0.0;
            const auto sparse = (int) FillGenerator::generate (s, 4, 4, 1)[0].hits.size();
            expectLessThan (sparse, 14);
            expectGreaterThan (sparse, 4, "beats and the first/last notes always play");

            s.subdivision = FillSubdivision::automatic;
            s.bpm = 240.0;
            expect ((int) FillGenerator::generate (s, 4, 4, 1)[0].hits.size() <= 8, "8ths at very fast tempos");
        }

        beginTest ("Kick under, flams, linear and dynamics behave as named");
        {
            FillSettings s;
            s.type = FillType::tomRun;
            s.length = FillLength::oneBar;
            s.density = 1.0;
            s.ending = FillEnding::none;
            s.placement = FillPlacement::lastBar;
            s.kickUnder = KickUnder::quarters;
            auto f = FillGenerator::generate (s, 4, 4, 1)[0];
            int kicks = 0;
            for (auto& h : f.hits) if (h.role == DrumRole::kick) { ++kicks; expectEquals (std::fmod (h.start, 1.0), 0.0); }
            expectEquals (kicks, 4);
            s.kickUnder = KickUnder::doubleBass;
            kicks = 0;
            const auto doubleBass = FillGenerator::generate (s, 4, 4, 1);   // keep alive for the loop
            for (auto& h : doubleBass[0].hits) if (h.role == DrumRole::kick) ++kicks;
            expectEquals (kicks, 16);

            s.kickUnder = KickUnder::none;
            s.type = FillType::flamRun;
            f = FillGenerator::generate (s, 4, 4, 1)[0];
            int graces = 0;
            for (size_t i = 1; i < f.hits.size(); ++i)
                if (f.hits[i].role == f.hits[i - 1].role && f.hits[i].start - f.hits[i - 1].start < 0.05
                    && f.hits[i - 1].velocity < f.hits[i].velocity)
                    ++graces;
            expectGreaterThan (graces, 5, "soft grace notes just before the main strokes");

            s.type = FillType::linear;
            for (int seed = 1; seed < 20; ++seed)
            {
                s.seed = seed;
                std::set<double> starts;
                bool together = false;
                const auto linear = FillGenerator::generate (s, 4, 4, 1);
                for (auto& h : linear[0].hits)
                    together = together || ! starts.insert (h.start).second;
                expect (! together, "linear: never two drums at once");
            }

            s.type = FillType::snareBuild;
            s.dynamics = FillDynamics::crescendo;
            s.flams = 0.0;
            f = FillGenerator::generate (s, 4, 4, 1)[0];
            const auto firstVel = f.hits.front().velocity, lastVel = f.hits.back().velocity;
            expectGreaterThan (lastVel, firstVel + 15, "crescendo gets louder");
        }

        beginTest ("Same seed: same fills. New seed or 'different each time': different fills");
        {
            FillSettings s;
            s.placement = FillPlacement::every2Bars;
            s.length = FillLength::oneBar;
            auto a = FillGenerator::generate (s, 4, 4, 8);
            auto b = FillGenerator::generate (s, 4, 4, 8);
            // Compares the fills' notes (not the landing hit, which wraps to 0 after the last bar).
            auto same = [] (const GeneratedFill& x, const GeneratedFill& y)
            {
                auto inside = [] (const GeneratedFill& f)
                {
                    std::vector<std::tuple<DrumRole, long long, int>> v;
                    for (auto& h : f.hits)
                        if (h.start >= f.start - 1.0e-9 && h.start < f.end - 1.0e-9)
                            v.emplace_back (h.role, std::llround ((h.start - f.start) * 1.0e6), h.velocity);
                    return v;
                };
                return inside (x) == inside (y);
            };
            for (size_t i = 0; i < a.size(); ++i)
                expect (same (a[i], b[i]));
            int differing = 0;
            for (size_t i = 1; i < a.size(); ++i)
                differing += same (a[0], a[i]) ? 0 : 1;
            expectGreaterThan (differing, 0, "fills in one loop differ");

            s.differentEachTime = false;
            a = FillGenerator::generate (s, 4, 4, 8);
            for (size_t i = 1; i < a.size(); ++i)
                expect (same (a[0], a[i]), "the same fill repeats");

            s.seed = 2;
            b = FillGenerator::generate (s, 4, 4, 8);
            expect (! same (a[0], b[0]), "new seed, new fill");
        }

        beginTest ("Writing into the editor: replaces only the fill regions, one undo step, keeps the groove's kick if asked");
        {
            DrumInsertProcessor proc;
            auto& model = proc.getEditorModel();
            proc.getGenerator().generate();                          // a 4-bar groove
            const auto before = model.getDocument().getNotes();
            const auto bar = model.getDocument().getBarLength();
            expectGreaterThan ((int) before.size(), 20);

            FillSettings s;
            s.placement = FillPlacement::every2Bars;
            s.length = FillLength::twoBeats;
            s.replace = FillReplace::keepKick;
            s.type = FillType::snareBuild;
            proc.setFillSettings (s);
            const auto fills = proc.generateFills();
            expectEquals ((int) fills.size(), 2);

            const auto& map = model.getMap();
            const auto after = model.getDocument().getNotes();
            auto inFill = [&] (double p) { for (auto& f : fills) if (p >= f.start - 1e-9 && p < f.end - 1e-9) return true; return false; };

            // Outside the fills nothing changed (apart from the landing hits on the next downbeats).
            auto key = [&] (const DrumNote& n) { return std::make_tuple (n.lane, (long long) std::llround (n.start * 1000.0), n.velocity); };
            std::multiset<std::tuple<int, long long, int>> outsideBefore, outsideAfter;
            for (auto& n : before) if (! inFill (n.start) && std::fmod (n.start, 2 * bar) > 1e-9) outsideBefore.insert (key (n));
            for (auto& n : after)  if (! inFill (n.start) && std::fmod (n.start, 2 * bar) > 1e-9) outsideAfter.insert (key (n));
            expect (outsideBefore == outsideAfter, "groove outside the fills is untouched");

            // Inside: the groove's kicks are still there; cymbals are gone.
            int kicksBefore = 0, kicksAfter = 0, cymbalsAfter = 0;
            for (auto& n : before) if (inFill (n.start) && map.findLane (n.lane)->role == DrumRole::kick) ++kicksBefore;
            for (auto& n : after)
                if (inFill (n.start))
                {
                    const auto c = categoryOf (map.findLane (n.lane)->role);
                    kicksAfter += c == DrumCategory::kick ? 1 : 0;
                    cymbalsAfter += (c == DrumCategory::cymbal || c == DrumCategory::hihat) ? 1 : 0;
                }
            expectEquals (kicksAfter, kicksBefore);
            expectEquals (cymbalsAfter, 0);

            model.undo();
            expectEquals ((int) model.getDocument().getNotes().size(), (int) before.size(), "one undo removes the fills");

            beginTest ("Fills page: GENERATE, New Variation, settings saved with the project");
            FillPanel panel (proc);
            panel.setSize (1200, 640);
            panel.generate();
            expect (panel.getSummary().contains ("Wrote 2 fills"), panel.getSummary());
            const auto seedBefore = proc.getFillSettings().seed;
            const auto notesFirst = model.getDocument().getNotes().size();
            panel.newVariation();
            expectEquals (proc.getFillSettings().seed, seedBefore + 1);
            expect (model.canUndo());
            juce::ignoreUnused (notesFirst);

            juce::MemoryBlock state;
            proc.getStateInformation (state);
            DrumInsertProcessor other;
            other.setStateInformation (state.getData(), (int) state.getSize());
            const auto r = other.getFillSettings();
            expect (r.type == FillType::snareBuild && r.replace == FillReplace::keepKick
                    && r.placement == FillPlacement::every2Bars && r.seed == seedBefore + 1);
        }
    }
};

static FillTests fillTests;
