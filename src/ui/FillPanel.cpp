#include "FillPanel.h"
#include "LookAndFeel.h"

namespace di
{

namespace
{
    void setupChoice (juce::Component& parent, juce::Label& label, juce::ComboBox& box, const juce::String& text,
                      const juce::StringArray& items, const juce::String& tip)
    {
        label.setText (text, juce::dontSendNotification);
        label.setColour (juce::Label::textColourId, colours::textDim);
        box.addItemList (items, 1);
        box.setTooltip (tip);
        parent.addAndMakeVisible (label);
        parent.addAndMakeVisible (box);
    }

    // Preview rows, top to bottom, like a drum chart.
    const DrumRole previewRows[] = { DrumRole::crash1, DrumRole::china, DrumRole::tom1, DrumRole::tom2, DrumRole::tom3,
                                     DrumRole::snare, DrumRole::floorTom1, DrumRole::floorTom2, DrumRole::kick };
    const char* previewNames[] = { "Crash", "China", "Tom 1", "Tom 2", "Tom 3", "Snare", "Floor 1", "Floor 2", "Kick" };
}

FillPanel::FillPanel (DrumInsertProcessor& p) : processor (p)
{
    juce::StringArray typeNames;
    for (int i = 0; i < numFillTypes; ++i)
        typeNames.add (toString ((FillType) i));

    setupChoice (*this, type.label, type.box, "Fill type", typeNames,
                 "What kind of fill. Automatic picks a different one for each fill.");
    setupChoice (*this, length.label, length.box, "Length", { "1 beat", "2 beats", "Half bar", "1 bar", "2 bars" },
                 "How long each fill is (it always ends at the end of the bar)");
    setupChoice (*this, subdivision.label, subdivision.box, "Notes", { "Automatic", "8ths", "16ths", "16th triplets", "32nds" },
                 "Note value of the fill. Automatic: 16ths, or 8ths above 210 bpm");
    setupChoice (*this, toms.label, toms.box, "Toms used", { "2 toms", "3 toms", "4 toms", "5 toms" },
                 "How many toms the fill moves over");
    setupChoice (*this, direction.label, direction.box, "Tom direction", { "High to low", "Low to high", "Bounce (down and up)", "Random" },
                 "Order the toms are played in");
    setupChoice (*this, dynamics.label, dynamics.box, "Dynamics", { "Crescendo", "Flat", "Decrescendo", "Accented beats" },
                 "Velocity shape across the fill");
    setupChoice (*this, kickUnder.label, kickUnder.box, "Kick under", { "None", "On the beats", "Every other note", "With every hit", "Double bass" },
                 "Kick played underneath tom and snare fills (fills that already use the feet keep their own)");
    setupChoice (*this, ending.label, ending.box, "Ending", { "Crash + kick on 1", "China + kick on 1", "Crash only", "None" },
                 "What lands on the downbeat after the fill");
    setupChoice (*this, placement.label, placement.box, "Where", { "Last bar only", "Every 2 bars", "Every 4 bars", "Every 8 bars", "Every bar" },
                 "Fills go at the end of these bars of the Drum Editor loop");
    setupChoice (*this, replace.label, replace.box, "Replace", { "Everything in the fill", "Keep groove kick", "Keep groove kick + cymbals" },
                 "What of the existing groove is replaced during the fill");

    juce::StringArray slots;
    for (int s = 0; s < DrumInsertProcessor::numSlots; ++s)
        slots.add ("Slot " + juce::String (s + 1));
    setupChoice (*this, slot.label, slot.box, "Kit lanes on", slots, "Fill notes go to this slot's lanes");

    auto setupKnob = [this] (Knob& k, const juce::String& name, const juce::String& tip)
    {
        k.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, true, 60, 16);
        k.slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        k.slider.setColour (juce::Slider::textBoxTextColourId, colours::textDim);
        k.slider.setRange (0.0, 100.0, 1.0);
        k.slider.textFromValueFunction = [] (double v) { return juce::String (juce::roundToInt (v)) + "%"; };
        k.slider.updateText();
        k.slider.setTooltip (tip);
        k.slider.onValueChange = [this] { pushSettings(); };
        k.label.setText (name, juce::dontSendNotification);
        k.label.setJustificationType (juce::Justification::centred);
        k.label.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        addAndMakeVisible (k.slider);
        addAndMakeVisible (k.label);
    };
    setupKnob (density, "DENSITY", "How many of the fill's notes are played (lower: more space)");
    setupKnob (intensity, "INTENSITY", "How hard the fill is played");
    setupKnob (flams, "FLAMS", "Flams on accented tom and snare hits");

