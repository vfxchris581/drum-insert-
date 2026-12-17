#include "PerformancePanel.h"
#include "LookAndFeel.h"

namespace di
{

namespace
{
    constexpr int titleH = 26, choiceRowH = 28, margin = 12;
}

PerformancePanel::Knob* PerformancePanel::addKnob (Section& section, const juce::String& paramId, const juce::String& text, bool small)
{
    auto& params = processor.getParameters();
    auto* k = knobs.add (new Knob());
    k->slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    k->slider.setTextBoxStyle (juce::Slider::TextBoxBelow, true, 64, 15);
    k->slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    k->slider.setColour (juce::Slider::textBoxTextColourId, colours::textDim);
    k->attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (params, paramId, k->slider);
    if (auto* p = params.getParameter (paramId))
    {
        const auto unit = p->getLabel();
        k->slider.textFromValueFunction = [unit] (double v)
        {
            return unit == "ms" ? juce::String (v, 1) + " ms" : juce::String (juce::roundToInt (v)) + (unit == "%" ? "%" : "");
        };
        k->slider.setTooltip (p->getName (64));
    }
    k->slider.updateText();
    k->label.setText (text, juce::dontSendNotification);
    k->label.setJustificationType (juce::Justification::centred);
    k->label.setFont (juce::FontOptions (small ? 11.0f : 12.0f, juce::Font::bold));
    k->label.setColour (juce::Label::textColourId, colours::text);
    addAndMakeVisible (k->slider);
    addAndMakeVisible (k->label);
    section.knobs.add (k);
    return k;
}

PerformancePanel::Choice* PerformancePanel::addChoice (Section& section, const juce::String& paramId, const juce::String& text)
{
    auto& params = processor.getParameters();
    auto* c = choices.add (new Choice());
    if (auto* p = dynamic_cast<juce::AudioParameterChoice*> (params.getParameter (paramId)))
        c->box.addItemList (p->choices, 1);
    c->attachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (params, paramId, c->box);
    c->label.setText (text, juce::dontSendNotification);
    c->label.setColour (juce::Label::textColourId, colours::textDim);
    addAndMakeVisible (c->box);
    addAndMakeVisible (c->label);
    section.choices.add (c);
    return c;
}

PerformancePanel::PerformancePanel (DrumInsertProcessor& p) : processor (p)
{
    kick.title = "DOUBLE BASS / KICK";
    snare.title = "SNARE";
    cymbals.title = "CYMBALS";
    humanize.title = "HUMANIZE  (live at playback - notes in the editor stay on the grid)";

    addChoice (kick, "gen_db_mode", "Mode");
    addChoice (kick, "gen_kick_sub", "Subdivision");
    addKnob (kick, "gen_doublebass", "Double Bass");
    addKnob (kick, "gen_burst_len", "Burst Length");
    addKnob (kick, "gen_kick_density", "Density");
    addKnob (kick, "gen_kick_vel", "Velocity");
    addKnob (kick, "gen_kick_accents", "Accents");
    addKnob (kick, "hum_foot", "Foot Balance");

    addKnob (snare, "gen_snare_density", "Density");
    addKnob (snare, "gen_ghosts", "Ghost Notes");
    addKnob (snare, "gen_rolls", "Rolls");
    addKnob (snare, "gen_flams", "Flams");
    addKnob (snare, "gen_snare_vel", "Velocity");
    addKnob (snare, "gen_snare_accents", "Accents");

    addChoice (cymbals, "gen_cymbal", "Main cymbal");
    addChoice (cymbals, "gen_ride", "Ride pattern");
    addChoice (cymbals, "gen_crash", "Crashes");
    addKnob (cymbals, "gen_cymbals", "Activity");
    addKnob (cymbals, "gen_china", "China");
    addKnob (cymbals, "gen_splash", "Splash");
    addKnob (cymbals, "gen_open_hats", "Open Hats");

    humanizeMaster = addKnob (humanize, "hum_amount", "HUMANIZE");
    for (int g = 0; g < HumanizeSettings::numGroups; ++g)
    {
        const juce::String n = HumanizeParameters::groupName (g);
        humanizeGrid.add (addKnob (humanize, HumanizeParameters::id (g, "time"), n + " Timing", true));
        humanizeGrid.add (addKnob (humanize, HumanizeParameters::id (g, "vel"), n + " Velocity", true));
        humanizeGrid.add (addKnob (humanize, HumanizeParameters::id (g, "feel"), n + " Push/Lay", true));
    }
    humanizeExtras.add (addKnob (humanize, "hum_hand", "Hand Balance", true));
    humanizeExtras.add (addKnob (humanize, "hum_drift", "Drift", true));
    humanizeExtras.add (addKnob (humanize, "hum_phrase", "Phrase Dyn.", true));
    humanizeExtras.add (addKnob (humanize, "hum_cym_accents", "Cym Accents", true));

    transitionsAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        processor.getParameters(), "gen_transitions", transitionsButton);
    addAndMakeVisible (transitionsButton);

    auto& gen = processor.getGenerator();
    kickRegen.onClick = [&gen]   { gen.newVariation (parts::kick); };
    snareRegen.onClick = [&gen]  { gen.newVariation (parts::snare); };
    cymbalRegen.onClick = [&gen] { gen.newVariation (parts::cymbals); };
    bakeButton.onClick = [this]  { processor.bakeHumanizeIntoNotes(); };
    bakeButton.setTooltip ("Write the humanized timing and velocities into the notes (undoable), then set Humanize to 0");
    for (auto* b : { &kickRegen, &snareRegen, &cymbalRegen, &bakeButton })
        addAndMakeVisible (*b);

