// Shell — the field. SPDX-License-Identifier: GPL-3.0-or-later
#include "FieldComponent.h"
#include "../ixi/look/IxiUiKit.h"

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
static constexpr float BPM_Y = 39.0f;           // "120 bpm" (centre)
static constexpr float TEXT_UNITS = 11.0f;      // text height
static constexpr float MUTED_ALPHA = 0.25f;
static const Colour REC_GREEN { 0xff00c000 };   // the original's record frame / line / just-recorded slot

void drawShape (Graphics& g, Rectangle<float> r, const std::array<float, 8>& q, Colour c, float thickness)
{
    const float sx = r.getWidth() / EDIT_SIZE, sy = r.getHeight() / EDIT_SIZE;
    auto pt = [&] (float x, float y) { return Point<float> (r.getX() + x * sx, r.getY() + y * sy); };
    Path p;
    p.startNewSubPath (pt (q[0], q[1]));
    p.lineTo (pt (q[2], q[3]));
    p.lineTo (pt (q[4], q[5]));
    p.lineTo (pt (q[6], q[7]));
    p.closeSubPath();
    p.startNewSubPath (pt (0, EDIT_SIZE * 0.5f));   // the tail: from the middle of the left edge to vertex 1
    p.lineTo (pt (q[0], q[1]));
    g.setColour (c);
    g.strokePath (p, PathStrokeType (thickness, PathStrokeType::mitered, PathStrokeType::rounded));
}

FieldComponent::FieldComponent (Model& m) : model (m)
{
    model.addListener (this);
    setOpaque (true);
    setRepaintsOnMouseActivity (false);
    for (int i = 0; i < NUM_SHAPES; ++i) seenStarts[(size_t) i] = model.recStarts (i);
    startTimerHz (15);
}

FieldComponent::~FieldComponent() { model.removeListener (this); }

// ---------------------------------------------------------------- geometry
void FieldComponent::resized() { invalidateGuides(); }

Point<float> FieldComponent::toNorm (Point<float> px) const
{
    return { jlimit (0.0f, 1.0f, px.x / std::max (1.0f, (float) getWidth())),
             jlimit (0.0f, 1.0f, 1.0f - px.y / std::max (1.0f, (float) getHeight())) };
}

int FieldComponent::shapeAt (Point<float> px) const
{
    const float half = shapePx() * 0.5f + 3.0f;
    // the selected ones are drawn on top: look at them first
    for (int pass = 0; pass < 2; ++pass)
        for (int i = NUM_SHAPES - 1; i >= 0; --i)
        {
            if ((model.selected.count (i) > 0) != (pass == 0)) continue;
            const auto c = toPx (model.positionOf (i));
            if (std::abs (px.x - c.x) <= half && std::abs (px.y - c.y) <= half) return i;
        }
    return -1;
}

int FieldComponent::pitchStepCents() const
{
    const auto p = model.engineParams();
    const float pxPerSt = (float) getWidth() / std::max (1.0f, (float) (p.pitchMax - p.pitchMin));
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
    for (int k = 0; k < NUM_SHAPES; ++k)
        if (slotArea (k).expanded (3.0f).contains (px)) return k;
    return -1;
}

Colour FieldComponent::ink() const
{
    const auto c = model.background;
    return c.getRed() + c.getGreen() + c.getBlue() < 300 ? Colour (0xffc8c8c8) : Colours::black;
}

// ---------------------------------------------------------------- timer
void FieldComponent::timerCallback()
{
    // a drag whose mouse-up was lost (focus change...) must not stay on
    if (drag != Drag::None && ! ModifierKeys::getCurrentModifiersRealtime().isAnyMouseButtonDown()) endDrag();
    if (recordingPath) recordPoint();
    const double now = Time::getMillisecondCounterHiRes();
    for (int i = 0; i < NUM_SHAPES; ++i)
    {
        const uint32_t s = model.recStarts (i);
        if (s != seenStarts[(size_t) i]) { seenStarts[(size_t) i] = s; startedAt[(size_t) i] = now; }
    }
    repaint();
}

