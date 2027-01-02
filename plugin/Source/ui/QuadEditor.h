// WireSampler — the window of a shape's points, over the field's top left (where the original had its 200 x 200 edit area, docs/ORIGINAL.md §2.4). A drag from the
// starting point, at the middle of its left edge, pulls a new point out, four at most. Drag a point to move it, back on the starting point to
// remove it, or drag inside to move them all; Ctrl + drag records the movement; the wheel over a point is its volume; double-click a point = remove it,
// anywhere else = remove them all; right-click a point = its menu. SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <JuceHeader.h>
#include "../Model.h"
#include "../ixi/look/IxiUiKit.h"
#include "FieldComponent.h"

namespace shell
{

class QuadEditor : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:

    explicit QuadEditor (Model& m) : model (m)
    {
        setTooltip ("Drag from the starting point, at the left, to pull a point out: a copy of the shape's loop, four at most. Up / down: its pitch, the shape's own on the middle line, up to an octave over and under. "
                    "Across: how late, in beats; the thick line is where the sound ends, and half way to it is half the sound. Mouse wheel over a point: its volume. Drag a point back to the start, or double-click it, to remove it. Drag inside to move them all. "
                    "Hold Ctrl / Cmd and drag to record the movement. Right-click a point: its menu. "
                    "With the shown shape selected, every selected shape changes the same way");
        startTimerHz (15);
    }

    /** The strip at the top that moves the window (inside, a drag moves the points): where its top left corner has to go, in the parent; and back to its own place. */
    static constexpr int BAR = 14;
    std::function<void (juce::Point<int>)> onMove;
    std::function<void()> onPlaceBack;
    juce::String getTooltip() override { return overBar ? "Drag to move this window. Double-click: back to its place" : juce::SettableTooltipClient::getTooltip(); }
    void mouseMove (const juce::MouseEvent& e) override { setOverBar (e.y < BAR); }
    void mouseExit (const juce::MouseEvent&) override { if (! carried) setOverBar (false); }

    /** One colour per vertex (owner), here and for its values in the SHAPE card. None is the red of what moves. */
    static juce::Colour vertexColour (int k)
    {
        static const juce::uint32 c[4] = { 0xffd97706, 0xffdb2777, 0xff0891b2, 0xff8b5cf6 };
        return juce::Colour (c[juce::jlimit (0, 3, k)]);
    }

