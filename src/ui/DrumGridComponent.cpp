#include "DrumGridComponent.h"
#include "LookAndFeel.h"

#include <cmath>

namespace di
{

namespace
{
    constexpr float noteEdgeGrab = 5.0f;
    constexpr float minNoteWidth = 7.0f;
    constexpr int muteSoloW = 18;

    bool isBlackKey (int note) { const int n = note % 12; return n == 1 || n == 3 || n == 6 || n == 8 || n == 10; }
}

DrumGridComponent::DrumGridComponent (DrumInsertProcessor& p)
    : processor (p), model (p.getEditorModel())
{
    setWantsKeyboardFocus (true);
    addAndMakeVisible (hScroll);
    addAndMakeVisible (vScroll);
    hScroll.addListener (this);
    vScroll.addListener (this);
    hScroll.setAutoHide (false);
    vScroll.setAutoHide (false);

    model.addChangeListener (this);
    processor.getMapInfoBroadcaster().addChangeListener (this);
    rebuildRows();
    startTimerHz (30);
}

DrumGridComponent::~DrumGridComponent()
{
    model.removeChangeListener (this);
    processor.getMapInfoBroadcaster().removeChangeListener (this);
}

//==============================================================================
void DrumGridComponent::setViewMode (ViewMode m)
{
    if (mode == m)
        return;

    mode = m;
    model.clearSelection();
    rebuildRows();

    if (mode == ViewMode::pianoRoll)
    {
        // Start with the usual drum range in view (note 84 at the top, downwards).
        scrollY = (float) ((127 - 84) * rowHeight());
        updateScrollBars();
    }
    repaint();
}

void DrumGridComponent::setPianoSlot (int slot)
{
    pianoSlot = juce::jlimit (0, DrumInsertProcessor::numSlots - 1, slot);
    rebuildRows();
    repaint();
}

void DrumGridComponent::zoomBy (float factor)
{
    pixelsPerBeat = juce::jlimit (12.0f, 800.0f, pixelsPerBeat * factor);
    updateScrollBars();
    repaint();
}

juce::String DrumGridComponent::nameForSlotNote (int slot, int note) const
{
    if (const auto* lane = model.getMap().findLaneFor (slot, note))
        return lane->name;

    // Names the loaded instrument reported (or the user saved for it), else General MIDI.
    for (const auto& e : processor.getSlotInstrumentMap (slot).entries)
        if (e.note == note)
            return e.name;

    return generalMidiDrumName (note);
}

void DrumGridComponent::rebuildRows()
{
    rows.clear();
    rowOfLane.clear();
    const auto& map = model.getMap();

    if (mode == ViewMode::drumGrid)
    {
        for (const auto& l : map.getLanes())
        {
            rowOfLane[l.uid] = (int) rows.size();
            rows.push_back ({ l.uid, l.slot, l.note, l.name, l.category, l.muted, l.solo });
        }
    }
    else
    {
        for (int note = 127; note >= 0; --note)
        {
            Row r;
            r.slot = pianoSlot;
            r.note = note;

            if (const auto* lane = map.findLaneFor (pianoSlot, note))
            {
                r.laneUid = lane->uid;
                r.name = lane->name;
                r.category = lane->category;
                r.muted = lane->muted;
                r.solo = lane->solo;
            }
            else
            {
                r.name = nameForSlotNote (pianoSlot, note);
            }

            rows.push_back (r);
        }
    }

    updateScrollBars();
}

//==============================================================================
juce::Rectangle<int> DrumGridComponent::getGridArea() const
{
    return getLocalBounds().withTrimmedLeft (headerWidth).withTrimmedTop (rulerHeight)
                           .withTrimmedBottom (velocityHeight + scrollBarSize).withTrimmedRight (scrollBarSize);
}

juce::Rectangle<int> DrumGridComponent::getVelocityArea() const
{
    auto r = getLocalBounds().withTrimmedLeft (headerWidth).withTrimmedRight (scrollBarSize);
    return r.removeFromBottom (velocityHeight + scrollBarSize).withTrimmedBottom (scrollBarSize).withTrimmedTop (4);
}

float DrumGridComponent::ppqToX (double ppq) const
{
    return (float) getGridArea().getX() + (float) ((ppq - scrollPpq) * pixelsPerBeat);
}

double DrumGridComponent::xToPpq (float x) const
{
    return scrollPpq + (x - (float) getGridArea().getX()) / pixelsPerBeat;
}

int DrumGridComponent::yToRow (float y) const
{
    const auto row = (int) std::floor ((y - (float) getGridArea().getY() + scrollY) / (float) rowHeight());
    return juce::jlimit (0, juce::jmax (0, (int) rows.size() - 1), row);
}

float DrumGridComponent::rowToY (int row) const
{
    return (float) getGridArea().getY() + (float) (row * rowHeight()) - scrollY;
}

int DrumGridComponent::rowOf (const DrumNote& n, const DrumMap& map) const
{
    if (mode == ViewMode::drumGrid)
    {
        const auto idx = map.indexOf (n.lane);
        return idx;
    }

    if (const auto* lane = map.findLane (n.lane); lane != nullptr && lane->slot == pianoSlot)
        return 127 - lane->note;

    return -1;
}

double DrumGridComponent::snapDown (double ppq) const
{
    return snap ? std::floor (ppq / grid + 1.0e-6) * grid : ppq;
}

double DrumGridComponent::snapNearest (double ppq) const
{
    return snap ? std::round (ppq / grid) * grid : ppq;
}

int DrumGridComponent::ensureLaneForRow (DrumMap& map, int row) const
{
    if (! juce::isPositiveAndBelow (row, (int) rows.size()))
        return 0;

    const auto& r = rows[(size_t) row];

    if (mode == ViewMode::drumGrid)
        return r.laneUid;

    if (const auto* lane = map.findLaneFor (r.slot, r.note))
        return lane->uid;

    auto name = r.name.isNotEmpty() ? r.name : "Note " + juce::String (r.note);
    const auto role = inferDrumRole (name);
    return map.addLane ({ 0, name, categoryOf (role), role, r.slot, r.note });
}

int DrumGridComponent::noteAtPoint (juce::Point<float> pos, bool& onRightEdge) const
{
    onRightEdge = false;
    const auto& doc = model.getDocument();
    const auto& map = model.getMap();
    int best = 0;

    for (const auto& n : doc.getNotes())
    {
        const auto row = rowOf (n, map);
        if (row < 0)
            continue;

        const auto y = rowToY (row);
        const auto x0 = ppqToX (n.start);
        const auto x1 = juce::jmax (x0 + minNoteWidth, ppqToX (n.start + n.length));

        if (pos.y >= y && pos.y < y + (float) rowHeight() && pos.x >= x0 && pos.x <= x1)
        {
            best = n.id;
            onRightEdge = pos.x >= x1 - noteEdgeGrab && (x1 - x0) > noteEdgeGrab * 2.0f;
        }
    }

    return best;
}

NoteIds DrumGridComponent::notesInBox (juce::Rectangle<float> box) const
{
    NoteIds ids;
    const auto& map = model.getMap();

    for (const auto& n : model.getDocument().getNotes())
    {
        const auto row = rowOf (n, map);
        if (row < 0)
            continue;

        const juce::Rectangle<float> nb (ppqToX (n.start), rowToY (row),
                                          juce::jmax (minNoteWidth, ppqToX (n.start + n.length) - ppqToX (n.start)),
                                          (float) rowHeight());
        if (nb.intersects (box))
            ids.insert (n.id);
    }

    return ids;
}

NoteIds DrumGridComponent::velocityTargets() const
{
    if (! model.getSelection().empty())
        return model.getSelection();

    NoteIds ids;
    const auto& map = model.getMap();
    for (const auto& n : model.getDocument().getNotes())
        if (rowOf (n, map) >= 0)
            ids.insert (n.id);
    return ids;
}

//==============================================================================
void DrumGridComponent::resized()
{
    const auto area = getGridArea();
    hScroll.setBounds (area.getX(), getHeight() - scrollBarSize, area.getWidth(), scrollBarSize);
    vScroll.setBounds (area.getRight(), area.getY(), scrollBarSize, area.getHeight());
    updateScrollBars();
}

void DrumGridComponent::updateScrollBars()
{
    const auto area = getGridArea();
    const auto length = model.getDocument().getLength();
    const auto visibleBeats = area.getWidth() / (double) pixelsPerBeat;
    const auto totalBeats = juce::jmax (length + 1.0, visibleBeats);

    scrollPpq = juce::jlimit (0.0, juce::jmax (0.0, totalBeats - visibleBeats), scrollPpq);
    hScroll.setRangeLimits (0.0, totalBeats, juce::dontSendNotification);
    hScroll.setCurrentRange (scrollPpq, visibleBeats, juce::dontSendNotification);

    const auto totalH = (float) (rows.size() * (size_t) rowHeight());
    scrollY = juce::jlimit (0.0f, juce::jmax (0.0f, totalH - (float) area.getHeight()), scrollY);
    vScroll.setRangeLimits (0.0, juce::jmax ((double) totalH, (double) area.getHeight()), juce::dontSendNotification);
    vScroll.setCurrentRange (scrollY, area.getHeight(), juce::dontSendNotification);
}

void DrumGridComponent::scrollBarMoved (juce::ScrollBar* bar, double start)
{
    if (bar == &hScroll) scrollPpq = start;
    else                 scrollY = (float) start;
    repaint();
}

void DrumGridComponent::changeListenerCallback (juce::ChangeBroadcaster*)
{
    rebuildRows();
    repaint();
}

void DrumGridComponent::timerCallback()
{
    const auto playing = processor.isTransportPlaying();
    const auto len = model.getDocument().getLength();
    const auto ppq = playing ? edit::wrap (processor.getTransportPpq(), len) : -1.0;

    if (std::abs (ppq - lastPlayheadPpq) > 1.0e-6)
    {
        const auto area = getGridArea();
        auto dirty = [&] (double p)
        {
            if (p >= 0.0)
                repaint (juce::roundToInt (ppqToX (p)) - 2, area.getY() - rulerHeight, 5, getHeight());
        };
        dirty (lastPlayheadPpq);
        dirty (ppq);
        lastPlayheadPpq = ppq;
    }
}

//==============================================================================
juce::Colour DrumGridComponent::colourFor (DrumCategory c) const
{
    switch (c)
    {
        case DrumCategory::kick:       return juce::Colour (0xffe5484d);
        case DrumCategory::snare:      return juce::Colour (0xfff5a524);
        case DrumCategory::hihat:      return juce::Colour (0xff3dd68c);
        case DrumCategory::tom:        return juce::Colour (0xff4cc3ff);
        case DrumCategory::cymbal:     return juce::Colour (0xffc084fc);
        case DrumCategory::percussion: return juce::Colour (0xfff472b6);
        case DrumCategory::other:      break;
    }
    return juce::Colour (0xffa1a1aa);
}

void DrumGridComponent::paint (juce::Graphics& g)
{
    g.fillAll (colours::background);
    paintGrid (g);
    paintNotes (g);
    paintPlayhead (g);
    paintRuler (g);
    paintVelocity (g);
    paintHeaders (g);
}

void DrumGridComponent::paintGrid (juce::Graphics& g)
{
    const auto area = getGridArea();
    const auto& doc = model.getDocument();
    juce::Graphics::ScopedSaveState save (g);
    g.reduceClipRegion (area);

    const int first = yToRow ((float) area.getY());
    const int last = yToRow ((float) area.getBottom());

    for (int r = first; r <= last && r < (int) rows.size(); ++r)
    {
        const auto y = rowToY (r);
        auto c = (r % 2 == 0) ? colours::panel : colours::panel.brighter (0.03f);
        if (mode == ViewMode::pianoRoll && isBlackKey (rows[(size_t) r].note))
            c = colours::background.brighter (0.02f);
        if (mode == ViewMode::pianoRoll && rows[(size_t) r].laneUid == 0)
            c = c.darker (0.15f);
        g.setColour (c);
        g.fillRect ((float) area.getX(), y, (float) area.getWidth(), (float) rowHeight());
    }

    // Vertical lines: grid steps, beats, bars.
    const auto barLen = doc.getBarLength();
    const auto beatLen = 4.0 / doc.getDenominator();
    const auto startPpq = std::floor (xToPpq ((float) area.getX()) / grid) * grid;
    const auto endPpq = xToPpq ((float) area.getRight());
    const bool drawSteps = grid * pixelsPerBeat >= 6.0;

    for (double p = juce::jmax (0.0, startPpq); p <= endPpq; p += grid)
    {
        const auto x = ppqToX (p);
        const bool isBar = std::abs (std::remainder (p, barLen)) < 1.0e-6;
        const bool isBeat = std::abs (std::remainder (p, beatLen)) < 1.0e-6;

        if (isBar)            g.setColour (colours::outline.brighter (0.5f));
        else if (isBeat)      g.setColour (colours::outline.brighter (0.1f));
        else if (drawSteps)   g.setColour (colours::outline.withAlpha (0.55f));
        else continue;

        g.drawVerticalLine (juce::roundToInt (x), (float) area.getY(), (float) area.getBottom());
    }

    // Beyond the loop end.
    const auto endX = ppqToX (doc.getLength());
    if (endX < (float) area.getRight())
    {
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillRect (endX, (float) area.getY(), (float) area.getRight() - endX, (float) area.getHeight());
        g.setColour (colours::accent);
        g.drawVerticalLine (juce::roundToInt (endX), (float) area.getY(), (float) area.getBottom());
    }

    // Edit cursor (paste position)
    g.setColour (colours::warning.withAlpha (0.6f));
    g.drawVerticalLine (juce::roundToInt (ppqToX (cursorPpq)), (float) area.getY(), (float) area.getBottom());
}

void DrumGridComponent::paintNotes (juce::Graphics& g)
{
    const auto area = getGridArea();
    juce::Graphics::ScopedSaveState save (g);
    g.reduceClipRegion (area);

    const auto& doc = model.getDocument();
    const auto& map = model.getMap();
    const auto& sel = model.getSelection();

    for (const auto& n : doc.getNotes())
    {
        const auto row = rowOf (n, map);
        if (row < 0)
            continue;

        const auto* lane = map.findLane (n.lane);
        const bool audible = lane != nullptr && map.isAudible (*lane);
        const auto x0 = ppqToX (n.start);
        const auto w = juce::jmax (minNoteWidth, ppqToX (n.start + n.length) - x0);
        const auto bounds = juce::Rectangle<float> (x0, rowToY (row), w, (float) rowHeight()).reduced (0.5f, 2.0f);

        if (! bounds.intersects (area.toFloat()))
            continue;

        auto c = colourFor (lane != nullptr ? lane->category : DrumCategory::other);
        c = c.withMultipliedBrightness (0.45f + 0.55f * (float) n.velocity / 127.0f);
        if (! audible) c = c.withSaturation (0.0f).withAlpha (0.35f);

        g.setColour (c);
        g.fillRoundedRectangle (bounds, 3.0f);

        if (sel.count (n.id) > 0)
        {
            g.setColour (juce::Colours::white);
            g.drawRoundedRectangle (bounds, 3.0f, 2.0f);
        }
    }

    if (gesture == Gesture::select && ! selectBox.isEmpty())
    {
        g.setColour (colours::text.withAlpha (0.12f));
        g.fillRect (selectBox);
        g.setColour (colours::text.withAlpha (0.6f));
        g.drawRect (selectBox, 1.0f);
    }
}

void DrumGridComponent::paintPlayhead (juce::Graphics& g)
{
    if (lastPlayheadPpq < 0.0)
        return;

    const auto area = getGridArea();
    const auto x = ppqToX (lastPlayheadPpq);
    if (x < (float) area.getX() || x > (float) area.getRight())
        return;

    g.setColour (juce::Colours::white.withAlpha (0.85f));
    g.drawLine (x, (float) area.getY() - rulerHeight, x, (float) getVelocityArea().getBottom(), 1.5f);
}

void DrumGridComponent::paintRuler (juce::Graphics& g)
{
    const auto area = getGridArea();
    const juce::Rectangle<int> ruler (area.getX(), 0, area.getWidth(), rulerHeight);
    const auto& doc = model.getDocument();

    g.setColour (colours::panelRaised);
    g.fillRect (ruler);

    juce::Graphics::ScopedSaveState save (g);
    g.reduceClipRegion (ruler);

    const auto barLen = doc.getBarLength();
    const auto beatLen = 4.0 / doc.getDenominator();
    const int firstBar = juce::jmax (0, (int) std::floor (xToPpq ((float) area.getX()) / barLen));
    const int lastBar = (int) std::ceil (xToPpq ((float) area.getRight()) / barLen);
    g.setFont (juce::FontOptions (12.0f));

    for (int bar = firstBar; bar <= lastBar; ++bar)
    {
        const auto x = ppqToX (bar * barLen);
        g.setColour (colours::text);
        g.drawVerticalLine (juce::roundToInt (x), 4.0f, (float) rulerHeight);
        g.drawText (juce::String (bar + 1), juce::Rectangle<float> (x + 3.0f, 2.0f, 40.0f, (float) rulerHeight - 4.0f),
                    juce::Justification::centredLeft);

        if (beatLen * pixelsPerBeat > 18.0)
            for (double b = beatLen; b < barLen - 1.0e-6; b += beatLen)
            {
                g.setColour (colours::textDim);
                g.drawVerticalLine (juce::roundToInt (ppqToX (bar * barLen + b)), (float) rulerHeight - 7.0f, (float) rulerHeight);
            }
    }

    g.setColour (colours::warning);
    const auto cx = ppqToX (cursorPpq);
    juce::Path tri;
    tri.addTriangle (cx - 5.0f, 0.0f, cx + 5.0f, 0.0f, cx, 8.0f);
    g.fillPath (tri);
}

void DrumGridComponent::paintVelocity (juce::Graphics& g)
{
    const auto area = getVelocityArea();
    g.setColour (colours::panel);
    g.fillRect (area);
    g.setColour (colours::outline);
    g.drawRect (area);

    juce::Graphics::ScopedSaveState save (g);
    g.reduceClipRegion (area);

    const auto& map = model.getMap();
    const auto& sel = model.getSelection();
    const bool hasSel = ! sel.empty();

    for (const auto& n : model.getDocument().getNotes())
    {
        if (rowOf (n, map) < 0)
            continue;

        const auto x = ppqToX (n.start);
        if (x < (float) area.getX() - 4.0f || x > (float) area.getRight() + 4.0f)
            continue;

        const auto h = (float) (area.getHeight() - 6) * (float) n.velocity / 127.0f;
        const auto* lane = map.findLane (n.lane);
        auto c = colourFor (lane != nullptr ? lane->category : DrumCategory::other);
        if (hasSel && sel.count (n.id) == 0)
            c = c.withAlpha (0.25f);

        g.setColour (c);
        g.fillRect (x - 1.5f, (float) area.getBottom() - 3.0f - h, 3.0f, h);
        g.fillEllipse (x - 3.0f, (float) area.getBottom() - 6.0f - h, 6.0f, 6.0f);
    }

    g.setColour (colours::textDim);
    g.setFont (juce::FontOptions (11.0f));
    g.drawText ("VELOCITY", area.reduced (6, 3), juce::Justification::topLeft);
}

void DrumGridComponent::paintHeaders (juce::Graphics& g)
{
    const auto area = getGridArea();
    const juce::Rectangle<int> column (0, area.getY(), headerWidth, area.getHeight());

    g.setColour (colours::panelRaised);
    g.fillRect (0, 0, headerWidth, rulerHeight);
    g.setColour (colours::textDim);
    g.setFont (juce::FontOptions (12.0f));
    g.drawText (mode == ViewMode::drumGrid ? "LANE  /  NOTE  /  SLOT" : "KEY  /  SOUND  (slot " + juce::String (pianoSlot + 1) + ")",
                juce::Rectangle<int> (8, 0, headerWidth - 8, rulerHeight), juce::Justification::centredLeft);

    juce::Graphics::ScopedSaveState save (g);
    g.reduceClipRegion (column);

    const int first = yToRow ((float) area.getY());
    const int last = yToRow ((float) area.getBottom());
    const auto rh = rowHeight();

    for (int r = first; r <= last && r < (int) rows.size(); ++r)
    {
        const auto& row = rows[(size_t) r];
        const auto y = (int) rowToY (r);
        juce::Rectangle<int> rect (0, y, headerWidth, rh);

        if (mode == ViewMode::pianoRoll)
        {
            g.setColour (isBlackKey (row.note) ? juce::Colour (0xff202227) : juce::Colour (0xff3a3e47));
            g.fillRect (rect.removeFromLeft (34));
            g.setColour (row.laneUid != 0 ? colours::text : colours::textDim);
            g.setFont (juce::FontOptions (11.0f));
            g.drawText (juce::MidiMessage::getMidiNoteName (row.note, true, true, 3) + " " + row.name,
                        rect.reduced (4, 0), juce::Justification::centredLeft);
            g.setColour (colours::outline);
            g.drawHorizontalLine (y + rh - 1, 0.0f, (float) headerWidth);
            continue;
        }

        g.setColour (r % 2 == 0 ? colours::panelRaised : colours::panelRaised.brighter (0.03f));
        g.fillRect (rect);
        g.setColour (colourFor (row.category));
        g.fillRect (rect.removeFromLeft (4));

        auto solo = rect.removeFromRight (muteSoloW).reduced (2, 4);
        auto mute = rect.removeFromRight (muteSoloW).reduced (2, 4);
        g.setColour (row.solo ? colours::warning : colours::outline);
        g.fillRoundedRectangle (solo.toFloat(), 2.0f);
        g.setColour (row.muted ? colours::accent : colours::outline);
        g.fillRoundedRectangle (mute.toFloat(), 2.0f);
        g.setColour (colours::text);
        g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
        g.drawText ("S", solo, juce::Justification::centred);
        g.drawText ("M", mute, juce::Justification::centred);

        g.setFont (juce::FontOptions (13.0f));
        g.setColour (row.muted ? colours::textDim : colours::text);
        g.drawText (row.name, rect.withTrimmedLeft (6).withTrimmedRight (62), juce::Justification::centredLeft, true);
        g.setColour (colours::textDim);
        g.setFont (juce::FontOptions (11.0f));
        g.drawText (juce::String (row.note) + " S" + juce::String (row.slot + 1), rect.removeFromRight (60).withTrimmedRight (4),
                    juce::Justification::centredRight);
    }
}

//==============================================================================
void DrumGridComponent::mouseMove (const juce::MouseEvent& e)
{
    bool edge = false;
    if (getGridArea().contains (e.getPosition()) && noteAtPoint (e.position, edge) != 0)
        setMouseCursor (edge ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::DraggingHandCursor);
    else
        setMouseCursor (juce::MouseCursor::NormalCursor);
}

void DrumGridComponent::mouseDown (const juce::MouseEvent& e)
{
    if (isShowing())
        grabKeyboardFocus();
    dragged = false;
    gesture = Gesture::none;
    downPos = e.position;

    const auto gridArea = getGridArea();

    // Lane headers
    if (e.x < headerWidth && e.y >= gridArea.getY() && e.y < gridArea.getBottom())
    {
        const auto row = yToRow (e.position.y);
        if (! juce::isPositiveAndBelow (row, (int) rows.size()) || mode != ViewMode::drumGrid)
            return;

        const auto rowData = rows[(size_t) row];
        const bool onSolo = e.x >= headerWidth - muteSoloW;
        const bool onMute = ! onSolo && e.x >= headerWidth - 2 * muteSoloW;

        if (onSolo || onMute)
        {
            model.perform (onSolo ? "Solo lane" : "Mute lane", [&] (DrumDocument&, DrumMap& map)
            {
                if (const auto* l = map.findLane (rowData.laneUid))
                {
                    auto lane = *l;
                    if (onSolo) lane.solo = ! lane.solo;
                    else        lane.muted = ! lane.muted;
                    map.updateLane (lane);
                }
            });
            return;
        }

        showLaneMenu (row);
        return;
    }

    // Ruler: place the edit cursor
    if (e.y < rulerHeight && e.x >= gridArea.getX())
    {
        cursorPpq = juce::jlimit (0.0, model.getDocument().getLength(), snapNearest (xToPpq (e.position.x)));
        repaint();
        return;
    }

    // Velocity lane
    if (getVelocityArea().contains (e.getPosition()))
    {
        gesture = Gesture::velocity;
        gestureDoc = model.copyDocument();
        gestureMap = model.copyMap();
        lastVelocityPos = e.position;
        mouseDrag (e);
        return;
    }

    if (! gridArea.contains (e.getPosition()))
        return;

    bool onEdge = false;
    const auto hit = noteAtPoint (e.position, onEdge);

    if (e.mods.isPopupMenu())
    {
        if (hit != 0)
            model.perform ("Delete note", [hit] (DrumDocument& d, DrumMap&) { d.remove ({ hit }); });
        else
            showGridMenu (e.position);
        return;
    }

    gestureDoc = model.copyDocument();
    gestureMap = model.copyMap();
    downPpq = xToPpq (e.position.x);
    downRow = yToRow (e.position.y);

    if (hit != 0)
    {
        auto sel = model.getSelection();

        if (e.mods.isCommandDown())
        {
            if (sel.count (hit) > 0) sel.erase (hit); else sel.insert (hit);
            model.setSelection (sel);
            return;
        }

        if (sel.count (hit) == 0)
            model.setSelection ({ hit });

        const auto* n = gestureDoc.find (hit);
        auditionRow (rowOf (*n, gestureMap), n->velocity);
        lastAuditionRow = rowOf (*n, gestureMap);
        anchorId = hit;
        anchorStart = n->start;
        anchorLength = n->length;
        gestureIds = model.getSelection();
        gesture = onEdge ? Gesture::resize : (e.mods.isAltDown() ? Gesture::copyMove : Gesture::move);
        return;
    }

    if (! e.mods.isShiftDown())
        auditionRow (downRow, defaultVelocity);   // hear the drum as soon as it's clicked

    gesture = e.mods.isShiftDown() ? Gesture::select : Gesture::addPending;
    gestureIds = e.mods.isShiftDown() ? model.getSelection() : NoteIds {};
    selectBox = {};
}

void DrumGridComponent::mouseDrag (const juce::MouseEvent& e)
{
    if (e.getDistanceFromDragStart() > 3)
        dragged = true;

    switch (gesture)
    {
        case Gesture::addPending:
            if (dragged)
                gesture = Gesture::select;
            else
                return;
            [[fallthrough]];

        case Gesture::select:
        {
            selectBox = juce::Rectangle<float> (downPos, e.position).getIntersection (getGridArea().toFloat());
            auto ids = notesInBox (selectBox);
            ids.insert (gestureIds.begin(), gestureIds.end()); // Shift: add to the previous selection
            model.setSelection (ids);
            repaint();
            break;
        }

        case Gesture::move:
        case Gesture::copyMove:
        {
            if (! dragged)
                return;

            const auto rawDelta = xToPpq (e.position.x) - downPpq;
            const auto deltaPpq = snapNearest (anchorStart + rawDelta) - anchorStart;
            const auto deltaRows = yToRow (e.position.y) - downRow;

            // Dragging a note onto another drum: hear the new drum.
            if (const auto anchorRow = juce::jlimit (0, (int) rows.size() - 1, rowOf (*gestureDoc.find (anchorId), gestureMap) + deltaRows);
                anchorRow != lastAuditionRow)
            {
                lastAuditionRow = anchorRow;
                if (const auto* a = gestureDoc.find (anchorId))
                    auditionRow (anchorRow, a->velocity);
            }

            auto doc = gestureDoc;
            auto map = gestureMap;
            std::vector<DrumNote> moved;

            for (auto id : gestureIds)
                if (const auto* n = doc.find (id))
                {
                    const auto row = rowOf (*n, gestureMap);
                    if (row < 0) continue;
                    auto c = *n;
                    c.start = edit::wrap (c.start + deltaPpq, doc.getLength());
                    const auto targetRow = juce::jlimit (0, (int) rows.size() - 1, row + deltaRows);
                    if (const auto lane = ensureLaneForRow (map, targetRow))
                        c.lane = lane;
                    moved.push_back (c);
                }

            if (gesture == Gesture::move)
                doc.remove (gestureIds);

            NoteIds created;
            for (auto& c : moved)
                if (auto id = doc.add (c))
                    created.insert (id);

            model.preview (doc, map);
            NoteIds alive;
            for (auto id : created)
                if (doc.find (id) != nullptr)
                    alive.insert (id);
            model.setSelection (alive);
            break;
        }

        case Gesture::resize:
        {
            const auto end = juce::jmax (anchorStart + DrumDocument::minLength, snapNearest (xToPpq (e.position.x)));
            const auto delta = (end - anchorStart) - anchorLength;
            auto doc = gestureDoc;
            edit::resize (doc, gestureIds, delta);
            model.preview (doc);
            break;
        }

        case Gesture::velocity:
        {
            const auto area = getVelocityArea().toFloat();
            const auto targets = velocityTargets();
            auto doc = model.copyDocument();
            const auto x0 = juce::jmin (lastVelocityPos.x, e.position.x) - 4.0f;
            const auto x1 = juce::jmax (lastVelocityPos.x, e.position.x) + 4.0f;

            for (auto id : targets)
                if (auto* n = doc.find (id))
                {
                    const auto x = ppqToX (n->start);
                    if (x < x0 || x > x1)
                        continue;

                    // Interpolate between the last and the current mouse position (line drawing).
                    const auto t = std::abs (e.position.x - lastVelocityPos.x) < 1.0f
                                       ? 1.0f : (x - lastVelocityPos.x) / (e.position.x - lastVelocityPos.x);
                    const auto y = lastVelocityPos.y + juce::jlimit (0.0f, 1.0f, t) * (e.position.y - lastVelocityPos.y);
                    n->velocity = juce::jlimit (1, 127, juce::roundToInt ((area.getBottom() - 3.0f - y) / (area.getHeight() - 6.0f) * 127.0f));
                }

            doc.normalise();
            model.preview (doc);
            lastVelocityPos = e.position;
            break;
        }

        case Gesture::none:
            break;
    }
}

void DrumGridComponent::auditionRow (int row, int velocity)
{
    if (! juce::isPositiveAndBelow (row, (int) rows.size()))
        return;
    const auto& r = rows[(size_t) row];
    if (r.laneUid != 0)
        processor.auditionLane (r.laneUid, velocity);
    else
        processor.auditionSlotNote (r.slot, r.note, velocity);
}

void DrumGridComponent::mouseUp (const juce::MouseEvent& e)
{
    switch (gesture)
    {
        case Gesture::addPending:
        {
            const auto row = yToRow (e.position.y);
            const auto start = snapDown (xToPpq (e.position.x));
            int created = 0;

            if (start >= 0.0 && start < model.getDocument().getLength())
            {
                model.perform ("Add note", [&] (DrumDocument& d, DrumMap& map)
                {
                    if (const auto lane = ensureLaneForRow (map, row))
                        created = d.add ({ 0, lane, start, snap ? grid : 0.25, defaultVelocity });
                });
            }

            model.setSelection (created != 0 ? NoteIds { created } : NoteIds {});
            cursorPpq = start;
            break;
        }

        case Gesture::move:
        case Gesture::copyMove:
            if (dragged)
                model.commitGesture (gesture == Gesture::move ? "Move notes" : "Copy notes", gestureDoc, gestureMap);
            else if (! e.mods.isCommandDown())
                model.setSelection ({ anchorId });
            break;

        case Gesture::resize:   model.commitGesture ("Change length", gestureDoc, gestureMap); break;
        case Gesture::velocity: model.commitGesture ("Change velocity", gestureDoc, gestureMap); break;
        case Gesture::select:   selectBox = {}; repaint(); break;
        case Gesture::none:     break;
    }

    gesture = Gesture::none;
}

void DrumGridComponent::mouseDoubleClick (const juce::MouseEvent& e)
{
    bool edge = false;
    if (getGridArea().contains (e.getPosition()))
        if (const auto hit = noteAtPoint (e.position, edge))
            model.perform ("Delete note", [hit] (DrumDocument& d, DrumMap&) { d.remove ({ hit }); });
}

void DrumGridComponent::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (e.mods.isCommandDown())
    {
        const auto anchor = xToPpq (e.position.x);
        zoomBy (w.deltaY > 0 ? 1.15f : 1.0f / 1.15f);
        scrollPpq = anchor - (e.position.x - (float) getGridArea().getX()) / pixelsPerBeat;
    }
    else if (e.mods.isShiftDown() || std::abs (w.deltaX) > std::abs (w.deltaY))
    {
        scrollPpq -= (std::abs (w.deltaX) > 0.0f ? w.deltaX : w.deltaY) * 400.0 / pixelsPerBeat;
    }
    else
    {
        scrollY -= w.deltaY * 300.0f;
    }

