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
        : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                                           .withOutput ("Cymbals", juce::AudioChannelSet::stereo(), true))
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

    // A deliberately non-General-MIDI layout, reported to hosts as VST3 pitch names, so tests
    // can check that Drum Insert reads it and re-maps its lanes.
    std::optional<juce::String> getNameForMidiNoteNumber (int note, int) override
    {
        switch (note)
        {
            case 24: return juce::String ("Kick Open");
            case 26: return juce::String ("Snare Center");
            case 27: return juce::String ("Snare Rimshot");
            case 28: return juce::String ("Snare Flam");
            case 60: return juce::String ("Hi-Hat Closed Tip");
            case 61: return juce::String ("Hi-Hat Open 1");
            case 62: return juce::String ("Hi-Hat Pedal");
            case 70: return juce::String ("Rack Tom 1");
            case 71: return juce::String ("Rack Tom 2");
            case 72: return juce::String ("Floor Tom 1");
            case 80: return juce::String ("Crash 1 Edge");
            case 81: return juce::String ("Crash 2 Edge");
            case 82: return juce::String ("China");
            case 84: return juce::String ("Ride Bow");
            case 85: return juce::String ("Ride Bell");
            default: return std::nullopt;
        }
    }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }

    bool isBusesLayoutSupported (const BusesLayout& l) const override
    {
        if (l.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
            return false;
        for (int i = 1; i < l.outputBuses.size(); ++i)
            if (! l.outputBuses[i].isDisabled() && l.outputBuses[i] != juce::AudioChannelSet::stereo())
                return false;
        return true;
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

        // Like a multi-output drum instrument: notes 60 and up come out of the second output.
        const bool hasSecond = buffer.getNumChannels() >= 4;
        auto render = [&] (int until)
        {
            for (; pos < until; ++pos)
                if (heldNote >= 0)
                {
                    const int ch = (heldNote >= 60 && hasSecond) ? 2 : 0;
                    // Note 127 simulates a broken instrument: it outputs NaN.
                    buffer.setSample (ch, pos, heldNote == 127 ? std::numeric_limits<float>::quiet_NaN()
                                                               : (float) heldNote / 128.0f);
                    buffer.setSample (ch + 1, pos, (float) heldVelocity / 127.0f);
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
