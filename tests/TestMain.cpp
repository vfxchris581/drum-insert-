#include <juce_gui_basics/juce_gui_basics.h>
#include <cstdio>

#include "plugin/PluginProcessor.h"
#include "generator/GrooveGenerator.h"

// `DrumInsertTests --screenshot out.png` renders the real editor with two hosted instruments.
static int renderScreenshot (const juce::File& out)
{
    di::DrumInsertProcessor proc;
    proc.prepareToPlay (48000.0, 256);

    auto found = proc.getScanManager().describeFile (juce::File (DI_TEST_INSTRUMENT_PATH).getFullPathName());
    if (found.isEmpty())
        return 2;

    juce::TemporaryFile mapsDir;
    proc.setRecognizer (std::make_unique<di::InstrumentRecognizer> (mapsDir.getFile()));

    int pending = 2;
    for (int slot : { 0, 1 })
        proc.loadInstrument (slot, *found[0], [&pending] (const juce::String&) { --pending; });

    while (pending > 0)
        juce::MessageManager::getInstance()->runDispatchLoopUntil (10);

    proc.getRack().setMidiChannel (1, 2);
    proc.getRack().setOutputRoute (1, di::OutputRoute::mainAndAux);

    // A generated groove so the editor has something to show.
    if (auto* style = proc.getParameters().getParameter ("gen_style"))
        style->setValueNotifyingHost (style->convertTo0to1 ((float) di::MetalStyle::death));
    proc.getGenerator().setBarSubdivision (1, di::BarSubdivision::eighthTriplet);
    proc.getGenerator().setBarSubdivision (3, di::BarSubdivision::sixteenthTriplet);
    proc.getGenerator().generate();

    auto snapshot = [] (juce::Component& c, const juce::File& file)
    {
        const auto image = c.createComponentSnapshot (c.getLocalBounds(), true, 2.0f);
        file.deleteFile();
        juce::FileOutputStream stream (file);
        juce::PNGImageFormat png;
        return png.writeImageToStream (image, stream);
    };

    std::unique_ptr<juce::AudioProcessorEditor> editor (proc.createEditor());
    editor->setSize (1240, 760);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
    bool ok = snapshot (*editor, out);

    // Second page: the drum editor.
    for (auto* child : editor->getChildren())
        if (auto* b = dynamic_cast<juce::TextButton*> (child); b != nullptr && b->getButtonText() == "Drum Editor")
            b->triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
    ok = snapshot (*editor, out.getSiblingFile (out.getFileNameWithoutExtension() + "-editor.png")) && ok;

    for (auto* child : editor->getChildren())
        if (auto* b = dynamic_cast<juce::TextButton*> (child); b != nullptr && b->getButtonText() == "Generator")
            b->triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
    ok = snapshot (*editor, out.getSiblingFile (out.getFileNameWithoutExtension() + "-generator.png")) && ok;

    for (auto* child : editor->getChildren())
        if (auto* b = dynamic_cast<juce::TextButton*> (child); b != nullptr && b->getButtonText() == "Fills")
            b->triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
    ok = snapshot (*editor, out.getSiblingFile (out.getFileNameWithoutExtension() + "-fills.png")) && ok;

    if (auto* amount = proc.getParameters().getParameter ("hum_amount"))
        amount->setValueNotifyingHost (0.6f);
    for (auto* child : editor->getChildren())
        if (auto* b = dynamic_cast<juce::TextButton*> (child); b != nullptr && b->getButtonText() == "Performance")
            b->triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
    ok = snapshot (*editor, out.getSiblingFile (out.getFileNameWithoutExtension() + "-performance.png")) && ok;

    juce::TemporaryFile libDir;
    proc.setLibrary (std::make_unique<di::Library> (libDir.getFile()));
    proc.saveGroove ("Death - verse blast");
    proc.saveGroove ("Death - chorus double bass");
    proc.saveGroove ("Breakdown 140");
    for (auto* child : editor->getChildren())
        if (auto* b = dynamic_cast<juce::TextButton*> (child); b != nullptr && b->getButtonText() == "Library")
            b->triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
    ok = snapshot (*editor, out.getSiblingFile (out.getFileNameWithoutExtension() + "-library.png")) && ok;

    // Diagnostics window, after some audio so the meter has numbers.
    {
        juce::AudioBuffer<float> buffer (proc.getTotalNumOutputChannels(), 256);
        juce::MidiBuffer midi;
        for (int i = 0; i < 400; ++i)
            proc.processBlock (buffer, midi);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (300);

        for (auto* child : editor->getChildren())
            if (auto* b = dynamic_cast<juce::TextButton*> (child); b != nullptr && b->getButtonText().startsWith ("Load "))
                b->triggerClick();
        juce::MessageManager::getInstance()->runDispatchLoopUntil (500);

        for (int i = 0; i < juce::TopLevelWindow::getNumTopLevelWindows(); ++i)
            if (auto* w = dynamic_cast<juce::DialogWindow*> (juce::TopLevelWindow::getTopLevelWindow (i)))
            {
                ok = snapshot (*w, out.getSiblingFile (out.getFileNameWithoutExtension() + "-diagnostics.png")) && ok;
                delete w;
                break;
            }
    }
    editor.reset();
    libDir.getFile().deleteRecursively();

    editor.reset();
    proc.releaseResources();
    mapsDir.getFile().deleteRecursively();
    return ok ? 0 : 1;
}

