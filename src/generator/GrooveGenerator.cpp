#include "GrooveGenerator.h"

#include <array>
#include <cmath>
#include <map>

namespace di
{

//==============================================================================
juce::String toString (MetalStyle s)
{
    return metalStyleNames()[(int) s];
}

juce::StringArray metalStyleNames()
{
    return { "Thrash", "Death", "Technical Death", "Progressive", "Metalcore", "Deathcore", "Black",
             "Power", "Groove", "Traditional Heavy", "Djent", "Melodic Death", "Doom", "Industrial" };
}

juce::String toString (BarType t)
{
    static const char* names[] = { "Backbeat", "Double bass", "Gallop", "Skank beat", "Syncopated groove",
                                   "Traditional blast", "Hammer blast", "Bomb blast", "Gravity blast",
                                   "Half-time groove", "Breakdown", "Djent polyrhythm", "Doom crawl", "Industrial" };
    return names[(int) t];
}

juce::String toString (BarSubdivision v)
{
    static const char* names[] = { "Auto", "Whole notes", "Half notes", "Quarter notes", "8th notes", "16th notes", "32nd notes",
                                   "Half-note triplets", "Quarter-note triplets", "8th-note triplets", "16th triplets (sextuplets)",
                                   "Quintuplets (5 per beat)", "Septuplets (7 per beat)", "Dotted quarters", "Dotted 8ths" };
    static_assert (std::size (names) == numBarSubdivisions);
    return names[(int) v];
}

double noteLength (BarSubdivision v)
{
    switch (v)
    {
        case BarSubdivision::automatic:        return 0.0;
        case BarSubdivision::whole:            return 4.0;
        case BarSubdivision::half:             return 2.0;
        case BarSubdivision::quarter:          return 1.0;
        case BarSubdivision::eighth:           return 0.5;
        case BarSubdivision::sixteenth:        return 0.25;
        case BarSubdivision::thirtySecond:     return 0.125;
        case BarSubdivision::halfTriplet:      return 4.0 / 3.0;
        case BarSubdivision::quarterTriplet:   return 2.0 / 3.0;
        case BarSubdivision::eighthTriplet:    return 1.0 / 3.0;
        case BarSubdivision::sixteenthTriplet: return 1.0 / 6.0;
        case BarSubdivision::quintuplet:       return 1.0 / 5.0;
        case BarSubdivision::septuplet:        return 1.0 / 7.0;
        case BarSubdivision::dottedQuarter:    return 1.5;
        case BarSubdivision::dottedEighth:     return 0.75;
    }
    return 0.0;
}

int partOf (DrumRole r)
{
    switch (categoryOf (r))
    {
        case DrumCategory::kick:   return parts::kick;
        case DrumCategory::snare:  return parts::snare;
        case DrumCategory::tom:    return parts::toms;
        case DrumCategory::hihat:
        case DrumCategory::cymbal:
        case DrumCategory::percussion: return parts::cymbals;
        case DrumCategory::other:  break;
    }
    return 0;
}

namespace
{
//==============================================================================
// Deterministic randomness: every decision draws from a stream keyed by what it decides,
// so regenerating one part or one bar range never shifts the randomness of the others.
uint64_t mix (uint64_t x)
{
    x += 0x9e3779b97f4a7c15ull;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
    return x ^ (x >> 31);
}

class Rng
{
public:
    Rng (int seed, int a, int b = 0, int c = 0)
        : state (mix (mix (mix ((uint64_t) (uint32_t) seed) ^ (uint64_t) (uint32_t) a) ^ ((uint64_t) (uint32_t) b << 20))
                 ^ ((uint64_t) (uint32_t) c << 40)) {}

    double next() noexcept
    {
        state = mix (state);
        return (double) (state >> 11) * (1.0 / 9007199254740992.0);
    }

    bool chance (double p) noexcept { return next() < p; }
    int nextInt (int n) noexcept { return n <= 0 ? 0 : juce::jmin (n - 1, (int) (next() * n)); }
    int range (int lo, int hi) noexcept { return lo + nextInt (hi - lo + 1); }

    template <size_t N>
    int pickWeighted (const std::array<double, N>& w) noexcept
    {
        double total = 0.0;
        for (auto v : w) total += juce::jmax (0.0, v);
        if (total <= 0.0) return 0;
        auto r = next() * total;
        for (size_t i = 0; i < N; ++i)
        {
            r -= juce::jmax (0.0, w[i]);
            if (r < 0.0) return (int) i;
        }
        return (int) N - 1;
    }

private:
    uint64_t state;
};

enum Stream { sPlan = 1, sSection, sKick, sSnare, sCymbal, sFill, sVel, sMotif, sGroups };

constexpr int numBarTypes = 14;
using Weights = std::array<double, numBarTypes>;

//                              bb   bbDB gall skank sync trad hamm bomb grav half brkd djnt doom indu
const Weights styleWeights[numMetalStyles] = {
    Weights { 3.0, 2.0, 2.0, 5.0, 1.0, 1.0, 0.0, 0.5, 0.0, 0.5, 0.3, 0.0, 0.0, 0.0 }, // thrash
    Weights { 1.0, 3.0, 1.0, 2.0, 1.0, 3.0, 1.0, 3.0, 1.0, 1.0, 0.5, 0.0, 0.0, 0.0 }, // death
    Weights { 0.5, 3.0, 1.0, 1.0, 2.0, 3.0, 1.0, 3.0, 2.0, 1.0, 0.5, 0.5, 0.0, 0.0 }, // technical death
    Weights { 2.0, 1.5, 0.5, 0.5, 3.0, 0.5, 0.0, 0.5, 0.0, 2.0, 0.5, 2.0, 0.0, 0.0 }, // progressive
    Weights { 2.0, 2.0, 1.0, 0.5, 2.0, 0.5, 0.0, 0.5, 0.0, 2.0, 4.0, 0.5, 0.0, 0.0 }, // metalcore
    Weights { 0.5, 2.0, 0.5, 0.5, 1.0, 2.0, 1.0, 2.0, 1.0, 2.0, 5.0, 0.5, 0.0, 0.0 }, // deathcore
    Weights { 0.5, 2.0, 0.5, 2.0, 0.3, 5.0, 1.0, 3.0, 0.5, 0.5, 0.0, 0.0, 0.0, 0.0 }, // black
    Weights { 2.0, 5.0, 3.0, 1.0, 0.5, 0.0, 0.0, 0.5, 0.0, 0.5, 0.0, 0.0, 0.0, 0.0 }, // power
    Weights { 3.0, 1.5, 1.0, 0.5, 5.0, 0.0, 0.0, 0.0, 0.0, 2.0, 1.0, 0.0, 0.0, 0.0 }, // groove
    Weights { 5.0, 1.0, 3.0, 1.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0 }, // traditional heavy
    Weights { 0.5, 1.0, 0.0, 0.0, 2.0, 0.0, 0.0, 0.0, 0.0, 2.0, 2.0, 6.0, 0.0, 0.0 }, // djent
    Weights { 1.5, 4.0, 2.0, 2.0, 1.0, 2.0, 0.5, 2.0, 0.0, 1.0, 0.5, 0.0, 0.0, 0.0 }, // melodic death
    Weights { 1.0, 0.3, 0.0, 0.0, 0.5, 0.0, 0.0, 0.0, 0.0, 3.0, 0.5, 0.0, 6.0, 0.0 }, // doom
    Weights { 2.0, 1.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.5, 0.0, 0.0, 5.0 }, // industrial
};

bool isBlast (BarType t)      { return t == BarType::traditionalBlast || t == BarType::hammerBlast || t == BarType::bombBlast || t == BarType::gravityBlast; }
bool isDoubleBass (BarType t) { return t == BarType::backbeatDoubleBass || t == BarType::gallop || t == BarType::bombBlast; }
bool isSlow (BarType t)       { return t == BarType::halfTimeGroove || t == BarType::breakdown || t == BarType::doomCrawl; }

Weights adjustedWeights (const GeneratorSettings& s)
{
    auto w = styleWeights[(int) s.style];

    for (int i = 0; i < numBarTypes; ++i)
    {
        const auto t = (BarType) i;
        if (isDoubleBass (t))            w[(size_t) i] *= 2.0 * s.doubleBass;   // 0 = no double bass at all
        if (isBlast (t))                 w[(size_t) i] *= 2.0 * s.blasts;
        if (isBlast (t) || isDoubleBass (t) || t == BarType::skank)
                                         w[(size_t) i] *= 0.4 + 1.2 * s.intensity;
        if (isSlow (t))                  w[(size_t) i] *= 1.4 - s.intensity;
        if (t == BarType::syncopatedGroove || t == BarType::djentPolyrhythm)
                                         w[(size_t) i] *= 0.5 + 1.5 * s.complexity;

        // An explicit feel is a rule, not a hint.
        if (s.feel == GrooveFeel::halfTime && ! (isSlow (t) || t == BarType::djentPolyrhythm))
            w[(size_t) i] = 0.0;
        if (s.feel == GrooveFeel::doubleTime)
            w[(size_t) i] *= (isBlast (t) || t == BarType::skank) ? 3.0 : (isSlow (t) ? 0.0 : 1.0);
        if (s.feel == GrooveFeel::normal && isSlow (t))
            w[(size_t) i] = 0.0;
    }

    double total = 0.0;
    for (auto v : w) total += v;
    if (total <= 1.0e-9)
    {
        if (s.feel == GrooveFeel::halfTime)        w[(size_t) BarType::halfTimeGroove] = 1.0;
        else if (s.feel == GrooveFeel::doubleTime) w[(size_t) BarType::skank] = 1.0;
        else                                       w[(size_t) BarType::backbeat] = 1.0;
    }
    return w;
}

//==============================================================================
struct Meter
{
    int num = 4, den = 4;
    double step = 0.25;              // 16th note in PPQ (32nd for x/32)
    int steps = 16;                  // steps per bar
    double barLength = 4.0;
    std::vector<int> groups;         // group start steps (beats, or 2+3 groupings)
    std::vector<int> groupLengths;

