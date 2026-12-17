#pragma once

#include "DrumDocument.h"

namespace di
{

/** How a human drummer deviates from the grid, per instrument group. */
struct HumanizeSettings
{
    struct Group
    {
        double timingMs = 6.0;    // maximum timing deviation (before the master amount)
        double velocity = 0.4;    // 0..1 velocity variation
        double feelMs = 0.0;      // constant push (-) / lay back (+), e.g. a laid-back snare
    };

    enum GroupIndex { kick = 0, snare, toms, cymbals, numGroups };

    double amount = 0.0;          // master 0..1; 0 = exact grid playback
    Group groups[numGroups];
    double footBalance = 0.3;     // 0..1 lead foot stronger in kick runs
    double handBalance = 0.3;     // 0..1 lead hand stronger in snare/tom runs
    double drift = 0.5;           // 0..1 how much timing wanders slowly (rushing/dragging) vs jitter
    double phraseDynamics = 0.3;  // 0..1 gentle per-bar energy changes
    double cymbalAccents = 0.5;   // 0..1 natural on-beat emphasis on hats/ride
    int seed = 1;

    bool operator== (const HumanizeSettings&) const;
    static HumanizeSettings defaults();
};

int humanizeGroupOf (DrumRole);

/** Builds the playback Pattern for `doc`, humanized. Deterministic for the same input.

    Musical constraints, always kept:
      - a hit never moves past the previous or next hit on the same lane (at most 35% of
        the gap), and never more than 25 ms in total;
      - ghost notes (velocity < 50) stay quiet and accents (>= 110) stay loud;
      - with amount = 0 the result equals DrumDocument::compile() exactly. */
Pattern compileHumanized (const DrumDocument&, const DrumMap&, const HumanizeSettings&, double bpm);

/** Writes the humanized timing and velocities into the notes themselves. */
void bakeHumanize (DrumDocument&, const DrumMap&, const HumanizeSettings&, double bpm);

} // namespace di
