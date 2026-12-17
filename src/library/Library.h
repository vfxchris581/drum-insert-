#pragma once

#include <juce_data_structures/juce_data_structures.h>
#include <optional>

namespace di
{

enum class LibraryKind { groove = 0, preset, drumMap };

/** One saved item on disk. */
struct LibraryItem
{
    juce::File file;
    juce::String name;
    juce::String detail;    // e.g. "Death - 4 bars of 4/4 - 213 notes"
    juce::Time modified;
};

/*  The user's library of grooves, generator/humanize presets and drum maps, stored as XML
    files under <settings>/Library/{Grooves,Presets,DrumMaps}. Shared by all instances.
    Message thread (file I/O). */
class Library
{
public:
    explicit Library (juce::File root = {});

    juce::File getFolder (LibraryKind) const;
    static juce::String extensionFor (LibraryKind);

    juce::Array<LibraryItem> list (LibraryKind) const;

    /** Saves `content` under `name` (replacing an item with the same name). */
    juce::Result save (LibraryKind, const juce::String& name, const juce::String& detail, const juce::ValueTree& content);
    std::optional<juce::ValueTree> load (const juce::File&) const;
    std::optional<LibraryKind> kindOf (const juce::File&) const;
    juce::Result rename (const juce::File&, const juce::String& newName);
    bool remove (const juce::File&);
    bool exists (LibraryKind, const juce::String& name) const;

private:
    juce::File fileFor (LibraryKind, const juce::String& name) const;
    juce::File root;
};

} // namespace di