    int backbeatGroup (int i) const noexcept { return i % 2 == 1; }
};

Meter makeMeter (int num, int den, const GeneratorSettings& s, int phrase)
{
    Meter m;
    m.num = num;
    m.den = den;
    m.barLength = num * 4.0 / den;
    m.step = den <= 16 ? 0.25 : 4.0 / den;
    m.steps = juce::jmax (1, (int) std::lround (m.barLength / m.step));
    const auto pulseSteps = juce::jmax (1, (int) std::lround ((4.0 / den) / m.step));

    std::vector<int> pulsesPerGroup;
    if (den <= 4)
    {
        pulsesPerGroup.assign ((size_t) num, 1);
    }
    else
    {
        // Odd meters: groups of 3 and 2 pulses (7/8 = 3+2+2 ...). Progressive styles rotate them.
        int n = num;
        while (n > 4) { pulsesPerGroup.push_back (3); n -= 3; }
        if (n == 4)      { pulsesPerGroup.push_back (2); pulsesPerGroup.push_back (2); }
        else if (n >= 2) { pulsesPerGroup.push_back (n); }
        else if (n == 1) { if (pulsesPerGroup.empty()) pulsesPerGroup.push_back (1); else pulsesPerGroup.back() += 1; }

        if (s.style == MetalStyle::progressive || s.style == MetalStyle::djent || s.style == MetalStyle::technicalDeath)
        {
            Rng r (s.seed, sGroups, phrase);
            std::rotate (pulsesPerGroup.begin(), pulsesPerGroup.begin() + r.nextInt ((int) pulsesPerGroup.size()), pulsesPerGroup.end());
        }
    }

    int pos = 0;
    for (auto p : pulsesPerGroup)
    {
        m.groups.push_back (pos);
        m.groupLengths.push_back (p * pulseSteps);
        pos += p * pulseSteps;
    }

    return m;
}

//==============================================================================
struct BarContext
{
    const GeneratorSettings& s;
    const Meter& m;
    BarPlan plan;
    int bar = 0;              // absolute bar number
    int phrase = 0;
    int barInPhrase = 0;
    double offset = 0.0;      // PPQ of the bar inside the generated range
    std::vector<GeneratedHit>* out = nullptr;
    int partsMask = parts::all;
    double fillStart = 1.0e9; // PPQ inside the bar where the fill takes over
};

int velocity (Rng& r, const GeneratorSettings& s, int base, double strength)
{
    const auto v = base + strength * (8.0 + 22.0 * s.accents) + (r.next() - 0.5) * 6.0;
    return juce::jlimit (1, 127, (int) std::lround (v));
}

int kickVelocity (Rng& r, const GeneratorSettings& s, int base, double strength)
{
    return velocity (r, s, base + (int) std::lround ((s.kickVelocity - 0.75) * 60.0), strength * (0.4 + 1.2 * s.kickAccents));
}

int snareVelocity (Rng& r, const GeneratorSettings& s, int base, double strength)
{
    // Ghost notes keep their level; the knob moves the main hits.
    const auto shift = base < 60 ? 0 : (int) std::lround ((s.snareVelocity - 0.75) * 60.0);
    return velocity (r, s, base + shift, strength * (0.4 + 1.2 * s.snareAccents));
}

void add (BarContext& c, DrumRole role, double posInBar, int vel, double length = 0.25)
{
    if ((partOf (role) & c.partsMask) == 0 || posInBar < -1.0e-9 || posInBar >= c.m.barLength - 1.0e-9)
        return;
    c.out->push_back ({ role, c.offset + posInBar, juce::jmax (DrumDocument::minLength, length), vel });
}

bool inFill (const BarContext& c, double posInBar) { return posInBar >= c.fillStart - 1.0e-9; }

std::vector<int> backbeatSteps (const Meter& m)
{
    std::vector<int> r;
    for (size_t i = 0; i < m.groups.size(); ++i)
        if (i % 2 == 1)
            r.push_back (m.groups[i]);
    if (r.empty()) r.push_back (m.groups.back());
    return r;
}

int halfTimeStep (const Meter& m) { return m.groups[m.groups.size() / 2]; }

bool contains (const std::vector<int>& v, int x) { return std::find (v.begin(), v.end(), x) != v.end(); }

//==============================================================================
DrumRole chooseCymbal (const BarContext& c, Rng& r)
{
    switch (c.s.cymbal)
    {
        case CymbalChoice::hiHat: return DrumRole::hihatClosed;
        case CymbalChoice::ride:  return DrumRole::ride;
        case CymbalChoice::china: return DrumRole::china;
        case CymbalChoice::crash: return DrumRole::crash1;
        case CymbalChoice::automatic: break;
    }

    const auto t = c.plan.type;
    const auto st = c.s.style;

    if (t == BarType::breakdown || (t == BarType::halfTimeGroove && (st == MetalStyle::metalcore || st == MetalStyle::deathcore)))
        return r.chance (0.75) ? DrumRole::china : DrumRole::crash1;
    if (t == BarType::djentPolyrhythm)
        return r.chance (0.5) ? DrumRole::china : (r.chance (0.5) ? DrumRole::ride : DrumRole::hihatClosed);
    if (t == BarType::doomCrawl)
        return r.chance (0.6) ? DrumRole::ride : DrumRole::crash1;
    if (t == BarType::industrial)
        return DrumRole::hihatClosed;
    if (isBlast (t))
    {
        if (st == MetalStyle::black) return r.chance (0.6) ? DrumRole::crash1 : DrumRole::ride;
        if (st == MetalStyle::deathcore || st == MetalStyle::technicalDeath) return r.chance (0.5) ? DrumRole::china : DrumRole::ride;
        return r.chance (0.7) ? DrumRole::ride : DrumRole::crash1;
    }
    if (isDoubleBass (t) || t == BarType::skank)
    {
        if (st == MetalStyle::power || st == MetalStyle::thrash) return r.chance (0.5) ? DrumRole::crash1 : DrumRole::ride;
        return r.chance (0.65) ? DrumRole::ride : DrumRole::china;
    }
    if (st == MetalStyle::melodicDeath || st == MetalStyle::power)
        return r.chance (0.5) ? DrumRole::ride : DrumRole::hihatClosed;
    return r.chance (0.8) ? DrumRole::hihatClosed : DrumRole::ride;
}

/** The repeating kick figure for a phrase, mutated per bar by `variation`. */
std::vector<bool> kickMotif (const BarContext& c, double density, bool avoidBackbeat)
{
    const auto& m = c.m;
    Rng motif (c.s.seed, sMotif, c.phrase, (int) c.plan.type);
    std::vector<bool> hits ((size_t) m.steps, false);
    const auto bb = backbeatSteps (m);

    // Build half a bar (or the whole bar for odd meters) and repeat it, so grooves feel composed.
    const bool repeatHalves = m.steps % 2 == 0 && m.den <= 4 && m.num % 2 == 0;
    const int len = repeatHalves ? m.steps / 2 : m.steps;

    for (int i = 0; i < len; ++i)
    {
        const bool strong = contains (m.groups, i);
        hits[(size_t) i] = i == 0 || motif.chance (density * (strong ? 1.3 : (i % 2 == 0 ? 0.9 : 0.6)));
    }
    if (repeatHalves)
        for (int i = 0; i < len; ++i)
            hits[(size_t) (i + len)] = hits[(size_t) i];

    if (avoidBackbeat)
        for (auto b : bb)
            hits[(size_t) b] = false;

    // Per-bar mutation: move, add or drop a hit (never in the first bar of a phrase).
    if (c.barInPhrase > 0)
    {
        Rng mut (c.s.seed, sKick, c.bar, 7);
        const int changes = (int) std::round (c.s.variation * 3.0 * mut.next());
        for (int k = 0; k < changes; ++k)
        {
            const auto i = 1 + mut.nextInt (m.steps - 1);
            if (avoidBackbeat && contains (bb, i)) continue;
            hits[(size_t) i] = ! hits[(size_t) i];
        }
    }

    return hits;
}

//==============================================================================
void generateKick (BarContext& c, Rng& r)
{
    const auto& m = c.m;
    const auto& s = c.s;
    const auto t = c.plan.type;
    const auto bb = backbeatSteps (m);
    const double bpm = s.bpm > 0.0 ? s.bpm : 160.0;

    auto kickAt = [&] (double pos, double strength)
    {
        if (! inFill (c, pos) || isDoubleBass (t) || isBlast (t))
            add (c, DrumRole::kick, pos, kickVelocity (r, s, 108, strength), m.step);
    };

    // Continuous double bass with alternating feet (leading foot slightly stronger).
    auto doubleBassRun = [&] (int fromStep, int toStep, bool triplets)
    {
        if (s.kickSubdivision == KickSubdivision::sixteenthTriplets) triplets = true;
        if (s.kickSubdivision == KickSubdivision::sixteenths)        triplets = false;

        if (triplets && m.den <= 4)
        {
            const double t16 = 1.0 / 6.0;  // 16th-note triplets
            int k = 0;
            for (double p = fromStep * m.step; p < toStep * m.step - 1.0e-9; p += t16, ++k)
                add (c, DrumRole::kick, p, kickVelocity (r, s, 104, k % 2 == 0 ? 0.35 : -0.15), t16);
            return;
        }
        const int stride = s.kickSubdivision == KickSubdivision::eighths ? 2 : 1;
        for (int i = fromStep; i < toStep; i += stride)
            add (c, DrumRole::kick, i * m.step, kickVelocity (r, s, 104, contains (m.groups, i) ? 0.5 : (i % 2 == 0 ? 0.2 : -0.2)), m.step);
    };

    // A burst of `burstLength` notes ending right before `endStep` (32nds when asked).
    auto burstBefore = [&] (int endStep)
    {
        const auto n = juce::jlimit (2, 12, s.burstLength);
        const auto len = s.kickSubdivision == KickSubdivision::thirtySecondBursts ? m.step * 0.5
                         : (s.kickSubdivision == KickSubdivision::sixteenthTriplets ? 1.0 / 6.0 : m.step);
        const auto end = endStep * m.step;
        for (int k = 0; k < n; ++k)
        {
            const auto p = end - (n - k) * len;
            if (p >= -1.0e-9 && ! inFill (c, p))
                add (c, DrumRole::kick, juce::jmax (0.0, p), kickVelocity (r, s, 100, k == 0 ? 0.3 : -0.1), len);
        }
    };

    auto gallopBar = [&]
    {
        // Per beat: "x . x x" (8th + two 16ths) or the reverse gallop "x x . x".
        const bool reverse = Rng (s.seed, sKick, c.phrase, 3).chance (0.35);
        for (size_t g = 0; g < m.groups.size(); ++g)
        {
            const int g0 = m.groups[g];
            const int len = m.groupLengths[g];
            if (len >= 4)
            {
                const int pat[] = { 0, reverse ? 1 : 2, 3 };
                for (int k = 0; k < 3; ++k)
                    add (c, DrumRole::kick, (g0 + pat[k]) * m.step, kickVelocity (r, s, 106, k == 0 ? 0.6 : -0.1), m.step);
            }
            else
            {
                for (int k = 0; k < len; ++k)
                    add (c, DrumRole::kick, (g0 + k) * m.step, kickVelocity (r, s, 104, k == 0 ? 0.5 : -0.1), m.step);
            }
        }
    };

    const auto densityScale = 0.4 + 1.2 * s.kickDensity;

    switch (t)
    {
        case BarType::backbeat:
        case BarType::industrial:
        {
            for (size_t g = 0; g < m.groups.size(); ++g)
                if (g % 2 == 0 || (t == BarType::industrial))
                    kickAt (m.groups[g] * m.step, g == 0 ? 0.8 : 0.4);

            if (t == BarType::industrial && s.intensity > 0.5)
                for (int i = 0; i < m.steps; i += 2)
                    if (! contains (m.groups, i)) kickAt (i * m.step, -0.2);

            // Pickups: an 8th before the backbeat, a 16th before the downbeat.
            if (t == BarType::backbeat)
                for (auto b : bb)
                    if (r.chance ((0.15 + 0.5 * s.complexity) * densityScale)) kickAt ((b - 2) * m.step, -0.1);
            if (t == BarType::backbeat && r.chance (0.3 * s.complexity))
                kickAt ((m.steps - 1) * m.step, -0.3);
            break;
        }

        case BarType::backbeatDoubleBass:
        {
            const bool autoTriplets = (s.style == MetalStyle::power || s.style == MetalStyle::melodicDeath || s.style == MetalStyle::death)
                                      && m.den <= 4 && bpm <= 190.0 && Rng (s.seed, sKick, c.phrase, 99).chance (0.25);
            auto mode = s.doubleBassMode;
            if (mode == DoubleBassMode::automatic)
                mode = (s.doubleBass >= 0.45 || s.intensity > 0.75) ? DoubleBassMode::continuous : DoubleBassMode::bursts;

            if (mode == DoubleBassMode::gallops)
            {
                gallopBar();
            }
            else if (mode == DoubleBassMode::continuous)
            {
                doubleBassRun (0, m.steps, autoTriplets);
            }
            else
            {
                // Bursts into each backbeat and into the next bar, single kicks on the pulses.
                kickAt (0.0, 0.8);
                for (auto b : bb)
                    burstBefore (b);
                burstBefore (m.steps);
            }
            break;
        }

        case BarType::gallop:
            gallopBar();
            break;

        case BarType::skank:
            for (auto g : m.groups) kickAt (g * m.step, 0.5);
            for (size_t g = 0; g < m.groups.size(); ++g)
                if (m.groupLengths[g] >= 6) kickAt ((m.groups[g] + 4) * m.step, 0.2);
            break;

        case BarType::syncopatedGroove:
        case BarType::breakdown:
        {
            const auto density = ((t == BarType::breakdown ? 0.25 : 0.2) + 0.35 * s.intensity + 0.15 * s.complexity) * densityScale;
            const auto motif = kickMotif (c, density, true);
            for (int i = 0; i < m.steps; ++i)
                if (motif[(size_t) i]) kickAt (i * m.step, contains (m.groups, i) ? 0.6 : 0.0);

            // Double bass bursts inside grooves (e.g. before the snare) when the knob asks for it.
            if (s.doubleBassMode != DoubleBassMode::gallops && r.chance (s.doubleBass * 0.7))
                burstBefore (bb[(size_t) r.nextInt ((int) bb.size())]);

            // Breakdown: drop a whole beat of silence for impact now and then.
            if (t == BarType::breakdown && r.chance (0.3 + 0.3 * s.variation) && m.groups.size() >= 3)
            {
                const auto g = 1 + r.nextInt ((int) m.groups.size() - 1);
                const auto from = m.groups[(size_t) g] * m.step;
                c.out->erase (std::remove_if (c.out->begin(), c.out->end(), [&] (const GeneratedHit& h)
                              {
                                  return h.role == DrumRole::kick && h.start > c.offset + from - 1.0e-9
                                         && h.start < c.offset + from + m.groupLengths[(size_t) g] * m.step - 1.0e-9;
                              }), c.out->end());
            }
            break;
        }

        case BarType::halfTimeGroove:
        case BarType::doomCrawl:
        {
            kickAt (0.0, 0.8);
            const auto density = (t == BarType::doomCrawl ? 0.08 + 0.12 * s.intensity : 0.15 + 0.25 * s.intensity) * densityScale;
            const auto ht = halfTimeStep (m);
            for (int i = 1; i < m.steps; ++i)
                if (i != ht && r.chance (density * (i % 2 == 0 ? 1.0 : 0.5)))
                    kickAt (i * m.step, -0.1);
            if (r.chance (s.doubleBass * 0.5))
                burstBefore (ht);
            break;
        }

        case BarType::djentPolyrhythm:
        {
            // A figure of odd length (5, 7, 9 or 11 sixteenths) cycling across the bar line.
            Rng fig (s.seed, sMotif, c.phrase, 1234);
            const int lengths[] = { 5, 7, 9, 11 };
            const int L = lengths[fig.nextInt (4)];
            std::vector<bool> cell ((size_t) L, false);
            cell[0] = true;
            for (int i = 1; i < L; ++i)
                cell[(size_t) i] = fig.chance (0.2 + 0.3 * s.intensity);
            const auto phase = (long long) c.bar * m.steps;
            for (int i = 0; i < m.steps; ++i)
                if (cell[(size_t) ((phase + i) % L)])
                    kickAt (i * m.step, ((phase + i) % L) == 0 ? 0.6 : 0.0);
            break;
        }

        case BarType::traditionalBlast:
        {
            const bool eighths = bpm > 220.0 || s.intensity < 0.35;
            for (int i = 0; i < m.steps; i += eighths ? 4 : 2)
                add (c, DrumRole::kick, i * m.step, kickVelocity (r, s, 104, contains (m.groups, i) ? 0.4 : 0.0), m.step);
            break;
        }

        case BarType::hammerBlast:
        {
            const int stride = (s.intensity > 0.8 && bpm <= 200.0) ? 1 : 2;
            for (int i = 0; i < m.steps; i += stride)
                add (c, DrumRole::kick, i * m.step, kickVelocity (r, s, 106, contains (m.groups, i) ? 0.4 : 0.0), m.step);
            break;
        }

        case BarType::bombBlast:
            doubleBassRun (0, m.steps, false);
            break;
        // (gallop handled above)

        case BarType::gravityBlast:
            for (auto g : m.groups)
                add (c, DrumRole::kick, g * m.step, kickVelocity (r, s, 108, 0.5), m.step);
            break;
    }
}

void generateSnare (BarContext& c, Rng& r)
{
    const auto& m = c.m;
    const auto& s = c.s;
    const auto t = c.plan.type;
    const auto bb = backbeatSteps (m);
    const double bpm = s.bpm > 0.0 ? s.bpm : 160.0;

    auto snareAt = [&] (double pos, int base, double strength, DrumRole role = DrumRole::snare)
    {
        if (! inFill (c, pos))
            add (c, role, pos, snareVelocity (r, s, base, strength), m.step);
    };

    switch (t)
    {
        case BarType::backbeat:
        case BarType::backbeatDoubleBass:
        case BarType::gallop:
        case BarType::syncopatedGroove:
        case BarType::industrial:
            for (auto b : bb) snareAt (b * m.step, 118, 0.7);
            break;

        case BarType::halfTimeGroove:
        case BarType::breakdown:
        case BarType::djentPolyrhythm:
            snareAt (halfTimeStep (m) * m.step, 120, 0.8);
            break;

        case BarType::doomCrawl:
            if (s.intensity > 0.6) for (auto b : bb) snareAt (b * m.step, 118, 0.7);
            else snareAt (halfTimeStep (m) * m.step, 120, 0.8);
            break;

        case BarType::skank:
            // Snare on the off-beats between the kick pulses.
            for (size_t g = 0; g < m.groups.size(); ++g)
                for (int k = 2; k < m.groupLengths[g]; k += 4)
                    snareAt ((m.groups[g] + k) * m.step, 112, 0.3);
            break;

        case BarType::traditionalBlast:
        {
            const bool eighths = bpm > 220.0 || s.intensity < 0.35;
            for (int i = eighths ? 2 : 1; i < m.steps; i += eighths ? 4 : 2)
                snareAt (i * m.step, 102, contains (m.groups, i - 1) ? 0.3 : 0.0);
            break;
        }

        case BarType::hammerBlast:
        {
            const int stride = (s.intensity > 0.8 && bpm <= 200.0) ? 1 : 2;
            for (int i = 0; i < m.steps; i += stride)
                snareAt (i * m.step, 108, contains (m.groups, i) ? 0.4 : 0.0);
            break;
        }

        case BarType::bombBlast:
            for (int i = 0; i < m.steps; i += 2)
                snareAt (i * m.step, 104, contains (m.groups, i) ? 0.4 : 0.0);
            break;

        case BarType::gravityBlast:
        {
            // One-handed roll against the rim: 16ths, or 32nds at moderate tempos, accented in 8ths.
            const bool thirtySeconds = bpm <= 150.0 && s.intensity > 0.7;
            const double stepLen = thirtySeconds ? m.step * 0.5 : m.step;
            int k = 0;
            for (double p = 0.0; p < m.barLength - 1.0e-9; p += stepLen, ++k)
                if (! inFill (c, p))
                    add (c, DrumRole::snare, p, snareVelocity (r, s, 92, (k % (thirtySeconds ? 4 : 2)) == 0 ? 0.6 : -0.3), stepLen);
            break;
        }
    }

    // Ghost notes: grooves only.
    const bool groovy = ! isBlast (t) && t != BarType::skank && t != BarType::industrial && t != BarType::breakdown;
    if (groovy && s.ghostNotes > 0.0)
    {
        Rng g (s.seed, sSnare, c.bar, 55);
        const auto main = (t == BarType::halfTimeGroove || t == BarType::breakdown || t == BarType::djentPolyrhythm || t == BarType::doomCrawl)
                              ? std::vector<int> { halfTimeStep (m) } : bb;
        for (int i = 1; i < m.steps; ++i)
        {
            const bool nearMain = std::any_of (main.begin(), main.end(), [i] (int b) { return std::abs (b - i) <= 0; });
            if (! nearMain && i % 2 == 1 && g.chance (s.ghostNotes * 0.45))
                snareAt (i * m.step, 32, -0.2);
        }
    }

    // A 16th pickup into a backbeat now and then (complexity).
    if (groovy && r.chance (0.25 * s.complexity) && ! bb.empty())
        snareAt ((bb.back() - 1) * m.step, 70, -0.2);

    if (! groovy)
        return;

    const auto mainHits = (t == BarType::halfTimeGroove || t == BarType::breakdown || t == BarType::djentPolyrhythm || t == BarType::doomCrawl)
                              ? std::vector<int> { halfTimeStep (m) } : bb;

    // Extra snare hits on off-beat 8ths (snare density).
    for (size_t g = 0; g < m.groups.size(); ++g)
    {
        const auto pos = m.groups[g] + juce::jmin (2, m.groupLengths[g] - 1);
        if (! contains (mainHits, pos) && pos < m.steps && r.chance (s.snareDensity * 0.35))
            snareAt (pos * m.step, 96, 0.0);
    }

    // Drag / short 32nd roll leading into a main hit.
    if (r.chance (s.rolls * 0.5))
    {
        const auto target = mainHits[(size_t) r.nextInt ((int) mainHits.size())];
        const auto t32 = m.step * 0.5;
        const int n = r.range (2, 4);
        for (int k = 0; k < n; ++k)
        {
            const auto p = target * m.step - (n - k) * t32;
            if (p >= 0.0 && ! inFill (c, p))
                add (c, DrumRole::snare, p, juce::jlimit (1, 127, 50 + k * 12), t32);
        }
    }

    // Flams: a soft grace note a 64th-triplet before an accented main hit.
    for (auto hit : mainHits)
        if (r.chance (s.flams * 0.5))
        {
            const auto p = hit * m.step - 1.0 / 24.0;
            if (p >= 0.0 && ! inFill (c, p))
                add (c, DrumRole::snare, p, juce::jlimit (1, 127, (int) std::lround (45 + r.next() * 15)), 1.0 / 24.0);
        }
}

void generateCymbals (BarContext& c, Rng& r)
{
    const auto& m = c.m;
    const auto& s = c.s;
    const auto t = c.plan.type;
    Rng choice (s.seed, sCymbal, c.phrase, (int) t);
    const auto cym = chooseCymbal (c, choice);
    const auto bb = backbeatSteps (m);

    auto cymAt = [&] (DrumRole role, double pos, int base, double strength)
    {
        if (! inFill (c, pos))
            add (c, role, pos, velocity (r, s, base, strength), m.step);
    };

    // Rate: quarters, 8ths or 16ths (16ths only make sense on closed hats).
    int stride = s.cymbalActivity < 0.33 ? 4 : (s.cymbalActivity < 0.72 ? 2 : 1);
    if (stride == 1 && cym != DrumRole::hihatClosed) stride = 2;

    const bool explicitRide = cym == DrumRole::ride && s.ridePattern != RidePattern::automatic;
    if (explicitRide)
    {
        switch (s.ridePattern)
        {
            case RidePattern::quarters:   stride = 4; break;
            case RidePattern::eighths:    stride = 2; break;
            case RidePattern::sixteenths: stride = 1; break;
            default:                      stride = 2; break;
        }
    }
    if (t == BarType::doomCrawl) stride = juce::jmax (stride, 4);
    if (t == BarType::industrial && cym == DrumRole::hihatClosed) stride = s.cymbalActivity > 0.4 ? 1 : 2;

    if (t == BarType::traditionalBlast)
    {
        // Cymbal rides on the kick hits.
        const bool eighths = s.bpm > 220.0 || s.intensity < 0.35;
        for (int i = 0; i < m.steps; i += eighths ? 4 : 2)
            cymAt (cym, i * m.step, 108, contains (m.groups, i) ? 0.4 : 0.0);
    }
    else if (t == BarType::breakdown && Rng (s.seed, sCymbal, c.phrase, 77).chance (0.5))
    {
        // Cymbal follows the guitar chugs (the kick figure). Collect first: adding hits
        // while iterating the same vector would invalidate the iteration.
        std::vector<double> kickPositions;
        for (const auto& h : *c.out)
            if (h.role == DrumRole::kick && h.start >= c.offset - 1.0e-9 && h.start < c.offset + m.barLength - 1.0e-9)
                kickPositions.push_back (h.start - c.offset);
        for (auto pos : kickPositions)
            cymAt (cym, pos, 112, 0.2);
    }
    else
    {
        for (int i = 0; i < m.steps; i += stride)
        {
            const bool onPulse = contains (m.groups, i);
            auto role = cym;
            if (explicitRide && s.ridePattern == RidePattern::bellOffBeats && ! onPulse)  role = DrumRole::rideBell;
            if (explicitRide && s.ridePattern == RidePattern::bellAndBow && onPulse)      role = DrumRole::rideBell;
            cymAt (role, i * m.step, cym == DrumRole::hihatClosed ? 96 : 104, onPulse ? 0.5 : (i % 2 == 0 ? 0.0 : -0.5));
        }
    }

    // Accents: open hat before backbeats, ride bell on off-beats, china stabs.
    if (cym == DrumRole::hihatClosed && ! isBlast (t))
        for (auto b : bb)
            if (b >= 2 && r.chance (s.openHats * 0.8))
            {
                const auto pos = (b - 2) * m.step;
                c.out->erase (std::remove_if (c.out->begin(), c.out->end(), [&] (const GeneratedHit& h)
                              { return h.role == DrumRole::hihatClosed && std::abs (h.start - (c.offset + pos)) < 1.0e-9; }),
                              c.out->end());
                cymAt (DrumRole::hihatOpen, pos, 100, 0.2);
            }

    if (cym == DrumRole::ride && ! explicitRide && ! isBlast (t) && r.chance (0.4 * s.complexity))
        for (size_t g = 0; g < m.groups.size(); ++g)
            if (m.groupLengths[g] >= 4)
                cymAt (DrumRole::rideBell, (m.groups[g] + m.groupLengths[g] / 2) * m.step, 100, 0.1);

    if (cym != DrumRole::china && r.chance (s.china * 0.6))
        cymAt (DrumRole::china, m.groups[(size_t) r.nextInt ((int) m.groups.size())] * m.step, 112, 0.6);

    if (r.chance (s.splash * 0.4))
    {
        const auto g = m.groups.size() - 1;
        cymAt (DrumRole::splash, (m.groups[g] + juce::jmin (2, m.groupLengths[g] - 1)) * m.step, 108, 0.3);
    }

    // Pedal hi-hat keeps time under ride/china grooves when the feet are free.
    if (cym != DrumRole::hihatClosed && ! isDoubleBass (t) && ! isBlast (t) && s.cymbalActivity > 0.45)
        for (auto b : bb)
            cymAt (DrumRole::hihatPedal, b * m.step, 80, -0.2);

    if (c.plan.crashOnOne)
    {
        c.out->erase (std::remove_if (c.out->begin(), c.out->end(), [&] (const GeneratedHit& h)
                      {
                          return (h.role == cym && cym != DrumRole::crash1) && std::abs (h.start - c.offset) < 1.0e-9;
                      }), c.out->end());
        add (c, DrumRole::crash1, 0.0, velocity (r, s, 122, 0.8), m.step);
    }

    // Crash 2 / china on downbeats of high-energy sections.
    if ((isBlast (t) || isDoubleBass (t)) && s.crashPlacement != CrashPlacement::off
        && s.cymbalActivity > 0.6 && c.barInPhrase == 2 && r.chance (0.6))
        add (c, cym == DrumRole::crash1 ? DrumRole::crash2 : DrumRole::crash1, 0.0, velocity (r, s, 118, 0.6), m.step);
}

/** Small bar-to-bar changes so repeating figures never sound pasted: cymbal accents,
    kick doubles, and a short pickup at the end of a phrase that has no fill. */
void addBarVariation (BarContext& c, Rng& r)
{
    const auto& m = c.m;
    const auto& s = c.s;
    const auto t = c.plan.type;
    if (s.variation <= 0.0)
        return;

    const auto barStart = c.offset, barEnd = c.offset + m.barLength;
    auto removeAt = [&] (DrumCategory cat, double pos)
    {
        c.out->erase (std::remove_if (c.out->begin(), c.out->end(), [&] (const GeneratedHit& h)
                      { return categoryOf (h.role) == cat && std::abs (h.start - (c.offset + pos)) < 1.0e-9; }), c.out->end());
    };
    auto hasHit = [&] (DrumRole role, double pos)
    {
        return std::any_of (c.out->begin(), c.out->end(), [&] (const GeneratedHit& h)
                            { return h.role == role && std::abs (h.start - (c.offset + pos)) < 1.0e-9; });
    };

    // 1. A cymbal accent (china / crash 2 / stack) on one pulse, different per bar.
    if (c.barInPhrase > 0 && r.chance (0.25 + 0.45 * s.variation * s.cymbalActivity))
    {
        const auto g = 1 + r.nextInt (juce::jmax (1, (int) m.groups.size() - 1));
        const auto pos = m.groups[(size_t) juce::jmin (g, (int) m.groups.size() - 1)] * m.step;
        if (! inFill (c, pos))
        {
            removeAt (DrumCategory::cymbal, pos);
            removeAt (DrumCategory::hihat, pos);
            add (c, r.chance (0.3 + 0.6 * s.china) ? DrumRole::china : DrumRole::crash2, pos, velocity (r, s, 116, 0.5), m.step);
        }
    }

    // 2. Kick double: a 16th right before a pulse (single-pedal grooves and blasts).
    if (! isDoubleBass (t) && r.chance (0.5 * s.variation))
    {
        const auto g = r.nextInt ((int) m.groups.size());
        const auto step = m.groups[(size_t) g] - 1;
        if (step > 0 && ! inFill (c, step * m.step) && ! hasHit (DrumRole::kick, step * m.step))
            add (c, DrumRole::kick, step * m.step, velocity (r, s, 96, -0.2), m.step);
    }

    // 3. Pickup into the next phrase when this phrase end has no fill.
    const bool phraseEnd = c.barInPhrase == juce::jlimit (1, 16, s.phraseBars) - 1;
    if (phraseEnd && ! c.plan.fill && r.chance (0.3 + 0.6 * s.variation))
    {
        const auto lastGroup = m.groups.back();
        const auto from = juce::jmax (lastGroup, m.steps - 2);
        for (int i = from; i < m.steps; ++i)
        {
            removeAt (DrumCategory::snare, i * m.step);
            removeAt (DrumCategory::hihat, i * m.step);
            add (c, r.chance (0.6) ? DrumRole::snare : DrumRole::tom1, i * m.step, velocity (r, s, 104, 0.2), m.step);
        }
    }

    // 4. Velocity contour differs a little per bar (phrasing).
    const auto lift = (r.next() - 0.5) * 8.0 * s.variation;
    for (auto& h : *c.out)
        if (h.start >= barStart - 1.0e-9 && h.start < barEnd - 1.0e-9)
            h.velocity = juce::jlimit (1, 127, (int) std::lround (h.velocity + lift));
}

void generateFill (BarContext& c, Rng& r)
{
    if (! c.plan.fill)
        return;

    const auto& m = c.m;
    const auto& s = c.s;
    const double bpm = s.bpm > 0.0 ? s.bpm : 160.0;
    const auto from = c.plan.fillStartPpq;
    const auto to = m.barLength;

    // Weighted fill types per style.
    enum Fill { tomRun, snareBuild, unisonTriplets, snareRoll, tomKick };
    std::array<double, 5> w { 3.0, 2.0, 1.0, 1.0, 1.5 };
    switch (s.style)
    {
        case MetalStyle::death: case MetalStyle::technicalDeath: case MetalStyle::black:
            w = { 2.0, 1.0, 1.0, 3.0, 2.0 }; break;
        case MetalStyle::progressive: case MetalStyle::djent:
            w = { 2.0, 1.0, 3.0, 1.0, 2.0 }; break;
        case MetalStyle::doom:
            w = { 4.0, 1.0, 0.0, 0.0, 1.0 }; break;
        case MetalStyle::metalcore: case MetalStyle::deathcore:
            w = { 2.0, 2.0, 2.0, 1.0, 3.0 }; break;
        default: break;
    }
    if (bpm > 200.0) w[3] = 0.0;
    const auto type = (Fill) r.pickWeighted (w);

    const DrumRole toms[] = { DrumRole::tom1, DrumRole::tom2, DrumRole::tom3, DrumRole::floorTom1, DrumRole::floorTom2 };
    const double stepLen = (s.style == MetalStyle::doom) ? m.step * 2.0 : m.step;
    const int n = (int) std::floor ((to - from) / stepLen + 1.0e-9);
    auto progress = [&] (int i) { return n <= 1 ? 1.0 : (double) i / (n - 1); };

    switch (type)
    {
        case tomRun:
            for (int i = 0; i < n; ++i)
            {
                const auto drum = toms[juce::jmin (4, (int) (progress (i) * 4.999))];
                add (c, drum, from + i * stepLen, velocity (r, s, 108, i % 2 == 0 ? 0.4 : -0.1), stepLen);
            }
            break;

        case snareBuild:
            for (int i = 0; i < n; ++i)
            {
                const bool last = i >= n - 2;
                add (c, last ? DrumRole::floorTom1 : DrumRole::snare, from + i * stepLen,
                     juce::jlimit (1, 127, (int) (70 + 57 * progress (i))), stepLen);
            }
            break;

        case unisonTriplets:
        {
            const double t16 = 1.0 / 6.0;
            const DrumRole cycle[] = { DrumRole::snare, DrumRole::tom1, DrumRole::kick, DrumRole::tom2, DrumRole::floorTom1, DrumRole::kick };
            int k = 0;
            for (double p = from; p < to - 1.0e-9; p += t16, ++k)
                add (c, cycle[k % 6], p, velocity (r, s, 106, k % 3 == 0 ? 0.4 : -0.1), t16);
            break;
        }

        case snareRoll:
        {
            const double t32 = m.step * 0.5;
            int k = 0;
            const auto rollEnd = to - m.step * 2.0;
            for (double p = from; p < rollEnd - 1.0e-9; p += t32, ++k)
                add (c, DrumRole::snare, p, juce::jlimit (1, 127, (int) (60 + 60 * (p - from) / juce::jmax (0.01, rollEnd - from))), t32);
            add (c, DrumRole::floorTom1, rollEnd, velocity (r, s, 118, 0.6), m.step);
            add (c, DrumRole::floorTom2, rollEnd + m.step, velocity (r, s, 120, 0.6), m.step);
            break;
        }

        case tomKick:
            for (int i = 0; i < n; ++i)
            {
                const auto p = from + i * stepLen;
                if (i % 2 == 0) add (c, toms[juce::jmin (4, (int) (progress (i) * 4.999))], p, velocity (r, s, 112, 0.3), stepLen);
                else            add (c, DrumRole::kick, p, velocity (r, s, 104, -0.1), stepLen);
            }
            break;
    }
}

//==============================================================================
/** Number of notes of length `d` that start inside the bar. The grid restarts on every bar. */
int gridSize (double barLength, double d) { return juce::jmax (1, (int) std::ceil (barLength / d - 1.0e-6)); }

/** A bar with a chosen note value. Every hit sits on that value's grid (so triplets never
    clash with 16ths), and one voice plays all of it. The bar type still shapes the pattern. */
void generateSubdivided (BarContext& c, Rng& r)
{
    const auto& m = c.m;
    const auto& s = c.s;
    const auto t = c.plan.type;
    const auto d = noteLength (c.plan.subdivision);
    const auto n = gridSize (m.barLength, d);
    const double bpm = s.bpm > 0.0 ? s.bpm : 160.0;
    const bool coarse = d >= 0.6;              // slower than 8th triplets

    auto pos = [d] (int k) { return k * d; };
    auto gridIndex = [&] (double p)            // grid note at p, or -1
    {
        const auto k = (int) std::lround (p / d);
        return k < n && std::abs (pos (k) - p) < 1.0e-6 ? k : -1;
    };

    std::vector<bool> pulse ((size_t) n, false), mainSnare ((size_t) n, false);
    for (auto g : m.groups)
        if (const auto k = gridIndex (g * m.step); k >= 0)
            pulse[(size_t) k] = true;

    // Main snare: the backbeats that exist on this grid, else beat 3, else the note nearest to it.
    bool anySnare = false;
    auto snareOnStep = [&] (int step)
    {
        if (const auto k = gridIndex (step * m.step); k > 0)
            mainSnare[(size_t) k] = anySnare = true;
    };
    if (! isSlow (t) && t != BarType::djentPolyrhythm)
        for (auto b : backbeatSteps (m)) snareOnStep (b);
    if (! anySnare)
        snareOnStep (halfTimeStep (m));
    if (! anySnare && n > 1)
        mainSnare[(size_t) juce::jlimit (1, n - 1, (int) std::lround (halfTimeStep (m) * m.step / d))] = true;

    // Who plays every note.
    bool leadKick = false, leadCymbal = false, leadSnare = false;
    const bool blastPattern = s.subdivisionVoice == SubdivisionVoice::automatic && (isBlast (t) || t == BarType::skank) && n > 1;
    switch (s.subdivisionVoice)
    {
        case SubdivisionVoice::kick:           leadKick = true; break;
        case SubdivisionVoice::cymbals:        leadCymbal = true; break;
        case SubdivisionVoice::snare:          leadSnare = true; break;
        case SubdivisionVoice::kickAndCymbals: leadKick = leadCymbal = true; break;
        case SubdivisionVoice::automatic:
            // 16ths and faster belong to the feet, slower values to the cymbal hand.
            leadKick = d < 0.26 && s.doubleBass > 0.02;
            leadCymbal = ! leadKick;
            break;
    }

    // A cymbal hand that isn't leading plays the fastest even part of the grid one hand can keep up.
    const auto perQuarter = 1.0 / d;
    const bool evenPerQuarter = std::abs (perQuarter - std::round (perQuarter)) < 1.0e-6;
    int cymbalStride = 1;
    if (evenPerQuarter)
    {
        const auto q = (int) std::lround (perQuarter);
        const auto limit = s.cymbalActivity < 0.33 ? 3.5 : 8.0;     // notes per second
        while (cymbalStride < q && (q % cymbalStride != 0 || q / cymbalStride * bpm / 60.0 > limit))
            ++cymbalStride;
    }

    // Kick figure for bars where the feet don't run: composed per phrase, like the other grooves.
    Rng motif (s.seed, sMotif, c.phrase, 4000 + (int) c.plan.subdivision);
    const auto density = (0.2 + 0.35 * s.intensity + 0.15 * s.complexity) * (0.4 + 1.2 * s.kickDensity);

    Rng choice (s.seed, sCymbal, c.phrase, (int) t);
    const auto cym = chooseCymbal (c, choice);
    const auto noteLen = juce::jmin (d, 1.0);

    // One cymbal accent on a later pulse, different per bar.
    int accentAt = -1;
    if (c.barInPhrase > 0 && r.chance ((0.25 + 0.45 * s.cymbalActivity) * s.variation))
        accentAt = gridIndex (m.groups[(size_t) r.nextInt ((int) m.groups.size())] * m.step);

    for (int k = 0; k < n; ++k)
    {
        const auto p = pos (k);
        const bool isPulse = pulse[(size_t) k] || k == 0, isMain = mainSnare[(size_t) k], even = k % 2 == 0;
        const bool motifHit = motif.chance (density * (isPulse ? 1.5 : 0.8));   // always drawn: keeps the figure stable
        const bool ghost = r.chance (s.ghostNotes * 0.3);
        const bool fill = inFill (c, p);
        bool kick = false, snare = false, cymbal = false;

        if (blastPattern)
        {
            switch (t)
            {
                case BarType::hammerBlast:  kick = snare = true; cymbal = k % cymbalStride == 0; break;
                case BarType::bombBlast:    kick = true; snare = even; cymbal = k % cymbalStride == 0; break;
                case BarType::gravityBlast: snare = true; kick = isPulse; cymbal = k % cymbalStride == 0; break;
                default:                    kick = cymbal = even; snare = ! even; break;   // traditional, skank
            }
        }
        else
        {
            kick = leadKick || k == 0 || (! isMain && (coarse || motifHit));
            cymbal = leadCymbal || k % cymbalStride == 0;
            snare = leadSnare || isMain;
        }

        if (kick && (! fill || leadKick || (blastPattern && t != BarType::gravityBlast)))
            add (c, DrumRole::kick, p, kickVelocity (r, s, leadKick ? 104 : 108, isPulse ? 0.5 : (even ? 0.1 : -0.2)), noteLen);

        if (fill)
            continue;

        if (snare)
        {
            const bool accent = blastPattern ? isPulse : isMain;
            add (c, DrumRole::snare, p, snareVelocity (r, s, accent ? 116 : (blastPattern ? 102 : 72), accent ? 0.7 : 0.0), noteLen);
        }
        else if (ghost && ! blastPattern && ! kick && ! isPulse && d < 0.6)
        {
            add (c, DrumRole::snare, p, snareVelocity (r, s, 32, -0.2), noteLen);
        }

        if (cymbal || k == accentAt || (k == 0 && c.plan.crashOnOne))
        {
            auto role = cym;
            if (cym == DrumRole::ride && ((s.ridePattern == RidePattern::bellAndBow && isPulse)
                                          || (s.ridePattern == RidePattern::bellOffBeats && ! isPulse)))
                role = DrumRole::rideBell;
            const bool crash = k == 0 && c.plan.crashOnOne;
            if (k == accentAt) role = cym != DrumRole::china && r.chance (0.3 + 0.6 * s.china) ? DrumRole::china : DrumRole::crash2;
            if (crash)         role = DrumRole::crash1;
            add (c, role, p, crash ? velocity (r, s, 122, 0.8)
                                   : velocity (r, s, cym == DrumRole::hihatClosed ? 96 : 104, isPulse ? 0.5 : (even ? 0.0 : -0.3)), noteLen);
        }
    }

    if (! c.plan.fill)
        return;

    // Fill on the same grid: down the toms, a snare build, or toms with kicks between.
    const int first = juce::jmax (0, (int) std::ceil (c.fillStart / d - 1.0e-6));
    const DrumRole toms[] = { DrumRole::tom1, DrumRole::tom2, DrumRole::tom3, DrumRole::floorTom1, DrumRole::floorTom2 };
    const int type = r.nextInt (3), count = n - first;
    for (int k = first; k < n; ++k)
    {
        const auto i = k - first;
        const auto progress = count <= 1 ? 1.0 : (double) i / (count - 1);
        auto drum = toms[juce::jmin (4, (int) (progress * 4.999))];
        if (type == 1 && i < count - 2)
            drum = DrumRole::snare;
        if (type == 2 && i % 2 == 1 && ! leadKick && ! blastPattern)
            drum = DrumRole::kick;
        add (c, drum, pos (k), velocity (r, s, 92 + (int) (20 * progress), pulse[(size_t) k] ? 0.4 : 0.0), noteLen);
    }
}

} // namespace

//==============================================================================
namespace
{
    /** Different styles must not share random choices for the same seed. */
    GeneratorSettings keyed (GeneratorSettings s)
    {
        s.seed = (int) (mix ((uint64_t) (uint32_t) s.seed * 131u + (uint64_t) s.style) & 0x7fffffff);
        return s;
    }
}

std::vector<BarPlan> GrooveGenerator::plan (const GeneratorSettings& settings, int num, int den, int firstBar, int numBars)
{
    const auto s = keyed (settings);
    std::vector<BarPlan> plans;
    const auto phraseBars = juce::jlimit (1, 16, s.phraseBars);
    const auto weights = adjustedWeights (s);

    // Plan one bar earlier than asked so "did the section change?" is known for the first bar.
    auto prevType = BarType::backbeat;
    for (int b = juce::jmax (0, firstBar - 1); b < firstBar + numBars; ++b)
    {
        const int phrase = b / phraseBars;
        const int inPhrase = b % phraseBars;
        const auto meter = makeMeter (num, den, s, phrase);

        Rng sec (s.seed, sSection, phrase);
        const auto primary = (BarType) sec.pickWeighted (weights);

        // Second half of a phrase may switch section (e.g. groove -> double bass -> blast).
        auto secondary = primary;
        if (phraseBars >= 4 && sec.chance (s.variation * 0.6))
        {
            auto w2 = weights;
            w2[(size_t) primary] *= 0.1;
            secondary = (BarType) sec.pickWeighted (w2);
        }

        BarPlan p;
        p.type = inPhrase < (phraseBars + 1) / 2 ? primary : secondary;

        switch (s.crashPlacement)
        {
            case CrashPlacement::phraseStarts:   p.crashOnOne = inPhrase == 0; break;
            case CrashPlacement::everyBar:       p.crashOnOne = true; break;
            case CrashPlacement::everyTwoBars:   p.crashOnOne = b % 2 == 0; break;
            case CrashPlacement::sectionChanges: p.crashOnOne = b == 0 || prevType != p.type; break;
            case CrashPlacement::off:            p.crashOnOne = false; break;
        }
        if (s.transitions && s.crashPlacement != CrashPlacement::off && b > 0 && prevType != p.type)
            p.crashOnOne = true;
        prevType = p.type;

        if (inPhrase == phraseBars - 1 && s.fills > 0.02)
        {
            Rng f (s.seed, sFill, b);
            if (f.chance (std::pow (s.fills, 0.6)))
            {
                p.fill = true;
                const int groupsToFill = s.fills < 0.4 ? 1 : (s.fills < 0.8 ? juce::jmax (1, (int) meter.groups.size() / 2)
                                                                            : (int) meter.groups.size());
                const auto g = juce::jmax (0, (int) meter.groups.size() - groupsToFill);
                p.fillStartPpq = meter.groups[(size_t) g] * meter.step;
            }
        }

        // A bar on its own note value: the fill needs at least one of those notes to play.
        p.subdivision = s.subdivisionFor (b);
        if (const auto d = noteLength (p.subdivision); d > 0.0 && p.fill
            && (gridSize (meter.barLength, d) - 1) * d < p.fillStartPpq - 1.0e-6)
            p.fill = false;

        if (b >= firstBar)
            plans.push_back (p);
    }

    return plans;
}

GeneratedGroove GrooveGenerator::generate (const GeneratorSettings& settings, int num, int den, int firstBar, int numBars, int partsMask)
{
    GeneratedGroove result;
    result.bars = plan (settings, num, den, firstBar, numBars);
    const auto s = keyed (settings);
    const auto phraseBars = juce::jlimit (1, 16, s.phraseBars);

    for (int i = 0; i < numBars; ++i)
    {
        const int bar = firstBar + i;
        const auto meter = makeMeter (num, den, s, bar / phraseBars);
        result.barLength = meter.barLength;

        BarContext c { s, meter, result.bars[(size_t) i] };
        c.bar = bar;
        c.phrase = bar / phraseBars;
        c.barInPhrase = bar % phraseBars;
        c.offset = i * meter.barLength;
        c.out = &result.hits;
        c.partsMask = parts::all;   // generate everything (kick feeds the cymbals), filter at the end
        c.fillStart = c.plan.fill ? c.plan.fillStartPpq : 1.0e9;

        if (c.plan.subdivision != BarSubdivision::automatic)
        {
            Rng sub (s.seed, 10, bar);
            generateSubdivided (c, sub);
            continue;
        }

        Rng kick (s.seed, sKick, bar), snare (s.seed, sSnare, bar), cym (s.seed, sCymbal, bar), fill (s.seed, sFill, bar, 1);
        generateKick (c, kick);
        generateSnare (c, snare);
        generateCymbals (c, cym);
        Rng var (s.seed, 9, bar);
        addBarVariation (c, var);
        generateFill (c, fill);
    }

    result.hits.erase (std::remove_if (result.hits.begin(), result.hits.end(),
                                       [partsMask] (const GeneratedHit& h) { return (partOf (h.role) & partsMask) == 0; }),
                       result.hits.end());
    return result;
}

//==============================================================================
int laneForRole (DrumMap& map, DrumRole role, int slot)
{
    for (const auto& l : map.getLanes())
        if (l.role == role && l.slot == slot)
            return l.uid;
    for (const auto& l : map.getLanes())
        if (l.role == role)
            return l.uid;

    const auto gm = DrumMap::generalMidiKit();
    for (const auto& l : gm.getLanes())
        if (l.role == role)
        {
            auto lane = l;
            lane.slot = slot;
            return map.addLane (lane);
        }
    return 0;
}

void writeGroove (DrumDocument& doc, DrumMap& map, const GeneratedGroove& groove, int firstBar, int numBars, int partsMask, int slot)
{
    const auto barLen = doc.getBarLength();
    const auto from = firstBar * barLen;
    const auto to = (firstBar + numBars) * barLen;

    if (to > doc.getLength() + 1.0e-9)
        doc.setLength (to);

    // Remove what the generator replaces.
    NoteIds old;
    for (const auto& n : doc.getNotes())
        if (const auto* lane = map.findLane (n.lane))
            if ((partOf (lane->role) & partsMask) != 0 && n.start >= from - 1.0e-9 && n.start < to - 1.0e-9)
                old.insert (n.id);
    doc.remove (old);

    std::map<DrumRole, int> laneFor;
    auto laneFor_ = [&] (DrumRole role)
    {
        if (auto it = laneFor.find (role); it != laneFor.end())
            return it->second;
        return laneFor[role] = laneForRole (map, role, slot);
    };

    std::vector<DrumNote> notes;
    notes.reserve (groove.hits.size());
    for (const auto& h : groove.hits)
        if (const auto lane = laneFor_ (h.role))
            notes.push_back ({ 0, lane, from + h.start, h.length, h.velocity });

    doc.addAll (std::move (notes));
}

} // namespace di
