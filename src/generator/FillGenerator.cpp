#include "FillGenerator.h"

namespace di
{

juce::String toString (FillType t)
{
    switch (t)
    {
        case FillType::automatic:   return "Automatic";
        case FillType::tomRun:      return "Tom run";
        case FillType::snareBuild:  return "Snare build-up";
        case FillType::snareRoll:   return "Snare roll";
        case FillType::sextuplets:  return "Sextuplets (hands + feet)";
        case FillType::linear:      return "Linear";
        case FillType::blastFill:   return "Blast fill";
        case FillType::tomKick:     return "Tom / kick alternating";
        case FillType::flamRun:     return "Flammed toms";
        case FillType::accents:     return "Syncopated accents";
        case FillType::cymbalStack: return "Cymbal stabs";
    }
    return {};
}

namespace
{
    uint64_t mix (uint64_t x) noexcept
    {
        x += 0x9e3779b97f4a7c15ull;
        x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
        x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
        return x ^ (x >> 31);
    }

    struct Rng
    {
        explicit Rng (uint64_t s) : state (mix (s)) {}
        double next() noexcept { state = mix (state); return (double) (state >> 11) * (1.0 / 9007199254740992.0); }
        bool chance (double p) noexcept { return next() < p; }
        int nextInt (int n) noexcept { return n <= 0 ? 0 : juce::jmin (n - 1, (int) (next() * n)); }
        uint64_t state;
    };

    constexpr double eps = 1.0e-9;

    // High to low: the toms a fill moves over, for 2..5 toms.
    std::vector<DrumRole> tomSet (int count)
    {
        using R = DrumRole;
        switch (juce::jlimit (2, 5, count))
        {
            case 2:  return { R::tom1, R::floorTom1 };
            case 3:  return { R::tom1, R::tom2, R::floorTom1 };
            case 4:  return { R::tom1, R::tom2, R::floorTom1, R::floorTom2 };
            default: return { R::tom1, R::tom2, R::tom3, R::floorTom1, R::floorTom2 };
        }
    }

    struct Builder
    {
        const FillSettings& s;
        Rng& rng;
        double from, to, step, beat;
        std::vector<GeneratedHit> hits;

        int steps() const { return juce::jmax (1, (int) std::floor ((to - from) / step + eps)); }
        double pos (int i) const { return from + i * step; }
        double progress (int i) const { const auto n = steps(); return n <= 1 ? 1.0 : (double) i / (n - 1); }

        int velocity (int i, bool accent = false, double offset = 0.0)
        {
            const auto base = 62.0 + 52.0 * juce::jlimit (0.0, 1.0, s.intensity);
            double shape = 0.0;
            switch (s.dynamics)
            {
                case FillDynamics::crescendo:   shape = -18.0 + 30.0 * progress (i); break;
                case FillDynamics::decrescendo: shape = 12.0 - 30.0 * progress (i); break;
                case FillDynamics::flat:        shape = 0.0; break;
                case FillDynamics::accented:    shape = accent ? 14.0 : -10.0; break;
            }
            if (accent && s.dynamics != FillDynamics::accented)
                shape += 8.0;
            const auto v = base + shape + offset + (rng.next() - 0.5) * 8.0;
            return juce::jlimit (1, 127, (int) std::lround (v));
        }

        void add (DrumRole role, double p, int vel, double len = -1.0)
        {
            hits.push_back ({ role, p, len > 0.0 ? len : step, vel });
        }

        /** Keep this step? First and last steps and accents always play. */
        bool plays (int i, bool accent)
        {
            if (i == 0 || i == steps() - 1 || accent)
                return true;
            return rng.chance (0.3 + 0.7 * juce::jlimit (0.0, 1.0, s.density));
        }

        bool onBeat (double p) const
        {
            const auto rel = (p - from) / beat;
            return std::abs (rel - std::round (rel)) < 1.0e-6;
        }

