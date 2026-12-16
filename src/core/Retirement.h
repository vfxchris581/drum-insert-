#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <vector>

namespace di
{

/*  Lets the message thread swap objects that the audio thread reads, without locks on the
    audio thread and without ever freeing something the audio thread may still be using.

    Audio thread:  wraps each processBlock in a ScopedAudioBlock and reads published pointers
                   with RtPtr::getForAudio() (sequentially consistent loads).
    Message thread: publishes with RtPtr::publish(); the previous object is handed to
                   retire() and destroyed later by collect(), once the audio thread has
                   finished every block that could have read the old pointer.

    Safety argument (Dekker-style, all operations seq_cst):
      audio:   inBlock = true;  p = ptr.load();  ...use p...;  ++epoch;  inBlock = false;
      message: ptr.store(new); e = epoch.load();   later: free old if (epoch > e || !inBlock)
    A block that loaded the old pointer started before the store, so either it already
    finished (then it incremented epoch before e was read, so nothing refers to old), or it
    is still running (inBlock is true and epoch == e until it finishes).
*/
class RealtimeRetirement
{
public:
    class ScopedAudioBlock
    {
    public:
        explicit ScopedAudioBlock (RealtimeRetirement& r) noexcept : owner (r)
        {
            owner.inBlock.store (true, std::memory_order_seq_cst);
        }

        ~ScopedAudioBlock()
        {
            owner.epoch.fetch_add (1, std::memory_order_seq_cst);
            owner.inBlock.store (false, std::memory_order_seq_cst);
        }

    private:
        RealtimeRetirement& owner;
    };

    // Any thread except the audio thread ---------------------------------------------------
    void retire (std::function<void()> destroyer)
    {
        if (destroyer == nullptr)
            return;

        const std::lock_guard lock (pendingLock);
        pending.push_back ({ epoch.load (std::memory_order_seq_cst), std::move (destroyer) });
    }

    template <typename T>
    void retire (std::unique_ptr<T> object)
    {
        if (object == nullptr)
            return;

        auto shared = std::shared_ptr<T> (object.release());
        retire ([shared]() mutable { shared.reset(); });
    }

    /** Destroys every retired object the audio thread can no longer reference. */
    int collect()
    {
        std::vector<std::function<void()>> ready;

        {
            const std::lock_guard lock (pendingLock);
            const auto now = epoch.load (std::memory_order_seq_cst);
            const auto busy = inBlock.load (std::memory_order_seq_cst);

            for (auto it = pending.begin(); it != pending.end();)
            {
                if (now > it->epochAtRetire || ! busy)
                {
                    ready.push_back (std::move (it->destroy));
                    it = pending.erase (it);
                }
                else
                {
                    ++it;
                }
            }
        }

        for (auto& destroy : ready)
            destroy();

        return (int) ready.size();
    }

    /** Call only when the audio thread is known to be stopped (e.g. in destructors). */
    void collectAllUnsafe()
    {
        std::vector<Item> items;
        {
            const std::lock_guard lock (pendingLock);
            items = std::move (pending);
            pending.clear();
        }
        for (auto& i : items)
            i.destroy();
    }

    size_t numPending() const { const std::lock_guard lock (pendingLock); return pending.size(); }

    uint64_t getEpoch() const noexcept { return epoch.load(); }

private:
    struct Item
    {
        uint64_t epochAtRetire;
        std::function<void()> destroy;
    };

    std::atomic<uint64_t> epoch { 0 };
    std::atomic<bool> inBlock { false };
    mutable std::mutex pendingLock;   // message / host threads only, never the audio thread
    std::vector<Item> pending;
};

/*  An owning pointer whose current value the audio thread can read lock-free. */
template <typename T>
class RtPtr
{
public:
    RtPtr() = default;
    ~RtPtr() = default;
    RtPtr (const RtPtr&) = delete;
    RtPtr& operator= (const RtPtr&) = delete;

    T* getForAudio() const noexcept { return live.load (std::memory_order_seq_cst); }

    /** Message thread: the owning view. */
    T* get() const noexcept { return owned.get(); }

    /** Message thread: publishes a new object and retires the old one. */
    void publish (std::unique_ptr<T> next, RealtimeRetirement& retirement)
    {
        live.store (next.get(), std::memory_order_seq_cst);
        auto old = std::move (owned);
        owned = std::move (next);
        retirement.retire (std::move (old));
    }

    /** Only when the audio thread is not running. */
    std::unique_ptr<T> releaseUnsafe()
    {
        live.store (nullptr);
        return std::move (owned);
    }

private:
    std::unique_ptr<T> owned;
    std::atomic<T*> live { nullptr };
};

} // namespace di
