#pragma once

#include <juce_data_structures/juce_data_structures.h>
#include <vector>

namespace di
{

/** Doubles written so they read back bit-for-bit (17 significant digits). */
juce::var exactDouble (double);
double readExactDouble (const juce::var&, double fallback);

/** One note of the drum performance. Times are in quarter notes (PPQ) from the loop start. */
struct PatternNote
{
    double startPpq = 0.0;
    double lengthPpq = 0.25;
    int slot = 0;          // hosted instrument slot index this note is sent to
    int note = 36;         // MIDI note number 0..127
    int velocity = 100;    // 1..127

    bool operator== (const PatternNote&) const = default;
};

/** An immutable-once-published loop of notes. The audio thread only reads it. */
class Pattern
{
public:
    static constexpr double minNoteLengthPpq = 1.0 / 128.0;

    Pattern() = default;
    explicit Pattern (double loopLengthPpq) : lengthPpq (loopLengthPpq) {}

    double getLengthPpq() const noexcept { return lengthPpq; }
    void setLengthPpq (double newLength);

    void addNote (PatternNote n);
    void setNotes (std::vector<PatternNote> newNotes) { notes = std::move (newNotes); normalise(); }
    const std::vector<PatternNote>& getNotes() const noexcept { return notes; }
    void clear() { notes.clear(); }

    /** Clamps every field to a valid range, drops notes outside the loop and sorts by start.
        Must be called (it is by addNote/fromValueTree) before the pattern is published. */
    void normalise();

    /** Index of the first note whose start is >= ppq (notes are sorted). */
    size_t lowerBound (double ppq) const noexcept;

    juce::ValueTree toValueTree() const;
    static Pattern fromValueTree (const juce::ValueTree&);

    bool operator== (const Pattern&) const = default;

private:
    double lengthPpq = 16.0; // 4 bars of 4/4
    std::vector<PatternNote> notes;
};

} // namespace di