    for (auto* c : { &type, &length, &subdivision, &toms, &direction, &dynamics, &kickUnder, &ending, &placement, &replace, &slot })
        c->box.onChange = [this] { pushSettings(); };

    differentButton.setTooltip ("On: each fill in the loop is a different variation. Off: the same fill repeats.");
    differentButton.onClick = [this] { pushSettings(); };
    addAndMakeVisible (differentButton);

    generateButton.setColour (juce::TextButton::buttonColourId, colours::accent);
    generateButton.setTooltip ("Write the fills into the Drum Editor (one undo step). Generating again replaces them.");
    generateButton.onClick = [this] { generate(); };
    variationButton.setTooltip ("Same options, different fills");
    variationButton.onClick = [this] { newVariation(); };
    addAndMakeVisible (generateButton);
    addAndMakeVisible (variationButton);

    previewLabel.setText ("PREVIEW (first fill)", juce::dontSendNotification);
    previewLabel.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    addAndMakeVisible (previewLabel);
    addAndMakeVisible (preview);

    summary.setColour (juce::Label::textColourId, colours::textDim);
    summary.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (summary);

    // Show the stored settings.
    const juce::ScopedValueSetter<bool> svs (updating, true);
    const auto s = processor.getFillSettings();
    type.box.setSelectedId ((int) s.type + 1, juce::dontSendNotification);
    length.box.setSelectedId ((int) s.length + 1, juce::dontSendNotification);
    subdivision.box.setSelectedId ((int) s.subdivision + 1, juce::dontSendNotification);
    toms.box.setSelectedId (s.toms - 1, juce::dontSendNotification);
    direction.box.setSelectedId ((int) s.direction + 1, juce::dontSendNotification);
    dynamics.box.setSelectedId ((int) s.dynamics + 1, juce::dontSendNotification);
    kickUnder.box.setSelectedId ((int) s.kickUnder + 1, juce::dontSendNotification);
    ending.box.setSelectedId ((int) s.ending + 1, juce::dontSendNotification);
    placement.box.setSelectedId ((int) s.placement + 1, juce::dontSendNotification);
    replace.box.setSelectedId ((int) s.replace + 1, juce::dontSendNotification);
    slot.box.setSelectedId (s.slot + 1, juce::dontSendNotification);
    density.slider.setValue (s.density * 100.0, juce::dontSendNotification);
    intensity.slider.setValue (s.intensity * 100.0, juce::dontSendNotification);
    flams.slider.setValue (s.flams * 100.0, juce::dontSendNotification);
    differentButton.setToggleState (s.differentEachTime, juce::dontSendNotification);
    summary.setText ("Choose the options and press GENERATE FILLS. The preview updates as you change them.",
                     juce::dontSendNotification);
    updatePreview();
}