// `DrumInsertTests --tab <style 0-13> [bars] [seed]` prints a generated groove as drum tab.
// `DrumInsertTests --export-midi <folder>` writes one General MIDI file per style.
static int printTab (int style, int bars, int seed)
{
    di::GeneratorSettings s;
    s.style = (di::MetalStyle) juce::jlimit (0, di::numMetalStyles - 1, style);
    s.seed = seed;
    const auto g = di::GrooveGenerator::generate (s, 4, 4, 0, bars);
    const di::DrumRole rows[] = { di::DrumRole::crash1, di::DrumRole::china, di::DrumRole::ride, di::DrumRole::rideBell,
                                  di::DrumRole::hihatOpen, di::DrumRole::hihatClosed, di::DrumRole::hihatPedal,
                                  di::DrumRole::tom1, di::DrumRole::tom2, di::DrumRole::tom3, di::DrumRole::floorTom1,
                                  di::DrumRole::floorTom2, di::DrumRole::snare, di::DrumRole::kick };
    std::printf ("%s, seed %d\n", di::toString (s.style).toRawUTF8(), seed);
    for (int b = 0; b < bars; ++b)
        std::printf ("bar %d: %s%s\n", b + 1, di::toString (g.bars[(size_t) b].type).toRawUTF8(), g.bars[(size_t) b].fill ? " + fill" : "");
    for (auto role : rows)
    {
        juce::String line = di::toString (role).paddedRight (' ', 12) + "|";
        bool any = false;
        for (int b = 0; b < bars; ++b)
        {
            for (int i = 0; i < 16; ++i)
            {
                char c = '-';
                for (const auto& h : g.hits)
                    if (h.role == role && h.start >= b * 4.0 + i * 0.25 - 1.0e-9 && h.start < b * 4.0 + (i + 1) * 0.25 - 1.0e-9)
                    { c = h.velocity < 60 ? 'g' : (std::abs (std::fmod (h.start, 0.25)) > 1.0e-6 ? 't' : 'x'); any = true; }
                line << c;
            }
            line << "|";
        }
        if (any) std::printf ("%s\n", line.toRawUTF8());
    }
    return 0;
}

static int exportMidi (const juce::File& folder)
{
    folder.createDirectory();
    const auto map = di::DrumMap::generalMidiKit();
    for (int st = 0; st < di::numMetalStyles; ++st)
    {
        di::GeneratorSettings s;
        s.style = (di::MetalStyle) st;
        s.bpm = st == (int) di::MetalStyle::doom ? 70.0 : 170.0;
        const auto g = di::GrooveGenerator::generate (s, 4, 4, 0, 16);
        juce::MidiMessageSequence seq;
        seq.addEvent (juce::MidiMessage::tempoMetaEvent ((int) (60000000.0 / s.bpm)), 0);
        for (const auto& h : g.hits)
        {
            int note = 36;
            for (const auto& l : map.getLanes())
                if (l.role == h.role) { note = l.note; break; }
            seq.addEvent (juce::MidiMessage::noteOn (10, note, (juce::uint8) h.velocity), h.start * 960.0);
            seq.addEvent (juce::MidiMessage::noteOff (10, note), (h.start + h.length) * 960.0 - 1.0);
        }
        seq.updateMatchedPairs();
        juce::MidiFile file;
        file.setTicksPerQuarterNote (960);
        file.addTrack (seq);
        auto out = folder.getChildFile (di::toString (s.style).replace (" ", "_") + ".mid");
        out.deleteFile();
        juce::FileOutputStream stream (out);
        file.writeTo (stream);
    }
    return 0;
}

int runBenchmark();

int main (int argc, char** argv)
{
    const juce::ScopedJuceInitialiser_GUI juceInit;

    if (argc > 2 && juce::String (argv[1]) == "--tab")
        return printTab (juce::String (argv[2]).getIntValue(), argc > 3 ? juce::String (argv[3]).getIntValue() : 4,
                         argc > 4 ? juce::String (argv[4]).getIntValue() : 1);
    if (argc > 2 && juce::String (argv[1]) == "--export-midi")
        return exportMidi (juce::File::getCurrentWorkingDirectory().getChildFile (argv[2]));

    if (argc > 1 && juce::String (argv[1]) == "--benchmark")
        return runBenchmark();

    if (argc > 2 && juce::String (argv[1]) == "--screenshot")
        return renderScreenshot (juce::File::getCurrentWorkingDirectory().getChildFile (argv[2]));

    juce::UnitTestRunner runner;
    runner.setAssertOnFailure (false);

    juce::String category = argc > 1 ? juce::String (argv[1]) : juce::String();

    if (category.isNotEmpty())
        runner.runTestsInCategory (category);
    else
        runner.runAllTests();

    int failures = 0, passes = 0;
    for (int i = 0; i < runner.getNumResults(); ++i)
    {
        const auto* r = runner.getResult (i);
        failures += r->failures;
        passes += r->passes;
    }

    std::printf ("\n==== %d checks passed, %d failed ====\n", passes, failures);
    return failures == 0 ? 0 : 1;
}