void FieldComponent::updateCursor()
{
    if (drag == Drag::None) startTimerHz (15);
    if (drag == Drag::Shapes || drag == Drag::Slot || drag == Drag::Bpm) setMouseCursor (MouseCursor::DraggingHandCursor);
    else if (hoverIndex >= 0) setMouseCursor (MouseCursor::DraggingHandCursor);
    else if (lastMouse.x >= 0 && (slotAt (lastMouse) >= 0 || bpmArea().contains (lastMouse))) setMouseCursor (MouseCursor::UpDownResizeCursor);
    else if (lastMouse.x >= 0 && sampleLabelArea().contains (lastMouse)) setMouseCursor (MouseCursor::PointingHandCursor);
    else setMouseCursor (MouseCursor::NormalCursor);
}

// ---------------------------------------------------------------- painting
void FieldComponent::paintGuides (Graphics& g)
{
    const auto p = model.engineParams();
    const String key = String (getWidth()) + "x" + String (getHeight()) + "|" + model.background.toString() + "|"
                     + String ((int) model.guidesVisible) + String ((int) p.pitchOn) + "|"
                     + String (p.pitchMin) + ":" + String (p.pitchMax) + ":" + String ((int) p.pitchGrid) + ":" + String (p.scale);
    if (guides.isValid() && key == guidesKey) { g.drawImageAt (guides, 0, 0); return; }
    guidesKey = key;
    guides = Image (Image::RGB, std::max (1, getWidth()), std::max (1, getHeight()), false);
    Graphics gg (guides);
    gg.fillAll (model.background);
    if (! model.guidesVisible) { g.drawImageAt (guides, 0, 0); return; }

    // the pitch axis is horizontal: vertical lines, labels and the cent ruler along the bottom (DECISIONS)
    const float W = (float) getWidth(), H = (float) getHeight();
    const Colour lc = ink() == Colours::black ? Colours::black : Colours::white;
    auto xOf = [&] (double st) { return (float) (W * (st - p.pitchMin) / (p.pitchMax - p.pitchMin)); };
    gg.setFont (mono (9.0f));
    if (p.pitchOn)
    {
        const double lo = p.pitchMin, hi = p.pitchMax;
        auto vline = [&] (double st, float alpha, const String& label)
        {
            const float x = std::round (xOf (st));
            gg.setColour (lc.withAlpha (alpha));
            gg.fillRect (x, 0.0f, 1.0f, H);
            if (label.isNotEmpty())
            {
                gg.setColour (lc.withAlpha (0.45f));
                gg.drawText (label, Rectangle<float> (x + 3, H - 15, 60, 11), Justification::bottomLeft);
            }
        };
        const float semitonePx = W / (float) (hi - lo);
        if (p.pitchGrid == PitchGrid::Cents)
        {
            const int tick = pitchStepCents();
            for (int k = (int) std::ceil (lo * 100.0 / tick) * tick; k <= (int) std::floor (hi * 100.0); k += tick)
            {
                const bool semi = k % 100 == 0, half = k % 50 == 0;
                const float th = semi ? 11.0f : half ? 7.0f : 4.0f, tw = semi ? 1.5f : 1.0f;
                gg.setColour (lc.withAlpha (semi ? 0.35f : 0.22f));
                gg.fillRect (std::round (xOf (k / 100.0)) - tw / 2, H - th, tw, th);
            }
        }
        if (p.pitchGrid == PitchGrid::Harmonic)
        {
            const int count = harmonicCount (lo, hi);
            for (int h = 1; h <= count; ++h)
                vline (harmonicSemitones (lo, h), h == 1 || (h & (h - 1)) == 0 ? 0.16f : 0.08f,
                       semitonePx * 12.0f * (float) (std::log2 (h + 1.0) - std::log2 ((double) h)) > 22.0f || (h & (h - 1)) == 0 ? "h" + String (h) : String());
        }
        else
        {
            for (int st = (int) std::ceil (lo); st <= (int) std::floor (hi); ++st)
            {
                const bool octave = st % 12 == 0;
                if (p.pitchGrid == PitchGrid::Scale && ! inScale (st, p.scale)) continue;
                if (! octave && semitonePx < 4.0f) continue;
                const bool edge = st <= (int) std::ceil (lo) || st >= (int) std::floor (hi);
                const String label = (octave || semitonePx >= 40.0f) && ! edge ? (st > 0 ? "+" : "") + String (st) + " st" : String();
                vline ((double) st, octave ? (st == 0 ? 0.22f : 0.15f) : 0.06f, label);
            }
        }
    }
    else
    {
        gg.setColour (lc.withAlpha (0.45f));
        gg.drawText ("Pitch off", Rectangle<float> (4, H - 15, 120, 11), Justification::bottomLeft);
    }
    g.drawImageAt (guides, 0, 0);
}

