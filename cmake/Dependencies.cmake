# JUCE is pinned to an exact tag. Pass -DDRUM_INSERT_JUCE_DIR=<path> to use a local checkout
# (it must be the same tag), otherwise it is fetched from GitHub at configure time.
set(DRUM_INSERT_JUCE_TAG "9.0.7")
set(DRUM_INSERT_JUCE_DIR "" CACHE PATH "Optional local JUCE checkout (tag ${DRUM_INSERT_JUCE_TAG})")

if(DRUM_INSERT_JUCE_DIR)
    add_subdirectory("${DRUM_INSERT_JUCE_DIR}" "${CMAKE_BINARY_DIR}/JUCE" EXCLUDE_FROM_ALL)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        ${DRUM_INSERT_JUCE_TAG}
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()
