#include "KitLayouts.h"

namespace di
{

namespace
{
    using R = DrumRole;

    /*  Steven Slate Drums 5, map preset "SSD5 Original" (the factory default), as shown on
        SSD5's Map page (NOTE / ARTICULATION IN SSD5), notes 0-127. Unused "User"/"Reserved"
        slots are left out. Where SSD5 has two notes for one sound, the first one listed for a
        role is what Drum Insert uses for that role. */
    KitLayout makeSsd5()
    {
        KitLayout k;
        k.id = "ssd5-original";
        k.name = "Steven Slate Drums 5 (SSD5 Original)";
        k.vendor = "Steven Slate Drums";
        k.sourceNote = "SSD5 Map page, preset \"SSD5 Original\"";
        k.matchesPlugin = [] (const juce::String& name, const juce::String& maker)
        {
            const auto n = name.toLowerCase().removeCharacters (" _-");
            return n.contains ("ssdsampler5") || n.contains ("ssd5") || n.contains ("stevenslatedrums5")
                || (maker.containsIgnoreCase ("slate") && n.startsWith ("ssd") && n.contains ("5"));
        };

        k.entries = {
            // Kick
            { 36, "Kick Center", R::kick },
            { 35, "Kick Double", R::none },
            // Snare
            { 38, "Snare Center", R::snare },
            { 37, "Snare Sidestick", R::snareSideStick },
            { 40, "Snare Rimshot", R::snareRimshot },
            { 39, "Snare Rimclick", R::none },
            { 33, "Snare Rimshot Edge", R::none },
            { 34, "Snare Side", R::none },
            { 21, "Snare Rolls", R::none },
            // Toms
            { 48, "Rack Tom 1 Center", R::tom1 },
            { 47, "Rack Tom 2 Center", R::tom2 },
            { 45, "Xtra Rack Tom Center", R::tom3 },
            { 43, "Floor Tom 1 Center", R::floorTom1 },
            { 41, "Floor Tom 2 Center", R::floorTom2 },
            { 19, "Rack Tom 1 Rimclick", R::none },
            { 17, "Rack Tom 2 Rimclick", R::none },
            { 16, "Xtra Rack Tom Rimclick", R::none },
            { 14, "Floor Tom 1 Rimclick", R::none },
            { 12, "Floor Tom 2 Rimclick", R::none },
            // Hi-hat
            { 67, "Hi-Hat Tip Closed", R::hihatClosed },
            { 72, "Hi-Hat Pedal", R::hihatPedal },
            { 70, "Hi-Hat Tip Open 2", R::hihatOpen },
            { 66, "Hi-Hat Tip Closed Tight", R::none },
            { 68, "Hi-Hat Tip Loosen", R::none },
            { 69, "Hi-Hat Tip Open 1", R::none },
            { 71, "Hi-Hat Tip Open 3", R::none },
            { 73, "Hi-Hat Footsplash", R::none },
            { 60, "Hi-Hat Shank Closed Tight", R::none },
            { 61, "Hi-Hat Shank Closed", R::none },
            { 62, "Hi-Hat Shank Loosen", R::none },
            { 63, "Hi-Hat Shank Open 1", R::none },
            { 64, "Hi-Hat Shank Open 2", R::none },
            { 65, "Hi-Hat Shank Open 3", R::none },
            { 46, "Hi-Hat Tip CC Controllable", R::none },
            { 26, "Hi-Hat Shank CC Controllable", R::none },
            { 42, "Hi-Hat Tip Closed (alt)", R::none },
            { 44, "Hi-Hat Pedal (alt)", R::none },
            { 22, "Hi-Hat Shank Closed (alt)", R::none },
            // Ride
            { 51, "Ride Bow Tip", R::ride },
            { 53, "Ride Bell", R::rideBell },
            { 52, "Ride Bow Shank", R::none },
            { 59, "Ride Edge", R::none },
            { 58, "Ride Choke", R::none },
            // Crashes, china, splash
            { 55, "Crash Left Edge", R::crash1 },
            { 57, "Crash Right Edge", R::crash2 },
            { 31, "China Edge", R::china },
            { 50, "Splash Edge", R::splash },
            { 54, "Crash Left Choke", R::none },
            { 56, "Crash Right Choke", R::none },
            { 91, "Crash Left Tip", R::none },
            { 92, "Crash Right Tip", R::none },
            { 32, "China Choke", R::none },
            { 93, "China Tip", R::none },
            { 49, "Splash Choke", R::none },
            { 90, "Splash Tip", R::none },
            { 28, "XL Cymbal Edge", R::none },
            { 27, "XL Cymbal Choke", R::none },
            { 95, "XL Cymbal Tip", R::none },
            { 29, "XR Cymbal Edge", R::none },
            { 30, "XR Cymbal Choke", R::none },
            { 94, "XR Cymbal Tip", R::none },
            // Percussion
            { 75, "Cowbell Tip", R::cowbell },
            { 74, "Cowbell Shank", R::none },
            { 79, "Tambourine Hit", R::tambourine },
            { 78, "Tambourine Down", R::none },
            { 77, "Tambourine Up", R::none },
            { 76, "Clap", R::none },
            { 82, "Shaker Hit", R::none },
            { 81, "Shaker Down", R::none },
            { 80, "Shaker Up", R::none },
            { 83, "Bell Left", R::none },
            { 84, "Bell Right", R::none },
        };
        return k;
    }
}

InstrumentMap KitLayout::toInstrumentMap (const juce::String& instrumentName) const
{
    InstrumentMap m;
    m.instrumentName = instrumentName;
    m.source = InstrumentMap::Source::builtInLayout;
    m.layoutName = name;
    m.entries = entries;
    return m;
}

namespace
{
    struct GeneratedLayout
    {
        const char* id;
        const char* name;
        const char* vendor;
        const char* source;
        std::vector<InstrumentMap::Entry> entries;
    };