    liveNote.setText ("Section controls shape the generator. With Live on (Generator page) they rewrite the groove while playing; "
                      "otherwise use the 'New ... variation' buttons.", juce::dontSendNotification);
    liveNote.setFont (juce::FontOptions (12.0f));
    liveNote.setColour (juce::Label::textColourId, colours::textDim);
    addAndMakeVisible (liveNote);
}

PerformancePanel::~PerformancePanel() = default;

void PerformancePanel::paint (juce::Graphics& g)
{
    g.fillAll (colours::background);
    for (auto* s : { &kick, &snare, &cymbals, &humanize })
    {
        g.setColour (colours::panel);
        g.fillRoundedRectangle (s->bounds.toFloat(), 8.0f);
        g.setColour (colours::outline);
        g.drawRoundedRectangle (s->bounds.toFloat(), 8.0f, 1.0f);
        g.setColour (colours::accent);
        g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        g.drawText (s->title, s->bounds.withHeight (titleH).withTrimmedLeft (12), juce::Justification::centredLeft);
    }
}

void PerformancePanel::layoutSection (Section& s, int knobColumns, int extraBottom)
{
    auto r = s.bounds.reduced (10).withTrimmedTop (titleH - 6);

    for (auto* c : s.choices)
    {
        auto line = r.removeFromTop (choiceRowH);
        c->label.setBounds (line.removeFromLeft (96));
        c->box.setBounds (line);
        r.removeFromTop (4);
    }

    r.removeFromBottom (extraBottom);
    const int rowsNeeded = (s.knobs.size() + knobColumns - 1) / knobColumns;
    const int cellW = r.getWidth() / knobColumns;
    const int cellH = juce::jmax (60, r.getHeight() / juce::jmax (1, rowsNeeded));

    for (int i = 0; i < s.knobs.size(); ++i)
    {
        auto cell = juce::Rectangle<int> (r.getX() + (i % knobColumns) * cellW, r.getY() + (i / knobColumns) * cellH, cellW, cellH).reduced (2);
        s.knobs[i]->label.setBounds (cell.removeFromTop (16));
        s.knobs[i]->slider.setBounds (cell);
    }
}

void PerformancePanel::resized()
{
    auto r = getLocalBounds().reduced (margin);
    liveNote.setBounds (r.removeFromBottom (20));
    r.removeFromBottom (4);

    auto top = r.removeFromTop (r.getHeight() * 52 / 100);
    r.removeFromTop (margin);
    const int w = (top.getWidth() - 2 * margin) / 3;
    kick.bounds = top.removeFromLeft (w);
    top.removeFromLeft (margin);
    snare.bounds = top.removeFromLeft (w);
    top.removeFromLeft (margin);
    cymbals.bounds = top;
    humanize.bounds = r;

    layoutSection (kick, 3, 34);
    kickRegen.setBounds (kick.bounds.reduced (10).removeFromBottom (28));
    layoutSection (snare, 3, 34);
    snareRegen.setBounds (snare.bounds.reduced (10).removeFromBottom (28));
    layoutSection (cymbals, 4, 64);
    {
        auto b = cymbals.bounds.reduced (10);
        cymbalRegen.setBounds (b.removeFromBottom (28));
        b.removeFromBottom (4);
        transitionsButton.setBounds (b.removeFromBottom (26));
    }

    // Humanize: master knob | 4 x 3 per-instrument grid | extras + bake.
    auto h = humanize.bounds.reduced (10).withTrimmedTop (titleH - 6);
    auto masterArea = h.removeFromLeft (140);
    humanizeMaster->label.setBounds (masterArea.removeFromTop (18));
    humanizeMaster->slider.setBounds (masterArea.withSizeKeepingCentre (130, juce::jmin (150, masterArea.getHeight())));
    h.removeFromLeft (10);

    auto extras = h.removeFromRight (260);
    bakeButton.setBounds (extras.removeFromBottom (30));
    extras.removeFromBottom (6);
    {
        const int cols = 2, cw = extras.getWidth() / cols, ch = extras.getHeight() / 2;
        for (int i = 0; i < humanizeExtras.size(); ++i)
        {
            auto cell = juce::Rectangle<int> (extras.getX() + (i % cols) * cw, extras.getY() + (i / cols) * ch, cw, ch).reduced (2);
            humanizeExtras[i]->label.setBounds (cell.removeFromTop (15));
            humanizeExtras[i]->slider.setBounds (cell);
        }
    }

    h.removeFromRight (10);
    {
        // Columns = instruments, rows = timing / velocity / push.
        const int cols = HumanizeSettings::numGroups, rows = 3;
        const int cw = h.getWidth() / cols, ch = h.getHeight() / rows;
        for (int g = 0; g < cols; ++g)
            for (int k = 0; k < rows; ++k)
            {
                auto* knob = humanizeGrid[g * rows + k];
                auto cell = juce::Rectangle<int> (h.getX() + g * cw, h.getY() + k * ch, cw, ch).reduced (2);
                knob->label.setBounds (cell.removeFromTop (14));
                knob->slider.setBounds (cell);
            }
    }
}

} // namespace di
