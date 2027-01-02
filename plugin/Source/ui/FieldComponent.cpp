// WireSampler — the field. SPDX-License-Identifier: GPL-3.0-or-later
#include "FieldComponent.h"
#include "../PathEdit.h"
#include "../ixi/look/IxiUiKit.h"
#include "QuadEditor.h"

namespace shell
{
using namespace juce;
using namespace ixi::ui;

// The sequence bar, in units of the field (the original's pixels on its 600 px stage, sprite 952 and fields 51-58)
static constexpr float BAR_W = 222.0f;          // from "sample ->" to the last slot
static constexpr float SLOT_X0 = 68.0f;         // first slot, from the bar's left
static constexpr float SLOT_DX = 20.0f;         // slot spacing
static constexpr float SLOT_SIZE = 13.0f;       // the squares
static constexpr float SLOT_TOP = 35.0f, SLOT_BOTTOM = 140.0f;   // a square's top moves between these
static constexpr float NUMBER_Y = 20.0f;        // the beat numbers (centre)
static constexpr float FALL_Y = 27.0f;          // under a number: where the fall of a recording starts
static constexpr float BPM_Y = 39.0f;           // "120 bpm" (centre)
static constexpr float UNIT_Y = 57.0f;          // "beat  bar" (centre): what the numbers count
static constexpr float MUTED_ALPHA = 0.25f;
static const Colour REC_GREEN { 0xff00c000 };
static constexpr float SCOPE_GAIN = 115.0f;   // the oscilloscope: pixels for a sound of 1, before it is held at the line's height
static constexpr double FINISHED_MS = 400.0;   // a slot that has just recorded is green this long

/** What a fill's hue does, for the tooltip: " (resonance at n Hz, spreads the copies n %)", else empty. */
static String hueText (Colour fill)
{
    float amount = 0, at = 0;
    ShellEngine::fillPeak (fill.getHue(), fill.getSaturationHSL(), fill.getFloatAlpha(), amount, at);
    if (amount < 0.005f) return {};
    const float st = ShellEngine::stereoFor (fill.getHue(), fill.getSaturationHSL(), fill.getFloatAlpha());
    return " (resonance at " + String (roundToInt (ShellEngine::peakHz (at) / 10.0f) * 10) + " Hz"
           + (std::abs (st) < 0.005f ? String() : ", spreads the copies " + String (roundToInt (std::abs (st) * 100.0f)) + " %") + ")";
}   // the original's record frame / line / just-recorded slot

int joinOrder (const std::array<float, 8>& q, const std::array<bool, 4>& on, std::array<int, 4>& order)
{
    int n = 0;
    for (int k = 0; k < 4; ++k) if (on[(size_t) k]) order[(size_t) n++] = k;
    if (n < 3) return n;   // nothing to cross
    using P = Point<double>;
    auto at = [&] (int k) { return P ((double) q[(size_t) (2 * k)], (double) q[(size_t) (2 * k + 1)]); };
    auto side = [] (P a, P b, P c) { return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); };
    auto cross = [&] (P a, P b, P c, P d) { return side (a, b, c) * side (a, b, d) < 0 && side (c, d, a) * side (c, d, b) < 0; };
    auto look = [&] (const std::array<int, 4>& o, double& length)
    {
        // the tail and the sides
        std::array<std::pair<P, P>, 5> lines;
        lines[0] = { P ((double) START_X, (double) START_Y), at (o[0]) };
        for (int k = 0; k < n; ++k) lines[(size_t) k + 1] = { at (o[(size_t) k]), at (o[(size_t) ((k + 1) % n)]) };
        int crossings = 0;
        length = 0;
        for (int a = 0; a <= n; ++a)
        {
            length += lines[(size_t) a].first.getDistanceFrom (lines[(size_t) a].second);
            for (int b = a + 1; b <= n; ++b) crossings += cross (lines[(size_t) a].first, lines[(size_t) a].second, lines[(size_t) b].first, lines[(size_t) b].second);
        }
        return crossings;
    };
    double shortest = 0;
    int fewest = look (order, shortest);
    if (fewest == 0) return n;
    auto o = order;
    while (std::next_permutation (o.begin(), o.begin() + n))
    {
        double length = 0;
        const int crossings = look (o, length);
        if (crossings < fewest || (crossings == fewest && length < shortest)) { fewest = crossings; shortest = length; order = o; }
    }
    return n;
}

Rectangle<float> drawShape (Graphics& g, Rectangle<float> r, const std::array<float, 8>& q, const std::array<bool, 4>& on, Colour c, float thickness, Colour fill, bool box)
{
    const float sx = r.getWidth() / EDIT_SIZE, sy = r.getHeight() / EDIT_SIZE;
    auto pt = [&] (float x, float y) { return Point<float> (r.getX() + x * sx, r.getY() + y * sy); };
    // a line from the starting point to the first one, and on through the others (owner); from three on they close, between themselves: a figure with a tail, as the original's
    Path p, inside, square;
    std::array<int, 4> order {};
    const int n = joinOrder (q, on, order);
    Point<float> first;
    p.startNewSubPath (pt (START_X, START_Y));
    for (int i = 0; i < n; ++i)
    {
        const auto k = (size_t) order[(size_t) i];
        const auto at = pt (q[2 * k], q[2 * k + 1]);
        p.lineTo (at);
        if (i == 0) { first = at; inside.startNewSubPath (at); }
        else inside.lineTo (at);
    }
    const bool closed = n > 2;
    if (closed) { p.lineTo (first); inside.closeSubPath(); }
    square.addRectangle (r);
    if (fill.getAlpha() > 0)
    {
        g.setColour (fill);
        g.fillPath (closed ? inside : square);   // it is heard without a figure too, so it is seen
    }
    if (box)
    {
        g.setColour (c.withMultipliedAlpha (0.45f));
        g.strokePath (square, PathStrokeType (1.0f));
    }
    g.setColour (c);
    if (n > 0) g.strokePath (p, PathStrokeType (thickness, PathStrokeType::curved, PathStrokeType::rounded));
    return (box ? square.getBounds() : p.getBounds()).expanded (thickness * 0.5f);
}

FieldComponent::FieldComponent (Model& m) : model (m)
{
    model.addListener (this);
    setOpaque (true);
    setRepaintsOnMouseActivity (false);
    for (int i = 0; i < NUM_SHAPES; ++i) seenStarts[(size_t) i] = model.placed (i);
    startTimerHz (15);
}

FieldComponent::~FieldComponent() { model.removeListener (this); }

// ---------------------------------------------------------------- geometry
void FieldComponent::resized() { invalidateGuides(); }

Point<float> FieldComponent::toNorm (Point<float> px) const
{
    const auto s = stage();
    return { jlimit (0.0f, 1.0f, (px.x - s.getX()) / s.getWidth()), jlimit (0.0f, 1.0f, 1.0f - (px.y - s.getY()) / s.getHeight()) };
}

int FieldComponent::shapeAt (Point<float> px) const
{
    // the selected ones are drawn on top: look at them first
    for (int pass = 0; pass < 2; ++pass)
        for (int i = NUM_SHAPES - 1; i >= 0; --i)
        {
            if ((model.selected.count (i) > 0) != (pass == 0)) continue;
            const float half = std::max (8.0f, shapePx (i) * 0.5f) + 3.0f;
            const auto c = toPx (model.positionOf (i));
            if (std::abs (px.x - c.x) <= half && std::abs (px.y - c.y) <= half) return i;
        }
    return -1;
}

int FieldComponent::pitchStepCents() const
{
    const auto p = model.engineParams();
    const float pxPerSt = stage().getHeight() / std::max (1.0f, (float) (p.pitchMax - p.pitchMin));
    return pxPerSt / 10.0f >= 2.0f ? 10 : 50;
}

float FieldComponent::barLeft() const { return ((float) getWidth() - BAR_W * unitPx()) * 0.5f; }   // centred (owner)

Rectangle<float> FieldComponent::sampleLabelArea() const
{
    const float u = unitPx();
    return { barLeft(), (NUMBER_Y - 8.0f) * u, (SLOT_X0 - 6.0f) * u, 16.0f * u };
}

Rectangle<float> FieldComponent::bpmArea() const
{
    const float u = unitPx();
    return { barLeft(), (BPM_Y - 8.0f) * u, (SLOT_X0 - 6.0f) * u, 16.0f * u };
}

Rectangle<float> FieldComponent::unitArea (bool bar) const
{
    // the two words of the selector, one after the other
    const float u = unitPx(), first = textWidth (sans (12.0f), "beat") + 10.0f;
    const float x = barLeft() + (bar ? first : 0.0f);
    return { x, (UNIT_Y - 8.0f) * u, bar ? textWidth (sans (12.0f), "bar") + 6.0f : first, 16.0f * u };
}

