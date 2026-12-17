#pragma once

#include <atomic>
#include <cstddef>

// Counts heap allocations made on the current thread while a ScopedAudioThread is alive.
// The global operator new/delete replacements live in AllocationTracker.cpp (test runner only).
namespace di::testing
{
    struct AllocationTracker
    {
        static std::atomic<long long> allocationsOnAudioThread;
        static thread_local bool onAudioThread;

        struct ScopedAudioThread
        {
            ScopedAudioThread() noexcept  { onAudioThread = true; }
            ~ScopedAudioThread() noexcept { onAudioThread = false; }
        };

        static long long count() noexcept { return allocationsOnAudioThread.load(); }
        static void reset() noexcept      { allocationsOnAudioThread = 0; }
    };
}
