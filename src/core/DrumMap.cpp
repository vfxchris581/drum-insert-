#include "DrumMap.h"

#include <algorithm>

namespace di
{

juce::String toString (DrumCategory c)
{
    switch (c)
    {
        case DrumCategory::kick:       return "kick";
        case DrumCategory::snare:      return "snare";
        case DrumCategory::hihat:      return "hihat";
        case DrumCategory::tom:        return "tom";
        case DrumCategory::cymbal:     return "cymbal";
        case DrumCategory::percussion: return "percussion";
        case DrumCategory::other:      break;
    }
    return "other";
}

DrumCategory drumCategoryFromString (const juce::String& s)
{
    for (auto c : { DrumCategory::kick, DrumCategory::snare, DrumCategory::hihat, DrumCategory::tom,
                    DrumCategory::cymbal, DrumCategory::percussion })
        if (s == toString (c))
            return c;
    return DrumCategory::other;
}

namespace
{
    struct RoleName { DrumRole role; const char* id; DrumCategory category; };
    const RoleName roleNames[] = {
        { DrumRole::kick, "kick", DrumCategory::kick },
        { DrumRole::snare, "snare", DrumCategory::snare },
        { DrumRole::snareSideStick, "snareSideStick", DrumCategory::snare },
        { DrumRole::snareRimshot, "snareRimshot", DrumCategory::snare },
        { DrumRole::hihatClosed, "hihatClosed", DrumCategory::hihat },
        { DrumRole::hihatPedal, "hihatPedal", DrumCategory::hihat },
        { DrumRole::hihatOpen, "hihatOpen", DrumCategory::hihat },
        { DrumRole::tom1, "tom1", DrumCategory::tom },
        { DrumRole::tom2, "tom2", DrumCategory::tom },
        { DrumRole::tom3, "tom3", DrumCategory::tom },
        { DrumRole::tom4, "tom4", DrumCategory::tom },
        { DrumRole::floorTom1, "floorTom1", DrumCategory::tom },
        { DrumRole::floorTom2, "floorTom2", DrumCategory::tom },
        { DrumRole::crash1, "crash1", DrumCategory::cymbal },
        { DrumRole::crash2, "crash2", DrumCategory::cymbal },
        { DrumRole::china, "china", DrumCategory::cymbal },
        { DrumRole::splash, "splash", DrumCategory::cymbal },
        { DrumRole::ride, "ride", DrumCategory::cymbal },
        { DrumRole::rideBell, "rideBell", DrumCategory::cymbal },
        { DrumRole::cowbell, "cowbell", DrumCategory::percussion },
        { DrumRole::tambourine, "tambourine", DrumCategory::percussion },
    };

    int lastNumberIn (const juce::String& s)
    {
        int end = s.length() - 1;
        while (end >= 0 && ! juce::CharacterFunctions::isDigit (s[end])) --end;
        if (end < 0) return -1;
        int start = end;
        while (start > 0 && juce::CharacterFunctions::isDigit (s[start - 1])) --start;
        return s.substring (start, end + 1).getIntValue();
    }