Rectangle<float> FieldComponent::pulseArea() const
{
    const auto r = bpmArea();
    const float x = std::min (r.getX() + textWidth (sans (12.0f), "300 bpm") + 7.0f, r.getRight() - 8.0f);   // it does not move with the number
    return Rectangle<float> (8.0f, 8.0f).withPosition (x, r.getCentreY() - 4.0f);
}

float FieldComponent::pulseAt (double beat, float bpm)
{
    const float phase = (float) (beat - std::floor (beat));
    if (phase * 60.0f / std::max (1.0f, bpm) < 0.07f) return 1.0f;   // a frame at 15 a second: every beat is seen fully lit
    return (1.0f - phase) * (1.0f - phase);
}

int FieldComponent::beatsLeft (int beats, float progress)
{
    return jlimit (1, std::max (1, beats), (int) std::ceil ((float) beats * (1.0f - progress) - 1.0e-3f));
}

float FieldComponent::fallAt (float slotTop, float progress)
{
    return FALL_Y + (slotTop + SLOT_SIZE - FALL_Y) * jlimit (0.0f, 1.0f, progress);
}

float FieldComponent::yForBeats (int beats) { return SLOT_TOP + (float) (jlimit (MIN_BEATS, MAX_BEATS, beats) - 1) * 10.0f; }

int FieldComponent::beatsForY (float y)
{
    // the original's drag: integer ((y - 35) x 0.1 + 1)
    return jlimit (MIN_BEATS, MAX_BEATS, (int) std::floor ((jlimit (SLOT_TOP, SLOT_BOTTOM, y) - SLOT_TOP) * 0.1f + 1.0f));
}

Rectangle<float> FieldComponent::slotArea (int k) const
{
    const float u = unitPx();
    const float top = drag == Drag::Slot && dragSlot == k ? slotDragY : yForBeats (model.beats[(size_t) k]);
    return { barLeft() + (SLOT_X0 + SLOT_DX * (float) k) * u, top * u, SLOT_SIZE * u, SLOT_SIZE * u };
}

int FieldComponent::slotAt (Point<float> px) const
{
    if (! barVisible()) return -1;
    for (int k = 0; k < NUM_SHAPES; ++k)
        if (slotArea (k).expanded (3.0f).contains (px)) return k;
    return -1;
}

Colour FieldComponent::ink() const
{
    return model.isFieldDark() ? Colour (0xffc8c8c8) : Colours::black;   // the colour and the image together (guide §3)
}

// ---------------------------------------------------------------- timer
void FieldComponent::timerCallback()
{
    // a drag whose mouse-up was lost (focus change...) must not stay on
    if (drag != Drag::None && ! ModifierKeys::getCurrentModifiersRealtime().isAnyMouseButtonDown()) endDrag();
    if (recordingPath) recordPoint();
    if (drag == Drag::Sound) updateCopyAll (ModifierKeys::getCurrentModifiersRealtime().isShiftDown());
    const double now = Time::getMillisecondCounterHiRes();
    for (int i = 0; i < NUM_SHAPES; ++i)
    {
        const uint32_t s = model.placed (i);
        if (s != seenStarts[(size_t) i]) { seenStarts[(size_t) i] = s; startedAt[(size_t) i] = now; }
    }
    if (const int rec = model.recSlot(); rec != seenRec) { if (seenRec >= 0) finishedAt = now; seenRec = rec; }
    updateFrameRate();
    lookForStarts();
    switch (nextFrame())
    {
        case Frame::Whole: repaint(); paintedAt = {}; break;
        case Frame::Parts: for (const auto& r : movingParts()) repaint (r); paintedAt = {}; break;
        case Frame::None:  break;
    }
}

const std::vector<int>& FieldComponent::pathHandles (int shape) const
{
    auto& h = handles[(size_t) shape];
    const auto& p = model.shapes[(size_t) shape].movePath;
    if (h.size != p.t.size() || h.duration != p.duration) h = { p.t.size(), p.duration, pathedit::handles (p, aspect()) };
    return h.at;
}

FieldComponent::PathPoint FieldComponent::pathPointAt (Point<float> px) const
{
    PathPoint found;
    if (! model.editPaths) return found;
    float nearest = 9.0f;
    for (int i : model.selected)
    {
        const auto& p = model.shapes[(size_t) i].movePath;
        if (! p.valid()) continue;
        const auto& at = pathHandles (i);
        for (int k = 0; k < (int) at.size(); ++k)
            if (const float d = toPx ({ p.x[(size_t) at[(size_t) k]], p.y[(size_t) at[(size_t) k]] }).getDistanceFrom (px); d < nearest) { nearest = d; found = { i, k }; }
    }
    return found;
}

void FieldComponent::paintPath (Graphics& g, int index)
{
    const auto& p = model.shapes[(size_t) index].movePath;
    if (! p.valid()) return;
    const Colour col = shapeColourOn (index, ink() != Colours::black);
    Path line;
    for (size_t i = 0; i < p.t.size(); ++i)
    {
        const auto at = toPx ({ p.x[i], p.y[i] });
        if (i == 0) line.startNewSubPath (at);
        else line.lineTo (at);
    }
    g.setColour (col.withAlpha (0.55f));
    g.strokePath (line, PathStrokeType (1.5f, PathStrokeType::curved, PathStrokeType::rounded));
    const auto& at = pathHandles (index);
    for (int k = (int) at.size() - 1; k >= 0; --k)
    {
        const PathPoint me { index, k };
        const bool lit = drag == Drag::PathPoint ? pathPoint == me : hoverPoint == me;
        const float d = lit ? 12.0f : 9.0f;
        const auto r = Rectangle<float> (d, d).withCentre (toPx ({ p.x[(size_t) at[(size_t) k]], p.y[(size_t) at[(size_t) k]] }));
        g.setColour (k == 0 || lit ? col : (ink() == Colours::black ? Colours::white : Colour (0xff1e293b)));   // the first one is solid: where it starts
        g.fillEllipse (r);
        g.setColour (col);
        g.drawEllipse (r, 1.5f);
    }
}

void FieldComponent::updateFrameRate()
{
    // 60 frames a second while something moves, 30 while a shape sounds (the oscilloscope under it) or a slot records (its bar falls), 15 otherwise. Only on a change: startTimer begins its wait again, and
    // the mouse moving over the field would hold every frame back.
    bool moving = drag != Drag::None || model.gliding();
    for (const auto& s : model.shapes) moving = moving || s.moving() || s.vertexMoving();
    bool sounding = model.recSlot() >= 0;
    if (! moving && model.isPlaying())
        for (int i = 0; i < NUM_SHAPES; ++i) sounding = sounding || (model.heard (i) && model.bufferSeconds (i) > 0);
    const int ms = 1000 / (moving ? 60 : sounding ? 30 : 15);
    if (getTimerInterval() != ms) startTimer (ms);
}

FieldComponent::Frame FieldComponent::nextFrame()
{
    // Drawing the whole field, 30 or 60 times a second, is most of what the app costs: with everything still only the lines under the shapes and the metronome's dot
    // change, and of what moves, its shape. Idle, nothing is drawn.
    const double now = Time::getMillisecondCounterHiRes();
    bool whole = drag != Drag::None || recordingPath || ! dropTo.empty() || model.isLoading() || model.gliding() || now - finishedAt < FINISHED_MS + 100.0;
    bool parts = model.isPlaying() || model.isSampling();
    for (int i = 0; i < NUM_SHAPES; ++i)
    {
        whole = whole || (startedAt[(size_t) i] > 0 && now - startedAt[(size_t) i] < 500.0);   // rings, and lines across the field
        parts = parts || model.shapes[(size_t) i].moving() || model.shapes[(size_t) i].vertexMoving();
    }
    // host automation and the host's tempo change these without a notification
    const auto p = model.engineParams();
    const std::array<float, 12> key { 1.0f, model.background.getFloatRed(), p.pitchMin, p.pitchMax, (float) p.pitchGrid, (float) p.scale, p.pitchOn ? 1.0f : 0.0f,
                                     model.bpmNow(), (float) model.recSlot(), (float) model.lastRecorded(), model.isPlaying() ? 1.0f : 0.0f, model.isSampling() ? 1.0f : 0.0f };
    if (key != idleKey) whole = true;
    idleKey = key;
    if (whole || std::exchange (wasWhole, whole)) { wasWhole = whole; return Frame::Whole; }   // and once more when it is over
    if (std::exchange (hadParts, parts)) return Frame::Parts;                                  // the last one: the playheads back to the start
    return parts ? Frame::Parts : Frame::None;
}

Rectangle<int> FieldComponent::shapeArea (int i) const
{
    // with its frame, umbrella and line
    const float half = shapePx (i) * 0.5f + 26.0f;
    return Rectangle<float> (2 * half, 2 * half).withCentre (toPx (model.positionOf (i))).getSmallestIntegerContainer();
}