void FieldComponent::paintBar (Graphics& g)
{
    const float u = unitPx();
    const Colour c = ink();
    const Font f = sans (std::max (8.5f, TEXT_UNITS * u / 1.18f));
    g.setFont (f);

    // sample -> : red while sampling (click or R)
    const bool sampling = model.isSampling();
    g.setColour (sampling ? Colour (0xffff0000) : c);
    g.drawText (String::fromUTF8 ("sample \xe2\x86\x92"), sampleLabelArea(), Justification::centredLeft, false);
    g.setColour (c);
    g.drawText (String (roundToInt (model.bpmNow())) + " bpm", bpmArea(), Justification::centredLeft, false);

    const int rec = model.recSlot(), last = model.lastRecorded();
    for (int k = 0; k < NUM_SHAPES; ++k)
    {
        const auto r = slotArea (k).toNearestInt().toFloat();
        const bool on = model.slotOn[(size_t) k];
        const float a = on ? 1.0f : 0.3f;   // right-click: off (the original's 30 %)
        const int beats = drag == Drag::Slot && dragSlot == k ? beatsForY (slotDragY) : model.beats[(size_t) k];
        g.setColour (c.withAlpha (a));
        g.drawText (String (beats), Rectangle<float> (r.getX() - 6.0f * u, (NUMBER_Y - 8.0f) * u, r.getWidth() + 12.0f * u, 16.0f * u),
                    Justification::centred, false);
        if (sampling && k == last && rec != k) { g.setColour (REC_GREEN.withAlpha (a)); g.fillRect (r); }
        g.setColour (rec == k ? Colour (0xffff0000) : Colour (0xff808080).withAlpha (a));
        g.drawRect (r, rec == k ? 2.0f : 1.0f);
        if (rec == k)
        {
            // how far this slot's recording has got: a bar inside the square
            g.setColour (Colour (0xffff0000).withAlpha (0.35f));
            g.fillRect (r.reduced (2).withWidth ((r.getWidth() - 4) * model.recProgress()));
        }
    }
}

