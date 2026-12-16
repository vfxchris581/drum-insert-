#pragma once

#include <juce_data_structures/juce_data_structures.h>
#include <vector>

namespace di
{

enum class DrumCategory { kick = 0, snare, hihat, tom, cymbal, percussion, other };

juce::String toString (DrumCategory);
DrumCategory drumCategoryFromString (const juce::String&);

/** What a kit piece *is*, independent of the note any instrument uses for it.
    Editor lanes and instrument note maps are matched through roles. */
enum class DrumRole
{
    none = 0,
    kick, snare, snareSideStick, snareRimshot,
    hihatClosed, hihatPedal, hihatOpen,
    tom1, tom2, tom3, tom4, floorTom1, floorTom2,
    crash1, crash2, china, splash, ride, rideBell,
    cowbell, tambourine
};

juce::String toString (DrumRole);
DrumRole drumRoleFromString (const juce::String&);
DrumCategory categoryOf (DrumRole);

/** Recognises a kit piece from a sound name as instruments report it, e.g. "Kick Open",
    "Snare Rimshot", "Hi-Hat Closed Tip", "Rack Tom 2", "Floor Tom 1", "Chinese Cymbal".
    Articulations that are not the plain hit (flams, rolls, chokes, edges...) give none. */
DrumRole inferDrumRole (const juce::String& name);

/** One editor lane: a named drum sound and where it is sent (slot + MIDI note). */
struct DrumLane
{
    int uid = 0;                 // stable identity used by notes; never reused within a map
    juce::String name;
    DrumCategory category = DrumCategory::other;
    DrumRole role = DrumRole::none;
    int slot = 0;                // rack slot index
    int note = 36;               // MIDI note the hosted instrument expects
    bool muted = false;
    bool solo = false;

    bool operator== (const DrumLane&) const = default;
};

/** The user-editable mapping from editor lanes to hosted instruments. */
class DrumMap
{
public:
    DrumMap() = default;

    /** General MIDI percussion (GM Level 1, notes 35-81) arranged as a metal kit. */
    static DrumMap generalMidiKit();

    const juce::String& getName() const noexcept { return name; }
    void setName (const juce::String& n) { name = n; }

    const std::vector<DrumLane>& getLanes() const noexcept { return lanes; }
    int getNumLanes() const noexcept { return (int) lanes.size(); }
    const DrumLane* findLane (int uid) const noexcept;
    int indexOf (int uid) const noexcept;               // -1 if absent
    const DrumLane* findLaneFor (int slot, int note) const noexcept;

    /** Returns the uid of the new lane. */
    int addLane (DrumLane lane, int insertIndex = -1);
    void removeLane (int uid);
    void updateLane (const DrumLane& lane);             // matched by uid
    void moveLane (int uid, int newIndex);
    void setAllLanesSlot (int slot);

    bool anySolo() const noexcept;
    bool isAudible (const DrumLane&) const noexcept;

    juce::ValueTree toValueTree() const;
    static DrumMap fromValueTree (const juce::ValueTree&);

    bool operator== (const DrumMap&) const = default;

private:
    juce::String name { "General MIDI" };
    std::vector<DrumLane> lanes;
    int nextUid = 1;
};

/** Standard General MIDI Level 1 percussion name for a note (35-81), empty otherwise. */
juce::String generalMidiDrumName (int note);

} // namespace di