    /*  147 drum libraries' default layouts (Toontrack, GetGood, MixWave, RS Drums, NI, BFD...),
        chosen by hand from the Map menu or MIDI Out. Generated by tools/gen_kit_layouts.py
        from the remidi engine catalog (MIT, (c) 2026 nullcrimson): the same note data as
        Metalidim's factory maps. */
    std::vector<KitLayout> generatedLayouts()
    {
        using R = DrumRole;
        const std::vector<GeneratedLayout> rows {
           #include "KitLayouts.generated.inc"
        };

        std::vector<KitLayout> out;
        for (const auto& g : rows)
        {
            KitLayout k;
            k.id = g.id;
            k.name = g.name;
            k.vendor = g.vendor;
            k.sourceNote = g.source;
            k.entries = g.entries;
            out.push_back (std::move (k));
        }
        return out;
    }
}

const std::vector<KitLayout>& builtInKitLayouts()
{
    static const std::vector<KitLayout> layouts = []
    {
        std::vector<KitLayout> all { makeSsd5() };
        for (auto& k : generatedLayouts())
            all.push_back (std::move (k));
        return all;
    }();
    return layouts;
}

juce::StringArray kitLayoutVendors()
{
    juce::StringArray v;
    for (auto& k : builtInKitLayouts())
        v.addIfNotAlreadyThere (k.vendor);
    v.sortNatural();
    return v;
}

const KitLayout* findKitLayout (const juce::String& id)
{
    for (auto& k : builtInKitLayouts())
        if (k.id == id)
            return &k;
    return nullptr;
}

const KitLayout* findKitLayoutForPlugin (const juce::String& pluginName, const juce::String& manufacturer)
{
    for (auto& k : builtInKitLayouts())
        if (k.matchesPlugin != nullptr && k.matchesPlugin (pluginName, manufacturer))
            return &k;
    return nullptr;
}

} // namespace di