void FieldComponent::paintShape (Graphics& g, int i)
{
    const auto& s = model.shapes[(size_t) i];
    const auto c = toPx (model.positionOf (i));
    const float sz = shapePx();
    const auto r = Rectangle<float> (sz, sz).withCentre (c);
    const Colour col = shapeColourOn (i, ink() != Colours::black).withAlpha (s.mute ? MUTED_ALPHA : 1.0f);
    drawShape (g, r, model.quadOf (i), col, 1.5f);

    const double now = Time::getMillisecondCounterHiRes();
    const double since = now - startedAt[(size_t) i];
    if (model.recSlot() == i)
    {
        // the original's green frame while its buffer records
        g.setColour (REC_GREEN);
        g.drawRect (r.expanded (6.0f), 1.0f);
    }
    if (startedAt[(size_t) i] > 0 && since < 420.0)
    {
        // trigger feedback (guide): an expanding ring in its colour when its buffer starts recording
        const float t = (float) (since / 420.0);
        const float rad = sz * 0.6f * (1.0f + 0.75f * t);
        g.setColour (shapeColourOn (i, ink() != Colours::black).withAlpha (0.6f * (1.0f - t)));
        g.drawEllipse (Rectangle<float> (rad * 2, rad * 2).withCentre (c), 1.5f);
    }
    if (startedAt[(size_t) i] > 0 && since < 200.0)
    {
        // and the original's green line from its slot to the shape
        g.setColour (REC_GREEN);
        g.drawLine (Line<float> (slotArea (i).getCentre(), c), 1.0f);
    }
    if (s.lock)
    {
        // a small padlock: excluded from sampling
        const auto lr = Rectangle<float> (8.0f, 7.0f).withPosition (r.getRight() - 2.0f, r.getY() - 6.0f);
        g.setColour (ink() == Colours::black ? slate700 : Colour (0xffcbd5e1));
        g.fillRoundedRectangle (lr.withTrimmedTop (3.0f), 1.0f);
        Path arc;
        arc.addCentredArc (lr.getCentreX(), lr.getY() + 3.0f, 2.5f, 3.0f, 0.0f, -MathConstants<float>::halfPi, MathConstants<float>::halfPi, true);
        g.strokePath (arc, PathStrokeType (1.2f));
    }
    if (model.selected.count (i) > 0)
    {
        // the guide's selection mark: blue 1 px frame 3 px out, white 1 px line inside it
        const auto rr = r.toNearestInt().toFloat();
        g.setColour (Colour (0xff2563eb));
        g.drawRect (rr.expanded (3.0f), 1.0f);
        g.setColour (Colours::white);
        g.drawRect (rr.expanded (2.0f), 1.0f);
    }
}

void FieldComponent::paint (Graphics& g)
{
    paintGuides (g);
    for (int pass = 0; pass < 2; ++pass)   // the selected ones on top
        for (int i = 0; i < NUM_SHAPES; ++i)
            if ((model.selected.count (i) > 0) == (pass == 1)) paintShape (g, i);
    paintBar (g);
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
    if (recordingPath)
    {
        g.setColour (Colour (0xffff0000));
        g.setFont (sans (11.0f));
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
                                            "or right-click a shape to import a sound. Then move the shapes: left \xe2\x86\x94 right = pitch, "
                                            "bottom \xe2\x86\x95 top = volume; their shape is the effect."),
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
        for (size_t k = 0; k < dragFrom.size() && k < paths.size(); ++k)
        {
            auto& p = paths[k];
            if (p.t.size() < 2) continue;
            p.duration = (double) p.t.back() + 1.0 / 30.0;
            model.setMovePath (dragFrom[k].first, std::move (p));
        }
        paths.clear();
        model.notifyToast ("Recorded the movement: it replays in a loop (stop movement in the shape menu, or Esc stops them all).");
    }
    drag = Drag::None;
    box = {};
    dragFrom.clear();
    grabbedIndex = -1;
    dragSlot = -1;
    updateCursor();
    repaint();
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
        startTimerHz (60);
        updateCursor();
        return;
    }
    if (sampleLabelArea().contains (pos)) { if (! mods.isPopupMenu()) model.toggleSampling(); return; }
    if (bpmArea().contains (pos) && ! mods.isPopupMenu())
    {
        if (model.engineParams().syncToHost && model.isPlaying() && std::abs (model.bpmNow() - model.param ("bpm")) > 0.5f)
            model.notifyToast ("The tempo comes from the host (Sync to host in SETTINGS).");
        drag = Drag::Bpm;
        dragStart = pos;
        bpmFrom = model.param ("bpm");
        startTimerHz (60);
        updateCursor();
        return;
    }

    const int index = shapeAt (pos);
    if (mods.isPopupMenu())
    {
        if (index >= 0) { model.show (index); showShapeMenu (index); }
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
        for (int i : model.selected)
        {
            if (model.shapes[(size_t) i].moving()) model.stopMovement (i);   // grabbing a moving shape stops it
            dragFrom.push_back ({ i, model.positionOf (i) });
        }
        recordingPath = mods.isAltDown();
        if (recordingPath)
        {
            pathStart = Time::getMillisecondCounterHiRes();
            paths.assign (dragFrom.size(), PathData());
            recordPoint();
        }
        updateCursor();
        startTimerHz (60);
        return;
    }

    boxAdds = mods.isShiftDown() || mods.isCommandDown() || mods.isCtrlDown();
    boxBase = boxAdds ? model.selected : std::set<int> {};
    if (! boxAdds) model.clearSelection();
    drag = Drag::Box;
    dragStart = pos;
    box = {};
    startTimerHz (60);
}