Rectangle<float> FieldComponent::blinkArea (int i, int k) const
{
    const auto q = model.pointsOf (i);
    const float sz = shapePx (i);
    const auto in = k == Model::START ? Point<float> (START_X, START_Y) : Point<float> (q[(size_t) (2 * k)], q[(size_t) (2 * k + 1)]);
    const auto at = toPx (model.positionOf (i)) + (in / EDIT_SIZE - Point<float> (0.5f, 0.5f)) * sz;
    return Rectangle<float> (11.0f, 11.0f).withCentre (at);
}

void FieldComponent::lookForStarts()
{
    const double now = Time::getMillisecondCounterHiRes();
    const bool playing = model.isPlaying();
    blinked.clear();
    for (int i = 0; i < NUM_SHAPES; ++i)
        for (int k = 0; k <= Model::START; ++k)
        {
            auto& until = blinkUntil[(size_t) i][(size_t) k];
            const bool was = until > 0;
            const auto starts = model.pointStarts (i, k);
            if (std::exchange (seenPoints[(size_t) i][(size_t) k], starts) != starts && playing && model.heard (i) && (k == Model::START || model.shapes[(size_t) i].on[(size_t) k])) until = now + BLINK_MS;
            else if (was && now >= until) until = 0;
            if (was != (until > 0)) blinked.add (blinkArea (i, k).getSmallestIntegerContainer().expanded (1));
        }
}

RectangleList<int> FieldComponent::movingParts() const
{
    RectangleList<int> parts;
    for (const auto& r : blinked) parts.add (r);
    for (int i = 0; i < NUM_SHAPES; ++i)
    {
        const auto& s = model.shapes[(size_t) i];
        if (s.moving() || s.vertexMoving()) { parts.add (paintedAt[(size_t) i]); parts.add (shapeArea (i)); }
        else parts.add (lineAt[(size_t) i]);
    }
    if (barVisible())
    {
        parts.add (pulseArea().getSmallestIntegerContainer().expanded (1));
        if (model.recSlot() >= 0) parts.add (slotArea (0).getUnion (slotArea (NUM_SHAPES - 1)).withTop (0).withBottom (SLOT_BOTTOM * unitPx()).getSmallestIntegerContainer().expanded (12, 2));
    }
    return parts;
}

void FieldComponent::updateCursor()
{
    updateFrameRate();
    if (drag == Drag::Sound && soundMoved) setMouseCursor (MouseCursor::CopyingCursor);
    else if (drag == Drag::PathPoint || (drag == Drag::None && hoverPoint.shape >= 0)) setMouseCursor (MouseCursor::PointingHandCursor);
    else if (drag == Drag::Shapes || drag == Drag::Slot || drag == Drag::Bpm) setMouseCursor (MouseCursor::DraggingHandCursor);
    else if (hoverIndex >= 0) setMouseCursor (MouseCursor::DraggingHandCursor);
    else if (lastMouse.x >= 0 && (slotAt (lastMouse) >= 0 || (barVisible() && bpmArea().contains (lastMouse)))) setMouseCursor (MouseCursor::UpDownResizeCursor);
    else if (lastMouse.x >= 0 && barVisible() && (sampleLabelArea().contains (lastMouse) || unitArea (false).contains (lastMouse) || unitArea (true).contains (lastMouse))) setMouseCursor (MouseCursor::PointingHandCursor);
    else setMouseCursor (MouseCursor::NormalCursor);
}

// ---------------------------------------------------------------- painting
void FieldComponent::paintGuides (Graphics& g)
{
    const auto p = model.engineParams();
    const auto& im = model.bgImage;
    const String key = String (getWidth()) + "x" + String (getHeight()) + "|" + model.background.toString() + "|"
                     + (im.valid() ? im.id + ":" + String (im.amount, 3) + ":" + String ((int) im.crop) : String ("-")) + "|"
                     + String ((int) model.guidesVisible) + String ((int) p.pitchOn) + "|"
                     + String (p.pitchMin) + ":" + String (p.pitchMax) + ":" + String ((int) p.pitchGrid) + ":" + String (p.scale);
    if (guides.isValid() && key == guidesKey) { g.drawImageAt (guides, 0, 0); return; }
    guidesKey = key;
    guides = Image (Image::RGB, std::max (1, getWidth()), std::max (1, getHeight()), false);
    Graphics gg (guides);
    gg.fillAll (model.background);
    if (im.valid())
    {
        // the background image under the guides and the shapes, mixed with the colour by Amount, in this one cached
        // layer (never scaled on every frame). Stretch keeps each shape on the same point of the image.
        ixi::BackImage::draw (gg, getLocalBounds().toFloat(), im.image, im.amount, im.crop, backScaled);
    }
    if (! model.guidesVisible) { g.drawImageAt (guides, 0, 0); return; }

    // the same guides as Lauki (pitch on the vertical): a dashed line on every semitone, the cent ruler on the
    // left, solid lines on the Scale / Harmonic grid, labels on the left, the pan centre and the axis labels
    const float w = (float) getWidth(), h = (float) getHeight();
    const float lo = p.pitchMin, hi = std::max (p.pitchMax, p.pitchMin + 1.0f), span = hi - lo;
    const auto where = stage();   // the lines go where the centres of the shapes do
    const float pxPerSt = where.getHeight() / span;
    auto yOfCents = [&] (float cents) { return where.getY() + where.getHeight() * (1.0f - (cents / 100.0f - lo) / span); };
    const int minC = roundToInt (lo * 100), maxC = roundToInt (hi * 100);

    if (p.pitchOn)
    {
        const float dashes[] = { 3.0f, 3.0f };
        for (int k = (int) std::ceil (minC / 100.0) * 100; k <= maxC; k += 100)
        {
            const float y = std::round (yOfCents ((float) k)) + 0.5f;
            if (y < 0 || y >= h) continue;
            gg.setColour (Colour (0xff94a3b8).withAlpha (k == 0 ? 0.55f : 0.30f));
            gg.drawDashedLine (Line<float> (0, y, w, y), dashes, 2, 1.0f);
        }
        const int tick = pitchStepCents();
        for (int k = (int) std::ceil ((double) minC / tick) * tick; k <= maxC; k += tick)
        {
            const float y = std::round (yOfCents ((float) k));
            const bool semi = k % 100 == 0, halfT = k % 50 == 0;
            const float tw = semi ? 11.0f : halfT ? 7.0f : 4.0f, th = semi ? 1.5f : 1.0f;
            gg.setColour (semi ? slate400 : slate300);
            gg.fillRect (0.0f, y - th / 2, tw, th);
        }
        auto gridLine = [&] (double st, bool strong)
        {
            const float y = std::round (yOfCents ((float) (st * 100.0)));
            if (y < 0 || y >= h) return -1.0f;
            gg.setColour (Colour (0xff475569).withAlpha (strong ? 0.70f : 0.38f));
            gg.fillRect (0.0f, y, w, 1.0f);
            return y;
        };
        if (p.pitchGrid == PitchGrid::Scale)
        {
            // the scale's notes may lie between semitones (Pelog): go through the notes, not the semitones
            forEachScaleNote (p.scale, lo, hi, [&] (double st, bool isRoot) { gridLine (st, isRoot); });
        }
        else if (p.pitchGrid == PitchGrid::Harmonic)
        {
            gg.setFont (mono (9.0f, true));
            float lastLabel = 1e9f;
            for (int k = 1, n = harmonicCount (lo, hi); k <= n; ++k)
            {
                const bool octave = (k & (k - 1)) == 0;
                const float y = gridLine (harmonicSemitones (lo, k), octave);
                if (y < 34 || y > h - 34 || std::abs (y - h / 2.0f) < 16 || lastLabel - y < 12) continue;
                lastLabel = y;
                gg.setColour (muted);
                gg.drawText ("h" + String (k), Rectangle<float> (w - 52, y - 13, 40, 12), Justification::bottomRight);
            }
        }

        // numbered references: at least three always in view (guide §3); in Off / Cents each on a full line (the
        // semitone ones are the dashed lines above), in Scale / Harmonic on a short tick at the left, since their
        // full lines are the grid's own notes
        const double margin = 16.0 / std::max (1.0f, pxPerSt);
        const int labelStep = pitchLabelStepCents (lo, hi, margin);
        const bool gridLines = p.pitchGrid == PitchGrid::Scale || p.pitchGrid == PitchGrid::Harmonic;
        gg.setFont (mono (10.0f, true));
        const int firstC = (int) std::ceil (((double) lo + margin) * 100.0 / labelStep) * labelStep;
        const int lastC = (int) std::floor (((double) hi - margin) * 100.0 / labelStep) * labelStep;
        for (int k = firstC; k <= lastC; k += labelStep)
        {
            const float y = std::round (yOfCents ((float) k));
            if (k % 100 != 0)
            {
                gg.setColour (Colour (0xff94a3b8).withAlpha (0.30f));
                if (gridLines) gg.fillRect (0.0f, y, 14.0f, 1.0f);
                else gg.drawDashedLine (Line<float> (0, y + 0.5f, w, y + 0.5f), dashes, 2, 1.0f);
            }
            else if (gridLines)
            {
                gg.setColour (slate400);
                gg.fillRect (0.0f, y, 14.0f, 1.0f);
            }
            gg.setColour (muted);
            const String num = k % 100 == 0 ? String (k / 100) : String ((double) k / 100.0, 1);
            gg.drawText (k > 0 ? "+" + num : num, Rectangle<float> (16, y - 7, 48, 14), Justification::centredLeft);
        }
        gg.setColour (slate400);
        gg.setFont (mono (9.0f, true));
        gg.drawText ("st", 8, 6, 20, 12, Justification::topLeft);
    }

    // pan: ticks top and bottom, the centre cross
    gg.setColour (Colour (0xff94a3b8).withAlpha (0.55f));
    gg.fillRect (w / 2 - 1, 0.0f, 2.0f, 10.0f);
    gg.fillRect (w / 2 - 1, h - 10, 2.0f, 10.0f);
    gg.fillRect (w / 2 - 11, h / 2 - 1, 22.0f, 2.0f);
    gg.fillRect (w / 2 - 1, h / 2 - 11, 2.0f, 22.0f);

    // axis labels (the top one on the left: the sequence bar is at the top centre)
    auto fmtSt = [] (float st) { const int v = roundToInt (st); return (v > 0 ? "+" : "") + String (v) + " st (" + (v > 0 ? "+" : "") + String (v * 100) + " ct)"; };
    auto axisLabel = [&] (const String& t, Rectangle<float> anchor, Justification j)
    {
        gg.setFont (mono (11.0f));
        const float tw = GlyphArrangement::getStringWidth (gg.getCurrentFont(), t) + 16, th = 19;
        Rectangle<float> r (tw, th);
        if (j == Justification::topLeft) r.setPosition (anchor.getX(), anchor.getY());
        else if (j == Justification::bottomLeft) r.setPosition (anchor.getX(), anchor.getBottom() - th);
        else if (j == Justification::centredLeft) r.setCentre (anchor.getX() + tw / 2, anchor.getCentreY());
        else r.setCentre (anchor.getRight() - tw / 2, anchor.getCentreY());
        gg.setColour (Colours::white.withAlpha (0.9f)); gg.fillRoundedRectangle (r, 3.0f);
        gg.setColour (Colour (0xffcbd5e1)); gg.drawRoundedRectangle (r.reduced (0.5f), 3.0f, 1.0f);
        gg.setColour (Colour (0xff475569)); gg.drawText (t, r, Justification::centred);
    };
    const auto area = Rectangle<float> (0, 0, w, h);
    if (p.pitchOn)
    {
        axisLabel ("+ PITCH (" + fmtSt (hi) + ")", area.reduced (12).withTrimmedLeft (52), Justification::topLeft);
        axisLabel ("- PITCH (" + fmtSt (lo) + ")", area.reduced (12).withTrimmedLeft (52), Justification::bottomLeft);
    }
    else
        axisLabel ("PITCH OFF (0 st)", area.reduced (12).withTrimmedLeft (52), Justification::bottomLeft);
    axisLabel ("L (-1.0)", area.withTrimmedLeft (64), Justification::centredLeft);
    axisLabel ("R (+1.0)", area.reduced (12), Justification::centredRight);
    g.drawImageAt (guides, 0, 0);
}