    updateScrollBars();
    repaint();
}

bool DrumGridComponent::keyPressed (const juce::KeyPress& key)
{
    const auto mods = key.getModifiers();
    const auto code = key.getKeyCode();
    const auto ch = juce::CharacterFunctions::toLowerCase (key.getTextCharacter());
    // Letter key codes can arrive in either case depending on platform.
    const auto letter = (code >= 'a' && code <= 'z') ? code - 'a' + 'A' : code;

    if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey) { deleteSelected(); return true; }

    if (mods.isCommandDown())
    {
        if (letter == 'A') { selectAll(); return true; }
        if (letter == 'C') { copy(); return true; }
        if (letter == 'X') { cut(); return true; }
        if (letter == 'V') { paste(); return true; }
        if (letter == 'D') { duplicate(); return true; }
        if (letter == 'Z') { if (mods.isShiftDown()) redo(); else undo(); return true; }
        if (letter == 'Y') { redo(); return true; }
    }

    if (mods.isAltDown() && (code == juce::KeyPress::upKey || code == juce::KeyPress::downKey))
    {
        const auto sel = model.getSelection();
        model.perform ("Change velocity", [&] (DrumDocument& d, DrumMap&)
                       { edit::changeVelocity (d, sel, code == juce::KeyPress::upKey ? 5 : -5); });
        return true;
    }

    if (code == juce::KeyPress::leftKey)  { nudge (-1, 0); return true; }
    if (code == juce::KeyPress::rightKey) { nudge (1, 0); return true; }
    if (code == juce::KeyPress::upKey)    { nudge (0, -1); return true; }
    if (code == juce::KeyPress::downKey)  { nudge (0, 1); return true; }
    if (ch == 'q' && ! mods.isCommandDown()) { quantize (1.0, 0.0); return true; }
    if (ch == '+' || ch == '=') { zoomBy (1.25f); return true; }
    if (ch == '-') { zoomBy (0.8f); return true; }

    return false;
}

