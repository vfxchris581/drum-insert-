#pragma once

#include "DrumMap.h"
#include "Pattern.h"

#include <set>
#include <vector>

namespace di
{

/** A note as the editor sees it: placed on a lane (drum sound), not yet on a slot/note. */
struct DrumNote
{
    int id = 0;
    int lane = 0;              // DrumLane::uid
    double start = 0.0;        // PPQ from loop start
    double length = 0.25;      // PPQ
    int velocity = 100;        // 1..127

    bool operator== (const DrumNote&) const = default;
};

using NoteIds = std::set<int>;

/** The editable drum performance: a loop of notes on lanes. */
class DrumDocument
{
public:
    static constexpr double minLength = Pattern::minNoteLengthPpq;
    static constexpr double maxLoopLength = 4096.0;

    double getLength() const noexcept { return lengthPpq; }
    int getNumerator() const noexcept { return numerator; }
    int getDenominator() const noexcept { return denominator; }
    double getBarLength() const noexcept { return numerator * 4.0 / denominator; }
    int getNumBars() const noexcept;

    /** Changes the time signature, keeping the same number of bars. */
    void setTimeSignature (int num, int den);
    /** Sets the loop length. Notes beyond the end are removed. */
    void setLength (double ppq);

    const std::vector<DrumNote>& getNotes() const noexcept { return notes; }
    const DrumNote* find (int id) const noexcept;
    DrumNote* find (int id) noexcept;

    /** Adds a note (id assigned, values clamped). Returns its id, or 0 if outside the loop. */
    int add (DrumNote n);
    /** Adds many notes with one normalisation pass. Returns the ids of those kept. */
    NoteIds addAll (std::vector<DrumNote> notesToAdd);
    void remove (const NoteIds&);
    void removeLane (int laneUid);
    void clear() { notes.clear(); }

    /** Clamps all values, keeps notes inside the loop, sorts, and removes exact duplicates
        (same lane, same start) keeping the most recently added. */
    void normalise();

    /** Builds the real-time Pattern: each note is sent to its lane's slot and MIDI note.
        Notes on missing, muted or non-soloed lanes are left out. */
    Pattern compile (const DrumMap&) const;

    juce::ValueTree toValueTree() const;
    static DrumDocument fromValueTree (const juce::ValueTree&);

    /** Converts a slot/note pattern into lanes of `map`, adding lanes it lacks. */
    static DrumDocument fromPattern (const Pattern&, DrumMap& map);

    bool operator== (const DrumDocument&) const = default;

private:
    double lengthPpq = 16.0;
    int numerator = 4, denominator = 4;
    std::vector<DrumNote> notes;
    int nextId = 1;
};

/** Edit operations. All keep the document normalised. */
namespace edit
{
    /** Wraps a position into [0, length). */
    double wrap (double ppq, double length) noexcept;

    /** Moves notes by `deltaPpq` (wrapping around the loop) and by `deltaLanes` lane rows
        in `map` order (clamped). Moved notes get new ids, which are returned; a moved
        note replaces any note it lands exactly on. */
    NoteIds move (DrumDocument&, const DrumMap&, const NoteIds&, double deltaPpq, int deltaLanes);

    void setLength (DrumDocument&, const NoteIds&, double newLength);
    void resize (DrumDocument&, const NoteIds&, double deltaLength);
    void setVelocity (DrumDocument&, const NoteIds&, int velocity);
    void changeVelocity (DrumDocument&, const NoteIds&, int delta);

    /** Copies notes `offsetPpq` later (wrapping). Returns the new ids. */
    NoteIds duplicate (DrumDocument&, const NoteIds&, double offsetPpq);

    /** Moves each note start toward the nearest grid line by `strength` (0..1).
        `swing` (0..1) delays every second grid line by up to half a grid step
        (0 = straight, 1/3 ~ triplet feel, 1 = 75% swing). Returns the notes' new ids. */
    NoteIds quantize (DrumDocument&, const NoteIds&, double grid, double strength, double swing);

    struct Clipboard
    {
        std::vector<DrumNote> notes;   // starts relative to the earliest copied note
        double span = 0.0;
        bool isEmpty() const noexcept { return notes.empty(); }
    };

    Clipboard copy (const DrumDocument&, const NoteIds&);
    NoteIds paste (DrumDocument&, const Clipboard&, double atPpq);

    /** Changes the loop length; when growing with `repeat`, the old loop is copied to fill. */
    void setLoopLength (DrumDocument&, double newLength, bool repeat);

    /** Id of the note on `lane` whose span contains `ppq` (with tolerance), or 0. */
    int noteAt (const DrumDocument&, int lane, double ppq, double tolerance) noexcept;

    NoteIds notesInRange (const DrumDocument&, const DrumMap&, double fromPpq, double toPpq,
                          int firstLaneIndex, int lastLaneIndex);
    NoteIds allNotes (const DrumDocument&);
}

} // namespace di