void FieldComponent::paintBar (Graphics& g)
{
    const float u = unitPx();
    const Colour c = ink();
    // the panel's fonts (owner): labels in sans, the slot values in mono, at fixed small sizes
    g.setFont (sans (12.0f));

    // sample -> : red while sampling (click or R)
    const bool sampling = model.isSampling();
    g.setColour (sampling ? Colour (0xffff0000) : c);
    g.drawText (String::fromUTF8 ("sample \xe2\x86\x92"), sampleLabelArea(), Justification::centredLeft, false);
    g.setColour (c);
    g.drawText (String (roundToInt (model.bpmNow())) + " bpm", bpmArea(), Justification::centredLeft, false);
    for (const bool bar : { false, true })   // the selector: the one in use, underlined; the other faint
    {
        const auto r = unitArea (bar);
        const bool inUse = model.slotBars == bar;
        g.setColour (c.withMultipliedAlpha (inUse ? 1.0f : 0.45f));
        g.drawText (bar ? "bar" : "beat", r, Justification::centredLeft, false);
        if (inUse) g.fillRect (r.getX(), r.getCentreY() + 8.0f, textWidth (sans (12.0f), bar ? "bar" : "beat"), 1.0f);
    }
    g.setColour (c);
    if (model.isPlaying())
    {
        // the metronome (owner): lit on each beat; red while sampling, as "sample ->"
        const auto dot = pulseArea();
        const Graphics::ScopedSaveState saved (g);
        g.reduceClipRegion (dot.getSmallestIntegerContainer().expanded (1));
        const Colour dc = sampling ? Colour (0xffff0000) : c;
        g.setColour (dc.withMultipliedAlpha (0.35f));
        g.drawEllipse (dot.reduced (0.5f), 1.0f);
        g.setColour (dc.withMultipliedAlpha (pulseAt (model.beatNow(), model.bpmNow())));
        g.fillEllipse (dot);
    }

    const int rec = model.recSlot(), last = model.lastRecorded();
    for (int k = 0; k < NUM_SHAPES; ++k)
    {
        const auto r = slotArea (k).toNearestInt().toFloat();
        const bool on = model.slotOn[(size_t) k];
        const float a = on ? 1.0f : 0.3f;   // right-click: off (the original's 30 %)
        const int beats = drag == Drag::Slot && dragSlot == k ? beatsForY (slotDragY) : model.beats[(size_t) k];
        const bool counting = rec == k && ! (drag == Drag::Slot && dragSlot == k);   // the beats left of its recording
        g.setColour (sampling || counting ? Colour (0xffff0000).withAlpha (a) : c.withAlpha (a));   // all in red while sampling (owner)
        g.setFont (mono (10.0f));
        g.drawText (String (counting ? beatsLeft (model.recBeats(), model.recProgress()) : beats), Rectangle<float> (r.getX() - 6.0f * u, (NUMBER_Y - 8.0f) * u, r.getWidth() + 12.0f * u, 16.0f * u),
                    Justification::centred, false);
        g.setColour (Colours::white);   // solid (owner): the guides, the background and the shapes do not show through
        g.fillRect (r);
        if (sampling && k == last && rec != k && Time::getMillisecondCounterHiRes() - finishedAt < FINISHED_MS) { g.setColour (REC_GREEN.withAlpha (a)); g.fillRect (r); }
        g.setColour (rec == k ? Colour (0xffff0000) : Colour (0xff808080).withAlpha (a));
        g.drawRect (r, rec == k ? 2.0f : 1.0f);
        if (rec == k)
        {
            // how far this slot's recording has got (owner): a bar that falls from the number and has crossed the square when it ends
            const float from = FALL_Y * u, y = fallAt (r.getY() / u, model.recProgress()) * u;
            g.setColour (Colour (0xffff0000).withAlpha (0.2f));
            g.fillRect (Rectangle<float>::leftTopRightBottom (r.getX(), from, r.getRight(), y));
            g.setColour (Colour (0xffff0000));
            g.fillRect (Rectangle<float> (r.getX(), y - 2.0f, r.getWidth(), 2.0f));
        }
    }
}

