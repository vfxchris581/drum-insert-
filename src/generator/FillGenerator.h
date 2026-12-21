#pragma once

#include "GrooveGenerator.h"

namespace di
{

/*  Drum fill generator (the "Fills" page). Writes only fills: at the end of the last bar, or
    at the end of every 2/4/8 bars, replacing what was there for the fill's length. The same
    settings always give the same fills; "New Variation" changes the seed. */

enum class FillType
{
    automatic = 0, tomRun, snareBuild, snareRoll, sextuplets, linear, blastFill,
    tomKick, flamRun, accents, cymbalStack
};
inline constexpr int numFillTypes = 11;
juce::String toString (FillType);

enum class FillLength      { oneBeat = 0, twoBeats, halfBar, oneBar, twoBars };
enum class FillSubdivision { automatic = 0, eighths, sixteenths, sixteenthTriplets, thirtySeconds };
enum class TomDirection    { highToLow = 0, lowToHigh, bounce, random };
enum class FillDynamics    { crescendo = 0, flat, decrescendo, accented };
enum class KickUnder       { none = 0, quarters, everyOther, unison, doubleBass };
enum class FillEnding      { crashAndKick = 0, chinaAndKick, crashOnly, none };
enum class FillPlacement   { lastBar = 0, every2Bars, every4Bars, every8Bars, everyBar };
enum class FillReplace     { everything = 0, keepKick, keepKickAndCymbals };

struct FillSettings
{
    FillType type = FillType::automatic;
    FillLength length = FillLength::twoBeats;
    FillSubdivision subdivision = FillSubdivision::automatic;
    int toms = 4;                         // how many toms the fill moves over (2..5)
    TomDirection direction = TomDirection::highToLow;
    double density = 0.85;                // 0..1: how many of the steps are played
    double intensity = 0.7;               // 0..1: overall loudness
    double flams = 0.0;                   // 0..1: flammed accents
    FillDynamics dynamics = FillDynamics::crescendo;
    KickUnder kickUnder = KickUnder::quarters;
    FillEnding ending = FillEnding::crashAndKick;
    FillPlacement placement = FillPlacement::every4Bars;
    FillReplace replace = FillReplace::everything;
    bool differentEachTime = true;        // each fill in the loop is its own variation
    int seed = 1;
    int slot = 0;
    double bpm = 160.0;                   // keeps automatic subdivisions playable

    juce::ValueTree toValueTree() const;
    static FillSettings fromValueTree (const juce::ValueTree&);
};

struct GeneratedFill
{
    double start = 0.0, end = 0.0;        // PPQ in the loop
    FillType type = FillType::tomRun;     // the type actually played (resolves "automatic")
    std::vector<GeneratedHit> hits;       // absolute PPQ in the loop (ending hit may wrap to 0)
};

class FillGenerator
{
public:
    /** Fills for a loop of `numBars` bars in the given meter. Deterministic. */
    static std::vector<GeneratedFill> generate (const FillSettings&, int numerator, int denominator, int numBars);

    /** Replaces the fill regions in the document with the generated fills (one undo step
        when called inside EditorModel::perform). Returns the fills written. */
    static std::vector<GeneratedFill> write (DrumDocument&, DrumMap&, const FillSettings&);

    /** Step length in PPQ that a fill uses (after resolving "automatic"). */
    static double stepLength (const FillSettings&, FillType resolved);
};

} // namespace di
