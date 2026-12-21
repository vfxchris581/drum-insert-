# A real VST3 instrument for the tests (never installed or shipped).
juce_add_plugin(DITestInstrument
    PRODUCT_NAME "DI Test Instrument"
    COMPANY_NAME "vfxchris581-tests"
    BUNDLE_ID "com.vfxchris581.druminsert.testinstrument"
    PLUGIN_MANUFACTURER_CODE Vfxt
    PLUGIN_CODE DiTi
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    VST3_CATEGORIES Instrument
    FORMATS VST3)
target_sources(DITestInstrument PRIVATE TestInstrument/TestInstrument.cpp)
target_compile_definitions(DITestInstrument PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(DITestInstrument PRIVATE juce::juce_audio_processors
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

# Test runner: compiles the same engine sources as the plugin.
juce_add_console_app(DrumInsertTests PRODUCT_NAME "DrumInsertTests" PLUGINHOST_AU TRUE)
list(TRANSFORM DRUM_INSERT_CORE_SOURCES PREPEND "${PROJECT_SOURCE_DIR}/" OUTPUT_VARIABLE _core_sources)
target_sources(DrumInsertTests PRIVATE
    ${_core_sources}
    TestMain.cpp
    SchedulerTests.cpp
    PatternTests.cpp
    RetirementTests.cpp
    HostingTests.cpp
    EditorTests.cpp
    UiTests.cpp
    GeneratorTests.cpp
    PerformanceTests.cpp
    LibraryTests.cpp
    AllocationTracker.cpp
    RealtimeTests.cpp
    FillTests.cpp)
target_include_directories(DrumInsertTests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_compile_definitions(DrumInsertTests PRIVATE
    ${DRUM_INSERT_COMPILE_DEFINITIONS}
    JUCE_MODAL_LOOPS_PERMITTED=1
    JUCE_UNIT_TESTS=0
    DI_TEST_INSTRUMENT_PATH="$<GENEX_EVAL:$<TARGET_PROPERTY:DITestInstrument_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>"
    DI_SCANNER_PATH="$<TARGET_FILE:DrumInsertScanner>")
target_link_libraries(DrumInsertTests PRIVATE
    ${DRUM_INSERT_JUCE_MODULES}
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)
add_dependencies(DrumInsertTests DITestInstrument_VST3 DrumInsertScanner)

add_test(NAME DrumInsertTests COMMAND DrumInsertTests)