//==============================================================================
void DrumGridComponent::quantize (double strength, double swing)
{
    auto ids = model.getSelection();
    const bool all = ids.empty();
    if (all)
        ids = edit::allNotes (model.getDocument());

    NoteIds result;
    model.perform ("Quantize", [&] (DrumDocument& d, DrumMap&) { result = edit::quantize (d, ids, grid, strength, swing); });
    if (! all)
        model.setSelection (result);
}

void DrumGridComponent::copy()           { model.copySelection(); }
void DrumGridComponent::cut()            { model.cutSelection(); }
void DrumGridComponent::paste()          { model.pasteAt (cursorPpq); }
void DrumGridComponent::duplicate()      { model.duplicateSelection(); }
void DrumGridComponent::deleteSelected() { model.deleteSelection(); }
void DrumGridComponent::selectAll()      { model.selectAll(); }
void DrumGridComponent::undo()           { model.undo(); }
void DrumGridComponent::redo()           { model.redo(); }

void DrumGridComponent::nudge (int gridSteps, int rowSteps)
{
    const auto sel = model.getSelection();
    if (sel.empty())
        return;

    NoteIds result;
    model.perform ("Nudge", [&] (DrumDocument& d, DrumMap& map)
    {
        if (mode == ViewMode::drumGrid)
        {
            result = edit::move (d, map, sel, gridSteps * grid, rowSteps);
            return;
        }

        // Piano roll: a row step is a semitone (one MIDI note).
        std::vector<DrumNote> moved;
        for (auto id : sel)
            if (const auto* n = d.find (id))
            {
                auto c = *n;
                c.start = edit::wrap (c.start + gridSteps * grid, d.getLength());
                const auto row = juce::jlimit (0, 127, rowOf (*n, map) + rowSteps);
                if (const auto lane = ensureLaneForRow (map, row))
                    c.lane = lane;
                moved.push_back (c);
            }
        d.remove (sel);
        for (auto& c : moved)
            if (auto id = d.add (c))
                result.insert (id);
    });
    model.setSelection (result);
}