    float scale() const { return area().getWidth() / EDIT_SIZE; }
    juce::Rectangle<float> area() const
    {
        const auto body = getLocalBounds().withTrimmedTop (BAR).toFloat();
        const float s = std::min (body.getWidth(), body.getHeight()) - 2.0f * (FLASH_SIZE + 2.0f);   // the square of the starting point whole
        return juce::Rectangle<float> (s, s).withCentre (body.getCentre());
    }
    /** The window measures beats (owner). Free: as many whole ones as the sound of the shown shape needs, and grey after its end: nothing is there, as it begins again at once. Beat and Bar: a whole
        repetition, and grey where there is silence until the next one: a point can be there. Mirror: the sound, and the playhead goes back over it. A place across is a part of `places`, so a point
        stays half way when the sound, its region or the tempo changes. */
    struct Ruler { double places = 0, beats = NO_SOUND_BEATS, end = 0, mark = 0.25; int number = 1; };   // end: of the sound; mark: between two of them; number: every how many beats it says which
    Ruler ruler() const
    {
        Ruler r;
        const auto& s = model.shapes[(size_t) model.shown];
        r.end = model.soundBeats (model.shown);
        r.places = Model::windowBeats (s, r.end);
        const double n = r.places > 0 ? r.places : NO_SOUND_BEATS;
        if (inTime (s)) r.end /= std::exp2 (model.pitchOfShape (model.shown) / 12.0);   // as it is heard there: what is left is silence
        const double whole = n > 16.5 ? 4.0 : n > 1.01 ? 1.0 : ShellEngine::stepFor (n);   // bars in a long one, parts of a beat in a short one
        r.beats = whole * std::max (1.0, std::ceil ((n - 0.01) / whole));   // a recording is a sample longer or shorter than its beats
        r.mark = n > 1.01 ? (r.beats > 8.5 ? 1.0 : r.beats > 4.5 ? 0.5 : 0.25) : whole;
        while (r.beats / r.mark > 32.5) r.mark *= 2.0;
        r.number = 1;
        while (r.beats / r.number > 8.5) r.number *= 2;
        return r;
    }
    static bool inTime (const Shape& s) { return s.start != Shape::Start::Free && ! s.mirror; }
    /** Where the points can be: 0..EDIT_SIZE across. */
    juce::Rectangle<float> soundArea() const
    {
        const auto r = ruler();
        const auto a = area();
        return r.places > 0 ? a.withWidth (a.getWidth() * (float) std::min (1.0, r.places / r.beats)) : a;
    }
    juce::Point<float> toPx (float x, float y) const { const auto a = soundArea(); return { a.getX() + x * a.getWidth() / EDIT_SIZE, a.getY() + y * scale() }; }
    juce::Point<float> toEdit (juce::Point<float> p) const { const auto a = soundArea(); return { (p.x - a.getX()) * EDIT_SIZE / a.getWidth(), (p.y - a.getY()) / scale() }; }
    static juce::String beatText (double beats)
    {
        const int quarters = juce::roundToInt (beats * 4.0);
        if (std::abs (beats * 4.0 - quarters) > 0.001) return juce::String (beats, 2);
        static const char* const parts[4] = { "", "1/4", "1/2", "3/4" };
        return quarters % 4 == 0 ? juce::String (quarters / 4) : quarters < 4 ? juce::String (parts[quarters]) : juce::String (beats, 2);
    }
    /** Where the loop is in its pass, a line that goes across the window; < 0: none. */
    float playheadX() const
    {
        const float at = model.isPlaying() && model.heard (model.shown) ? model.passPosOf (model.shown) : -1.0f;
        if (at < 0) return -1.0f;
        const auto a = soundArea();
        return std::floor (a.getX() + a.getWidth() * at);
    }

    static constexpr float FLASH_SIZE = 11.0f;   // half of it, on a point at its whole volume
    /** Point k of the shown shape has just begun to sound: it is a square standing on its corner meanwhile, as on the field (owner). */
    bool flash (int k) const { return juce::Time::getMillisecondCounterHiRes() - flashAt[(size_t) k] < FieldComponent::BLINK_MS; }

    /** The points of the shown shape that have begun to sound. Only round them is painted. True while there may be more. */
    bool lookForStarts (bool showing)
    {
        const int i = model.shown;
        const auto& s = model.shapes[(size_t) i];
        const bool sounding = showing && model.isPlaying() && model.heard (i);
        const auto q = model.pointsOf (i);
        const bool same = std::exchange (flashesOf, i) == i;
        bool any = false;
        for (int k = 0; k <= START; ++k)
        {
            const auto n = (size_t) k;
            const auto starts = model.pointStarts (i, k);
            const bool began = std::exchange (seenStarts[n], starts) != starts;
            if (! same) flashAt[n] = 0;
            if (k != START && ! s.on[n]) continue;
            any = true;
            if (same && began && sounding) flashAt[n] = juce::Time::getMillisecondCounterHiRes();
            const bool on = flash (k);
            if (on != flashing[n]) repaint (juce::Rectangle<float> (2.0f * FLASH_SIZE + 4.0f, 2.0f * FLASH_SIZE + 4.0f).withCentre (k == START ? toPx (START_X, START_Y) : toPx (q[2 * n], q[2 * n + 1])).getSmallestIntegerContainer());
            flashing[n] = on;   // painted twice: when it begins, and when it is over
        }
        return any && sounding;
    }

    /** Is point k of the shown shape being dragged? */
    bool carries (int k) const { return down && dragged && vertex == k; }