void FieldComponent::paintShape (Graphics& g, int i)
{
    const auto& s = model.shapes[(size_t) i];
    const auto c = toPx (model.positionOf (i));
    const float sz = shapePx (i);
    const auto r = Rectangle<float> (sz, sz).withCentre (c);
    const auto area = shapeArea (i);
    paintedAt[(size_t) i] = paintedAt[(size_t) i].getUnion (area);   // all of it since the last frame
    const double now = Time::getMillisecondCounterHiRes(), since = now - startedAt[(size_t) i];
    // each one inside its own part: one rectangle is far cheaper to draw in than a list of them
    const Graphics::ScopedSaveState saved (g);
    if (! (startedAt[(size_t) i] > 0 && since < 500.0) && ! g.reduceClipRegion (area)) return;   // (its ring and the line from the slot go out of it)
    const float a = model.heard (i) ? 1.0f : MUTED_ALPHA;
    const Colour col = shapeColourOn (i, ink() != Colours::black).withAlpha (a);
    const auto drawn = r.expanded (0.75f);
    paintPlayhead (g, i, Rectangle<float> (r.getX(), r.getY(), r.getWidth(), std::max (r.getHeight(), drawn.getBottom() - r.getY())));
    const bool selected = model.selected.count (i) > 0;
    if (! g.clipRegionIntersects (drawn.expanded (selected ? 4.0f : 1.0f).withTrimmedTop (s.lock ? -12.0f : 0.0f).withTrimmedRight (s.lock ? -11.0f : 0.0f).getSmallestIntegerContainer())) return;   // only its line
    drawShape (g, r, model.pointsOf (i), s.on, col, 1.5f, s.fill.withMultipliedAlpha (a));
    for (int k = 0; k <= Model::START; ++k)
    {
        if ((k != Model::START && ! s.on[(size_t) k]) || ! blinks (i, k)) continue;
        g.setColour (k == Model::START ? col : QuadEditor::vertexColour (k));
        const auto b = blinkArea (i, k);
        Path square;   // standing on a corner (owner)
        square.addQuadrilateral (b.getCentreX(), b.getY(), b.getRight(), b.getCentreY(), b.getCentreX(), b.getBottom(), b.getX(), b.getCentreY());
        g.fillPath (square);
    }
    if (startedAt[(size_t) i] > 0 && since < FINISHED_MS)
    {
        // the original's green frame, when a recording reaches it
        g.setColour (REC_GREEN);
        g.drawRect (drawn.expanded (6.0f), 1.0f);
    }
    if (startedAt[(size_t) i] > 0 && since < 420.0)
    {
        // trigger feedback (guide): an expanding ring in its colour when a recording reaches it
        const float t = (float) (since / 420.0);
        const float rad = sz * 0.6f * (1.0f + 0.75f * t);
        g.setColour (shapeColourOn (i, ink() != Colours::black).withAlpha (0.6f * (1.0f - t)));
        g.drawEllipse (Rectangle<float> (rad * 2, rad * 2).withCentre (c), 1.5f);
    }
    if (startedAt[(size_t) i] > 0 && since < 200.0 && barVisible())
    {
        // and the original's green line: the slot has finished, and its sound goes to the shape
        g.setColour (REC_GREEN);
        g.drawLine (Line<float> (slotArea (jlimit (0, NUM_SHAPES - 1, model.recFrom (i))).getCentre(), c), 1.0f);
    }
    if (s.lock)
    {
        // a small umbrella: protected from sampling
        const auto box = Rectangle<float> (13.0f, 12.0f).withPosition (drawn.getRight() - 3.0f, drawn.getY() - 11.0f);
        const float cx = box.getCentreX(), rim = box.getY() + 6.5f, w = box.getWidth() / 3.0f;
        Path dome, stem;
        dome.startNewSubPath (box.getX(), rim);
        dome.cubicTo (box.getX(), box.getY() - 1.6f, box.getRight(), box.getY() - 1.6f, box.getRight(), rim);
        for (int k = 0; k < 3; ++k)   // the scalloped edge, right to left
        {
            const float x = box.getRight() - w * (float) k;
            dome.quadraticTo (x - w * 0.5f, rim - 2.0f, x - w, rim);
        }
        dome.closeSubPath();
        stem.startNewSubPath (cx, rim - 1.5f);
        stem.lineTo (cx, box.getBottom() - 1.8f);
        stem.quadraticTo (cx, box.getBottom(), cx + 1.5f, box.getBottom());
        stem.quadraticTo (cx + 3.0f, box.getBottom(), cx + 3.0f, box.getBottom() - 1.8f);
        g.setColour (ink() == Colours::black ? slate700 : Colour (0xffcbd5e1));
        g.fillPath (dome);
        g.strokePath (stem, PathStrokeType (1.3f));
    }
    if (selected)
    {
        // the guide's selection mark: blue 1 px frame 3 px out, white 1 px line inside it
        const auto rr = drawn.toNearestInt().toFloat();
        g.setColour (Colour (0xff2563eb));
        g.drawRect (rr.expanded (3.0f), 1.0f);
        g.setColour (Colours::white);
        g.drawRect (rr.expanded (2.0f), 1.0f);
    }
}

int FieldComponent::scopeStart (const float* points, int n)
{
    // the first rising zero: the drawing holds still instead of running sideways
    for (int k = 1; k < n; ++k) if (points[k - 1] <= 0 && points[k] > 0) return k;
    return 0;
}

float FieldComponent::playheadY (Rectangle<float> shape, float height) const
{
    // over the shape when there is no room under it: a shape at the bottom, some 36 st down, may sound only now and then, and it has to be seen that it does
    const float under = shape.getBottom() + 4.0f + height;
    return under + height + 1.0f <= (float) getHeight() ? under : shape.getY() - 4.0f - height;
}

void FieldComponent::paintPlayhead (Graphics& g, int i, Rectangle<float> r)
{
    // a line under the shape, two things in one (owner): red up to the play position in its region, and it vibrates with what the
    // shape sounds like now, as an oscilloscope. Straight when stopped or silent
    lineAt[(size_t) i] = {};
    if (model.bufferSeconds (i) <= 0) return;
    const auto& s = model.shapes[(size_t) i];
    const bool playing = model.isPlaying();
    const float span = std::max (1.0e-6f, s.regionEnd - s.regionStart);
    float t = playing ? (model.playPosOf (i) - s.regionStart) / span : 0.0f;
    t = jlimit (0.0f, 1.0f, t);
    const float height = std::min (9.0f, 0.2f * shapePx (i));   // how far it swings, each way
    const float x0 = r.getX(), w = r.getWidth(), y0 = playheadY (r, height);   // r: the turned shape's bounds
    lineAt[(size_t) i] = Rectangle<float> (x0, y0 - height, w, 2 * height).expanded (3.0f, 1.0f).getSmallestIntegerContainer();
    const Graphics::ScopedSaveState saved (g);
    if (! g.reduceClipRegion (lineAt[(size_t) i])) return;
    const float a = model.heard (i) ? 1.0f : MUTED_ALPHA;
    const Colour rest = (ink() == Colours::black ? Colour (0xff94a3b8) : Colour (0xff6b7280)).withAlpha (a), played = Colour (0xffe11d48).withAlpha (a);

    constexpr int window = 276;   // points: 25 ms
    std::array<float, 2 * window> points {};
    float most = 0;
    if (playing)
    {
        model.readScope (i, points.data(), (int) points.size());
        for (float p : points) most = std::max (most, std::abs (p));
    }
    if (most * SCOPE_GAIN < 0.3f)
    {
        g.setColour (rest);
        g.fillRect (x0, y0 - 1.0f, w, 2.0f);
        g.setColour (played);
        g.fillRect (x0, y0 - 1.0f, w * t, 2.0f);
        return;
    }
    const float* from = points.data() + scopeStart (points.data(), window);
    const int n = jlimit (8, window / 2, roundToInt (w));   // one point per pixel
    const int upTo = roundToInt (t * (float) n);
    Path before, after;
    for (int k = 0; k <= n; ++k)
    {
        const int b = k * (window - 1) / (n + 1), e = std::max (b + 1, (k + 1) * (window - 1) / (n + 1));
        float v = 0;
        for (int j = b; j < e; ++j) v += from[j];
        const Point<float> pt { x0 + w * (float) k / (float) n, y0 - height * std::tanh (v / (float) (e - b) * SCOPE_GAIN / height) };
        if (k <= upTo) { if (k == 0) before.startNewSubPath (pt); else before.lineTo (pt); }
        if (k >= upTo) { if (k == upTo) after.startNewSubPath (pt); else after.lineTo (pt); }
    }
    g.setColour (rest);
    g.strokePath (after, PathStrokeType (1.5f));
    g.setColour (played);
    g.strokePath (before, PathStrokeType (1.5f));
}

void FieldComponent::mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w)
{
    // the mouse wheel over a shape: its volume (and its size); with Ctrl / Cmd its rotation;
    // over a selected one, every selected shape's. Shift: finer
    const int i = shapeAt (e.position);
    if (i < 0) return;
    const float d = (w.isReversed ? -w.deltaY : w.deltaY) * (e.mods.isShiftDown() ? 0.05f : 0.25f);
    if (std::abs (d) < 1.0e-6f) return;
    const bool rotate = e.mods.isCommandDown() || e.mods.isCtrlDown();
    for (int k : model.targetsFor (i))
    {
        if (rotate) model.setRotation (k, model.rotationOf (k) + d * (MAX_ROTATION - MIN_ROTATION));
        else model.setVolume (k, model.volumeOf (k) + d);
    }
}