        /** Tom for step i following the direction setting. */
        DrumRole tomAt (int i, const std::vector<DrumRole>& toms)
        {
            const auto n = (int) toms.size();
            const auto p = progress (i);
            int idx = 0;
            switch (s.direction)
            {
                case TomDirection::highToLow: idx = (int) (p * (n - 0.001)); break;
                case TomDirection::lowToHigh: idx = n - 1 - (int) (p * (n - 0.001)); break;
                case TomDirection::bounce:
                {
                    const auto t = p < 0.5 ? p * 2.0 : (1.0 - p) * 2.0;
                    idx = (int) (t * (n - 0.001));
                    break;
                }
                case TomDirection::random:
                    // Change drum every two steps, never the same drum twice in a row.
                    if (i % 2 == 0 || lastRandomTom < 0)
                    {
                        auto next = rng.nextInt (n);
                        if (n > 1 && next == lastRandomTom) next = (next + 1) % n;
                        lastRandomTom = next;
                    }
                    idx = lastRandomTom;
                    break;
            }
            return toms[(size_t) juce::jlimit (0, n - 1, idx)];
        }
        int lastRandomTom = -1;

        void flam (DrumRole role, double p, int vel)
        {
            // Grace note a 64th-ish before the main stroke, softer.
            const auto grace = juce::jmin (step * 0.25, 0.04);
            if (p - grace >= from - eps)
                add (role, p - grace, juce::jmax (1, vel / 2), grace);
        }
    };

    FillType resolveType (const FillSettings& s, Rng& rng, double fillLen, double bpm)
    {
        if (s.type != FillType::automatic)
            return s.type;

        // Weighted choice; very fast tempos avoid 32nd rolls, short fills avoid long builds.
        std::array<double, numFillTypes> w { 0.0, 4.0, 2.0, 1.5, 1.5, 1.0, 1.0, 2.0, 1.0, 1.0, 0.8 };
        if (bpm > 200.0) w[(size_t) FillType::snareRoll] = 0.0;
        if (fillLen <= 1.0 + eps) { w[(size_t) FillType::snareBuild] = 0.5; w[(size_t) FillType::accents] = 0.0; }

        double total = 0.0;
        for (auto v : w) total += v;
        auto r = rng.next() * total;
        for (size_t i = 0; i < w.size(); ++i)
        {
            r -= w[i];
            if (r < 0.0)
                return (FillType) i;
        }
        return FillType::tomRun;
    }

    double fillLengthPpq (FillLength l, double beat, double bar)
    {
        switch (l)
        {
            case FillLength::oneBeat:  return beat;
            case FillLength::twoBeats: return 2.0 * beat;
            case FillLength::halfBar:  return bar * 0.5;
            case FillLength::oneBar:   return bar;
            case FillLength::twoBars:  return 2.0 * bar;
        }
        return 2.0 * beat;
    }

    int intervalBars (FillPlacement p, int numBars)
    {
        switch (p)
        {
            case FillPlacement::lastBar:    return numBars;
            case FillPlacement::every2Bars: return 2;
            case FillPlacement::every4Bars: return 4;
            case FillPlacement::every8Bars: return 8;
            case FillPlacement::everyBar:   return 1;
        }
        return numBars;
    }

