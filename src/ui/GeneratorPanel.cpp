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

    // Menu order; item id = enum value + 1.
    void addSubdivisionItems (juce::ComboBox& box)
    {
        using S = BarSubdivision;
        auto add = [&box] (std::initializer_list<S> values)
        {
            for (auto v : values) box.addItem (toString (v), (int) v + 1);
        };
        add ({ S::automatic });
        box.addSectionHeading ("Straight");
        add ({ S::whole, S::half, S::quarter, S::eighth, S::sixteenth, S::thirtySecond });
        box.addSectionHeading ("Triplets");
        add ({ S::halfTriplet, S::quarterTriplet, S::eighthTriplet, S::sixteenthTriplet });
        box.addSectionHeading ("Odd groupings");
        add ({ S::quintuplet, S::septuplet });
        box.addSectionHeading ("Dotted");
        add ({ S::dottedQuarter, S::dottedEighth });
    }
}

/** "Bar 3  [8th-note triplets v]  Backbeat - crash on one". */
class GeneratorPanel::BarRow final : public juce::Component
{
public:
    explicit BarRow (GeneratorPanel& p) : panel (p)
    {
        addSubdivisionItems (box);
        box.setTooltip ("Note value this bar is built on. Auto lets the style decide.");
        box.onChange = [this] { panel.generator.setBarSubdivision (bar, (BarSubdivision) (box.getSelectedId() - 1)); };
        name.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        info.setFont (juce::FontOptions (13.0f));
        info.setMinimumHorizontalScale (0.8f);
        for (auto* c : std::initializer_list<juce::Component*> { &name, &box, &info })
            addAndMakeVisible (*c);
    }

    void update (int newBar)
    {
        bar = newBar;
        name.setText ("Bar " + juce::String (bar + 1), juce::dontSendNotification);
        box.setSelectedId ((int) panel.generator.getBarSubdivision (bar) + 1, juce::dontSendNotification);
        const auto text = panel.describeBar (bar);
        info.setText (text, juce::dontSendNotification);
        info.setTooltip (text);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (6, 2);
        name.setBounds (r.removeFromLeft (58));
        box.setBounds (r.removeFromLeft (juce::jmin (210, r.getWidth() / 2)));
        r.removeFromLeft (6);
        info.setBounds (r);
    }

private:
    GeneratorPanel& panel;
    int bar = 0;
    juce::Label name, info;
    juce::ComboBox box;
};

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
    planView.setModel (this);
    planView.setRowHeight (30);
    planView.setOutlineThickness (1);
    planView.setColour (juce::ListBox::backgroundColourId, colours::panel);
    planView.setColour (juce::ListBox::outlineColourId, colours::outline);
    addAndMakeVisible (planView);

    allBarsLabel.setText ("All bars", juce::dontSendNotification);
    allBarsLabel.setColour (juce::Label::textColourId, colours::textDim);
    addSubdivisionItems (allBarsBox);
    allBarsBox.setTextWhenNothingSelected ("Mixed");
    allBarsBox.setTooltip ("Set the same note value for every bar");
    allBarsBox.onChange = [this]
    {
        if (allBarsBox.getSelectedId() > 0)
            generator.setAllBarSubdivisions ((BarSubdivision) (allBarsBox.getSelectedId() - 1));
    };
    addAndMakeVisible (allBarsLabel);
    addAndMakeVisible (allBarsBox);
    setupCombo (voiceBox, voiceLabel, "Played by", "gen_sub_voice", voiceAttachment);
    voiceBox.setTooltip ("Which drums play every note of the chosen value. Auto: 16ths and faster on the kick, slower values on the "
                         "cymbal, blast bars split it between the hands and feet.");

    seedLabel.setColour (juce::Label::textColourId, colours::textDim);
    seedLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (seedLabel);

    generator.addChangeListener (this);
    processor.getEditorModel().addChangeListener (this);   // loop length
    refresh();
}

GeneratorPanel::~GeneratorPanel()
{
    processor.getEditorModel().removeChangeListener (this);
    generator.removeChangeListener (this);
    planView.setModel (nullptr);
}

void GeneratorPanel::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &processor.getEditorModel() && processor.getEditorModel().getDocument().getNumBars() == numBarsShown)
        return;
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

    numBarsShown = juce::jmin (GeneratorController::maxSubdivisionBars, processor.getEditorModel().getDocument().getNumBars());
    bool same = true;
    for (int b = 1; b < numBarsShown; ++b)
        same = same && generator.getBarSubdivision (b) == generator.getBarSubdivision (0);
    allBarsBox.setSelectedId (same ? (int) generator.getBarSubdivision (0) + 1 : 0, juce::dontSendNotification);
    planView.updateContent();
    for (int b = 0; b < numBarsShown; ++b)
        if (auto* row = dynamic_cast<BarRow*> (planView.getComponentForRowNumber (b)))
            row->update (b);
}

juce::Component* GeneratorPanel::refreshComponentForRow (int row, bool, juce::Component* existing)
{
    if (! juce::isPositiveAndBelow (row, numBarsShown))
    {
        delete existing;
        return nullptr;
    }
    auto* r = existing != nullptr ? static_cast<BarRow*> (existing) : new BarRow (*this);
    r->update (row);
    return r;
}

juce::String GeneratorPanel::describeBar (int bar) const
{
    const auto& plan = generator.getLastPlan();
    const auto index = bar - generator.getLastFirstBar();
    const auto chosen = generator.getBarSubdivision (bar);

    if (! juce::isPositiveAndBelow (index, (int) plan.size()) || plan[(size_t) index].subdivision != chosen)
        return chosen == BarSubdivision::automatic && plan.empty() ? juce::String ("Press GENERATE") : juce::String ("Press GENERATE to apply");

    const auto& p = plan[(size_t) index];
    juce::String text = toString (p.type);
    if (p.crashOnOne) text << "  - crash on one";
    if (p.fill)
    {
        const auto beat = p.fillStartPpq + 1.0;
        text << "  - fill from beat " << (std::abs (beat - std::round (beat)) < 1.0e-6 ? juce::String ((int) std::round (beat))
                                                                                     : juce::String (beat, 2));
    }
    return text;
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

    line = row (28);
    planLabel.setBounds (line.removeFromLeft (112));
    voiceBox.setBounds (line.removeFromRight (juce::jmin (140, line.getWidth() / 4)));
    voiceLabel.setBounds (line.removeFromRight (74));
    line.removeFromRight (8);
    allBarsLabel.setBounds (line.removeFromLeft (62));
    allBarsBox.setBounds (line);
    planView.setBounds (r);
}

} // namespace di
