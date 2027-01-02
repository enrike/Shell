// WireSampler — the field: background, guides (pitch lines), the sequence bar (as the original), the eight shapes,
// selection and the mouse (docs/DESIGN.md §2, §5). The whole field is the stage: positions are normalised and sizes
// are in height units (the field is FIELD_H units high, the original's 600 px stage).
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <JuceHeader.h>
#include "../Model.h"
#include "ClickOrDrag.h"
#include "HeldKeys.h"

namespace shell
{

class FieldComponent : public juce::Component,
                       public juce::TooltipClient,
                       private Model::Listener,
                       private juce::Timer
{
public:
    explicit FieldComponent (Model&);
    ~FieldComponent() override;

    void invalidateGuides() { guides = {}; repaint(); }
    std::function<void (std::set<int>)> onImport;        // "import sound" in the shape menu

    // geometry (also used by the tests)
    float unitPx() const { return (float) std::max (1, getHeight()) / FIELD_H; }   // pixels per unit
    /** A shape's size on the field: its volume (shapeScaleFor). */
    float shapePx (int index) const { return std::max (8.0f, SHAPE_UNITS * unitPx() * shapeScaleFor (model.volumeOf (index))); }
    /** Where the centres of the shapes can be: a little inside the field, so that not more than a quarter of a shape goes out of it (the biggest;
        turned, its corners a little more). Pan and pitch have their whole range in it. */
    juce::Rectangle<float> stage() const
    {
        const float in = std::max (2.0f, 0.25f * SHAPE_UNITS * unitPx() * shapeScaleFor (1.0f));
        return { in, in, std::max (1.0f, (float) getWidth() - 2 * in), std::max (1.0f, (float) getHeight() - 2 * in) };
    }
    juce::Point<float> toPx (juce::Point<float> n) const { const auto s = stage(); return { s.getX() + n.x * s.getWidth(), s.getY() + (1.0f - n.y) * s.getHeight() }; }
    juce::Point<float> toNorm (juce::Point<float> px) const;
    int shapeAt (juce::Point<float> px) const;              // index, -1 = none (the top one)
    int pitchStepCents() const;
    float playheadY (juce::Rectangle<float> shape, float height) const;   // the middle of the line of a shape with those bounds

    // Edit Paths: the movement of the selected shapes, with points to drag
    struct PathPoint { int shape = -1, handle = -1; bool operator== (const PathPoint& o) const { return shape == o.shape && handle == o.handle; } };
    const std::vector<int>& pathHandles (int shape) const;    // points of its path
    PathPoint pathPointAt (juce::Point<float> px) const;      // shape -1 = none

    // the sequence bar (as the original: sample ->, 120 bpm, eight slots dragged between y 35 and 140)
    float barLeft() const;                                  // px
    juce::Rectangle<float> sampleLabelArea() const;
    juce::Rectangle<float> bpmArea() const;
    juce::Rectangle<float> unitArea (bool bar) const;   // "beat" / "bar"
    juce::Rectangle<float> slotArea (int slot) const;       // the square where it is now
    int slotAt (juce::Point<float> px) const;               // -1 = none (also while the bar is hidden)
    bool barVisible() const { return model.sequenceVisible; }
    static int beatsForY (float yUnits);                    // y of a square's top (units) -> beats
    static float yForBeats (int beats);
    /** What changes by itself from one frame to the next (the rest of the field is not drawn again). */
    juce::RectangleList<int> movingParts() const;
    juce::Rectangle<float> pulseArea() const;               // the metronome's dot, after "120 bpm"
    static float pulseAt (double beat, float bpm);          // how lit it is: 1 on the beat, then it fades
    static int scopeStart (const float* points, int n);     // where the oscilloscope's line begins
    static float fallAt (float slotTop, float progress);     // the bar that falls from a slot's number to its square (units)
    static int beatsLeft (int beats, float progress);       // of a recording: 4, 3, 2, 1

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override { hoverIndex = -1; }
    juce::String getTooltip() override;

    void showShapeMenu (int index);
    juce::PopupMenu shapeMenu (int index) const;
    /** Esc: cancels what is being dragged (shapes, box, slot, tempo, a sound), back as it was. True if there was one. */
    bool cancelDrag();
    bool cancelSoundDrag() { return drag == Drag::Sound && cancelDrag(); }
    /** Audio files dragged over the field (guide §3): the shapes that will get the sound, ringed, and a label at
        the top ("Drop here: ..."). Empty = none. */
    void showDropTargets (std::set<int> targets, const juce::String& label);
    const std::set<int>& soundDragTargets() const { return soundTo; }   // for the tests
    int frameInterval() const { return getTimerInterval(); }            // ms, for the tests
    juce::String copyLabel() const { return copyingAll ? "copy all" : "copy sound"; }   // next to the pointer in that drag
    bool soundDragging() const { return drag == Drag::Sound && soundMoved; }
    const std::set<int>& fileDropTargets() const { return dropTo; }     // for the tests
    const juce::String& fileDropLabel() const { return dropLabel; }

    /** The points that have begun to sound, and the loops, on their starting point (Model::START): a small square, on its corner, blinks on each one, and only that is painted. */
    void lookForStarts();
    bool blinks (int shape, int point) const { return blinkUntil[(size_t) shape][(size_t) point] > 0; }
    juce::Rectangle<float> blinkArea (int shape, int point) const;
    static constexpr double BLINK_MS = 110.0;
    juce::RectangleList<int> blinked;                              // to paint in the next frame

private:
    void timerCallback() override;
    void shapesChanged() override { updateFrameRate(); repaint(); }
    void selectionChanged() override { repaint(); }
    void sequenceChanged() override { repaint(); }
    void settingsChanged() override { invalidateGuides(); }
    void samplingChanged() override { repaint(); }
    void buffersChanged() override { repaint(); }

    void paintGuides (juce::Graphics&);
    void paintBar (juce::Graphics&);
    void paintShape (juce::Graphics&, int index);
    void paintPath (juce::Graphics&, int index);
    void paintPlayhead (juce::Graphics&, int index, juce::Rectangle<float> shapeBounds);
    void paintRings (juce::Graphics&, const std::set<int>& targets);   // the shapes a sound goes to
    void endDrag();
    void updateCursor();
    void grabShapes (bool stop);
    void recordPoint();
    juce::Colour ink() const;     // text and slots: black on light fields, light grey on dark ones (colour and image)
    ixi::BackImage::Scaled backScaled;   // the background image scaled to the field, kept between paints

    Model& model;
    juce::Image guides;
    juce::String guidesKey;

    enum class Drag { None, Shapes, Box, Slot, Bpm, Sound, PathPoint } drag = Drag::None;
    int soundFrom = -1;                                     // Drag::Sound: the right-button drag's source shape
    bool soundMoved = false;                                // more than 4 px: a copy, not a click (the menu)
    bool copyingAll = false;                                // Shift: all of the shape, not only its sound
    std::set<int> soundTo;                                  // who gets the sound if it is dropped here
    std::set<int> dropTo;                                   // audio files dragged over a shape: who gets them
    juce::String dropLabel;
    int grabbedIndex = -1, hoverIndex = -1, dragSlot = -1;
    float slotDragY = 0;                                    // units, the square's top while it is dragged
    float bpmFrom = 120;
    juce::Point<float> dragStart;                           // px
    float aspect() const { const auto s = stage(); return s.getWidth() / s.getHeight(); }
    PathPoint pathPoint, hoverPoint;                        // Drag::PathPoint, and the one under the pointer
    PathData pathWas;                                       // before that drag
    struct Handles { size_t size = 0; double duration = 0; std::vector<int> at; };
    mutable std::array<Handles, NUM_SHAPES> handles;        // worked out once for each recording: they stay while it is edited
    ClickOrDrag clickOrDrag;                                // Drag::Shapes
    std::vector<std::pair<int, juce::Point<float>>> dragGiven;  // the same with the heights that they had been given (Esc)
    std::vector<std::pair<int, juce::Point<float>>> dragFrom;   // index -> normalised position at mouse down
    juce::Rectangle<float> box;
    bool boxAdds = false, moved = false, clickedInGroup = false, modClick = false, addedOnDown = false;
    bool axisLock = false;                                  // Shift + drag: keep to the main direction
    int axis = -1;                                          // 0 horizontal, 1 vertical, -1 not decided yet
    bool ctrlRecords = false;                               // Ctrl / Cmd was held when a shape was pressed: a drag records the movement
    bool recordingPath = false;                             // Ctrl + drag
    double pathStart = 0;
    std::vector<PathData> paths;                            // one per dragged shape (same order as dragFrom)
    std::set<int> boxBase, selectedBefore;
    std::vector<std::pair<int, PathData>> stoppedPaths;     // of the grabbed shapes that were moving (Esc brings them back)
    juce::Point<float> lastMouse { -1.0f, -1.0f };
    std::array<float, 12> idleKey {};                        // what the field shows that can change without a notification
    void updateCopyAll (bool shift);
    void updateFrameRate();
    enum class Frame { None, Parts, Whole };
    Frame nextFrame();                                      // what has to be drawn again
    juce::Rectangle<int> shapeArea (int index) const;
    std::array<std::array<juce::uint32, 5>, NUM_SHAPES> seenPoints {};
    std::array<std::array<double, 5>, NUM_SHAPES> blinkUntil {};   // 0: no
    std::array<juce::Rectangle<int>, NUM_SHAPES> paintedAt, lineAt;   // where each shape and its line were drawn
    bool wasWhole = true, hadParts = false;

    // recording feedback: when each buffer started recording (ms)
    std::array<uint32_t, NUM_SHAPES> seenStarts {};
    std::array<double, NUM_SHAPES> startedAt {};
    double finishedAt = 0;                 // when the last slot finished: it is green for a moment
    int seenRec = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FieldComponent)
};

/** The order in which a shape's points are joined: as they were pulled out while no lines cross, else the shortest one without crossings. Returns how many there are; the drawing only, the sound has no order. */
int joinOrder (const std::array<float, 8>& quad, const std::array<bool, 4>& on, std::array<int, 4>& order);

/** Draws a shape: its box, faint (the square that is clicked and dragged; `box` false: without it) and
    a line from its starting point, the middle of its left edge, to the first point and on through the others, that close between themselves from three on, filled with `fill` (transparent: none; without a figure, the box). Returns the bounds of what was drawn. Shared with the SHAPE card's buttons and the shape's window. */
juce::Rectangle<float> drawShape (juce::Graphics& g, juce::Rectangle<float> r, const std::array<float, 8>& points, const std::array<bool, 4>& on, juce::Colour c,
                                  float thickness, juce::Colour fill = juce::Colour (0x00000000), bool box = true);

} // namespace shell