    void build (Builder& b, FillType type)
    {
        const auto& s = b.s;
        const auto toms = tomSet (s.toms);
        const auto n = b.steps();
        const bool handsOnly = type == FillType::linear || type == FillType::sextuplets
                            || type == FillType::blastFill || type == FillType::tomKick;

        switch (type)
        {
            case FillType::automatic:
            case FillType::tomRun:
            case FillType::flamRun:
                for (int i = 0; i < n; ++i)
                {
                    const bool accent = b.onBeat (b.pos (i));
                    if (! b.plays (i, accent)) continue;
                    const auto drum = b.tomAt (i, toms);
                    const auto v = b.velocity (i, accent);
                    if (type == FillType::flamRun ? (i % 2 == 0) : (accent && b.rng.chance (s.flams)))
                        b.flam (drum, b.pos (i), v);
                    b.add (drum, b.pos (i), v);
                }
                break;

            case FillType::snareBuild:
                for (int i = 0; i < n; ++i)
                {
                    const bool last = i >= n - 2 && n >= 4;
                    const bool accent = b.onBeat (b.pos (i));
                    if (! b.plays (i, accent || last)) continue;
                    const auto drum = last ? toms[(size_t) (i == n - 1 ? toms.size() - 1 : toms.size() / 2)] : DrumRole::snare;
                    const auto v = b.velocity (i, accent);
                    if (accent && b.rng.chance (s.flams)) b.flam (drum, b.pos (i), v);
                    b.add (drum, b.pos (i), v);
                }
                break;

            case FillType::snareRoll:
            {
                // 32nd (or finer) roll, crescendo, two big floor-tom hits to finish.
                const auto rollStep = b.step * 0.5;
                const auto endHits = juce::jmin (2.0 * b.step, (b.to - b.from) * 0.5);
                const auto rollEnd = b.to - endHits;
                int k = 0;
                for (double p = b.from; p < rollEnd - eps; p += rollStep, ++k)
                {
                    const auto t = (p - b.from) / juce::jmax (0.01, rollEnd - b.from);
                    const auto base = 50.0 + 70.0 * t * (0.6 + 0.4 * s.intensity);
                    b.add (DrumRole::snare, p, juce::jlimit (1, 127, (int) std::lround (base + (b.rng.next() - 0.5) * 6.0)), rollStep);
                }
                const auto low = toms.back();
                const auto mid = toms[toms.size() >= 2 ? toms.size() - 2 : 0];
                b.add (mid, rollEnd, b.velocity (n - 2, true, 10.0), b.step);
                if (rollEnd + b.step < b.to - eps)
                    b.add (low, rollEnd + b.step, b.velocity (n - 1, true, 12.0), b.step);
                break;
            }

            case FillType::sextuplets:
            {
                // Groups of 3: hand, hand, kick (R L K) on 16th-note triplets, hands moving round the kit.
                const auto t = 1.0 / 6.0;
                const auto total = (int) std::floor ((b.to - b.from) / t + eps);
                int handIdx = 0;
                for (int k = 0; k < total; ++k)
                {
                    const auto p = b.from + k * t;
                    const auto local = (double) k / juce::jmax (1, total - 1);
                    if (k % 3 == 2)
                    {
                        b.add (DrumRole::kick, p, b.velocity (k * n / juce::jmax (1, total), false, -6.0), t);
                        continue;
                    }
                    const auto drum = handIdx++ == 0 ? DrumRole::snare
                                                     : toms[(size_t) juce::jlimit (0, (int) toms.size() - 1, (int) (local * ((int) toms.size() - 0.001)))];
                    b.add (drum, p, b.velocity (k * n / juce::jmax (1, total), k % 3 == 0), t);
                }
                break;
            }

            case FillType::linear:
            {
                // No two limbs together: groups of hand-hand-kick or hand-kick.
                int i = 0;
                while (i < n)
                {
                    const auto groupLen = b.rng.chance (0.6) ? 3 : 2;
                    for (int g = 0; g < groupLen && i < n; ++g, ++i)
                    {
                        const bool isKick = g == groupLen - 1;
                        if (isKick)
                            b.add (DrumRole::kick, b.pos (i), b.velocity (i, false, -4.0));
                        else
                            b.add (g == 0 ? b.tomAt (i, toms) : DrumRole::snare, b.pos (i), b.velocity (i, g == 0));
                    }
                }
                break;
            }

            case FillType::blastFill:
                // Hammer-style blast moving across the toms: kick + hand on every step.
                for (int i = 0; i < n; ++i)
                {
                    const auto hand = (i % 2 == 0) ? DrumRole::snare : b.tomAt (i, toms);
                    b.add (hand, b.pos (i), b.velocity (i, i % 2 == 0));
                    b.add (DrumRole::kick, b.pos (i), b.velocity (i, false, -6.0));
                }
                break;

            case FillType::tomKick:
                for (int i = 0; i < n; ++i)
                {
                    if (i % 2 == 0) b.add (b.tomAt (i, toms), b.pos (i), b.velocity (i, true));
                    else            b.add (DrumRole::kick, b.pos (i), b.velocity (i, false, -6.0));
                }
                break;

            case FillType::accents:
            {
                // 3+3+2 style groupings: big unison hits on group starts, ghosted snare between.
                const std::vector<int> groups = (n % 3 == 2 || n < 6) ? std::vector<int> { 3, 3, 2 } : std::vector<int> { 3, 3 };
                int i = 0, gi = 0;
                while (i < n)
                {
                    const auto len = groups[(size_t) (gi++ % (int) groups.size())];
                    for (int g = 0; g < len && i < n; ++g, ++i)
                    {
                        if (g == 0)
                        {
                            b.add (b.tomAt (i, toms), b.pos (i), b.velocity (i, true, 6.0));
                            b.add (DrumRole::kick, b.pos (i), b.velocity (i, true));
                        }
                        else if (b.plays (i, false) && b.rng.chance (0.5 + 0.4 * s.density))
                        {
                            b.add (DrumRole::snare, b.pos (i), juce::jlimit (1, 127, (int) (35 + 25 * s.intensity)));
                        }
                    }
                }
                break;
            }

            case FillType::cymbalStack:
                // Stabs on crash/china with kick, tom answers between.
                for (int i = 0; i < n; ++i)
                {
                    const bool stab = i % 4 == 0 || i == n - 1;
                    if (stab)
                    {
                        b.add ((i / 4) % 2 == 0 ? DrumRole::crash1 : DrumRole::china, b.pos (i), b.velocity (i, true, 6.0));
                        b.add (DrumRole::kick, b.pos (i), b.velocity (i, true));
                    }
                    else if (b.plays (i, false))
                    {
                        b.add (b.tomAt (i, toms), b.pos (i), b.velocity (i, false));
                    }
                }
                break;
        }

        // Kick underneath (fills that already use the feet keep their own kick part).
        if (! handsOnly && type != FillType::accents && type != FillType::cymbalStack && s.replace == FillReplace::everything)
        {
            for (int i = 0; i < n; ++i)
            {
                const auto p = b.pos (i);
                bool kick = false;
                switch (s.kickUnder)
                {
                    case KickUnder::none:       break;
                    case KickUnder::quarters:   kick = b.onBeat (p); break;
                    case KickUnder::everyOther: kick = i % 2 == 0; break;
                    case KickUnder::doubleBass: kick = true; break;
                    case KickUnder::unison:
                        for (const auto& h : b.hits)
                            if (h.role != DrumRole::kick && std::abs (h.start - p) < 1.0e-6) { kick = true; break; }
                        break;
                }
                if (kick)
                    b.add (DrumRole::kick, p, b.velocity (i, b.onBeat (p), -8.0));
            }
        }
    }
}

double FillGenerator::stepLength (const FillSettings& s, FillType type)
{
    switch (s.subdivision)
    {
        case FillSubdivision::eighths:           return 0.5;
        case FillSubdivision::sixteenths:        return 0.25;
        case FillSubdivision::sixteenthTriplets: return 1.0 / 6.0;
        case FillSubdivision::thirtySeconds:     return 0.125;
        case FillSubdivision::automatic:         break;
    }

    // Automatic: 16ths, 8ths at very fast tempos, triplets for sextuplet fills.
    if (type == FillType::sextuplets)
        return 1.0 / 6.0;
    const auto bpm = s.bpm > 0.0 ? s.bpm : 160.0;
    return bpm > 210.0 ? 0.5 : 0.25;
}

std::vector<GeneratedFill> FillGenerator::generate (const FillSettings& s, int num, int den, int numBars)
{
    std::vector<GeneratedFill> fills;
    if (numBars <= 0 || num <= 0 || den <= 0)
        return fills;

    const auto bar = num * 4.0 / den;
    const auto beat = 4.0 / den;
    const auto loopLen = bar * numBars;
    const auto interval = juce::jmax (1, juce::jmin (numBars, intervalBars (s.placement, numBars)));
    const auto fillLen = juce::jmin (fillLengthPpq (s.length, beat, bar), interval * bar);

    int occurrence = 0;
    for (int endBar = interval; endBar <= numBars; endBar += interval, ++occurrence)
    {
        const auto end = endBar * bar;
        Rng rng ((uint64_t) (uint32_t) s.seed * 7919u + (uint64_t) (s.differentEachTime ? occurrence : 0) * 104729u);

        GeneratedFill f;
        f.end = end;
        f.start = end - fillLen;
        f.type = resolveType (s, rng, fillLen, s.bpm);

        Builder b { s, rng, f.start, f.end, stepLength (s, f.type), beat, {} };
        build (b, f.type);

        // Landing hit on the next downbeat (wraps to the loop start after the last bar).
        const auto land = end >= loopLen - eps ? 0.0 : end;
        const auto landVel = juce::jlimit (1, 127, (int) std::lround (100 + 25 * s.intensity));
        switch (s.ending)
        {
            case FillEnding::crashAndKick:
                b.hits.push_back ({ DrumRole::crash1, land, 1.0, landVel });
                b.hits.push_back ({ DrumRole::kick, land, 0.25, landVel });
                break;
            case FillEnding::chinaAndKick:
                b.hits.push_back ({ DrumRole::china, land, 1.0, landVel });
                b.hits.push_back ({ DrumRole::kick, land, 0.25, landVel });
                break;
            case FillEnding::crashOnly:
                b.hits.push_back ({ DrumRole::crash1, land, 1.0, landVel });
                break;
            case FillEnding::none:
                break;
        }

        f.hits = std::move (b.hits);
        fills.push_back (std::move (f));
    }
    return fills;
}

std::vector<GeneratedFill> FillGenerator::write (DrumDocument& doc, DrumMap& map, const FillSettings& s)
{
    const auto bar = doc.getBarLength();
    const auto numBars = juce::jmax (1, (int) std::lround (doc.getLength() / bar));
    auto fills = generate (s, doc.getNumerator(), doc.getDenominator(), numBars);

    int replaced = parts::all;
    if (s.replace == FillReplace::keepKick)           replaced = parts::snare | parts::toms | parts::cymbals;
    if (s.replace == FillReplace::keepKickAndCymbals) replaced = parts::snare | parts::toms;

    NoteIds old;
    for (const auto& f : fills)
        for (const auto& n : doc.getNotes())
            if (const auto* lane = map.findLane (n.lane))
                if ((partOf (lane->role) & replaced) != 0 && n.start >= f.start - eps && n.start < f.end - eps)
                    old.insert (n.id);
    doc.remove (old);

    std::map<DrumRole, int> lanes;
    std::vector<DrumNote> notes;
    for (const auto& f : fills)
        for (const auto& h : f.hits)
        {
            // Kept parts stay as they were: don't stack the fill's own hits of those parts on top.
            const bool inside = h.start >= f.start - eps && h.start < f.end - eps;
            if (inside && (partOf (h.role) & replaced) == 0)
                continue;

            auto it = lanes.find (h.role);
            if (it == lanes.end())
                it = lanes.emplace (h.role, laneForRole (map, h.role, s.slot)).first;
            if (it->second != 0)
                notes.push_back ({ 0, it->second, h.start, h.length, h.velocity });
        }

    doc.addAll (std::move (notes));
    return fills;
}

//==============================================================================
juce::ValueTree FillSettings::toValueTree() const
{
    juce::ValueTree v ("FILLS");
    v.setProperty ("type", (int) type, nullptr);
    v.setProperty ("length", (int) length, nullptr);
    v.setProperty ("subdivision", (int) subdivision, nullptr);
    v.setProperty ("toms", toms, nullptr);
    v.setProperty ("direction", (int) direction, nullptr);
    v.setProperty ("density", density, nullptr);
    v.setProperty ("intensity", intensity, nullptr);
    v.setProperty ("flams", flams, nullptr);
    v.setProperty ("dynamics", (int) dynamics, nullptr);
    v.setProperty ("kickUnder", (int) kickUnder, nullptr);
    v.setProperty ("ending", (int) ending, nullptr);
    v.setProperty ("placement", (int) placement, nullptr);
    v.setProperty ("replace", (int) replace, nullptr);
    v.setProperty ("different", differentEachTime, nullptr);
    v.setProperty ("seed", seed, nullptr);
    v.setProperty ("slot", slot, nullptr);
    return v;
}

FillSettings FillSettings::fromValueTree (const juce::ValueTree& v)
{
    FillSettings s;
    if (! v.isValid())
        return s;
    auto en = [&] (const char* id, int def, int max) { return juce::jlimit (0, max, (int) v.getProperty (id, def)); };
    s.type = (FillType) en ("type", 0, numFillTypes - 1);
    s.length = (FillLength) en ("length", 1, 4);
    s.subdivision = (FillSubdivision) en ("subdivision", 0, 4);
    s.toms = juce::jlimit (2, 5, (int) v.getProperty ("toms", 4));
    s.direction = (TomDirection) en ("direction", 0, 3);
    s.density = juce::jlimit (0.0, 1.0, (double) v.getProperty ("density", 0.85));
    s.intensity = juce::jlimit (0.0, 1.0, (double) v.getProperty ("intensity", 0.7));
    s.flams = juce::jlimit (0.0, 1.0, (double) v.getProperty ("flams", 0.0));
    s.dynamics = (FillDynamics) en ("dynamics", 0, 3);
    s.kickUnder = (KickUnder) en ("kickUnder", 1, 4);
    s.ending = (FillEnding) en ("ending", 0, 3);
    s.placement = (FillPlacement) en ("placement", 2, 4);
    s.replace = (FillReplace) en ("replace", 0, 2);
    s.differentEachTime = (bool) v.getProperty ("different", true);
    s.seed = (int) v.getProperty ("seed", 1);
    s.slot = juce::jlimit (0, 7, (int) v.getProperty ("slot", 0));
    return s;
}

} // namespace di