    static constexpr int START = Model::START;   // the starting point, for pointAt
    /** The point (0..3) under the pointer, START, or -1. */
    int pointAt (juce::Point<float> px) const
    {
        const auto q = model.pointsOf (model.shown);
        const auto& on = model.shapes[(size_t) model.shown].on;
        int best = -1;
        float bestD = 20.0f * scale();   // the original: < 20 px
        for (int k = 0; k < 4; ++k)
        {
            if (! on[(size_t) k]) continue;
            const float d = toPx (q[(size_t) (2 * k)], q[(size_t) (2 * k + 1)]).getDistanceFrom (px);
            if (d < bestD) { bestD = d; best = k; }
        }
        return toPx (START_X, START_Y).getDistanceFrom (px) < bestD ? START : best;
    }
    /** A point that is let go here goes back into the starting point. */
    static bool atStart (float x, float y) { return std::hypot (x - START_X, y - START_Y) < 10.0f; }

    static float contrast (juce::Colour a, juce::Colour b)   // 1..21, as WCAG counts it
    {
        auto light = [] (juce::Colour c)
        {
            auto part = [] (float v) { return v <= 0.04045f ? v / 12.92f : std::pow ((v + 0.055f) / 1.055f, 2.4f); };
            return 0.2126f * part (c.getFloatRed()) + 0.7152f * part (c.getFloatGreen()) + 0.0722f * part (c.getFloatBlue()) + 0.05f;
        };
        return std::max (light (a), light (b)) / std::min (light (a), light (b));
    }
    /** Black or white, whichever is seen better on this colour, and only as much of it as is needed: a grey of its own got lost on the colours like it. */
    static juce::Colour lineInk (juce::Colour under, float wanted)
    {
        const auto ink = contrast (juce::Colours::black, under) > contrast (juce::Colours::white, under) ? juce::Colours::black : juce::Colours::white;
        float alpha = 0.2f;
        while (alpha < 1.0f && contrast (under.overlaidWith (ink.withAlpha (alpha)), under) < wanted) alpha += 0.05f;
        return ink.withAlpha (std::min (1.0f, alpha));
    }
    /** What is under the window's lines: the field's colour, with what its image adds. */
    juce::Colour under() const
    {
        const auto& im = model.bgImage;
        const float mix = im.valid() ? im.amount * im.cover * 0.45f : 0.0f;   // the window lets this much through
        return model.background.interpolatedWith (juce::Colour::greyLevel (im.brightness), mix).withAlpha (1.0f);
    }

    /** What is written by point k: its number; with its volume when it is not the whole, and while it is dragged, what its place means instead. */
    juce::String labelOf (int k) const
    {
        const float vol = model.shapes[(size_t) model.shown].pointVolume[(size_t) k], gain = ShellEngine::gainFor (vol);
        return juce::String (k + 1) + (carries (k) ? "  " + model.copyText (model.shown, k) : vol >= 0.999f ? juce::String() : "  " + formatDb (gain > 0 ? juce::Decibels::gainToDecibels (gain) : MIN_DB));
    }
    static float labelWidth (const juce::String& text) { return std::ceil (juce::GlyphArrangement::getStringWidth (ixi::ui::mono (11.0f), text)) + 8.0f; }
    /** On the side of the middle, and inside the window. */
    juce::Rectangle<float> labelArea (int k) const
    {
        const auto q = model.pointsOf (model.shown);
        const auto p = toPx (q[(size_t) (2 * k)], q[(size_t) (2 * k + 1)]);
        const float w = labelWidth (labelOf (k));
        const float x = p.x > area().getCentreX() ? p.x - 9.0f - w : p.x + 9.0f;
        return { juce::jlimit (3.0f, std::max (3.0f, (float) getWidth() - w - 3.0f), x), p.y < area().getCentreY() ? p.y + 5.0f : p.y - 19.0f, w, 14.0f };
    }
    /** On a light plate, as the labels of the field's axes: whatever is under it (the shape's colour, other shapes, an image) it can be read. */
    static void label (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& text, juce::Colour ink = juce::Colour (0xff475569))
    {
        g.setColour (juce::Colours::white.withAlpha (0.9f));
        g.fillRoundedRectangle (r, 3.0f);
        g.setColour (ink);
        g.setFont (ixi::ui::mono (11.0f));
        g.drawText (text, r, juce::Justification::centred, false);
    }

