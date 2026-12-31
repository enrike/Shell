// Shell — the quad editor, a window over the field's top left (the original's 200 x 200 edit area, docs/ORIGINAL.md §2.4): the shown
// shape's quad in large, the vertex numbers, the tail. Drag a vertex (near it) to move it, drag inside to move the
// four (it stops when a vertex would leave the square), M + drag records the movement, double-click = the square,
// right-click a vertex = Reset / Stop. SPDX-License-Identifier: GPL-3.0-or-later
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
    std::function<bool()> recordKeyDown = recordMovementKeyDown;   // M held: a drag records the movement (tests replace it)

    explicit QuadEditor (Model& m) : model (m)
    {
        setTooltip ("Drag a vertex (or inside, to move the four): pulled in from its corner, each vertex sets an effect. "
                    "Hold M and drag to record the movement. Double-click: the square. Right-click a vertex: reset / stop. "
                    "With the shown shape selected, every selected shape changes the same way");
        startTimerHz (15);
    }

    /** The base text and, for the shown shape's effect, what each of the eight values does. */
    juce::String getTooltip() override
    {
        return juce::SettableTooltipClient::getTooltip() + "\n" + mappingText (model.shapes[(size_t) model.shown].effect);
    }
    static juce::String mappingText (int effect)
    {
        static const char* ids[8] = { "1H", "1V", "2H", "2V", "3H", "3V", "4H", "4V" };
        const int e = juce::jlimit (0, kNumEffects - 1, effect);
        if (e == (int) EffectMode::Copies)
            return "Copies: each vertex is a copy of the loop. Away from its corner: louder. Across: how late, 0 at the left to 2 beats. Up / down: its pitch, the middle line = the shape's, up to an octave over and under";
        juce::String t (kEffectNames[e]);
        t << ":";
        for (int k = 0; k < 8; ++k) t << (k == 0 ? " " : ", ") << ids[k] << " " << kEffectParamNames[e][k];
        return t;
    }

    /** One colour per vertex (owner), here and for its values in the SHAPE card. None is the red of what moves. */
    static juce::Colour vertexColour (int k)
    {
        static const juce::uint32 c[4] = { 0xffd97706, 0xffdb2777, 0xff0891b2, 0xff8b5cf6 };
        return juce::Colour (c[juce::jlimit (0, 3, k)]);
    }

    float scale() const { return area().getWidth() / EDIT_SIZE; }
    juce::Rectangle<float> area() const
    {
        const float s = (float) std::min (getWidth(), getHeight()) - 16.0f;
        return juce::Rectangle<float> (s, s).withCentre (getLocalBounds().toFloat().getCentre());
    }
    juce::Point<float> toPx (float x, float y) const { const auto a = area(); return { a.getX() + x * scale(), a.getY() + y * scale() }; }
    juce::Point<float> toEdit (juce::Point<float> p) const { const auto a = area(); return { (p.x - a.getX()) / scale(), (p.y - a.getY()) / scale() }; }

    int vertexAt (juce::Point<float> px) const
    {
        const auto q = model.quadOf (model.shown);
        int best = -1;
        float bestD = 20.0f * scale();   // the original: < 20 px
        for (int k = 0; k < 4; ++k)
        {
            const float d = toPx (q[(size_t) (2 * k)], q[(size_t) (2 * k + 1)]).getDistanceFrom (px);
            if (d < bestD) { bestD = d; best = k; }
        }
        return best;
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
        const int i = model.shown;
        const auto q = model.quadOf (i);
        const float alpha = model.heard (i) ? 1.0f : 0.4f;
        if (model.shapes[(size_t) i].effect == (int) EffectMode::Copies)
        {
            // what the places mean: the line of the shape's own pitch, and the beats
            g.setColour ((dark ? juce::Colour (0xff6b7280) : slate400).withAlpha (0.7f));
            g.fillRect (a.getX(), a.getCentreY() - 0.5f, a.getWidth(), 1.0f);
            for (int k = 0; k <= 8; ++k)
            {
                const float h = k % 4 == 0 ? 10.0f : k % 2 == 0 ? 6.0f : 3.0f;
                g.fillRect (a.getX() + a.getWidth() * (float) k / 8.0f - 0.5f, a.getCentreY() - h, 1.0f, 2.0f * h);
            }
        }
        drawShape (g, a, q, shapeColourOn (i, dark).withAlpha (alpha), 1.5f, model.shapes[(size_t) i].fill.withMultipliedAlpha (alpha));
        g.setFont (mono (11.0f));
        for (int k = 0; k < 4; ++k)
        {
            const auto p = toPx (q[(size_t) (2 * k)], q[(size_t) (2 * k + 1)]);
            const bool moving = model.shapes[(size_t) i].vertexPaths[(size_t) k].valid();
            g.setColour (vertexColour (k));
            g.fillEllipse (p.x - 6.0f, p.y - 6.0f, 12.0f, 12.0f);
            if (moving)   // it replays a movement: a red ring
            {
                g.setColour (juce::Colour (0xffdc2626));
                g.drawEllipse (p.x - 8.5f, p.y - 8.5f, 17.0f, 17.0f, 1.5f);
                g.setColour (vertexColour (k));
            }
            // the number inside the quad, next to its vertex (as the original)
            const float dx = (k == 0 || k == 3) ? 11.0f : -21.0f, dy = (k == 0 || k == 1) ? 10.0f : -20.0f;
            g.drawText (juce::String (k + 1), juce::Rectangle<float> (p.x + dx, p.y + dy, 10, 10), juce::Justification::centred);
        }
        if (recording)
        {
            g.setColour (juce::Colour (0xffdc2626));
            g.drawText (juce::String::fromUTF8 ("\xe2\x97\x8f rec"), a.reduced (4).removeFromBottom (12), juce::Justification::bottomRight);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const int i = model.shown;
        const int v = vertexAt (e.position);
        if (e.mods.isPopupMenu())
        {
            if (v < 0) return;
            juce::PopupMenu m;
            m.setLookAndFeel (&getLookAndFeel());   // or it takes JUCE's own dark colours
            m.addSectionHeader ("Vertex " + juce::String (v + 1));
            m.addItem (1, "reset");
            const auto& sh = model.shapes[(size_t) i];
            m.addItem (3, "start movement", ! sh.vertexPaths[(size_t) v].valid() && sh.stoppedVertexPaths[(size_t) v].valid());
            m.addItem (2, "stop movement", sh.vertexPaths[(size_t) v].valid());
            juce::Component::SafePointer<QuadEditor> safe (this);
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(), [safe, i, v] (int r)
            {
                if (safe == nullptr) return;
                for (int k : safe->model.cardTargets())   // every selected shape (the square is disabled with none)
                {
                    if (r == 1) safe->model.resetVertex (k, v);
                    if (r == 2) safe->model.stopVertexPath (k, v);
                    if (r == 3) safe->model.startVertexPath (k, v);
                }
            });
            return;
        }
        vertex = v;
        // the drag moves the same vertex (or the four) by the same amount in every selected shape, as a group drag
        // on the field; dragging a vertex (or the quad) stops its recorded movement, a click does not
        dragged = false;
        start = e.position;
        bool moves = false;
        for (int k : model.cardTargets())
            for (int n = 0; n < 4; ++n)
                moves = moves || ((vertex < 0 || n == vertex) && model.shapes[(size_t) k].vertexPaths[(size_t) n].valid());
        recording = recordKeyDown != nullptr && recordKeyDown();   // M + drag
        clickOrDrag.press (e, moves && ! recording);
        pressed = model.quadOf (i);
        grab (recording);
        if (recording)
        {
            recStart = juce::Time::getMillisecondCounterHiRes();
            record();
        }
        startTimerHz (60);
    }

    void grab (bool stop)
    {
        targets.clear();
        for (int k : model.cardTargets())
        {
            std::array<bool, 4> moved {};
            for (int n = 0; n < 4; ++n)
                moved[(size_t) n] = stop && (vertex < 0 || n == vertex) && model.shapes[(size_t) k].vertexPaths[(size_t) n].valid();
            if (stop && vertex >= 0) model.stopVertexPath (k, vertex);
            else if (stop) model.stopVertexPaths (k);
            targets.push_back ({ k, model.shapes[(size_t) k].quad, {}, moved });
        }
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! dragged && ! clickOrDrag.isDrag (e)) return;
        if (! dragged && ! recording)
        {
            // from where they are now; the vertex under the pointer from where it was pressed, so that it comes to the pointer
            grab (true);
            for (auto& t : targets)
                if (vertex >= 0 && t.shape == model.shown)
                    for (int n = 2 * vertex; n < 2 * vertex + 2; ++n) t.from[(size_t) n] = pressed[(size_t) n];
        }
        dragged = true;
        const auto d = (e.position - start) / scale();
        for (const auto& t : targets)
        {
            const auto& from = t.from;
            auto q = from;
            if (vertex >= 0)
            {
                q[(size_t) (2 * vertex)] = juce::jlimit (0.0f, EDIT_SIZE, from[(size_t) (2 * vertex)] + d.x);
                q[(size_t) (2 * vertex + 1)] = juce::jlimit (0.0f, EDIT_SIZE, from[(size_t) (2 * vertex + 1)] + d.y);
            }
            else
            {
                // the whole quad: it stops as soon as a vertex would leave the square (as the original)
                float dx = d.x, dy = d.y;
                for (int k = 0; k < 4; ++k)
                {
                    dx = juce::jlimit (-from[(size_t) (2 * k)], EDIT_SIZE - from[(size_t) (2 * k)], dx);
                    dy = juce::jlimit (-from[(size_t) (2 * k + 1)], EDIT_SIZE - from[(size_t) (2 * k + 1)], dy);
                }
                for (int k = 0; k < 4; ++k) { q[(size_t) (2 * k)] += dx; q[(size_t) (2 * k + 1)] += dy; }
            }
            model.setQuad (t.shape, q);
        }
        record();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (recording && ! dragged) { cancelDrag(); startTimerHz (15); return; }   // M + click: nothing to record
        if (recording)
        {
            record();
            recording = false;
            for (auto& t : targets)
                for (int k = 0; k < 4; ++k)
                {
                    if (vertex >= 0 && k != vertex) continue;
                    auto& p = t.paths[(size_t) k];
                    if (p.t.size() < 2) continue;
                    p.duration = (double) p.t.back() + 1.0 / 30.0;
                    model.setVertexPath (t.shape, k, std::move (p));
                }
            model.notifyToast (vertex >= 0 ? "Recorded vertex " + juce::String (vertex + 1) + ": it replays in a loop."
                                           : juce::String ("Recorded the quad's movement: it replays in a loop."));
        }
        vertex = -1;
        targets.clear();
        startTimerHz (15);
    }

    /** Esc: cancels the drag, everything back as it was (a movement being recorded is dropped). True if there was one. */
    bool cancelDrag()
    {
        if (targets.empty()) return false;
        const auto were = std::move (targets);
        targets.clear();
        recording = false;
        vertex = -1;
        for (const auto& t : were)
        {
            if (! dragged && t.moved == std::array<bool, 4> {}) continue;   // nothing was touched
            model.setQuad (t.shape, t.from);
            for (int k = 0; k < 4; ++k) if (t.moved[(size_t) k]) model.startVertexPath (t.shape, k);
        }
        repaint();
        return true;
    }

    void mouseDoubleClick (const juce::MouseEvent&) override { for (int k : model.cardTargets()) model.resetQuad (k); }

private:
    void timerCallback() override
    {
        // the quad repaints when the model changes (setQuad); here the recording, and the vertices that move by themselves
        if (recording) record();
        const bool moving = isShowing() && model.shapes[(size_t) model.shown].vertexMoving();
        if (moving) repaint();
        const int ms = 1000 / (moving || ! targets.empty() ? 60 : 15);
        if (getTimerInterval() != ms) startTimer (ms);
    }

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
    struct Target { int shape; std::array<float, 8> from; std::array<PathData, 4> paths; std::array<bool, 4> moved; };   // moved: the vertices that were moving
    std::vector<Target> targets;   // the shapes a drag moves: the shown one, or every selected one if it is selected
    juce::Point<float> start;
    ClickOrDrag clickOrDrag;
    std::array<float, 8> pressed {};   // the shown shape's quad when the button went down
    bool dragged = false;   // more than a click
    bool recording = false;
    double recStart = 0;
};

} // namespace shell