    bool hasAny (const juce::String& s, std::initializer_list<const char*> words)
    {
        for (auto* w : words)
            if (s.contains (w))
                return true;
        return false;
    }
}

juce::String toString (DrumRole r)
{
    for (const auto& rn : roleNames)
        if (rn.role == r)
            return rn.id;
    return "none";
}

DrumRole drumRoleFromString (const juce::String& s)
{
    for (const auto& rn : roleNames)
        if (s == rn.id)
            return rn.role;
    return DrumRole::none;
}

DrumCategory categoryOf (DrumRole r)
{
    for (const auto& rn : roleNames)
        if (rn.role == r)
            return rn.category;
    return DrumCategory::other;
}

DrumRole inferDrumRole (const juce::String& rawName)
{
    const auto s = " " + rawName.toLowerCase().replace ("_", " ").replace ("-", " ").trim() + " ";
    const auto n = lastNumberIn (s);

    // Variations that are not the plain hit of a piece.
    if (hasAny (s, { "flam", "roll", "ruff", "drag", "choke", "grab", "mute", "brush", "swirl", "rim only",
                     "sizzle", "buzz", "ghost", " stop", "release", " off " }))
        return DrumRole::none;

    // "Edge" is the main hit of hats and crash-type cymbals, but an articulation elsewhere.
    if (s.contains ("edge") && hasAny (s, { "snare", "ride", "tom", "kick" }))
        return DrumRole::none;

    if (hasAny (s, { "kick", "bass drum", " bd " }))
        return DrumRole::kick;

    if (hasAny (s, { "side stick", "sidestick", "cross stick", "crossstick", "x stick" }))
        return DrumRole::snareSideStick;

    if (s.contains ("snare"))
    {
        if (hasAny (s, { "rimshot", "rim shot", " rim " }))
            return DrumRole::snareRimshot;
        return DrumRole::snare;
    }

    if (hasAny (s, { "hihat", "hi hat", "hat", " hh " }))
    {
        if (hasAny (s, { "pedal", "foot", "chick" }))  return DrumRole::hihatPedal;
        if (s.contains ("open"))                         return DrumRole::hihatOpen;
        return DrumRole::hihatClosed;
    }

    if (s.contains ("tom"))
    {
        if (s.contains (" rim")) return DrumRole::none;

        if (s.contains ("floor"))
        {
            if (s.contains ("low")) return DrumRole::floorTom2;   // GM "Low Floor Tom"
            if (s.contains ("high")) return DrumRole::floorTom1;  // GM "High Floor Tom"
            return n >= 2 ? DrumRole::floorTom2 : DrumRole::floorTom1;
        }

        if (s.contains ("hi mid") || s.contains ("high mid")) return DrumRole::tom2;
        if (s.contains ("low mid")) return DrumRole::tom3;
        if (n >= 1 && n <= 4)
            return (DrumRole) ((int) DrumRole::tom1 + (n - 1));
        if (s.contains ("high") || s.contains (" hi ")) return DrumRole::tom1;
        if (s.contains ("low")) return DrumRole::tom4;
        return DrumRole::tom1;
    }

    if (hasAny (s, { "china", "chinese" }))  return DrumRole::china;
    if (s.contains ("splash"))                return DrumRole::splash;
    if (s.contains ("cowbell"))               return DrumRole::cowbell;
    if (s.contains ("tambourine"))            return DrumRole::tambourine;

    if (s.contains ("ride"))
        return s.contains ("bell") ? DrumRole::rideBell : DrumRole::ride;

    if (s.contains ("crash"))
        return n == 2 ? DrumRole::crash2 : DrumRole::crash1;

    return DrumRole::none;
}

juce::String generalMidiDrumName (int note)
{
    static const char* names[] = {
        "Acoustic Bass Drum", "Bass Drum 1", "Side Stick", "Acoustic Snare", "Hand Clap", "Electric Snare",
        "Low Floor Tom", "Closed Hi-Hat", "High Floor Tom", "Pedal Hi-Hat", "Low Tom", "Open Hi-Hat",
        "Low-Mid Tom", "Hi-Mid Tom", "Crash Cymbal 1", "High Tom", "Ride Cymbal 1", "Chinese Cymbal",
        "Ride Bell", "Tambourine", "Splash Cymbal", "Cowbell", "Crash Cymbal 2", "Vibraslap",
        "Ride Cymbal 2", "Hi Bongo", "Low Bongo", "Mute Hi Conga", "Open Hi Conga", "Low Conga",
        "High Timbale", "Low Timbale", "High Agogo", "Low Agogo", "Cabasa", "Maracas",
        "Short Whistle", "Long Whistle", "Short Guiro", "Long Guiro", "Claves", "Hi Wood Block",
        "Low Wood Block", "Mute Cuica", "Open Cuica", "Mute Triangle", "Open Triangle"
    };

    if (note < 35 || note > 81)
        return {};
    return names[note - 35];
}

DrumMap DrumMap::generalMidiKit()
{
    DrumMap map;
    map.name = "General MIDI";

    struct Entry { const char* name; DrumRole role; int note; };
    const Entry kit[] = {
        { "Kick",             DrumRole::kick,           36 },
        { "Snare",            DrumRole::snare,          38 },
        { "Snare Rimshot",    DrumRole::snareRimshot,   40 },
        { "Snare Side Stick", DrumRole::snareSideStick, 37 },
        { "Hi-Hat Closed",    DrumRole::hihatClosed,    42 },
        { "Hi-Hat Pedal",     DrumRole::hihatPedal,     44 },
        { "Hi-Hat Open",      DrumRole::hihatOpen,      46 },
        { "Tom 1",            DrumRole::tom1,           50 },
        { "Tom 2",            DrumRole::tom2,           48 },
        { "Tom 3",            DrumRole::tom3,           47 },
        { "Tom 4",            DrumRole::tom4,           45 },
        { "Floor Tom 1",      DrumRole::floorTom1,      43 },
        { "Floor Tom 2",      DrumRole::floorTom2,      41 },
        { "Crash 1",          DrumRole::crash1,         49 },
        { "Crash 2",          DrumRole::crash2,         57 },
        { "China",            DrumRole::china,          52 },
        { "Splash",           DrumRole::splash,         55 },
        { "Ride",             DrumRole::ride,           51 },
        { "Ride Bell",        DrumRole::rideBell,       53 },
        { "Cowbell",          DrumRole::cowbell,        56 },
        { "Tambourine",       DrumRole::tambourine,     54 },
    };

    for (const auto& e : kit)
        map.addLane ({ 0, e.name, categoryOf (e.role), e.role, 0, e.note });

    return map;
}

const DrumLane* DrumMap::findLane (int uid) const noexcept
{
    for (const auto& l : lanes)
        if (l.uid == uid)
            return &l;
    return nullptr;
}

int DrumMap::indexOf (int uid) const noexcept
{
    for (size_t i = 0; i < lanes.size(); ++i)
        if (lanes[i].uid == uid)
            return (int) i;
    return -1;
}

const DrumLane* DrumMap::findLaneFor (int slot, int note) const noexcept
{
    for (const auto& l : lanes)
        if (l.slot == slot && l.note == note)
            return &l;
    return nullptr;
}

int DrumMap::addLane (DrumLane lane, int insertIndex)
{
    lane.uid = nextUid++;
    lane.note = juce::jlimit (0, 127, lane.note);
    lane.slot = juce::jmax (0, lane.slot);

    if (insertIndex < 0 || insertIndex > (int) lanes.size())
        lanes.push_back (lane);
    else
        lanes.insert (lanes.begin() + insertIndex, lane);

    return lane.uid;
}

void DrumMap::removeLane (int uid)
{
    lanes.erase (std::remove_if (lanes.begin(), lanes.end(), [uid] (const DrumLane& l) { return l.uid == uid; }),
                 lanes.end());
}

void DrumMap::updateLane (const DrumLane& lane)
{
    for (auto& l : lanes)
        if (l.uid == lane.uid)
        {
            l = lane;
            l.note = juce::jlimit (0, 127, l.note);
            l.slot = juce::jmax (0, l.slot);
        }
}

void DrumMap::moveLane (int uid, int newIndex)
{
    const auto from = indexOf (uid);
    if (from < 0)
        return;

    auto lane = lanes[(size_t) from];
    lanes.erase (lanes.begin() + from);
    newIndex = juce::jlimit (0, (int) lanes.size(), newIndex);
    lanes.insert (lanes.begin() + newIndex, lane);
}

void DrumMap::setAllLanesSlot (int slot)
{
    for (auto& l : lanes)
        l.slot = juce::jmax (0, slot);
}

bool DrumMap::anySolo() const noexcept
{
    return std::any_of (lanes.begin(), lanes.end(), [] (const DrumLane& l) { return l.solo; });
}

bool DrumMap::isAudible (const DrumLane& l) const noexcept
{
    if (l.muted)
        return false;
    return ! anySolo() || l.solo;
}

juce::ValueTree DrumMap::toValueTree() const
{
    juce::ValueTree tree ("DRUMMAP");
    tree.setProperty ("name", name, nullptr);
    tree.setProperty ("nextUid", nextUid, nullptr);

    for (const auto& l : lanes)
    {
        juce::ValueTree lt ("LANE");
        lt.setProperty ("uid", l.uid, nullptr);
        lt.setProperty ("name", l.name, nullptr);
        lt.setProperty ("category", toString (l.category), nullptr);
        lt.setProperty ("role", toString (l.role), nullptr);
        lt.setProperty ("slot", l.slot, nullptr);
        lt.setProperty ("note", l.note, nullptr);
        lt.setProperty ("muted", l.muted, nullptr);
        lt.setProperty ("solo", l.solo, nullptr);
        tree.appendChild (lt, nullptr);
    }

    return tree;
}

DrumMap DrumMap::fromValueTree (const juce::ValueTree& tree)
{
    DrumMap map;
    map.lanes.clear();

    if (! tree.hasType ("DRUMMAP"))
        return generalMidiKit();

    map.name = tree.getProperty ("name", "Custom").toString();
    int maxUid = 0;

    for (const auto& lt : tree)
    {
        if (! lt.hasType ("LANE"))
            continue;

        DrumLane l;
        l.uid = lt.getProperty ("uid", 0);
        l.name = lt.getProperty ("name").toString();
        l.category = drumCategoryFromString (lt.getProperty ("category").toString());
        l.role = drumRoleFromString (lt.getProperty ("role").toString());
        l.slot = juce::jmax (0, (int) lt.getProperty ("slot", 0));
        l.note = juce::jlimit (0, 127, (int) lt.getProperty ("note", 36));
        l.muted = lt.getProperty ("muted", false);
        l.solo = lt.getProperty ("solo", false);

        if (l.uid <= 0 || map.findLane (l.uid) != nullptr)
            continue;

        maxUid = juce::jmax (maxUid, l.uid);
        map.lanes.push_back (l);
    }

    map.nextUid = juce::jmax ((int) tree.getProperty ("nextUid", 1), maxUid + 1);
    return map;
}

} // namespace di