void FieldComponent::paint (Graphics& g)
{
    paintGuides (g);
    for (int pass = 0; pass < 2; ++pass)   // the selected ones on top
        for (int i = 0; i < NUM_SHAPES; ++i)
            if ((model.selected.count (i) > 0) == (pass == 1)) paintShape (g, i);
    if (model.editPaths) for (int i : model.selected) paintPath (g, i);
    if (barVisible()) paintBar (g);
    if (drag == Drag::Box && ! box.isEmpty())
    {
        Path rect, dashed;
        rect.addRectangle (box);
        const float dashes[] = { 4.0f, 3.0f };
        PathStrokeType (1.0f).createDashedStroke (dashed, rect, dashes, 2);
        g.setColour (blue.withAlpha (0.07f));
        g.fillRect (box);
        g.setColour (blue);
        g.fillPath (dashed);
    }
    // a sound dragged with the right button: a dotted blue line from the shape to the pointer, the targets ringed
    if (drag == Drag::Sound && soundMoved && soundFrom >= 0)
    {
        paintRings (g, soundTo);
        const auto c = toPx (model.positionOf (soundFrom));
        const auto d = lastMouse - c;
        const float len = d.getDistanceFromOrigin(), half = shapePx (soundFrom) * 0.5f;
        if (len > half)
        {
            Path line, dashed;
            line.startNewSubPath (c + d * (half / len));
            line.lineTo (lastMouse);
            const float dashes[] = { 2.0f, 3.0f };
            PathStrokeType (1.5f).createDashedStroke (dashed, line, dashes, 2);
            g.setColour (Colour (0xff2563eb));
            g.fillPath (dashed);
        }
        // next to the pointer: what letting go does (Shift: all)
        g.setFont (sans (11.0f));
        const String text = copyLabel();
        const int w = (int) GlyphArrangement::getStringWidth (g.getCurrentFont(), text) + 14;
        const auto r = Rectangle<int> ((int) lastMouse.x + 16, (int) lastMouse.y + 18, w, 20).constrainedWithin (getLocalBounds());
        g.setColour (Colour (0xe60f172a));
        g.fillRoundedRectangle (r.toFloat(), 4.0f);
        g.setColour (Colours::white);
        g.drawText (text, r, Justification::centred);
    }
    // audio files dragged over a shape (the editor sets them): who gets them, and a label at the top
    if (! dropTo.empty())
    {
        paintRings (g, dropTo);
        g.setFont (sans (13.0f));
        const int w = (int) GlyphArrangement::getStringWidth (g.getCurrentFont(), dropLabel) + 24;
        const auto r = Rectangle<int> (0, 0, w, 26).withCentre ({ getWidth() / 2, (barVisible() ? (int) (SLOT_BOTTOM * unitPx()) : 0) + 24 });
        g.setColour (Colour (0xe60f172a));
        g.fillRoundedRectangle (r.toFloat(), 4.0f);
        g.setColour (Colours::white);
        g.drawText (dropLabel, r, Justification::centred);
    }
    if (recordingPath)
    {
        g.setColour (Colour (0xffff0000));
        g.setFont (sans (13.0f));
        g.drawText (String::fromUTF8 ("\xe2\x97\x8f recording the movement (let go to replay it)"), getLocalBounds().reduced (10).removeFromBottom (18),
                    Justification::centredRight);
    }
    bool empty = true;
    for (int i = 0; i < NUM_SHAPES; ++i) empty = empty && model.bufferSeconds (i) <= 0;
    if (empty && ! model.isLoading() && ! model.isSampling())
    {
        g.setColour ((ink() == Colours::black ? slate700 : Colours::white).withAlpha (0.7f));
        g.setFont (sans (13.0f));
        g.drawFittedText (String::fromUTF8 ("Click sample \xe2\x86\x92 (or press R) to record the input round the eight shapes, "
                                            "or right-click a shape to import a sound. Then move the shapes: bottom \xe2\x86\x95 top = pitch, "
                                            "left \xe2\x86\x94 right = pan, the mouse wheel = volume (size), and pull points out of them."),
                          getLocalBounds().reduced (40).removeFromBottom (60), Justification::centred, 3);
    }
}

// ---------------------------------------------------------------- mouse
void FieldComponent::endDrag()
{
    if (recordingPath)
    {
        recordingPath = false;
        recordPoint();
        std::vector<std::pair<int, PathData>> group;
        for (size_t k = 0; k < dragFrom.size() && k < paths.size(); ++k)
        {
            auto& p = paths[k];
            if (p.t.size() < 2) continue;
            p.duration = (double) p.t.back() + 1.0 / 30.0;
            group.push_back ({ dragFrom[k].first, std::move (p) });
        }
        model.setMovePaths (std::move (group));
        paths.clear();
        model.notifyToast ("Recorded the movement: it replays in a loop (Clear movement in the SHAPE card clears it).");
    }
    drag = Drag::None;
    box = {};
    dragFrom.clear();
    soundFrom = -1;
    soundMoved = false;
    soundTo.clear();
    grabbedIndex = -1;
    dragSlot = -1;
    updateCursor();
    repaint();
}

void FieldComponent::paintRings (Graphics& g, const std::set<int>& targets)
{
    for (int i : targets)
    {
        const auto c = toPx (model.positionOf (i));
        const float rad = shapePx (i) * 0.5f * 1.42f + 4.0f;   // round the whole square the shape is drawn in
        const auto r = Rectangle<float> (2 * rad, 2 * rad).withCentre (c);
        g.setColour (Colour (0xff2563eb).withAlpha (0.12f));
        g.fillEllipse (r);
        g.setColour (Colour (0xff2563eb));
        g.drawEllipse (r, 2.0f);
    }
}

bool FieldComponent::cancelDrag()
{
    if (drag == Drag::None) return false;
    const auto what = drag;
    const auto back = dragGiven;
    const auto stopped = std::move (stoppedPaths);
    recordingPath = false;   // a movement being recorded is dropped
    paths.clear();
    endDrag();
    if (what == Drag::Shapes && (moved || ! stopped.empty()))
    {
        model.moveShapes (back, true);
        model.setMovePaths (stopped);   // the ones that were moving go on
    }
    else if (what == Drag::PathPoint && moved && model.shapes[(size_t) pathPoint.shape].movePath.t.size() == pathWas.t.size()) model.changeMovePath (pathPoint.shape, pathWas);
    else if (what == Drag::Box) model.setSelection (selectedBefore);
    else if (what == Drag::Bpm) model.setParam ("bpm", bpmFrom);
    return true;   // Slot: its length changes only when it is let go; Sound: nothing is copied
}

void FieldComponent::updateCopyAll (bool shift)
{
    const bool all = shift || (soundFrom >= 0 && model.bufferSeconds (soundFrom) <= 0);   // without a sound, all is what there is
    if (all != copyingAll) { copyingAll = all; repaint(); }
}

void FieldComponent::showDropTargets (std::set<int> targets, const String& label)
{
    if (targets == dropTo && label == dropLabel) return;
    dropTo = std::move (targets);
    dropLabel = label;
    repaint();
}

void FieldComponent::grabShapes (bool stop)
{
    // a drag stops the shapes that move; a click does not (owner: they lost their movement)
    dragFrom.clear();
    dragGiven.clear();
    for (int i : model.selected)
    {
        if (stop && model.shapes[(size_t) i].moving())
        {
            stoppedPaths.push_back ({ i, model.shapes[(size_t) i].movePath });
            model.stopMovement (i);
        }
        const auto at = model.positionOf (i);
        const auto& s = model.shapes[(size_t) i];
        dragFrom.push_back ({ i, { at.x, s.moving() ? at.y : model.noteHeight (s.y) } });
        dragGiven.push_back ({ i, s.moving() ? at : Point<float> (s.x, s.y) });
    }
}

void FieldComponent::recordPoint()
{
    if (! recordingPath) return;
    const float t = (float) ((Time::getMillisecondCounterHiRes() - pathStart) / 1000.0);
    for (size_t k = 0; k < dragFrom.size() && k < paths.size(); ++k)
    {
        const auto p = model.positionOf (dragFrom[k].first);
        auto& path = paths[k];
        if (! path.t.empty() && t - path.t.back() < 0.005f) continue;
        path.t.push_back (t);
        path.x.push_back (p.x);
        path.y.push_back (p.y);
    }
}