    void paint (juce::Graphics& g) override
    {
        using namespace ixi::ui;
        const auto a = area();
        // see-through (owner): the shapes that pass under it are seen, in the field's own colour so that a dark one works too
        const bool dark = model.isFieldDark();
        g.fillAll (model.background.withAlpha (0.55f));
        g.setColour (dark ? juce::Colour (0xff6b7280) : slate300);
        g.drawRect (getLocalBounds(), 1);
        g.setColour (overBar ? muted : dark ? juce::Colour (0xff9ca3af) : slate400);   // the grip, as the cards'
        g.fillRoundedRectangle ((float) getWidth() * 0.5f - 12.0f, 6.0f, 24.0f, 3.0f, 1.5f);
        const int i = model.shown;
        const auto q = model.pointsOf (i);
        const float alpha = model.heard (i) ? 1.0f : 0.4f;
        {
            // what the places mean: the line of the shape's own pitch, the beats, and where the sound ends
            const auto r = ruler();
            g.setColour (lineInk (under(), model.bgImage.valid() ? 3.0f : 2.1f));   // an image is not the same everywhere
            g.fillRect (a.getX(), std::floor (a.getCentreY()), a.getWidth(), 1.0f);   // on a whole pixel, or it is two rows of half the strength
            const double whole = r.beats > 1.01 ? 1.0 : r.mark;
            for (int k = 0; k * r.mark < r.beats + 1.0e-6; ++k)
            {
                const double at = k * r.mark;
                const auto on = [at] (double every) { return std::abs (at / every - std::round (at / every)) < 1.0e-6; };
                const float h = on (whole) ? 10.0f : on (0.5 * whole) ? 6.0f : 3.0f;
                const float x = std::floor (a.getX() + a.getWidth() * (float) (at / r.beats));
                g.fillRect (x, a.getCentreY() - h, 1.0f, 2.0f * h);
            }
            if (r.end > 0)
            {
                const auto ink = lineInk (under(), 2.1f);
                const float end = std::floor (a.getX() + a.getWidth() * (float) std::min (1.0, r.end / r.beats));
                if (end < a.getRight() - 2.0f)   // only when it ends before the last beat (owner): else the window is the sound
                {
                    g.setColour (ink.withMultipliedAlpha (0.45f));
                    g.fillRect (juce::Rectangle<float> (end, (float) BAR, (float) getWidth() - 1.0f - end, (float) getHeight() - 1.0f - BAR));
                    g.setColour (ink);
                    g.fillRect (juce::Rectangle<float> (end, (float) BAR, 2.0f, (float) getHeight() - 1.0f - BAR));
                }
            }
            g.setColour (lineInk (under(), 4.5f));   // to be read
            g.setFont (mono (10.0f));
            const double each = r.beats > 1.01 ? (double) r.number : r.beats;
            for (int k = 0; k * each < r.beats + 1.0e-6; ++k)
            {
                const double at = k * each;
                const float x = a.getX() + a.getWidth() * (float) (at / r.beats);
                const auto text = beatText (at);
                const float half = 5.0f + 3.0f * (float) text.length();   // the last one, clear of the line of the end
                g.drawText (text, juce::Rectangle<float> (40.0f, 10.0f).withCentre ({ juce::jlimit (half, a.getRight() - half, x), (float) getHeight() - 8.0f }), juce::Justification::centred);
            }
            if (const float x = shownPlayhead; x >= 0)   // where followSound has put it, not where the loop is now: what is painted here can be another part of the window, and the line would stay behind
            {
                g.setColour (juce::Colour (0xffe11d48));   // as the line under the shape
                g.fillRect (juce::Rectangle<float> (x, (float) BAR, 1.0f, (float) getHeight() - 1.0f - BAR));
            }
        }
        const auto& s = model.shapes[(size_t) i];
        const auto colour = shapeColourOn (i, dark).withAlpha (alpha);
        drawShape (g, soundArea(), q, s.on, colour, 1.5f, s.fill.withMultipliedAlpha (alpha), false);
        // the starting point; a plus while another point can come out of it
        const auto from = toPx (START_X, START_Y);
        g.setColour (colour);
        auto diamond = [&g] (juce::Point<float> p, float half)   // it has just begun to sound
        {
            juce::Path square;
            square.addQuadrilateral (p.x, p.y - half, p.x + half, p.y, p.x, p.y + half, p.x - half, p.y);
            g.fillPath (square);
        };
        if (flash (START)) diamond (from, FLASH_SIZE + 1.0f);
        else g.fillEllipse (from.x - 7.0f, from.y - 7.0f, 14.0f, 14.0f);
        if (s.freePoint() >= 0)
        {
            g.setColour (colour.getPerceivedBrightness() > 0.6f ? juce::Colours::black : juce::Colours::white);
            g.fillRect (from.x - 4.0f, from.y - 0.75f, 8.0f, 1.5f);
            g.fillRect (from.x - 0.75f, from.y - 4.0f, 1.5f, 8.0f);
        }
        for (int k = 0; k < 4; ++k)
        {
            if (! s.on[(size_t) k]) continue;
            const auto p = toPx (q[(size_t) (2 * k)], q[(size_t) (2 * k + 1)]);
            const bool moving = model.shapes[(size_t) i].vertexPaths[(size_t) k].valid();
            g.setColour (vertexColour (k));
            const float vol = s.pointVolume[(size_t) k], rad = 2.5f + 3.5f * vol;   // its volume
            if (flash (k)) diamond (p, FLASH_SIZE - 6.0f + rad);
            else g.fillEllipse (p.x - rad, p.y - rad, 2.0f * rad, 2.0f * rad);
            if (moving)   // it replays a movement: a red ring
            {
                g.setColour (juce::Colour (0xffdc2626));
                g.drawEllipse (p.x - 8.5f, p.y - 8.5f, 17.0f, 17.0f, 1.5f);
            }
        }
        // over every point, and the one that is dragged over the rest
        for (int k = 0; k < 4; ++k) if (s.on[(size_t) k] && ! carries (k)) label (g, labelArea (k), labelOf (k));
        for (int k = 0; k < 4; ++k) if (s.on[(size_t) k] && carries (k)) label (g, labelArea (k), labelOf (k));
        if (recording)
        {
            const auto text = juce::String::fromUTF8 ("\xe2\x97\x8f rec");
            label (g, a.reduced (4).removeFromTop (14).removeFromRight (labelWidth (text)), text, juce::Colour (0xffb91c1c));
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        carried = false;
        if (e.y < BAR)
        {
            carried = e.mods.isLeftButtonDown() && ! e.mods.isPopupMenu();
            carriedFrom = getPosition();
            carriedBy = e.getPosition();
            return;
        }
        const int i = model.shown;
        const int v = pointAt (e.position);
        if (e.mods.isPopupMenu())
        {
            if (v < 0 || v == START) return;
            juce::PopupMenu m;
            m.setLookAndFeel (&getLookAndFeel());   // or it takes JUCE's own dark colours
            m.addSectionHeader ("Point " + juce::String (v + 1));
            const auto& sh = model.shapes[(size_t) i];
            m.addItem (1, "remove");
            m.addItem (4, "full volume", sh.pointVolume[(size_t) v] < 0.999f);
            m.addItem (3, "start movement", ! sh.vertexPaths[(size_t) v].valid() && sh.stoppedVertexPaths[(size_t) v].valid());
            m.addItem (2, "stop movement", sh.vertexPaths[(size_t) v].valid());
            juce::Component::SafePointer<QuadEditor> safe (this);
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(), [safe, v] (int r)
            {
                if (safe == nullptr) return;
                for (int k : safe->model.cardTargets())   // every selected shape (the window is disabled with none)
                {
                    if (r == 1) safe->model.removePoint (k, v);
                    if (r == 2) safe->model.stopVertexPath (k, v);
                    if (r == 3) safe->model.startVertexPath (k, v);
                    if (r == 4) safe->model.setPointVolume (k, v, 1.0f);
                }
            });
            return;
        }
        if (v == START && model.shapes[(size_t) i].freePoint() < 0) { model.notifyToast ("Four points at most."); return; }
        // the drag moves the same point (or all of them) by the same amount in every selected shape, as a group drag
        // on the field, or pulls a new one out in each; dragging a point stops its recorded movement, a click does not
        down = true;
        adding = v == START;
        vertex = adding ? model.shapes[(size_t) i].freePoint() : v;
        dragged = false;
        start = e.position;
        bool moves = false;
        for (int k : model.cardTargets())
            for (int n = 0; n < 4; ++n)
                moves = moves || (! adding && (vertex < 0 || n == vertex) && model.shapes[(size_t) k].vertexPaths[(size_t) n].valid());
        recording = e.mods.isCommandDown() || e.mods.isCtrlDown();   // Ctrl + drag
        clickOrDrag.press (e, moves && ! recording);
        pressed = model.pointsOf (i);
        grab (recording);
        if (recording)
        {
            recStart = juce::Time::getMillisecondCounterHiRes();
            if (adding) for (auto& t : targets) if (t.point >= 0) model.movePoint (t.shape, t.point, START_X, START_Y);
            record();
        }
        startTimerHz (60);
    }

