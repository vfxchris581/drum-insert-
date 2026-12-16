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

    for (int slot : { 0, 1 })
        proc.getRack().loadPlugin (slot, *found[0]);

    while (proc.getRack().isBusy())
        juce::MessageManager::getInstance()->runDispatchLoopUntil (10);

    proc.getRack().setMidiChannel (1, 2);
    proc.getRack().setOutputRoute (1, di::OutputRoute::mainAndAux);

    std::unique_ptr<juce::AudioProcessorEditor> editor (proc.createEditor());
    editor->setSize (1180, 640);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (200);

    const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f);
    juce::FileOutputStream stream (out);
    stream.setPosition (0);
    stream.truncate();
    juce::PNGImageFormat png;
    const bool ok = png.writeImageToStream (image, stream);
    editor.reset();
    proc.releaseResources();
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