void FieldComponent::mouseDrag (const MouseEvent& e)
{
    lastMouse = e.position;
    if (! e.mods.isAnyMouseButtonDown()) { endDrag(); return; }
    const float u = unitPx();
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
        if (! moved && delta.getDistanceFromOrigin() < 2.0f) return;
        moved = true;
        if (axisLock)
        {
            if (axis < 0 && delta.getDistanceFromOrigin() >= 4.0f) axis = std::abs (delta.x) >= std::abs (delta.y) ? 0 : 1;
            if (axis == 0) delta.y = 0;
            else if (axis == 1) delta.x = 0;
            else return;
        }
        float dx = delta.x / std::max (1.0f, (float) getWidth());
        float dy = -delta.y / std::max (1.0f, (float) getHeight());
        // the group moves together and stops at the edges (fixes ORIGINAL.md §6.14)
        for (auto& [index, from] : dragFrom)
        {
            dx = jlimit (-from.x, 1.0f - from.x, dx);
            dy = jlimit (-from.y, 1.0f - from.y, dy);
        }
        std::vector<std::pair<int, Point<float>>> pos;
        for (auto& [index, from] : dragFrom)
            pos.push_back ({ index, { model.snapX (jlimit (0.0f, 1.0f, from.x + dx), pitchStepCents()), from.y + dy } });
        model.moveShapes (pos);
        recordPoint();
    }
    else if (drag == Drag::Box)
    {
        box = Rectangle<float> (dragStart, e.position);
        std::set<int> ids = boxBase;
        const float half = shapePx() * 0.5f;
        for (int i = 0; i < NUM_SHAPES; ++i)
        {
            const auto c = toPx (model.positionOf (i));
            if (box.intersects (Rectangle<float> (c.x - half, c.y - half, 2 * half, 2 * half))) ids.insert (i);
        }
        model.setSelection (ids);
        repaint();
    }
}

void FieldComponent::mouseUp (const MouseEvent&)
{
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
    if (index < 0 || slotAt (e.position) >= 0) return;
    model.resetQuad (index);   // as the original: back to the square, vertex paths stopped
    model.notifyToast (String ("Shape ") + SHAPE_COLOUR_NAMES[index] + ": back to the square (no effects).");
}

void FieldComponent::mouseMove (const MouseEvent& e)
{
    lastMouse = e.position;
    hoverIndex = slotAt (e.position) >= 0 ? -1 : shapeAt (e.position);
    updateCursor();
}