FillSettings FillPanel::currentSettings() const
{
    auto s = processor.getFillSettings();
    auto pick = [] (const juce::ComboBox& b) { return juce::jmax (0, b.getSelectedId() - 1); };
    s.type = (FillType) pick (type.box);
    s.length = (FillLength) pick (length.box);
    s.subdivision = (FillSubdivision) pick (subdivision.box);
    s.toms = juce::jlimit (2, 5, toms.box.getSelectedId() + 1);
    s.direction = (TomDirection) pick (direction.box);
    s.dynamics = (FillDynamics) pick (dynamics.box);
    s.kickUnder = (KickUnder) pick (kickUnder.box);
    s.ending = (FillEnding) pick (ending.box);
    s.placement = (FillPlacement) pick (placement.box);
    s.replace = (FillReplace) pick (replace.box);
    s.slot = pick (slot.box);
    s.density = density.slider.getValue() / 100.0;
    s.intensity = intensity.slider.getValue() / 100.0;
    s.flams = flams.slider.getValue() / 100.0;
    s.differentEachTime = differentButton.getToggleState();
    return s;
}

void FillPanel::pushSettings()
{
    if (updating)
        return;
    processor.setFillSettings (currentSettings());
    updatePreview();
}

void FillPanel::updatePreview()
{
    auto s = currentSettings();
    if (const auto bpm = processor.getTransportBpm(); bpm > 0.0)
        s.bpm = bpm;
    const auto& doc = processor.getEditorModel().getDocument();
    const auto bars = juce::jmax (1, (int) std::lround (doc.getLength() / doc.getBarLength()));
    const auto fills = FillGenerator::generate (s, doc.getNumerator(), doc.getDenominator(), bars);
    preview.setFill (fills.empty() ? nullptr : &fills.front(), doc.getBarLength(), 4.0 / doc.getDenominator());
    previewLabel.setText (fills.empty() ? "PREVIEW" : "PREVIEW (first fill): " + toString (fills.front().type).toUpperCase(),
                          juce::dontSendNotification);
}

void FillPanel::generate()
{
    processor.setFillSettings (currentSettings());
    const auto fills = processor.generateFills();

    juce::StringArray where, kinds;
    const auto bar = processor.getEditorModel().getDocument().getBarLength();
    for (const auto& f : fills)
    {
        where.add (juce::String ((int) std::lround (f.end / bar)));
        kinds.addIfNotAlreadyThere (toString (f.type));
    }
    summary.setText (fills.empty() ? "No fills written (the loop is empty?)"
                                    : "Wrote " + juce::String ((int) fills.size()) + (fills.size() == 1 ? " fill" : " fills")
                                      + " ending at bar " + where.joinIntoString (", ") + ": " + kinds.joinIntoString (", ")
                                      + ". Undo removes them.",
                     juce::dontSendNotification);
    updatePreview();
    if (onGenerated)
        onGenerated();
}

void FillPanel::newVariation()
{
    auto s = processor.getFillSettings();
    s.seed += 1;
    processor.setFillSettings (s);
    generate();
}

void FillPanel::paint (juce::Graphics& g)
{
    g.fillAll (colours::background);
}

void FillPanel::resized()
{
    auto r = getLocalBounds().reduced (16, 12);

    // Left: options in two columns. Right: knobs, preview, buttons.
    auto left = r.removeFromLeft (juce::jmin (620, r.getWidth() / 2));
    r.removeFromLeft (20);

    const int rowH = 30, gap = 8, labelW = 104;
    auto column = [&] (juce::Rectangle<int> area, std::initializer_list<Choice*> items)
    {
        for (auto* c : items)
        {
            auto row = area.removeFromTop (rowH);
            c->label.setBounds (row.removeFromLeft (labelW));
            c->box.setBounds (row);
            area.removeFromTop (gap);
        }
        return area;
    };
    auto col1 = left.removeFromLeft (left.getWidth() / 2 - 8);
    left.removeFromLeft (16);
    column (col1, { &type, &length, &subdivision, &toms, &direction, &slot });
    auto rest = column (left, { &dynamics, &kickUnder, &ending, &placement, &replace });
    differentButton.setBounds (rest.removeFromTop (rowH).withTrimmedLeft (labelW));

    auto knobRow = r.removeFromTop (120);
    const auto kw = knobRow.getWidth() / 3;
    for (auto* k : { &density, &intensity, &flams })
    {
        auto cell = knobRow.removeFromLeft (kw);
        k->label.setBounds (cell.removeFromTop (20));
        k->slider.setBounds (cell.withSizeKeepingCentre (juce::jmin (100, cell.getWidth()), cell.getHeight()));
    }

    r.removeFromTop (8);
    auto buttons = r.removeFromBottom (44);
    generateButton.setBounds (buttons.removeFromLeft (buttons.getWidth() * 3 / 5).reduced (0, 2));
    buttons.removeFromLeft (10);
    variationButton.setBounds (buttons.reduced (0, 2));
    r.removeFromBottom (8);
    summary.setBounds (r.removeFromBottom (44));
    previewLabel.setBounds (r.removeFromTop (20));
    preview.setBounds (r);
}