void FieldComponent::mouseDown (const MouseEvent& e)
{
    if (drag != Drag::None) endDrag();
    const auto pos = e.position;
    lastMouse = pos;
    const auto mods = e.mods;

    // the sequence bar is on top of the field
    if (const int k = slotAt (pos); k >= 0)
    {
        if (mods.isPopupMenu()) { model.setSlotOn (k, ! model.slotOn[(size_t) k]); return; }
        drag = Drag::Slot;
        dragSlot = k;
        dragStart = pos;
        slotDragY = yForBeats (model.beats[(size_t) k]);
        updateFrameRate();
        updateCursor();
        return;
    }
    if (barVisible() && sampleLabelArea().contains (pos)) { if (! mods.isPopupMenu()) model.toggleSampling(); return; }
    for (const bool bar : { false, true })
        if (barVisible() && unitArea (bar).contains (pos)) { if (! mods.isPopupMenu()) model.setSlotBars (bar); return; }
    if (barVisible() && bpmArea().contains (pos) && ! mods.isPopupMenu())
    {
        if (model.engineParams().syncToHost && model.isPlaying() && std::abs (model.bpmNow() - model.param ("bpm")) > 0.5f)
            model.notifyToast ("The tempo comes from the host (Sync to host in SETTINGS).");
        drag = Drag::Bpm;
        dragStart = pos;
        bpmFrom = model.param ("bpm");
        updateFrameRate();
        updateCursor();
        return;
    }

    // a point of a path, over the shapes: one that moves passes over them. Ctrl held: a drag records, as always
    if (const auto point = pathPointAt (pos); point.shape >= 0 && ! mods.isPopupMenu() && ! (mods.isCommandDown() || mods.isCtrlDown()))
    {
        drag = Drag::PathPoint;
        pathPoint = point;
        pathWas = model.shapes[(size_t) point.shape].movePath;
        dragStart = pos;
        moved = false;
        updateFrameRate();
        updateCursor();
        return;
    }

    const int index = shapeAt (pos);
    if (mods.isPopupMenu())
    {
        // right button (Ctrl + click on a Mac): a click opens the menu at mouse up, a drag copies the sound onto
        // another shape (guide §3); the press selects nothing (the selection may be the target)
        if (index >= 0)
        {
            drag = Drag::Sound;
            soundFrom = index;
            soundMoved = false;
            updateCopyAll (mods.isShiftDown());
            soundTo.clear();
            dragStart = pos;
            updateFrameRate();
        }
        return;
    }

    if (index >= 0)
    {
        // Shift / Ctrl / Cmd + click adds or removes it; Shift + drag keeps to the main direction (decision 12)
        modClick = mods.isShiftDown() || mods.isCommandDown() || mods.isCtrlDown();
        addedOnDown = false;
        if (modClick)
        {
            if (! model.selected.count (index)) { model.toggleSelected (index); addedOnDown = true; }
            else model.show (index);
        }
        else if (! model.selected.count (index)) model.selectOnly (index);
        else model.show (index);
        clickedInGroup = model.selected.size() > 1 && ! modClick;
        drag = Drag::Shapes;
        moved = false;
        grabbedIndex = index;
        dragStart = pos;
        axisLock = mods.isShiftDown();
        axis = -1;
        dragFrom.clear();
        stoppedPaths.clear();
        recordingPath = false;
        bool moving = false;
        for (int i : model.selected) moving = moving || model.shapes[(size_t) i].moving();
        ctrlRecords = mods.isCommandDown() || mods.isCtrlDown();   // not a letter: Linux stops a trackpad while one is held; not Alt: the window managers take it
        clickOrDrag.press (e, moving);
        grabShapes (false);
        updateCursor();
        updateFrameRate();
        return;
    }

    boxAdds = mods.isShiftDown() || mods.isCommandDown() || mods.isCtrlDown();
    selectedBefore = model.selected;
    boxBase = boxAdds ? model.selected : std::set<int> {};
    if (! boxAdds) model.clearSelection();
    drag = Drag::Box;
    dragStart = pos;
    box = {};
    updateFrameRate();
}

void FieldComponent::mouseDrag (const MouseEvent& e)
{
    lastMouse = e.position;
    if (! e.mods.isAnyMouseButtonDown()) { endDrag(); return; }
    const float u = unitPx();
    if (drag == Drag::Sound)
    {
        if (! soundMoved && e.position.getDistanceFrom (dragStart) < 4.0f) return;
        soundMoved = true;
        soundTo = model.soundTargets (soundFrom, slotAt (e.position) >= 0 ? -1 : shapeAt (e.position));
        updateCopyAll (e.mods.isShiftDown());
        updateCursor();
        repaint();
        return;
    }
    if (drag == Drag::PathPoint)
    {
        if (! moved && e.position.getDistanceFrom (dragStart) < 2.0f) return;
        const auto now = model.shapes[(size_t) pathPoint.shape].movePath;
        if (now.t.size() != pathWas.t.size()) { endDrag(); return; }   // it was cleared or recorded again meanwhile
        moved = true;
        const auto d = e.position - dragStart;
        model.changeMovePath (pathPoint.shape, pathedit::moved (pathWas, pathHandles (pathPoint.shape), pathPoint.handle,
                                                                d.x / stage().getWidth(), -d.y / stage().getHeight(), aspect()));
        return;
    }
    if (drag == Drag::Slot)
    {
        slotDragY = jlimit (SLOT_TOP, SLOT_BOTTOM, yForBeats (model.beats[(size_t) dragSlot]) + (e.position.y - dragStart.y) / u);
        repaint();
    }
    else if (drag == Drag::Bpm)
    {
        // up = faster, one bpm per unit (the original: bpm = 120 - dy)
        model.setParam ("bpm", jlimit (MIN_BPM, MAX_BPM, std::round (bpmFrom + (dragStart.y - e.position.y) / u)));
        repaint();
    }
    else if (drag == Drag::Shapes)
    {
        auto delta = e.position - dragStart;
        if (! moved && ! clickOrDrag.isDrag (e)) return;
        if (! moved && ! recordingPath)
        {
            if (ctrlRecords)
            {
                // known only now: a click with it adds the shape to the selection or takes it out
                if (addedOnDown) model.selectOnly (grabbedIndex);
                recordingPath = true;
            }
            // from where they are now; the one under the pointer from where it was pressed, so that it comes to the pointer
            const auto pressed = dragFrom;
            grabShapes (true);
            for (auto& now : dragFrom)
                for (const auto& was : pressed)
                    if (now.first == grabbedIndex && was.first == grabbedIndex) now.second = was.second;
            if (recordingPath)
            {
                pathStart = Time::getMillisecondCounterHiRes();
                paths.assign (dragFrom.size(), PathData());
                recordPoint();
            }
        }
        moved = true;
        if (axisLock)
        {
            if (axis < 0 && delta.getDistanceFromOrigin() >= 4.0f) axis = std::abs (delta.x) >= std::abs (delta.y) ? 0 : 1;
            if (axis == 0) delta.y = 0;
            else if (axis == 1) delta.x = 0;
            else return;
        }
        float dx = delta.x / stage().getWidth();
        float dy = -delta.y / stage().getHeight();
        // the group moves together and stops at the edges (fixes ORIGINAL.md §6.14)
        for (auto& [index, from] : dragFrom)
        {
            dx = jlimit (-from.x, 1.0f - from.x, dx);
            dy = jlimit (-from.y, 1.0f - from.y, dy);
        }
        std::vector<std::pair<int, Point<float>>> pos;
        for (auto& [index, from] : dragFrom)
            pos.push_back ({ index, { from.x + dx, model.snapY (jlimit (0.0f, 1.0f, from.y + dy), pitchStepCents()) } });
        model.moveShapes (pos);
        recordPoint();
    }
    else if (drag == Drag::Box)
    {
        box = Rectangle<float> (dragStart, e.position);
        std::set<int> ids = boxBase;
        for (int i = 0; i < NUM_SHAPES; ++i)
        {
            const float half = shapePx (i) * 0.5f;
            const auto c = toPx (model.positionOf (i));
            if (box.intersects (Rectangle<float> (c.x - half, c.y - half, 2 * half, 2 * half))) ids.insert (i);
        }
        model.setSelection (ids);
        repaint();
    }
}

void FieldComponent::mouseUp (const MouseEvent& e)
{
    if (drag == Drag::Sound)
    {
        const int from = soundFrom;
        const bool click = ! soundMoved, all = copyingAll;   // what the label says counts
        const auto to = model.soundTargets (from, slotAt (e.position) >= 0 ? -1 : shapeAt (e.position));
        endDrag();
        if (click)
        {
            // the menu acts on the selection if the shape is in it; otherwise it selects that shape alone first
            if (model.selected.count (from) == 0) model.selectOnly (from);
            else model.show (from);
            showShapeMenu (from);
        }
        else if (! to.empty())
        {
            if (all) model.copyAll (from, to);
            else model.copySound (from, to);
        }
        return;
    }
    if (drag == Drag::Slot && dragSlot >= 0) model.setBeats (dragSlot, beatsForY (slotDragY));
    // a click (no drag) on a shape of a group selects only it
    const int index = grabbedIndex;
    const bool selectIt = drag == Drag::Shapes && ! moved && clickedInGroup;
    const bool removeIt = drag == Drag::Shapes && ! moved && modClick && ! addedOnDown;
    clickedInGroup = modClick = false;
    if (drag != Drag::None) endDrag();
    if (selectIt) model.selectOnly (index);
    if (removeIt) model.toggleSelected (index);
}

