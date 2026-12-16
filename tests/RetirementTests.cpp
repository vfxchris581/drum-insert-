#include "core/Retirement.h"
#include <juce_core/juce_core.h>
#include <thread>

using namespace di;

class RetirementTests final : public juce::UnitTest
{
public:
    RetirementTests() : juce::UnitTest ("Real-time object retirement", "engine") {}

    struct Tracked
    {
        explicit Tracked (std::atomic<int>& c) : count (c) { ++count; }
        ~Tracked() { value = -1; --count; }
        std::atomic<int>& count;
        int value = 42;
    };

    void runTest() override
    {
        beginTest ("Object stays alive while an audio block that may use it is running");
        {
            std::atomic<int> alive { 0 };
            RealtimeRetirement r;
            RtPtr<Tracked> ptr;
            ptr.publish (std::make_unique<Tracked> (alive), r);

            {
                RealtimeRetirement::ScopedAudioBlock block (r);
                auto* seen = ptr.getForAudio();
                ptr.publish (std::make_unique<Tracked> (alive), r);   // swap during the block
                r.collect();
                expectEquals (alive.load(), 2);                       // old one must survive
                expectEquals (seen->value, 42);
            }

            r.collect();
            expectEquals (alive.load(), 1);
        }

        beginTest ("Collected immediately when no block is running");
        {
            std::atomic<int> alive { 0 };
            RealtimeRetirement r;
            RtPtr<Tracked> ptr;
            ptr.publish (std::make_unique<Tracked> (alive), r);
            ptr.publish (nullptr, r);
            r.collect();
            expectEquals (alive.load(), 0);
        }

        beginTest ("Concurrent audio thread never sees a freed object");
        {
            std::atomic<int> alive { 0 };
            std::atomic<bool> stop { false }, bad { false };
            RealtimeRetirement r;
            RtPtr<Tracked> ptr;
            ptr.publish (std::make_unique<Tracked> (alive), r);

            std::thread audio ([&]
            {
                while (! stop)
                {
                    RealtimeRetirement::ScopedAudioBlock block (r);
                    if (auto* t = ptr.getForAudio())
                        for (int i = 0; i < 50; ++i)
                            if (t->value != 42) bad = true;
                }
            });

            for (int i = 0; i < 20000; ++i)
            {
                ptr.publish (std::make_unique<Tracked> (alive), r);
                r.collect();
            }

            stop = true;
            audio.join();
            r.collect();
            expect (! bad.load());
            expectEquals (alive.load(), 1);
        }
    }
};

static RetirementTests retirementTests;