    void grab (bool stop)
    {
        targets.clear();
        for (int k : model.cardTargets())
        {
            const auto& sh = model.shapes[(size_t) k];
            const auto were = sh.on;
            const int point = vertex < 0 ? -1 : adding ? sh.freePoint() : sh.on[(size_t) vertex] ? vertex : -1;
            std::array<bool, 4> moved {};
            for (int n = 0; n < 4; ++n)
                moved[(size_t) n] = stop && ! adding && (vertex < 0 || n == vertex) && model.shapes[(size_t) k].vertexPaths[(size_t) n].valid();
            for (int n = 0; n < 4; ++n) if (moved[(size_t) n]) model.stopVertexPath (k, n);
            targets.push_back ({ k, point, model.shapes[(size_t) k].quad, model.pointsOf (k), were, {}, moved });
        }
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (carried)
        {
            // so that the place it was taken by is under the pointer again (not e.getMouseDownPosition(): JUCE gives it in the coordinates of the window as it has moved)
            if (onMove != nullptr) onMove (getPosition() + e.getPosition() - carriedBy);
            return;
        }
        if (! down || (! dragged && ! clickOrDrag.isDrag (e))) return;
        if (! dragged && ! recording)
        {
            // from where they are now; the point under the pointer from where it was pressed, so that it comes to the pointer
            grab (true);
            for (auto& t : targets)
                if (vertex >= 0 && ! adding && t.shape == model.shown)
                    for (int n = 2 * vertex; n < 2 * vertex + 2; ++n) t.seen[(size_t) n] = pressed[(size_t) n];
        }
        dragged = true;
        const auto d = toEdit (e.position) - toEdit (start);
        for (const auto& t : targets)
        {
            const auto& from = t.seen;
            if (vertex >= 0)
            {
                if (t.point < 0) continue;
                const float x = adding ? START_X : from[(size_t) (2 * t.point)], y = adding ? START_Y : from[(size_t) (2 * t.point + 1)];
                model.movePoint (t.shape, t.point, x + d.x, y + d.y, ! recording);   // a movement is recorded as it is made, and heard on the beats
                continue;
            }
            // all of them: they stop as soon as one would leave the square (as the original)
            auto q = from;
            float dx = d.x, dy = d.y;
            for (int k = 0; k < 4; ++k)
            {
                if (! t.on[(size_t) k]) continue;
                dx = juce::jlimit (-from[(size_t) (2 * k)], EDIT_SIZE - from[(size_t) (2 * k)], dx);
                dy = juce::jlimit (-from[(size_t) (2 * k + 1)], EDIT_SIZE - from[(size_t) (2 * k + 1)], dy);
            }
            const double beats = recording ? 0.0 : model.windowBeats (t.shape);
            for (int k = 0; k < 4; ++k) if (t.on[(size_t) k]) { q[(size_t) (2 * k)] = ShellEngine::snapAcross (q[(size_t) (2 * k)] + dx, beats); q[(size_t) (2 * k + 1)] += dy; }
            model.setPoints (t.shape, Model::turned (q, -model.rotationOf (t.shape)), t.on);
        }
        record();
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (std::exchange (carried, false)) { setOverBar (e.y < BAR && contains (e.getPosition())); return; }
        if (! std::exchange (down, false)) return;   // the menu, a fifth point, or Esc has cancelled it
        if (recording && ! dragged) { cancelDrag(); startTimerHz (15); return; }   // Ctrl + click: nothing to record
        if (recording)
        {
            record();
            recording = false;
            for (auto& t : targets)
                for (int k = 0; k < 4; ++k)
                {
                    if (vertex >= 0 ? k != t.point : ! t.on[(size_t) k]) continue;
                    auto& p = t.paths[(size_t) k];
                    if (p.t.size() < 2) continue;
                    p.duration = (double) p.t.back() + 1.0 / 30.0;
                    model.setVertexPath (t.shape, k, std::move (p));
                }
            model.notifyToast (vertex >= 0 ? "Recorded point " + juce::String (vertex + 1) + ": it replays in a loop."
                                           : juce::String ("Recorded the points' movement: it replays in a loop."));
        }
        else if (dragged && vertex >= 0)
        {
            const bool onStart = toPx (START_X, START_Y).getDistanceFrom (e.position) < 10.0f;   // the pointer too: the point goes from one place of the beat to the next
            for (auto& t : targets)   // let go on the starting point: it goes back into it
            {
                if (t.point < 0) continue;
                const auto q = model.pointsOf (t.shape);
                if (onStart || atStart (q[(size_t) (2 * t.point)], q[(size_t) (2 * t.point + 1)])) model.removePoint (t.shape, t.point);
            }
        }
        vertex = -1;
        adding = false;
        targets.clear();
        startTimerHz (15);
        repaint();   // its values go
    }

