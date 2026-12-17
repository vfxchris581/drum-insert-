#include "Humanizer.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace di
{

namespace
{
    constexpr double maxShiftMs = 25.0;
    constexpr double neighbourFraction = 0.35;
    constexpr double runGapPpq = 0.26;   // hits closer than ~a 16th form a run (double bass, rolls)

    uint64_t mix (uint64_t x)
    {
        x += 0x9e3779b97f4a7c15ull;
        x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
        x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
        return x ^ (x >> 31);
    }

    /** Deterministic value in [-1, 1]. */
    double noise (int seed, int stream, int64_t key)
    {
        const auto h = mix (mix ((uint64_t) (uint32_t) seed * 0x100000001b3ull + (uint64_t) (uint32_t) stream) ^ (uint64_t) key);
        return (double) (h >> 11) * (2.0 / 9007199254740992.0) - 1.0;
    }

    /** Smooth noise: random knots every `period`, cosine-interpolated. Models slow rushing/dragging. */
    double smoothNoise (int seed, int stream, double t, double period)
    {
        const auto x = t / period;
        const auto k = (int64_t) std::floor (x);
        const auto f = x - (double) k;
        const auto w = (1.0 - std::cos (f * juce::MathConstants<double>::pi)) * 0.5;
        return noise (seed, stream, k) * (1.0 - w) + noise (seed, stream, k + 1) * w;
    }

    struct Result
    {
        int id;
        double start;
        int velocity;
    };

    std::vector<Result> humanizeNotes (const DrumDocument& doc, const DrumMap& map, const HumanizeSettings& h, double bpm)
    {
        std::vector<Result> out;
        const auto& notes = doc.getNotes();
        out.reserve (notes.size());

        if (bpm <= 0.0) bpm = 120.0;
        const auto msPerPpq = 60000.0 / bpm;
        const auto amount = juce::jlimit (0.0, 1.0, h.amount);
        const auto len = doc.getLength();
        const auto barLen = doc.getBarLength();

        // Neighbours and run positions per lane.
        std::map<int, std::vector<const DrumNote*>> byLane;
        for (const auto& n : notes)
            byLane[n.lane].push_back (&n);

        std::map<int, double> prevGap, nextGap;
        std::map<int, int> runIndex, runLength;

        for (auto& [lane, list] : byLane)
        {
            std::sort (list.begin(), list.end(), [] (auto* a, auto* b) { return a->start < b->start; });

            for (size_t i = 0; i < list.size(); ++i)
            {
                const auto* n = list[i];
                prevGap[n->id] = i > 0 ? n->start - list[i - 1]->start : 1.0e9;
                nextGap[n->id] = i + 1 < list.size() ? list[i + 1]->start - n->start : 1.0e9;
            }

            for (size_t i = 0; i < list.size();)
            {
                size_t j = i + 1;
                while (j < list.size() && list[j]->start - list[j - 1]->start <= runGapPpq + 1.0e-9)
                    ++j;
                for (size_t k = i; k < j; ++k)
                {
                    runIndex[list[k]->id] = (int) (k - i);
                    runLength[list[k]->id] = (int) (j - i);
                }
                i = j;
            }
        }

        for (const auto& n : notes)
        {
            const auto* lane = map.findLane (n.lane);
            const auto role = lane != nullptr ? lane->role : DrumRole::none;
            const auto groupIndex = lane != nullptr && role == DrumRole::none
                                        ? (lane->category == DrumCategory::kick ? 0 : lane->category == DrumCategory::snare ? 1
                                           : lane->category == DrumCategory::tom ? 2 : 3)
                                        : humanizeGroupOf (role);
            const auto& g = h.groups[groupIndex];

            Result r { n.id, n.start, n.velocity };

            if (amount > 0.0)
            {
                // --- timing ------------------------------------------------------------------
                const auto drift = smoothNoise (h.seed, 100 + groupIndex, n.start, 2.0);
                const auto jitter = noise (h.seed, 1, n.id) * 0.8;
                auto offMs = amount * (g.timingMs * (h.drift * drift + (1.0 - h.drift) * jitter) + g.feelMs);
                offMs = juce::jlimit (-maxShiftMs, maxShiftMs, offMs);

                auto offPpq = offMs / msPerPpq;
                offPpq = juce::jlimit (-neighbourFraction * prevGap[n.id], neighbourFraction * nextGap[n.id], offPpq);
                if (n.start < 1.0e-9)
                    offPpq = juce::jmax (0.0, offPpq);   // never pull the loop downbeat before the loop start

                r.start = edit::wrap (n.start + offPpq, len);

                // --- velocity ----------------------------------------------------------------
                double v = n.velocity;
                v *= 1.0 + amount * g.velocity * 0.18 * noise (h.seed, 2, n.id);

                const auto runLen = runLength[n.id];
                const auto idx = runIndex[n.id];
                if (runLen >= 3)
                {
                    const auto balance = groupIndex == 0 ? h.footBalance : (groupIndex <= 2 ? h.handBalance : 0.0);
                    v += idx % 2 == 0 ? amount * balance * 4.0 : -amount * balance * 14.0;
                }

                if (groupIndex == 3)
                {
                    const auto inBeat = std::fmod (n.start, 1.0);
                    const auto onBeat = inBeat < 1.0e-6 || inBeat > 1.0 - 1.0e-6;
                    const auto onEighth = std::abs (inBeat - 0.5) < 1.0e-6;
                    v += amount * h.cymbalAccents * (onBeat ? 10.0 : (onEighth ? -6.0 : -10.0));
                }

                v += amount * h.phraseDynamics * 8.0 * smoothNoise (h.seed, 300, n.start / barLen, 1.0);

                // Keep the dynamic category the drummer intended.
                if (n.velocity < 50)        v = juce::jlimit (8.0, 49.0, v);
                else if (n.velocity >= 110) v = juce::jlimit (110.0, 127.0, v);
                else                        v = juce::jlimit (50.0, 109.0, v);

                r.velocity = juce::jlimit (1, 127, (int) std::lround (v));
            }

            out.push_back (r);
        }

        return out;
    }
}

bool HumanizeSettings::operator== (const HumanizeSettings& o) const
{
    for (int i = 0; i < numGroups; ++i)
        if (groups[i].timingMs != o.groups[i].timingMs || groups[i].velocity != o.groups[i].velocity || groups[i].feelMs != o.groups[i].feelMs)
            return false;
    return amount == o.amount && footBalance == o.footBalance && handBalance == o.handBalance && drift == o.drift
        && phraseDynamics == o.phraseDynamics && cymbalAccents == o.cymbalAccents && seed == o.seed;
}

HumanizeSettings HumanizeSettings::defaults()
{
    HumanizeSettings h;
    h.groups[kick]    = { 4.0, 0.35, 0.0 };
    h.groups[snare]   = { 6.0, 0.45, 3.0 };   // a slightly laid-back backbeat
    h.groups[toms]    = { 7.0, 0.45, 0.0 };
    h.groups[cymbals] = { 6.0, 0.40, -1.0 };
    return h;
}

int humanizeGroupOf (DrumRole r)
{
    switch (categoryOf (r))
    {
        case DrumCategory::kick:  return HumanizeSettings::kick;
        case DrumCategory::snare: return HumanizeSettings::snare;
        case DrumCategory::tom:   return HumanizeSettings::toms;
        default: break;
    }
    return HumanizeSettings::cymbals;
}

Pattern compileHumanized (const DrumDocument& doc, const DrumMap& map, const HumanizeSettings& h, double bpm)
{
    if (h.amount <= 0.0)
        return doc.compile (map);

    const auto results = humanizeNotes (doc, map, h, bpm);
    std::map<int, const Result*> byId;
    for (const auto& r : results)
        byId[r.id] = &r;

    Pattern p (doc.getLength());
    std::vector<PatternNote> out;
    out.reserve (doc.getNotes().size());

    for (const auto& n : doc.getNotes())
        if (const auto* lane = map.findLane (n.lane); lane != nullptr && map.isAudible (*lane))
        {
            const auto* r = byId[n.id];
            out.push_back ({ r->start, n.length, lane->slot, lane->note, r->velocity });
        }

    p.setNotes (std::move (out));
    return p;
}

void bakeHumanize (DrumDocument& doc, const DrumMap& map, const HumanizeSettings& h, double bpm)
{
    if (h.amount <= 0.0)
        return;

    const auto results = humanizeNotes (doc, map, h, bpm);
    std::vector<DrumNote> updated;
    NoteIds ids;

    for (const auto& r : results)
        if (const auto* n = doc.find (r.id))
        {
            auto c = *n;
            c.start = r.start;
            c.velocity = r.velocity;
            updated.push_back (c);
            ids.insert (r.id);
        }

    doc.remove (ids);
    doc.addAll (std::move (updated));
}

} // namespace di
