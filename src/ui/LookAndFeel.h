#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace di
{

namespace colours
{
    inline const juce::Colour background   { 0xff131417 };
    inline const juce::Colour panel        { 0xff1c1e23 };
    inline const juce::Colour panelRaised  { 0xff252830 };
    inline const juce::Colour outline      { 0xff33373f };
    inline const juce::Colour text         { 0xffe6e8eb };
    inline const juce::Colour textDim      { 0xff8b9099 };
    inline const juce::Colour accent       { 0xffe5484d }; // metal red
    inline const juce::Colour ok           { 0xff3dd68c };
    inline const juce::Colour warning      { 0xfff5a524 };
}

class DrumInsertLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    DrumInsertLookAndFeel();

    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height, float sliderPos,
                           float startAngle, float endAngle, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool highlighted, bool down) override;
    void drawComboBox (juce::Graphics&, int width, int height, bool isButtonDown, int buttonX, int buttonY,
                       int buttonW, int buttonH, juce::ComboBox&) override;
};

} // namespace di
