#include "GeneratorPanel.h"
#include "LookAndFeel.h"

namespace di
{

namespace
{
    const char* knobTips[] = {
        "Energy: faster sections, denser kick and cymbal patterns",
        "How much double bass: none, bursts, or continuous 16ths / triplets",
        "How much blast beat (traditional, hammer, bomb, gravity) in styles that use them",
        "How often fills happen at phrase ends, and how long they are",
        "Syncopation, odd accents, pickups, polyrhythmic figures",
        "Quiet snare notes between the backbeats",
        "Cymbal density (quarters / 8ths / 16ths) and accents (open hats, bell, china)",
        "Dynamic range: accented vs. unaccented hits",
        "How much the bars of a phrase differ from each other"
    };
}

GeneratorPanel::GeneratorPanel (DrumInsertProcessor& p)
    : processor (p), generator (p.getGenerator())
{
    auto& params = processor.getParameters();
    const auto ids = GeneratorController::knobParameterIds();

    for (int i = 0; i < ids.size(); ++i)
    {
        auto* k = knobs.add (new Knob());
        k->slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        k->slider.setTextBoxStyle (juce::Slider::TextBoxBelow, true, 60, 16);
        k->slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        k->slider.setColour (juce::Slider::textBoxTextColourId, colours::textDim);
        k->slider.setTooltip (knobTips[i]);
        k->attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (params, ids[i], k->slider);
        k->slider.textFromValueFunction = [] (double v) { return juce::String (juce::roundToInt (v)) + "%"; };
        k->slider.updateText();

        if (auto* param = params.getParameter (ids[i]))
            k->label.setText (param->getName (32).fromFirstOccurrenceOf ("Gen ", false, false).toUpperCase(), juce::dontSendNotification);
        k->label.setJustificationType (juce::Justification::centred);
        k->label.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        addAndMakeVisible (k->slider);
        addAndMakeVisible (k->label);
    }

    auto setupCombo = [this, &params] (juce::ComboBox& box, juce::Label& label, const juce::String& text,
                                       const juce::String& paramId, std::unique_ptr<ComboAttachment>& attachment)
    {
        if (auto* param = dynamic_cast<juce::AudioParameterChoice*> (params.getParameter (paramId)))
            box.addItemList (param->choices, 1);
        attachment = std::make_unique<ComboAttachment> (params, paramId, box);
        label.setText (text, juce::dontSendNotification);
        label.setColour (juce::Label::textColourId, colours::textDim);
        addAndMakeVisible (box);
        addAndMakeVisible (label);
    };

    setupCombo (styleBox, styleLabel, "Style", "gen_style", styleAttachment);
    setupCombo (feelBox, feelLabel, "Feel", "gen_feel", feelAttachment);
    setupCombo (cymbalBox, cymbalLabel, "Main cymbal", "gen_cymbal", cymbalAttachment);
    setupCombo (phraseBox, phraseLabel, "Phrase", "gen_phrase", phraseAttachment);

    liveAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (params, "gen_live", liveButton);
    addAndMakeVisible (liveButton);
    liveNote.setText ("Live rewrites the generated bars each time a knob moves (hand edits there are replaced; Undo brings them back).",
                      juce::dontSendNotification);
    liveNote.setFont (juce::FontOptions (12.0f));
    liveNote.setColour (juce::Label::textColourId, colours::textDim);
    addAndMakeVisible (liveNote);

    rangeLabel.setText ("Generate into", juce::dontSendNotification);
    rangeLabel.setColour (juce::Label::textColourId, colours::textDim);
    rangeModeBox.addItem ("Whole loop", 1);
    rangeModeBox.addItem ("Bars...", 2);
    rangeModeBox.onChange = [this] { applyRange(); };
    for (int b = 1; b <= 64; ++b)
    {
        fromBarBox.addItem ("from bar " + juce::String (b), b);
        numBarsBox.addItem (juce::String (b) + (b == 1 ? " bar" : " bars"), b);
    }
    fromBarBox.onChange = [this] { applyRange(); };
    numBarsBox.onChange = [this] { applyRange(); };
    for (auto* c : { &rangeModeBox, &fromBarBox, &numBarsBox })
        addAndMakeVisible (*c);
    addAndMakeVisible (rangeLabel);

    slotLabel.setText ("Kit lanes on", juce::dontSendNotification);
    slotLabel.setColour (juce::Label::textColourId, colours::textDim);
    for (int s = 0; s < DrumInsertProcessor::numSlots; ++s)
        slotBox.addItem ("Slot " + juce::String (s + 1), s + 1);
    slotBox.onChange = [this] { generator.setTargetSlot (slotBox.getSelectedId() - 1); };
    slotBox.setTooltip ("If several slots have lanes for the same kit piece, generated notes go to this slot's lanes");
    addAndMakeVisible (slotBox);
    addAndMakeVisible (slotLabel);

    generateButton.setColour (juce::TextButton::buttonColourId, colours::accent);
    generateButton.setTooltip ("Write a new groove into the Drum Editor (one undo step)");
    generateButton.onClick = [this] { generator.generate(); if (onGenerated) onGenerated(); };
    variationButton.setTooltip ("Same settings, different random choices");
    variationButton.onClick = [this] { generator.newVariation(); };
    addAndMakeVisible (generateButton);
    addAndMakeVisible (variationButton);

    regenLabel.setText ("New variation of only:", juce::dontSendNotification);
    regenLabel.setColour (juce::Label::textColourId, colours::textDim);
    addAndMakeVisible (regenLabel);
    kickButton.onClick = [this]    { generator.newVariation (parts::kick); };
    snareButton.onClick = [this]   { generator.newVariation (parts::snare); };
    cymbalsButton.onClick = [this] { generator.newVariation (parts::cymbals); };
    tomsButton.onClick = [this]    { generator.newVariation (parts::toms); };
    for (auto* b : { &kickButton, &snareButton, &cymbalsButton, &tomsButton })
    {
        b->setTooltip ("Regenerate this part with a new seed and keep everything else");
        addAndMakeVisible (*b);
    }

    planLabel.setText ("ARRANGEMENT", juce::dontSendNotification);
    planLabel.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    planLabel.setColour (juce::Label::textColourId, colours::textDim);
    addAndMakeVisible (planLabel);
    planView.setMultiLine (true);
    planView.setReadOnly (true);
    planView.setCaretVisible (false);
    planView.setColour (juce::TextEditor::backgroundColourId, colours::panel);
    planView.setColour (juce::TextEditor::outlineColourId, colours::outline);
    planView.setColour (juce::TextEditor::textColourId, colours::text);
    planView.setFont (juce::FontOptions (13.0f));
    addAndMakeVisible (planView);

    seedLabel.setColour (juce::Label::textColourId, colours::textDim);
    seedLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (seedLabel);

    generator.addChangeListener (this);
    refresh();
}

GeneratorPanel::~GeneratorPanel()
{
    generator.removeChangeListener (this);
}

void GeneratorPanel::changeListenerCallback (juce::ChangeBroadcaster*)
{
    refresh();
}

void GeneratorPanel::applyRange()
{
    const bool bars = rangeModeBox.getSelectedId() == 2;
    fromBarBox.setEnabled (bars);
    numBarsBox.setEnabled (bars);
    generator.setRange (juce::jmax (0, fromBarBox.getSelectedId() - 1), bars ? juce::jmax (1, numBarsBox.getSelectedId()) : 0);
}

void GeneratorPanel::refresh()
{
    const bool bars = generator.getRangeNumBars() > 0;
    rangeModeBox.setSelectedId (bars ? 2 : 1, juce::dontSendNotification);
    fromBarBox.setSelectedId (generator.getRangeFirstBar() + 1, juce::dontSendNotification);
    numBarsBox.setSelectedId (juce::jmax (1, generator.getRangeNumBars()), juce::dontSendNotification);
    fromBarBox.setEnabled (bars);
    numBarsBox.setEnabled (bars);
    slotBox.setSelectedId (generator.getTargetSlot() + 1, juce::dontSendNotification);
    seedLabel.setText ("Variation #" + juce::String (generator.getSeed()), juce::dontSendNotification);

    juce::String text;
    const auto& plan = generator.getLastPlan();
    if (plan.empty())
        text = "Press GENERATE. The groove is written into the Drum Editor, where every hit can be edited.";
    for (size_t i = 0; i < plan.size(); ++i)
    {
        text << "Bar " << (generator.getLastFirstBar() + (int) i + 1) << ":  " << toString (plan[i].type);
        if (plan[i].crashOnOne) text << "  - crash on one";
        if (plan[i].fill)
        {
            const auto beat = plan[i].fillStartPpq + 1.0;
            text << "  - fill from beat " << (std::abs (beat - std::round (beat)) < 1.0e-6 ? juce::String ((int) std::round (beat))
                                                                                         : juce::String (beat, 2));
        }
        text << "\n";
    }
    planView.setText (text, false);
}

void GeneratorPanel::paint (juce::Graphics& g)
{
    g.fillAll (colours::background);

    g.setColour (colours::panel);
    g.fillRoundedRectangle (knobArea.toFloat(), 8.0f);
    g.setColour (colours::outline);
    g.drawRoundedRectangle (knobArea.toFloat(), 8.0f, 1.0f);

    g.setColour (colours::textDim);
    g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    g.drawText ("GROOVE CONTROLS", knobArea.withHeight (28).withTrimmedLeft (14), juce::Justification::centredLeft);
}

void GeneratorPanel::resized()
{
    auto r = getLocalBounds().reduced (14);

    knobArea = r.removeFromLeft (juce::jmin (540, r.getWidth() / 2));
    {
        auto k = knobArea.reduced (14).withTrimmedTop (22);
        const int cellW = k.getWidth() / 3, cellH = k.getHeight() / 3;
        for (int i = 0; i < knobs.size(); ++i)
        {
            auto cell = juce::Rectangle<int> (k.getX() + (i % 3) * cellW, k.getY() + (i / 3) * cellH, cellW, cellH).reduced (8);
            knobs[i]->label.setBounds (cell.removeFromTop (20));
            knobs[i]->slider.setBounds (cell);
        }
    }

    r.removeFromLeft (18);
    auto row = [&r] (int h) { auto x = r.removeFromTop (h); r.removeFromTop (8); return x; };
    auto labelled = [] (juce::Rectangle<int> line, juce::Label& l, juce::Component& c, int labelW = 110)
    {
        l.setBounds (line.removeFromLeft (labelW));
        c.setBounds (line);
    };

    auto line = row (34);
    labelled (line.removeFromLeft (line.getWidth() / 2 - 6), styleLabel, styleBox, 50);
    line.removeFromLeft (12);
    labelled (line, feelLabel, feelBox, 50);

    line = row (30);
    labelled (line.removeFromLeft (line.getWidth() / 2 - 6), cymbalLabel, cymbalBox, 100);
    line.removeFromLeft (12);
    labelled (line, phraseLabel, phraseBox, 60);

    line = row (30);
    rangeLabel.setBounds (line.removeFromLeft (100));
    rangeModeBox.setBounds (line.removeFromLeft (120));
    line.removeFromLeft (6);
    fromBarBox.setBounds (line.removeFromLeft (130));
    line.removeFromLeft (6);
    numBarsBox.setBounds (line.removeFromLeft (100));

    line = row (30);
    slotLabel.setBounds (line.removeFromLeft (100));
    slotBox.setBounds (line.removeFromLeft (120));
    seedLabel.setBounds (line);

    line = row (46);
    generateButton.setBounds (line.removeFromLeft (line.getWidth() / 2 - 6));
    line.removeFromLeft (12);
    variationButton.setBounds (line);

    line = row (30);
    regenLabel.setBounds (line.removeFromLeft (150));
    const int w = (line.getWidth() - 18) / 4;
    for (auto* b : { &kickButton, &snareButton, &cymbalsButton, &tomsButton })
    {
        b->setBounds (line.removeFromLeft (w));
        line.removeFromLeft (6);
    }

    liveButton.setBounds (row (26));
    liveNote.setBounds (row (34));

    planLabel.setBounds (row (20));
    planView.setBounds (r);
}

} // namespace di