void FieldComponent::mouseDoubleClick (const MouseEvent& e)
{
    const int index = shapeAt (e.position);
    if (index < 0 || slotAt (e.position) >= 0 || pathPointAt (e.position).shape >= 0) return;
    const auto targets = model.targetsFor (index);
    for (int k : targets) model.removePoints (k);
    model.notifyToast (targets.size() > 1 ? String ("The selected shapes: no points, the loop alone.")
                                          : String ("Shape ") + SHAPE_COLOUR_NAMES[index] + ": no points, the loop alone.");
}

void FieldComponent::mouseMove (const MouseEvent& e)
{
    lastMouse = e.position;
    hoverIndex = slotAt (e.position) >= 0 ? -1 : shapeAt (e.position);
    if (const auto over = slotAt (e.position) >= 0 ? PathPoint() : pathPointAt (e.position); ! (over == hoverPoint)) { hoverPoint = over; repaint(); }
    updateCursor();
}

PopupMenu FieldComponent::shapeMenu (int index) const
{
    const auto& s = model.shapes[(size_t) index];
    PopupMenu m, copy, all;
    const auto targetsNow = model.targetsFor (index);
    m.addSectionHeader (targetsNow.size() > 1 ? String ((int) targetsNow.size()) + " shapes"
                                              : String ("Shape ") + String (index + 1) + " (" + SHAPE_COLOUR_NAMES[index] + ")");
    m.addItem (1, s.mute ? "unmute" : "mute");
    PopupMenu ways;
    ways.addItem (20, "forward", true, s.way() == Shape::Way::Forward);
    ways.addItem (21, "reverse", true, s.way() == Shape::Way::Back);
    ways.addItem (22, "mirror (there and back)", true, s.way() == Shape::Way::Mirror);
    ways.addSeparator();
    ways.addItem (23, "free", true, s.start == Shape::Start::Free);
    ways.addItem (24, "begins on a beat", true, s.start == Shape::Start::Beat);
    ways.addItem (25, "begins on a bar", true, s.start == Shape::Start::Bar);
    m.addSubMenu ("loop", ways);
    m.addItem (3, String::fromUTF8 ("import sound\xe2\x80\xa6"));
    for (int k = 0; k < NUM_SHAPES; ++k)
    {
        if (k == index) continue;
        const String name = String ("shape ") + String (k + 1) + " (" + SHAPE_COLOUR_NAMES[k] + ")";
        copy.addItem (100 + k, name);
        all.addItem (300 + k, name);
    }
    m.addSubMenu ("copy sound to", copy, model.bufferSeconds (index) > 0);
    m.addSubMenu ("copy all to", all);
    m.addItem (13, "clear sound", model.anySound (targetsNow));
    m.addItem (4, "protect sound", true, s.lock);
    m.addSeparator();
    m.addItem (5, "snap to pitch 0");
    m.addItem (6, "stop movement", s.moving());
    m.addItem (7, "stop the points' movement", s.vertexMoving());
    m.addItem (8, "remove all points");
    m.addItem (9, "random points");
    m.addSeparator();
    bool anyMoves = false;
    for (const auto& sh : model.shapes) anyMoves = anyMoves || sh.moving() || sh.vertexMoving();
    m.addItem (12, model.isPlaying() ? "stop" : "play");   // the same as the button in the top bar
    m.addItem (10, "stop all movements", anyMoves);
    m.addItem (11, "random places");
    return m;
}

void FieldComponent::showShapeMenu (int index)
{
    SafePointer<FieldComponent> safe (this);
    auto menu = shapeMenu (index);
    menu.setLookAndFeel (&getLookAndFeel());   // or it takes JUCE's own dark colours
    menu.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition(), [safe, index, wasPlaying = model.isPlaying()] (int r)
    {
        if (safe == nullptr || r == 0) return;
        auto& md = safe->model;
        const auto& sh = md.shapes[(size_t) index];
        // on a selected shape the menu acts on every selected shape (toggles take the clicked shape's new value)
        const auto targets = md.targetsFor (index);
        const bool mute = ! sh.mute, lock = ! sh.lock;
        switch (r)
        {
            case 1: for (int k : targets) md.setMute (k, mute); break;
            case 20: case 21: case 22: for (int k : targets) md.setWay (k, (Shape::Way) (r - 20)); break;
            case 23: case 24: case 25: for (int k : targets) md.setLoopStart (k, (Shape::Start) (r - 23)); break;
            case 3: if (safe->onImport) safe->onImport (targets); break;
            case 13: md.clearSound (targets); break;
            case 4: md.setLocks (targets, lock); break;
            case 5: for (int k : targets) md.snapToPitch0 (k); break;
            case 6: for (int k : targets) md.stopMovement (k); break;
            case 7: for (int k : targets) md.stopVertexPaths (k); break;
            case 8: for (int k : targets) md.removePoints (k); break;
            case 9: for (int k : targets) md.randomPoints (k); break;
            case 10: md.stopAllPaths(); md.notifyToast ("Every movement stopped."); break;
            case 11: md.randomPlaces(); break;
            case 12: if (md.isPlaying() == wasPlaying) md.pressPlay(); break;   // only what the menu said
            default:
                if (r >= 100 && r < 100 + NUM_SHAPES) md.copySound (index, r - 100);
                if (r >= 300 && r < 300 + NUM_SHAPES) md.copyAll (index, { r - 300 });
                break;
        }
    });
}

String FieldComponent::getTooltip()
{
    if (drag != Drag::None) return {};
    if (lastMouse.x >= 0)
    {
        if (const int k = slotAt (lastMouse); k >= 0)
            return String ("Slot ") + String (k + 1) + ": records "
                 + String (model.beats[(size_t) k]) + (model.slotBars ? " bar" : " beat") + (model.beats[(size_t) k] == 1 ? "" : "s")
                 + " (" + formatSeconds (model.beats[(size_t) k] * model.slotUnit() * 60.0 / std::max (1.0f, model.bpmNow())) + ")"
                 + "; when it ends, the sound goes to the next shape that is not protected" + (model.slotOn[(size_t) k] ? "" : " (off)") + ". Drag down: longer. Right-click: on / off";
        if (barVisible() && sampleLabelArea().contains (lastMouse)) return "Sampling on / off (R): records the input slot by slot, round the shapes that are not protected";
        if (barVisible() && (unitArea (false).contains (lastMouse) || unitArea (true).contains (lastMouse)))
            return "What the slots' numbers count: beats, or bars of 4 beats (recordings four times as long at the same tempo)";
        if (barVisible() && bpmArea().contains (lastMouse)) return "Tempo: drag up / down (30 to 300 bpm). The dot lights up on each beat while WireSampler plays";
    }
    if (hoverIndex < 0) return {};
    const int i = hoverIndex;
    const auto& s = model.shapes[(size_t) i];
    const auto pos = model.positionOf (i);
    const auto p = model.engineParams();
    const float gain = ShellEngine::gainFor (s.volume);
    const float pan = pos.x * 2.0f - 1.0f;
    String t;
    t << "Shape " << (i + 1) << " (" << SHAPE_COLOUR_NAMES[i] << ")" << (s.mute ? ", muted" : model.heard (i) ? "" : ", left out by Isolate") << (s.lock ? ", protected" : "")
      << (s.mirror ? ", mirror" : s.reverse ? ", reversed" : "") << "\n"
      << "pitch: " << (p.pitchOn ? formatPitch (model.pitchOfShape (i)) : String ("off")) << (p.pitchOn && s.detune > 0 ? ", detune +/-" + String (roundToInt (s.detune * 100.0f)) + " ct" : String()) << "\n"
      << "pan: " << (std::abs (pan) < 0.005f ? String ("centre") : (pan < 0 ? "L " : "R ") + String (std::abs (pan), 2)) << "\n"
      << "volume: " << (gain > 0 ? formatDb (Decibels::gainToDecibels (gain)) : formatDb (MIN_DB)) << " (mouse wheel)\n"
      << "buffer: " << (model.bufferSeconds (i) > 0 ? formatSeconds (model.bufferSeconds (i)) + (model.info[(size_t) i].name.isNotEmpty() ? " (" + model.info[(size_t) i].name + ")" : String())
                                                    : String ("empty")) << "\n"
      << "fill: " << (s.fill.getAlpha() == 0 ? String ("none") : "#" + s.fill.toDisplayString (true).toLowerCase())
      << hueText (s.fill) << "\n"
      << "rotation: " << String (roundToInt (s.rotation)) << String::fromUTF8 ("\xc2\xb0") << " (Ctrl / Cmd + wheel)\n"
      << (s.moving() || s.vertexMoving() ? "movement: x" + String (s.moveSpeed, 2) + "\n" : String())
      << "copies: ";
    for (int k = 0; k < 4; ++k) t << (k == 0 ? "" : ",  ") << (k + 1) << " " << model.copyText (i, k);
    return t;
}

} // namespace shell
