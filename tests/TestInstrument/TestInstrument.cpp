// A real VST3 instrument used only by the automated tests. It is loaded through exactly the
// same hosting path as Superior Drummer, SSD or Kontakt, and its output encodes what MIDI it
// received so the tests can check routing, timing and audio return sample by sample:
//   left  = (held note number) / 128
//   right = (velocity of that note) / 127
// It also has a "Latency" parameter (reported to the host on prepare) and a "Tag" parameter,
// used to test latency compensation and state save/restore through the real VST3 state path.

#include <juce_audio_processors/juce_audio_processors.h>

class TestInstrument final : public juce::AudioProcessor
{
public:
    TestInstrument()
        : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true))
    {
        addParameter (latencyParam = new juce::AudioParameterInt ({ "latency", 1 }, "Latency", 0, 4096, 0));
        addParameter (tagParam = new juce::AudioParameterFloat ({ "tag", 1 }, "Tag", 0.0f, 1.0f, 0.0f));
    }

    const juce::String getName() const override { return "DI Test Instrument"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 3; }
    int getCurrentProgram() override { return program; }
    void setCurrentProgram (int p) override { program = p; }
    const juce::String getProgramName (int p) override { return "Kit " + juce::String (p + 1); }
    void changeProgramName (int, const juce::String&) override {}
    bool hasEditor() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }

    bool isBusesLayoutSupported (const BusesLayout& l) const override
    {
        return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
    }

    void prepareToPlay (double, int) override
    {
        heldNote = -1;
        setLatencySamples (latencyParam->get());
    }

    void releaseResources() override {}

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
    {
        buffer.clear();
        int pos = 0;

        auto render = [&] (int until)
        {
            for (; pos < until; ++pos)
                if (heldNote >= 0)
                {
                    buffer.setSample (0, pos, (float) heldNote / 128.0f);
                    buffer.setSample (1, pos, (float) heldVelocity / 127.0f);
                }
        };

        for (const auto meta : midi)
        {
            render (juce::jmin (meta.samplePosition, buffer.getNumSamples()));
            const auto m = meta.getMessage();

            if (m.isNoteOn())
            {
                heldNote = m.getNoteNumber();
                heldVelocity = m.getVelocity();
            }
            else if ((m.isNoteOff() && m.getNoteNumber() == heldNote) || m.isAllNotesOff())
            {
                heldNote = -1;
            }
        }

        render (buffer.getNumSamples());
    }

    void getStateInformation (juce::MemoryBlock& dest) override
    {
        juce::ValueTree t ("TEST");
        t.setProperty ("latency", latencyParam->get(), nullptr);
        t.setProperty ("tag", tagParam->get(), nullptr);
        t.setProperty ("program", program, nullptr);
        juce::MemoryOutputStream out (dest, false);
        t.writeToStream (out);
    }

    void setStateInformation (const void* data, int size) override
    {
        auto t = juce::ValueTree::readFromData (data, (size_t) size);
        if (! t.hasType ("TEST"))
            return;

        *latencyParam = (int) t.getProperty ("latency", 0);
        *tagParam = (float) t.getProperty ("tag", 0.0f);
        program = t.getProperty ("program", 0);
        setLatencySamples (latencyParam->get());
    }

private:
    juce::AudioParameterInt* latencyParam = nullptr;
    juce::AudioParameterFloat* tagParam = nullptr;
    int program = 0;
    int heldNote = -1, heldVelocity = 0;
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new TestInstrument();
}
