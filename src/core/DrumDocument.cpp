#include "DrumDocument.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace di
{

namespace
{
    constexpr double eps = 1.0e-9;
    const int validDenominators[] = { 1, 2, 4, 8, 16, 32 };
}

int DrumDocument::getNumBars() const noexcept
{
    return juce::jmax (1, (int) std::ceil (lengthPpq / getBarLength() - 1.0e-6));
}

void DrumDocument::setTimeSignature (int num, int den)
{
    const auto bars = getNumBars();
    numerator = juce::jlimit (1, 32, num);
    denominator = std::find (std::begin (validDenominators), std::end (validDenominators), den) != std::end (validDenominators)
                      ? den : 4;
    setLength (bars * getBarLength());
}

void DrumDocument::setLength (double ppq)
{
    lengthPpq = juce::jlimit (0.25, maxLoopLength, ppq);
    normalise();
}

const DrumNote* DrumDocument::find (int id) const noexcept
{
    for (const auto& n : notes)
        if (n.id == id)
            return &n;
    return nullptr;
}

DrumNote* DrumDocument::find (int id) noexcept
{
    for (auto& n : notes)
        if (n.id == id)
            return &n;
    return nullptr;
}

int DrumDocument::add (DrumNote n)
{
    if (! (n.start >= -eps && n.start < lengthPpq - eps))
        return 0;

    n.id = nextId++;
    notes.push_back (n);
    normalise();
    return find (n.id) != nullptr ? n.id : 0;
}

NoteIds DrumDocument::addAll (std::vector<DrumNote> notesToAdd)
{
    NoteIds ids;
    for (auto& n : notesToAdd)
    {
        if (! (n.start >= -eps && n.start < lengthPpq - eps))
            continue;
        n.id = nextId++;
        ids.insert (n.id);
        notes.push_back (n);
    }

    normalise();

    NoteIds kept;
    for (auto id : ids)
        if (find (id) != nullptr)
            kept.insert (id);
    return kept;
}

void DrumDocument::remove (const NoteIds& ids)
{
    notes.erase (std::remove_if (notes.begin(), notes.end(), [&ids] (const DrumNote& n) { return ids.count (n.id) > 0; }),
                 notes.end());
}

void DrumDocument::removeLane (int laneUid)
{
    notes.erase (std::remove_if (notes.begin(), notes.end(), [laneUid] (const DrumNote& n) { return n.lane == laneUid; }),
                 notes.end());
}

void DrumDocument::normalise()
{
    for (auto& n : notes)
    {
        if (std::abs (n.start) < eps) n.start = 0.0;
        n.velocity = juce::jlimit (1, 127, n.velocity);
        n.length = juce::jlimit (minLength, lengthPpq, n.length);
    }

    notes.erase (std::remove_if (notes.begin(), notes.end(), [this] (const DrumNote& n)
                 {
                     return ! (n.start >= 0.0 && n.start < lengthPpq) || n.lane <= 0;
                 }),
                 notes.end());

    // Two hits on the same drum at the same instant: keep the newest (highest id).
    std::sort (notes.begin(), notes.end(), [] (const DrumNote& a, const DrumNote& b)
               {
                   if (a.lane != b.lane) return a.lane < b.lane;
                   if (std::abs (a.start - b.start) > eps) return a.start < b.start;
                   return a.id > b.id;
               });
    notes.erase (std::unique (notes.begin(), notes.end(), [] (const DrumNote& a, const DrumNote& b)
                 {
                     return a.lane == b.lane && std::abs (a.start - b.start) <= eps;
                 }),
                 notes.end());

    std::sort (notes.begin(), notes.end(), [] (const DrumNote& a, const DrumNote& b)
               {
                   return std::abs (a.start - b.start) > eps ? a.start < b.start : a.id < b.id;
               });
}

Pattern DrumDocument::compile (const DrumMap& map) const
{
    Pattern p (lengthPpq);
    std::vector<PatternNote> out;
    out.reserve (notes.size());

    for (const auto& n : notes)
        if (const auto* lane = map.findLane (n.lane); lane != nullptr && map.isAudible (*lane))
            out.push_back ({ n.start, n.length, lane->slot, lane->note, n.velocity });

    p.setNotes (std::move (out));
    return p;
}

juce::ValueTree DrumDocument::toValueTree() const
{
    juce::ValueTree tree ("DRUMDOC");
    tree.setProperty ("length", exactDouble (lengthPpq), nullptr);
    tree.setProperty ("num", numerator, nullptr);
    tree.setProperty ("den", denominator, nullptr);
    tree.setProperty ("nextId", nextId, nullptr);

    for (const auto& n : notes)
    {
        juce::ValueTree nt ("N");
        nt.setProperty ("id", n.id, nullptr);
        nt.setProperty ("lane", n.lane, nullptr);
        nt.setProperty ("s", exactDouble (n.start), nullptr);
        nt.setProperty ("l", exactDouble (n.length), nullptr);
        nt.setProperty ("v", n.velocity, nullptr);
        tree.appendChild (nt, nullptr);
    }

    return tree;
}

DrumDocument DrumDocument::fromValueTree (const juce::ValueTree& tree)
{
    DrumDocument d;

    if (! tree.hasType ("DRUMDOC"))
        return d;

    d.numerator = juce::jlimit (1, 32, (int) tree.getProperty ("num", 4));
    const int den = tree.getProperty ("den", 4);
    d.denominator = std::find (std::begin (validDenominators), std::end (validDenominators), den) != std::end (validDenominators) ? den : 4;
    d.lengthPpq = juce::jlimit (0.25, maxLoopLength, readExactDouble (tree.getProperty ("length"), 16.0));

    int maxId = 0;
    for (const auto& nt : tree)
    {
        if (! nt.hasType ("N"))
            continue;

        DrumNote n;
        n.id = nt.getProperty ("id", 0);
        n.lane = nt.getProperty ("lane", 0);
        n.start = readExactDouble (nt.getProperty ("s"), 0.0);
        n.length = readExactDouble (nt.getProperty ("l"), 0.25);
        n.velocity = nt.getProperty ("v", 100);

        if (n.id <= 0 || d.find (n.id) != nullptr)
            continue;

        maxId = juce::jmax (maxId, n.id);
        d.notes.push_back (n);
    }

    d.nextId = juce::jmax ((int) tree.getProperty ("nextId", 1), maxId + 1);
    d.normalise();
    return d;
}

DrumDocument DrumDocument::fromPattern (const Pattern& pattern, DrumMap& map)
{
    DrumDocument d;
    d.lengthPpq = pattern.getLengthPpq();

    for (const auto& pn : pattern.getNotes())
    {
        const auto* lane = map.findLaneFor (pn.slot, pn.note);
        int laneUid = lane != nullptr ? lane->uid : 0;

        if (laneUid == 0)
        {
            auto name = generalMidiDrumName (pn.note);
            if (name.isEmpty())
                name = "Note " + juce::String (pn.note);
            const auto role = inferDrumRole (name);
            laneUid = map.addLane ({ 0, name, categoryOf (role), role, pn.slot, pn.note });
        }

        d.notes.push_back ({ d.nextId++, laneUid, pn.startPpq, pn.lengthPpq, pn.velocity });
    }

    d.normalise();
    return d;
}

//==============================================================================
namespace edit
{

double wrap (double ppq, double length) noexcept
{
    if (length <= 0.0)
        return 0.0;

    auto r = std::fmod (ppq, length);
    if (r < 0.0) r += length;
    if (r >= length - eps) r = 0.0;
    return r;
}

NoteIds move (DrumDocument& doc, const DrumMap& map, const NoteIds& ids, double deltaPpq, int deltaLanes)
{
    const auto len = doc.getLength();
    std::vector<DrumNote> moved;

    for (auto id : ids)
        if (auto* n = doc.find (id))
        {
            auto copy = *n;
            copy.start = wrap (copy.start + deltaPpq, len);

            if (deltaLanes != 0 && map.getNumLanes() > 0)
            {
                const auto idx = map.indexOf (copy.lane);
                if (idx >= 0)
                    copy.lane = map.getLanes()[(size_t) juce::jlimit (0, map.getNumLanes() - 1, idx + deltaLanes)].uid;
            }

            moved.push_back (copy);
        }

    // Re-add with new ids last, so a moved note wins over one it lands on.
    doc.remove (ids);
    NoteIds created;
    for (auto& n : moved)
        if (auto id = doc.add (n))
            created.insert (id);

    NoteIds alive;
    for (auto id : created)
        if (doc.find (id) != nullptr)
            alive.insert (id);
    return alive;
}

void setLength (DrumDocument& doc, const NoteIds& ids, double newLength)
{
    for (auto id : ids)
        if (auto* n = doc.find (id))
            n->length = newLength;
    doc.normalise();
}

void resize (DrumDocument& doc, const NoteIds& ids, double deltaLength)
{
    for (auto id : ids)
        if (auto* n = doc.find (id))
            n->length += deltaLength;
    doc.normalise();
}

void setVelocity (DrumDocument& doc, const NoteIds& ids, int velocity)
{
    for (auto id : ids)
        if (auto* n = doc.find (id))
            n->velocity = velocity;
    doc.normalise();
}

void changeVelocity (DrumDocument& doc, const NoteIds& ids, int delta)
{
    for (auto id : ids)
        if (auto* n = doc.find (id))
            n->velocity += delta;
    doc.normalise();
}

NoteIds duplicate (DrumDocument& doc, const NoteIds& ids, double offsetPpq)
{
    std::vector<DrumNote> copies;
    for (auto id : ids)
        if (const auto* n = doc.find (id))
        {
            auto c = *n;
            c.start = wrap (c.start + offsetPpq, doc.getLength());
            copies.push_back (c);
        }

    NoteIds created;
    for (auto& c : copies)
        if (auto id = doc.add (c))
            created.insert (id);

    // add() may drop an older copy that a later one landed on; keep only survivors.
    NoteIds alive;
    for (auto id : created)
        if (doc.find (id) != nullptr)
            alive.insert (id);
    return alive;
}

NoteIds quantize (DrumDocument& doc, const NoteIds& ids, double grid, double strength, double swing)
{
    if (grid <= 0.0)
        return ids;

    strength = juce::jlimit (0.0, 1.0, strength);
    swing = juce::jlimit (0.0, 1.0, swing);

    std::vector<DrumNote> updated;
    for (auto id : ids)
        if (const auto* n = doc.find (id))
        {
            const auto index = std::llround (n->start / grid);
            auto target = (double) index * grid;
            if (index % 2 != 0)
                target += swing * 0.5 * grid;

            auto c = *n;
            c.start = wrap (n->start + (target - n->start) * strength, doc.getLength());
            updated.push_back (c);
        }

    doc.remove (ids);
    NoteIds created;
    for (auto& c : updated)
        if (auto id = doc.add (c))
            created.insert (id);

    NoteIds alive;
    for (auto id : created)
        if (doc.find (id) != nullptr)
            alive.insert (id);
    return alive;
}

Clipboard copy (const DrumDocument& doc, const NoteIds& ids)
{
    Clipboard clip;
    double first = std::numeric_limits<double>::max(), last = 0.0;

    for (auto id : ids)
        if (const auto* n = doc.find (id))
        {
            clip.notes.push_back (*n);
            first = juce::jmin (first, n->start);
            last = juce::jmax (last, n->start + n->length);
        }

    for (auto& n : clip.notes)
        n.start -= first;

    clip.span = clip.notes.empty() ? 0.0 : last - first;
    return clip;
}

NoteIds paste (DrumDocument& doc, const Clipboard& clip, double atPpq)
{
    NoteIds created;
    for (auto n : clip.notes)
    {
        n.start = wrap (atPpq + n.start, doc.getLength());
        if (auto id = doc.add (n))
            created.insert (id);
    }

    NoteIds alive;
    for (auto id : created)
        if (doc.find (id) != nullptr)
            alive.insert (id);
    return alive;
}

void setLoopLength (DrumDocument& doc, double newLength, bool repeat)
{
    const auto oldLength = doc.getLength();
    const auto original = doc.getNotes();
    doc.setLength (newLength);

    if (! repeat || doc.getLength() <= oldLength)
        return;

    for (double offset = oldLength; offset < doc.getLength() - eps; offset += oldLength)
        for (auto n : original)
        {
            n.start += offset;
            if (n.start < doc.getLength() - eps)
                doc.add (n);
        }
}

int noteAt (const DrumDocument& doc, int lane, double ppq, double tolerance) noexcept
{
    int best = 0;
    double bestStart = -1.0;

    for (const auto& n : doc.getNotes())
        if (n.lane == lane && ppq >= n.start - tolerance && ppq <= n.start + juce::jmax (n.length, tolerance))
            if (n.start > bestStart)
            {
                best = n.id;
                bestStart = n.start;
            }

    return best;
}

NoteIds notesInRange (const DrumDocument& doc, const DrumMap& map, double fromPpq, double toPpq,
                      int firstLaneIndex, int lastLaneIndex)
{
    if (fromPpq > toPpq) std::swap (fromPpq, toPpq);
    if (firstLaneIndex > lastLaneIndex) std::swap (firstLaneIndex, lastLaneIndex);

    NoteIds ids;
    for (const auto& n : doc.getNotes())
    {
        const auto idx = map.indexOf (n.lane);
        if (idx >= firstLaneIndex && idx <= lastLaneIndex && n.start + n.length > fromPpq && n.start < toPpq)
            ids.insert (n.id);
    }
    return ids;
}

NoteIds allNotes (const DrumDocument& doc)
{
    NoteIds ids;
    for (const auto& n : doc.getNotes())
        ids.insert (n.id);
    return ids;
}

} // namespace edit
} // namespace di
