#pragma once

#include "../host/InstrumentRack.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace di
{

/** Floating editor windows for hosted instruments. Message thread only. Windows are always
    closed (and their editors deleted) before the instrument they show is removed. */
class PluginWindowManager
{
public:
    explicit PluginWindowManager (InstrumentRack&);
    ~PluginWindowManager();

    void showWindow (int slot);
    void closeWindow (int slot);
    void closeAll();
    bool isOpen (int slot) const;

private:
    class Window;

    InstrumentRack& rack;
    std::array<std::unique_ptr<Window>, (size_t) InstrumentRack::numSlots> windows;
    std::array<juce::Point<int>, (size_t) InstrumentRack::numSlots> lastPositions {};
};

} // namespace di