    /** Esc: cancels the drag, everything back as it was (a movement being recorded is dropped). True if there was one. */
    bool cancelDrag()
    {
        if (std::exchange (carried, false)) { if (onMove != nullptr) onMove (carriedFrom); return true; }
        if (targets.empty()) return false;
        down = false;
        const auto were = std::move (targets);
        targets.clear();
        recording = false;
        vertex = -1;
        const bool added = std::exchange (adding, false);
        for (const auto& t : were)
        {
            if (! dragged && ! added && t.moved == std::array<bool, 4> {}) continue;   // nothing was touched
            model.setPoints (t.shape, t.from, t.on);
            for (int k = 0; k < 4; ++k) if (t.moved[(size_t) k]) model.startVertexPath (t.shape, k);
        }
        repaint();
        return true;
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (e.y < BAR) { if (onPlaceBack != nullptr) onPlaceBack(); return; }
        const int v = pointAt (e.position);
        if (v == START) return;
        for (int k : model.cardTargets())
            if (v >= 0) model.removePoint (k, v);
            else model.removePoints (k);
    }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        // as over a shape of the field; Shift: finer
        const int v = pointAt (e.position);
        const float d = (w.isReversed ? -w.deltaY : w.deltaY) * (e.mods.isShiftDown() ? 0.05f : 0.25f);
        if (v < 0 || v == START || std::abs (d) < 1.0e-6f) return;
        for (int k : model.cardTargets())
            if (const auto& s = model.shapes[(size_t) k]; s.on[(size_t) v]) model.setPointVolume (k, v, s.pointVolume[(size_t) v] + d);
    }

    float paintedPlayhead() const { return shownPlayhead; }   // for the tests
    /** What followSound does. */
    bool moveRuler()
    {
        const auto r = ruler();
        const double now = r.places * 1000.0 + r.end;
        if (std::abs (now - std::exchange (shownBeats, now)) > 1.0e-2) repaint();   // another measure, or the sound ends in another place
        const float x = playheadX(), was = shownPlayhead;
        if (std::abs (x - was) > 0.5f)
        {
            shownPlayhead = x;
            for (const float at : { x, was }) if (at >= 0) repaint ((int) at, BAR, 2, getHeight() - BAR);
        }
        return x >= 0;
    }

