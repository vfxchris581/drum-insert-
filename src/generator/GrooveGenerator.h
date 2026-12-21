#pragma once

#include "../core/DrumDocument.h"

namespace di
{

enum class MetalStyle
{
    thrash = 0, death, technicalDeath, progressive, metalcore, deathcore, black, power,
    groove, heavy, djent, melodicDeath, doom, industrial
};
inline constexpr int numMetalStyles = 14;
juce::String toString (MetalStyle);
juce::StringArray metalStyleNames();

enum class GrooveFeel { automatic = 0, normal, halfTime, doubleTime };
enum class CymbalChoice { automatic = 0, hiHat, ride, china, crash };
enum class DoubleBassMode { automatic = 0, continuous, bursts, gallops };
enum class KickSubdivision { automatic = 0, sixteenths, sixteenthTriplets, eighths, thirtySecondBursts };
enum class RidePattern { automatic = 0, quarters, eighths, sixteenths, bellOffBeats, bellAndBow };
enum class CrashPlacement { phraseStarts = 0, everyBar, everyTwoBars, sectionChanges, off };

/** Note value a single bar is built on. Automatic: the style decides, as before. Lengths follow
    standard notation: each straight value halves the one before; a tuplet fits N even notes
    into its usual space (triplet 3 in 2, quintuplet 5 in 4, sextuplet 6 in 4, septuplet 7 in 4).
    The numbers are saved in projects: append only. */
enum class BarSubdivision
{
    automatic = 0, whole, half, quarter, eighth, sixteenth, thirtySecond,
    halfTriplet, quarterTriplet, eighthTriplet, sixteenthTriplet,
    quintuplet, septuplet, dottedQuarter, dottedEighth
};
inline constexpr int numBarSubdivisions = 15;
juce::String toString (BarSubdivision);
/** Length of one note in quarter notes (PPQ); 0 for automatic. */
double noteLength (BarSubdivision);

/** Which part of the kit plays every note of a bar's chosen note value. */
enum class SubdivisionVoice { automatic = 0, kick, cymbals, snare, kickAndCymbals };

/** Kinds of bar the generator can play. */
enum class BarType
{
    backbeat, backbeatDoubleBass, gallop, skank, syncopatedGroove,
    traditionalBlast, hammerBlast, bombBlast, gravityBlast,
    halfTimeGroove, breakdown, djentPolyrhythm, doomCrawl, industrial
};
juce::String toString (BarType);

/** Drum parts that can be generated independently. */
namespace parts
{
    inline constexpr int kick = 1, snare = 2, cymbals = 4, toms = 8, all = 15;
}
int partOf (DrumRole);

struct GeneratorSettings
{
    MetalStyle style = MetalStyle::thrash;
    GrooveFeel feel = GrooveFeel::automatic;
    CymbalChoice cymbal = CymbalChoice::automatic;
    int seed = 1;
    int phraseBars = 4;          // 2, 4 or 8
    double bpm = 160.0;          // used to keep subdivisions playable

    // 0..1 controls
    double intensity = 0.6;      // energy and density
    double doubleBass = 0.5;     // how much double bass
    double blasts = 0.4;         // how much blast beat (styles that use them)
    double fills = 0.5;          // how often and how long fills are
    double complexity = 0.4;     // syncopation, odd accents, groupings
    double ghostNotes = 0.3;     // snare ghost notes
    double cymbalActivity = 0.5; // cymbal density and accents
    double accents = 0.6;        // dynamic range of velocities
    double variation = 0.5;      // how much bars within a phrase differ

    // --- Double bass section (kick part only) ------------------------------------------------
    DoubleBassMode doubleBassMode = DoubleBassMode::automatic;
    KickSubdivision kickSubdivision = KickSubdivision::automatic;
    int burstLength = 4;         // notes per double bass burst (2..12)
    double kickDensity = 0.5;    // single-pedal kick density in grooves
    double kickVelocity = 0.75;  // overall kick level
    double kickAccents = 0.5;    // accent on pulses vs. in-between notes

    // --- Snare section ----------------------------------------------------------------------
    double snareDensity = 0.3;   // extra snare hits around the backbeat
    double rolls = 0.2;          // drags / short 32nd rolls into backbeats
    double flams = 0.15;         // flams on accented backbeats
    double snareVelocity = 0.75;
    double snareAccents = 0.5;

    // --- Cymbal section ---------------------------------------------------------------------
    RidePattern ridePattern = RidePattern::automatic;
    CrashPlacement crashPlacement = CrashPlacement::phraseStarts;
    double china = 0.35;         // china accents
    double splash = 0.15;        // splash accents
    double openHats = 0.4;       // open hi-hat barks before backbeats
    bool transitions = true;     // crash when the groove changes section

    // --- Note value per bar (index = bar number in the loop; missing bars are automatic) -----
    std::vector<BarSubdivision> barSubdivisions;
    SubdivisionVoice subdivisionVoice = SubdivisionVoice::automatic;

    BarSubdivision subdivisionFor (int bar) const
    {
        return juce::isPositiveAndBelow (bar, (int) barSubdivisions.size()) ? barSubdivisions[(size_t) bar]
                                                                            : BarSubdivision::automatic;
    }
};

struct GeneratedHit
{
    DrumRole role = DrumRole::kick;
    double start = 0.0;          // PPQ from the start of the generated range
    double length = 0.25;
    int velocity = 100;
};

/** What was decided for each bar (shown in the UI and used by tests). */
struct BarPlan
{
    BarType type = BarType::backbeat;
    bool fill = false;
    double fillStartPpq = 0.0;   // relative to bar start
    bool crashOnOne = false;
    BarSubdivision subdivision = BarSubdivision::automatic;
};

struct GeneratedGroove
{
    std::vector<GeneratedHit> hits;
    std::vector<BarPlan> bars;
    double barLength = 4.0;
};

/** Deterministic: the same settings, meter and bar range always give the same groove.
    Bars are numbered from the start of the loop, so regenerating bars 5-8 with the same
    seed reproduces what a whole-loop generation would have put there. */
class GrooveGenerator
{
public:
    static GeneratedGroove generate (const GeneratorSettings&, int numerator, int denominator,
                                     int firstBar, int numBars, int partsMask = parts::all);

    /** Bar plan only (cheap). */
    static std::vector<BarPlan> plan (const GeneratorSettings&, int numerator, int denominator, int firstBar, int numBars);
};

/** Replaces the notes of `partsMask` between bars [firstBar, firstBar + numBars) of the
    document with `groove`. Lanes are found by kit-piece role (preferring `slot`); missing
    kit pieces get a new General MIDI lane on `slot`. Notes outside the range, and notes
    of other parts, are untouched. */
/** Lane for a kit piece: on `slot` if there is one, else any lane with that role, else a new
    General MIDI lane on `slot`. Returns 0 if the role has no General MIDI note. */
int laneForRole (DrumMap&, DrumRole, int slot);

void writeGroove (DrumDocument&, DrumMap&, const GeneratedGroove&, int firstBar, int numBars, int partsMask, int slot);

} // namespace di
