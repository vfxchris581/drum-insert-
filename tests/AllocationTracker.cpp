// Replaces the global allocation functions for the test runner only, so tests can prove that
// the audio callback never allocates. Every form of operator new funnels through track().

#include "AllocationTracker.h"
#include <cstdlib>
#include <new>
#if defined (_WIN32)
 #include <malloc.h>
#endif

namespace di::testing
{
    std::atomic<long long> AllocationTracker::allocationsOnAudioThread { 0 };
    thread_local bool AllocationTracker::onAudioThread = false;
}

namespace
{
    inline void track() noexcept
    {
        if (di::testing::AllocationTracker::onAudioThread)
            di::testing::AllocationTracker::allocationsOnAudioThread.fetch_add (1, std::memory_order_relaxed);
    }

    void* allocate (std::size_t size)
    {
        track();
        if (auto* p = std::malloc (size == 0 ? 1 : size))
            return p;
        throw std::bad_alloc();
    }

    void* allocateAligned (std::size_t size, std::align_val_t align)
    {
        track();
        const auto a = (std::size_t) align;
        const auto rounded = ((size == 0 ? 1 : size) + a - 1) / a * a;
       #if defined (_WIN32)
        if (auto* p = _aligned_malloc (rounded, a))
       #else
        if (auto* p = std::aligned_alloc (a, rounded))
       #endif
            return p;
        throw std::bad_alloc();
    }

    void freeAligned (void* p) noexcept
    {
       #if defined (_WIN32)
        _aligned_free (p);
       #else
        std::free (p);
       #endif
    }
}

void* operator new (std::size_t s)                                    { return allocate (s); }
void* operator new[] (std::size_t s)                                  { return allocate (s); }
void* operator new (std::size_t s, const std::nothrow_t&) noexcept    { try { return allocate (s); } catch (...) { return nullptr; } }
void* operator new[] (std::size_t s, const std::nothrow_t&) noexcept  { try { return allocate (s); } catch (...) { return nullptr; } }
void* operator new (std::size_t s, std::align_val_t a)                { return allocateAligned (s, a); }
void* operator new[] (std::size_t s, std::align_val_t a)              { return allocateAligned (s, a); }

void operator delete (void* p) noexcept                               { std::free (p); }
void operator delete[] (void* p) noexcept                             { std::free (p); }
void operator delete (void* p, std::size_t) noexcept                  { std::free (p); }
void operator delete[] (void* p, std::size_t) noexcept                { std::free (p); }
void operator delete (void* p, std::align_val_t) noexcept             { freeAligned (p); }
void operator delete[] (void* p, std::align_val_t) noexcept           { freeAligned (p); }
void operator delete (void* p, std::size_t, std::align_val_t) noexcept   { freeAligned (p); }
void operator delete[] (void* p, std::size_t, std::align_val_t) noexcept { freeAligned (p); }
void operator delete (void* p, const std::nothrow_t&) noexcept        { std::free (p); }
void operator delete[] (void* p, const std::nothrow_t&) noexcept      { std::free (p); }
