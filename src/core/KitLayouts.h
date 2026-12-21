#pragma once

#include "InstrumentMap.h"

namespace di
{

/*  Built-in note layouts for drum instruments that do not report their note names to the
    host, or that run inside a sampler (Kontakt) where Drum Insert cannot see which library
    is loaded. Each table is copied from the instrument's own mapping page, never guessed.

    A layout can also name the plugins it belongs to: those get it automatically on load
    (unless the user saved their own map). Any layout can be chosen by hand for any slot
    from the slot's Map menu. */
struct KitLayout
{
    juce::String id;                 // stable, used in saved state
    juce::String name;               // shown in menus, e.g. "Steven Slate Drums 5 (SSD5 Original)"
    juce::String vendor;             // menu group, e.g. "Toontrack"
    juce::String sourceNote;         // where the table came from
    std::vector<InstrumentMap::Entry> entries;

    /** True if this layout is the default for a plugin with this name/manufacturer. */
    bool (*matchesPlugin) (const juce::String& pluginName, const juce::String& manufacturer) = nullptr;

    InstrumentMap toInstrumentMap (const juce::String& instrumentName) const;
};

const std::vector<KitLayout>& builtInKitLayouts();
/** Vendors in menu order (alphabetical), for grouping the layout menus. */
juce::StringArray kitLayoutVendors();
const KitLayout* findKitLayout (const juce::String& id);
const KitLayout* findKitLayoutForPlugin (const juce::String& pluginName, const juce::String& manufacturer);

} // namespace di