//==============================================================================
void DrumGridComponent::showGridMenu (juce::Point<float> pos)
{
    cursorPpq = juce::jlimit (0.0, model.getDocument().getLength(), snapDown (xToPpq (pos.x)));
    repaint();

    juce::PopupMenu m;
    m.addItem (1, "Paste here", ! model.getClipboard().isEmpty());
    m.addItem (2, "Select all");
    m.addSeparator();
    m.addItem (3, "Quantize all to grid");
    m.addItem (4, "Undo " + model.getUndoDescription(), model.canUndo());
    m.addItem (5, "Redo " + model.getRedoDescription(), model.canRedo());

    juce::Component::SafePointer<DrumGridComponent> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options(), [safe] (int r)
    {
        if (safe == nullptr) return;
        switch (r)
        {
            case 1: safe->paste(); break;
            case 2: safe->selectAll(); break;
            case 3: safe->model.clearSelection(); safe->quantize (1.0, 0.0); break;
            case 4: safe->undo(); break;
            case 5: safe->redo(); break;
            default: break;
        }
    });
}

void DrumGridComponent::showLaneMenu (int row)
{
    const auto laneUid = rows[(size_t) row].laneUid;
    const auto* lanePtr = model.getMap().findLane (laneUid);
    if (lanePtr == nullptr)
        return;

    const auto lane = *lanePtr;
    juce::PopupMenu m, notes, slots, roles;

    for (int octave = 0; octave < 11; ++octave)
    {
        juce::PopupMenu sub;
        for (int k = 0; k < 12; ++k)
        {
            const int note = octave * 12 + k;
            if (note > 127) break;
            auto label = juce::String (note) + "  " + juce::MidiMessage::getMidiNoteName (note, true, true, 3);
            const auto gm = generalMidiDrumName (note);
            if (gm.isNotEmpty()) label << "  (" << gm << ")";
            sub.addItem (1000 + note, label, true, note == lane.note);
        }
        notes.addSubMenu (juce::MidiMessage::getMidiNoteName (octave * 12, true, true, 3) + " ...", sub);
    }

    for (int s = 0; s < DrumInsertProcessor::numSlots; ++s)
    {
        const auto info = processor.getRack().getSlotInfo (s);
        slots.addItem (2000 + s, "Slot " + juce::String (s + 1) + (info.hasInstance ? " - " + info.name : juce::String()),
                       true, s == lane.slot);
    }

    for (int r = 0; r <= (int) DrumRole::tambourine; ++r)
        roles.addItem (3000 + r, r == 0 ? juce::String ("(none)") : toString ((DrumRole) r), true, r == (int) lane.role);

    m.addSectionHeader (lane.name);
    m.addItem (1, "Rename...");
    m.addSubMenu ("MIDI note (" + juce::String (lane.note) + ")", notes);
    m.addSubMenu ("Send to slot", slots);
    m.addSubMenu ("Kit piece (for automatic mapping)", roles);
    m.addSeparator();
    m.addItem (2, "Select all notes in lane");
    m.addItem (3, "Move lane up", row > 0);
    m.addItem (4, "Move lane down", row < (int) rows.size() - 1);
    m.addItem (5, "Insert new lane below");
    m.addItem (6, "Delete lane and its notes");

    juce::Component::SafePointer<DrumGridComponent> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options(), [safe, lane, row] (int r)
    {
        if (safe == nullptr || r == 0)
            return;

        auto& editorModel = safe->model;
        auto update = [&editorModel] (const juce::String& name, DrumLane changed)
        {
            editorModel.perform (name, [&] (DrumDocument&, DrumMap& map) { map.updateLane (changed); });
        };

        if (r >= 3000) { auto l = lane; l.role = (DrumRole) (r - 3000); l.category = categoryOf (l.role); update ("Set kit piece", l); return; }
        if (r >= 2000) { auto l = lane; l.slot = r - 2000; update ("Send lane to slot", l); return; }
        if (r >= 1000) { auto l = lane; l.note = r - 1000; update ("Set lane note", l); return; }

        switch (r)
        {
            case 1:
            {
                auto* w = new juce::AlertWindow ("Rename lane", {}, juce::MessageBoxIconType::NoIcon);
                w->addTextEditor ("name", lane.name);
                w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
                w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
                w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, lane, w] (int result)
                {
                    if (safe == nullptr || result != 1) return;
                    auto l = lane;
                    l.name = w->getTextEditorContents ("name").trim();
                    if (l.name.isEmpty()) return;
                    if (l.role == DrumRole::none) { l.role = inferDrumRole (l.name); l.category = categoryOf (l.role); }
                    safe->model.perform ("Rename lane", [&] (DrumDocument&, DrumMap& map) { map.updateLane (l); });
                }), true);
                break;
            }
            case 2:
            {
                NoteIds ids;
                for (const auto& n : editorModel.getDocument().getNotes())
                    if (n.lane == lane.uid) ids.insert (n.id);
                editorModel.setSelection (ids);
                break;
            }
            case 3: editorModel.perform ("Move lane", [&] (DrumDocument&, DrumMap& map) { map.moveLane (lane.uid, row - 1); }); break;
            case 4: editorModel.perform ("Move lane", [&] (DrumDocument&, DrumMap& map) { map.moveLane (lane.uid, row + 1); }); break;
            case 5:
                editorModel.perform ("Insert lane", [&] (DrumDocument&, DrumMap& map)
                {
                    map.addLane ({ 0, "New Lane", DrumCategory::other, DrumRole::none, lane.slot, 60 }, row + 1);
                });
                break;
            case 6:
                editorModel.perform ("Delete lane", [&] (DrumDocument& d, DrumMap& map) { d.removeLane (lane.uid); map.removeLane (lane.uid); });
                break;
            default: break;
        }
    });
}

} // namespace di
