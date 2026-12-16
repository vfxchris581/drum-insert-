#include <juce_gui_basics/juce_gui_basics.h>
#include <cstdio>

#include "plugin/PluginProcessor.h"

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

    // A short metal groove so the editor has something to show.
    auto& model = proc.getEditorModel();
    model.perform ("Demo", [] (di::DrumDocument& d, di::DrumMap& map)
    {
        auto lane = [&] (di::DrumRole r) { for (auto& l : map.getLanes()) if (l.role == r) return l.uid; return 0; };
        for (int i = 0; i < 64; ++i)
        {
            const double t = i * 0.25;
            d.add ({ 0, lane (di::DrumRole::kick), t, 0.25, 100 + (i % 2) * 15 });
            if (i % 8 == 4) d.add ({ 0, lane (di::DrumRole::snare), t, 0.25, 120 });
            if (i % 2 == 0) d.add ({ 0, lane (di::DrumRole::china), t, 0.25, 90 + (i % 4) * 8 });
        }
        d.add ({ 0, lane (di::DrumRole::crash1), 0.0, 0.25, 127 });
        for (int i = 0; i < 8; ++i)
            d.add ({ 0, lane (i < 4 ? di::DrumRole::tom1 : di::DrumRole::floorTom1), 14.0 + i * 0.25, 0.25, 100 + i * 3 });
    });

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

    editor.reset();
    proc.releaseResources();
    mapsDir.getFile().deleteRecursively();
    return ok ? 0 : 1;
}

int main (int argc, char** argv)
{
    const juce::ScopedJuceInitialiser_GUI juceInit;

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