private:
    void setOverBar (bool over)
    {
        if (over == overBar) return;
        overBar = over;
        setMouseCursor (over ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }

    void timerCallback() override
    {
        // the quad repaints when the model changes; here the recording, and the vertices that move by themselves
        if (recording) record();
        const bool moving = isShowing() && model.shapes[(size_t) model.shown].vertexMoving();
        const bool flashes = lookForStarts (isShowing());
        if (moving) repaint();
        const bool runs = followSound();
        const int ms = 1000 / (moving || ! targets.empty() ? 60 : flashes || runs ? 30 : 15);
        if (getTimerInterval() != ms) startTimer (ms);
    }

    /** The ruler when the sound or the tempo has changed, and the playhead: only the two places where it was and is. True while it runs. */
    bool followSound() { return isShowing() && moveRuler(); }

    void record()
    {
        if (! recording) return;
        const float t = (float) ((juce::Time::getMillisecondCounterHiRes() - recStart) / 1000.0);
        for (auto& tg : targets)
        {
            const auto q = model.shapes[(size_t) tg.shape].quad;
            for (int k = 0; k < 4; ++k)
            {
                auto& p = tg.paths[(size_t) k];
                if (! p.t.empty() && t - p.t.back() < 0.005f) continue;
                p.t.push_back (t);
                p.x.push_back (q[(size_t) (2 * k)]);
                p.y.push_back (q[(size_t) (2 * k + 1)]);
            }
        }
    }

    Model& model;
    int vertex = -1;
    bool overBar = false, carried = false;   // the strip that moves the window: the pointer is over it, dragged by it
    juce::Point<int> carriedFrom, carriedBy;   // its place when it was taken, and where in it
    bool down = false;      // pressed on something that can be dragged
    bool adding = false;    // `vertex` is a new point, pulled out of the starting point
    // point: the one that the drag moves in this shape (-1: all of them, or it has none like it); from, on: its points before; seen: where they were in the window; moved: the ones that were moving
    struct Target { int shape, point; std::array<float, 8> from, seen; std::array<bool, 4> on; std::array<PathData, 4> paths; std::array<bool, 4> moved; };
    std::vector<Target> targets;   // the shapes a drag moves: the shown one, or every selected one if it is selected
    juce::Point<float> start;
    ClickOrDrag clickOrDrag;
    std::array<float, 8> pressed {};   // the shown shape's quad when the button went down
    bool dragged = false;   // more than a click
    float shownPlayhead = -1.0f;   // where it was painted last
    double shownBeats = 0;
    bool recording = false;
    double recStart = 0;
    int flashesOf = -1;
    std::array<juce::uint32, 5> seenStarts {};   // the four, and START: the loop itself
    std::array<double, 5> flashAt {};
    std::array<bool, 5> flashing {};
};

} // namespace shell