void FieldComponent::showShapeMenu (int index)
{
    const auto& s = model.shapes[(size_t) index];
    PopupMenu m, copy;
    m.addSectionHeader (String ("Shape ") + String (index + 1) + " (" + SHAPE_COLOUR_NAMES[index] + ")");
    m.addItem (1, s.mute ? "unmute" : "mute");
    m.addItem (2, "reverse sound", true, s.reverse);
    m.addItem (3, String::fromUTF8 ("import sound\xe2\x80\xa6"));
    for (int k = 0; k < NUM_SHAPES; ++k)
        if (k != index) copy.addItem (100 + k, String ("shape ") + String (k + 1) + " (" + SHAPE_COLOUR_NAMES[k] + ")", model.bufferSeconds (index) > 0);
    m.addSubMenu ("copy sound to", copy, model.bufferSeconds (index) > 0);
    m.addItem (4, "lock sound (no sampling)", true, s.lock);
    m.addSeparator();
    m.addItem (5, "snap to pitch 0");
    m.addItem (6, "stop movement", s.moving());
    m.addItem (7, "stop vertex paths", s.vertexMoving());
    m.addItem (8, "reset shape");
    m.addItem (9, "random shape");
    m.addSeparator();
    m.addItem (10, "stop all shapes");
    m.addItem (11, "random places");
    SafePointer<FieldComponent> safe (this);
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition(), [safe, index] (int r)
    {
        if (safe == nullptr || r == 0) return;
        auto& md = safe->model;
        const auto& sh = md.shapes[(size_t) index];
        switch (r)
        {
            case 1: md.setMute (index, ! sh.mute); break;
            case 2: md.setReverse (index, ! sh.reverse); break;
            case 3:
            {
                std::set<int> targets = md.selected.count (index) > 0 ? md.selected : std::set<int> { index };
                if (safe->onImport) safe->onImport (targets);
                break;
            }
            case 4: md.setLock (index, ! sh.lock); break;
            case 5: md.snapToPitch0 (index); break;
            case 6: md.stopMovement (index); break;
            case 7: md.stopVertexPaths (index); break;
            case 8: md.resetQuad (index); break;
            case 9: md.randomQuad (index); break;
            case 10: md.stopAllPaths(); md.notifyToast ("Every movement and vertex path stopped."); break;
            case 11: md.randomPlaces(); break;
            default: if (r >= 100 && r < 100 + NUM_SHAPES) md.copySound (index, r - 100); break;
        }
    });
}

String FieldComponent::getTooltip()
{
    if (drag != Drag::None) return {};
    if (lastMouse.x >= 0)
    {
        if (const int k = slotAt (lastMouse); k >= 0)
            return String ("Slot ") + String (k + 1) + ": buffer " + String (k + 1) + " (" + SHAPE_COLOUR_NAMES[k] + ") records "
                 + String (model.beats[(size_t) k]) + " beat" + (model.beats[(size_t) k] == 1 ? "" : "s")
                 + (model.slotOn[(size_t) k] ? "" : " (off)") + ". Drag down: longer. Right-click: on / off";
        if (sampleLabelArea().contains (lastMouse)) return "Sampling on / off (R): records the input round the eight buffers, slot by slot";
        if (bpmArea().contains (lastMouse)) return "Tempo: drag up / down (30 to 300 bpm)";
    }
    if (hoverIndex < 0) return {};
    const int i = hoverIndex;
    const auto& s = model.shapes[(size_t) i];
    const auto pos = model.positionOf (i);
    const auto p = model.engineParams();
    const float gain = ShellEngine::gainFor (pos.y);
    const auto v = ShellEngine::quadValues (model.quadOf (i).data());
    String t;
    t << "Shape " << (i + 1) << " (" << SHAPE_COLOUR_NAMES[i] << ")" << (s.mute ? ", muted" : "") << (s.lock ? ", locked" : "")
      << (s.reverse ? ", reversed" : "") << "\n"
      << "pitch: " << (p.pitchOn ? formatPitch (model.pitchOf (pos.x)) : String ("off")) << "\n"
      << "volume: " << (gain > 0 ? formatDb (Decibels::gainToDecibels (gain)) : formatDb (MIN_DB)) << "\n"
      << "buffer: " << (model.bufferSeconds (i) > 0 ? formatSeconds (model.bufferSeconds (i)) + (model.info[(size_t) i].name.isNotEmpty() ? " (" + model.info[(size_t) i].name + ")" : String())
                                                    : String ("empty")) << "\n"
      << "effects: 1H " << roundToInt (v[0]) << "  1V " << roundToInt (v[1]) << "  2H " << roundToInt (v[2]) << "  2V " << roundToInt (v[3])
      << "  3H " << roundToInt (v[4]) << "  3V " << roundToInt (v[5]) << "  4H " << roundToInt (v[6]);
    return t;
}

} // namespace shell