//==============================================================================
void FillPanel::Preview::setFill (const GeneratedFill* f, double barLength, double beatLength)
{
    hasFill = f != nullptr;
    hits.clear();
    if (f != nullptr)
    {
        start = f->start;
        end = f->end;
        beat = beatLength;
        juce::ignoreUnused (barLength);
        for (const auto& h : f->hits)
            hits.push_back (h);
    }
    repaint();
}

void FillPanel::Preview::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (colours::panel);
    g.fillRoundedRectangle (r, 6.0f);

    if (! hasFill)
    {
        g.setColour (colours::textDim);
        g.drawText ("No fill with these options", r, juce::Justification::centred);
        return;
    }

    const auto names = 64.0f;
    const auto rows = (int) std::size (previewRows);
    auto area = r.reduced (8.0f);
    const auto labels = area.removeFromLeft (names);
    // One extra beat on the right shows the landing hit.
    const auto span = (end - start) + beat;
    const auto rowH = area.getHeight() / (float) rows;
    auto xOf = [&] (double ppq) { return area.getX() + (float) ((ppq - start) / span) * area.getWidth(); };

    g.setFont (juce::FontOptions (11.5f));
    for (int i = 0; i < rows; ++i)
    {
        const auto y = area.getY() + rowH * (float) i;
        g.setColour (colours::textDim);
        g.drawText (previewNames[i], labels.withY (y).withHeight (rowH), juce::Justification::centredLeft);
        g.setColour (colours::outline.withAlpha (0.5f));
        g.drawHorizontalLine ((int) (y + rowH), area.getX(), area.getRight());
    }

    // Beat lines, and the bar line where the fill ends.
    for (double p = start; p <= start + span + 1.0e-9; p += beat)
    {
        const auto isEnd = std::abs (p - end) < 1.0e-6;
        g.setColour (isEnd ? colours::accent : colours::outline);
        g.drawVerticalLine ((int) xOf (p), area.getY(), area.getBottom());
    }

    for (const auto& h : hits)
    {
        int row = -1;
        for (int i = 0; i < rows; ++i)
            if (previewRows[i] == h.role)
                row = i;
        if (row < 0)
            continue;

        // The landing hit is stored at the next downbeat (or the loop start): draw it after the bar line.
        const auto p = (h.start < start - 1.0e-9) ? end : h.start;
        const auto x = xOf (p);
        const auto w = juce::jmax (4.0f, (float) (juce::jmin (h.length, 0.25) / span) * area.getWidth() - 2.0f);
        const auto y = area.getY() + rowH * (float) row + 2.0f;
        const auto c = categoryOf (h.role) == DrumCategory::kick ? juce::Colour (0xffe5484d)
                     : categoryOf (h.role) == DrumCategory::snare ? juce::Colour (0xfff5a524)
                     : categoryOf (h.role) == DrumCategory::tom ? juce::Colour (0xff4cc2ff)
                     : juce::Colour (0xffd9a6ff);
        g.setColour (c.withAlpha (0.35f + 0.65f * (float) h.velocity / 127.0f));
        g.fillRoundedRectangle (x + 1.0f, y, w, rowH - 4.0f, 2.0f);
    }
}

} // namespace di
