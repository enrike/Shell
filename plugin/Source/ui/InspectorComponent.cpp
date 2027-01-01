// Shell — right panel. SPDX-License-Identifier: GPL-3.0-or-later
#include "InspectorComponent.h"

namespace shell
{
using namespace juce;
using namespace ixi::ui;

// ---------------------------------------------------------------- RecMeter (from Lauki)
static constexpr float RM_MIN = -60, RM_MAX = 6, RM_FLOOR = -90, RM_FALL = 22;

float RecMeter::xOf (float db) const
{
    return 1.0f + (jlimit (RM_MIN, RM_MAX, db) - RM_MIN) / (RM_MAX - RM_MIN) * ((float) getWidth() - 2.0f);
}

void RecMeter::update (float pl, float pr, bool st, double dt)
{
    const double now = Time::getMillisecondCounterHiRes();
    const float lv[2] = { pl > 0 ? 20.0f * std::log10 (pl) : RM_FLOOR, pr > 0 ? 20.0f * std::log10 (pr) : RM_FLOOR };
    for (int i = 0; i < 2; ++i)
    {
        auto& c = chans[i];
        const float v = std::max (RM_FLOOR, lv[i]);
        c.disp = v > c.disp ? v : std::max (RM_FLOOR, c.disp - RM_FALL * (float) dt);
        if (v >= c.hold) { c.hold = v; c.holdUntil = now + 1500; }
        else if (now > c.holdUntil) c.hold = std::max (c.disp, c.hold - RM_FALL * (float) dt);
    }
    stereo = st;
    String key;
    key << (int) st << "|";
    for (auto& c : chans) key << roundToInt (xOf (c.disp)) << ":" << roundToInt (xOf (c.hold)) << "|";
    if (key != lastKey) { lastKey = key; repaint(); }
}

void RecMeter::paint (Graphics& g)
{
    const float w = (float) getWidth(), h = (float) getHeight();
    g.setColour (Colour (0xff171b22));
    g.fillRoundedRectangle (0, 0, w, h, 2.0f);
    ColourGradient grad (Colour (0xff15803d), xOf (RM_MIN), 0, Colour (0xffb91c1c), xOf (RM_MAX), 0, false);
    const std::pair<float, uint32> stops[] = { { -18.f, 0xff22c55e }, { -9.f, 0xffa3e635 }, { -6.f, 0xfffacc15 }, { -3.f, 0xfffb923c }, { 0.f, 0xffef4444 } };
    for (auto& [db, col] : stops) grad.addColour ((xOf (db) - xOf (RM_MIN)) / (xOf (RM_MAX) - xOf (RM_MIN)), Colour (col));
    const int rows = stereo ? 2 : 1;
    const float gap = 2, bh = (h - 2 - gap * (float) (rows - 1)) / (float) rows;
    for (int i = 0; i < rows; ++i)
    {
        const auto& c = chans[i];
        const float y = 1 + (float) i * (bh + gap);
        if (c.disp > RM_MIN) { g.setGradientFill (grad); g.fillRect (1.0f, y, xOf (c.disp) - 1.0f, bh); }
        if (c.hold > RM_MIN)
        {
            g.setColour (c.hold > 0 ? Colour (0xffef4444) : Colours::white.withAlpha (0.8f));
            g.fillRect (xOf (c.hold) - 1.0f, y, 2.0f, bh);
        }
    }
    g.setColour (Colours::white.withAlpha (0.25f));
    g.fillRect (xOf (0), 1.0f, 1.0f, h - 2);
}

// ---------------------------------------------------------------- ShapeButton
void ShapeButton::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (1.0f);
    const bool isShown = model.shown == index && ! model.selected.empty();   // none selected: the card is ALL SHAPES
    g.setColour (isShown ? Colours::white : slate50);
    g.fillRoundedRectangle (r, 3.0f);
    g.setColour (isShown ? slate700 : slate200);
    g.drawRoundedRectangle (r, 3.0f, isShown ? 1.5f : 1.0f);
    const float s = std::min (r.getWidth(), r.getHeight()) - 10.0f;
    const float alpha = model.heard (index) ? 1.0f : 0.25f;
    drawShape (g, Rectangle<float> (s, s).withCentre (r.getCentre()), model.pointsOf (index), model.shapes[(size_t) index].on, SHAPE_COLOURS[index].withAlpha (alpha), 1.2f,
               model.shapes[(size_t) index].fill.withMultipliedAlpha (alpha));
    if (model.selected.count (index) > 0)
    {
        g.setColour (Colour (0xff2563eb));
        g.fillRect (r.getX() + 4, r.getBottom() - 3, r.getWidth() - 8, 2.0f);
    }
}

// ---------------------------------------------------------------- SceneButton
void SceneButton::paint (Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (1.0f);
    const bool full = model.scenes[(size_t) index].used, chosen = model.scene == index;
    g.setColour (full ? slate700 : slate50);
    g.fillRoundedRectangle (r, 3.0f);
    if (const float p = model.sceneProgress(); p >= 0.0f && model.sceneBound() == index)   // on their way
    {
        Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (r.withWidth (r.getWidth() * p).toNearestInt());
        g.setColour (Colour (0xff2563eb));
        g.fillRoundedRectangle (r, 3.0f);
    }
    g.setColour (chosen ? Colour (0xff2563eb) : full ? slate700 : slate200);
    g.drawRoundedRectangle (chosen ? r.reduced (0.5f) : r, 3.0f, chosen ? 2.0f : 1.0f);
    if (model.sceneBars > 0 && model.sceneAt == index)   // by themselves: the one they are in, which need not be the one chosen
    {
        g.setColour (Colour (0xff60a5fa));
        g.fillRoundedRectangle (r.reduced (4.0f, 3.0f).removeFromBottom (3.0f), 1.5f);
    }
    g.setColour (full ? Colours::white : muted);
    g.setFont (sans (11.0f, full));
    g.drawText (String (index + 1), getLocalBounds(), Justification::centred);
}

void SceneButton::mouseDown (const MouseEvent& e)
{
    model.chooseScene (index);
    if (! e.mods.isPopupMenu()) return;
    PopupMenu m;
    const bool full = model.scenes[(size_t) index].used;
    m.addItem (1, "Load scene " + String (index + 1), full);
    m.addItem (2, full ? "Save over it" : "Save in it");
    m.addItem (3, "Empty it", full);
    m.setLookAndFeel (&getLookAndFeel());
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition(), [safe = SafePointer<SceneButton> (this)] (int id)
    {
        if (safe == nullptr) return;
        if (id == 1) safe->model.loadScene (safe->index);
        if (id == 2) safe->model.saveScene (safe->index);
        if (id == 3) safe->model.emptyScene (safe->index);
    });
}

// ---------------------------------------------------------------- FillSwatch
void FillSwatch::paint (Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (1.0f);
    Path clip;
    clip.addRoundedRectangle (r, 3.0f);
    {
        Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (clip);
        g.fillAll (Colours::white);
        if (colour.getAlpha() > 0 && colour.getAlpha() < 255)
        {
            // a checkerboard shows the alpha
            g.setColour (slate200);
            const float c = 5.0f;
            for (float y = r.getY(); y < r.getBottom(); y += c)
                for (float x = r.getX() + (((int) ((y - r.getY()) / c)) % 2 == 0 ? 0.0f : c); x < r.getRight(); x += 2 * c)
                    g.fillRect (x, y, c, c);
        }
        g.setColour (colour);
        g.fillRect (r);
        if (colour.getAlpha() == 0)
        {
            g.setColour (Colour (0xffdc2626));
            g.drawLine (r.getX() + 2, r.getBottom() - 2, r.getRight() - 2, r.getY() + 2, 1.2f);
        }
    }
    g.setColour (isMouseOver() ? slate700 : line);
    g.drawRoundedRectangle (r, 3.0f, 1.0f);
}

/** The fill picker in its CallOutBox: a colour with alpha, and No fill. Edits the shapes it was opened for. */
class FillPicker : public Component, private ChangeListener
{
public:
    FillPicker (Model& m, std::set<int> t) : model (m), targets (std::move (t))
    {
        const auto c = model.shapes[(size_t) model.shown].fill;
        // with no fill, start from the shape's colour half transparent: the first click already shows something
        selector.setCurrentColour (c.getAlpha() > 0 ? c : SHAPE_COLOURS[model.shown].withAlpha (0.5f), dontSendNotification);
        selector.addChangeListener (this);
        wheelOnlyScrolls (selector);   // its sliders come later than the panel
        addAndMakeVisible (selector);
        none.setTooltip ("Back to no fill: the shape's sound without tone or drive (also: right-click the swatch)");
        none.onClick = [this] { for (int k : targets) model.setFill (k, Colour (0x00000000)); };
        addAndMakeVisible (none);
        setSize (240, 300);
    }
    void resized() override
    {
        auto r = getLocalBounds();
        none.setBounds (r.removeFromBottom (26).reduced (2, 2));
        selector.setBounds (r);
    }
private:
    void changeListenerCallback (ChangeBroadcaster*) override
    {
        for (int k : targets) model.setFill (k, selector.getCurrentColour());
    }
    Model& model;
    std::set<int> targets;
    ColourSelector selector { ColourSelector::showAlphaChannel | ColourSelector::showColourspace | ColourSelector::showSliders };
    StyledButton none { "No fill", StyledButton::normal(), 11.0f };
};

void InspectorContent::openFillPicker()
{
    CallOutBox::launchAsynchronously (std::make_unique<FillPicker> (model, model.cardTargets()), fillSwatch.getScreenBounds(), nullptr);
}

// ---------------------------------------------------------------- InspectorContent
InspectorContent::InspectorContent (Model& m, AudioProcessorValueTreeState& a) : quad (m), model (m), apvts (a)
{
    auto add = [this] (std::initializer_list<Component*> cs) { for (auto* c : cs) addAndMakeVisible (c); };
    auto initRow = [&] (ToggleRow& r, const String& name, const String& tip)
    {
        r.name.setText (name);
        r.name.setTooltip (tip);
        add ({ &r.name, &r.seg });
    };

    // ---------------- SHAPE
    add ({ &shapeHead, &shapeBadge, &editPathsBtn, &values, &values2, &values3, &values4, &muteBtn, &soloBtn, &reverseBtn, &startBtn, &lockBtn, &importBtn, &clearSoundBtn, &resetBtn, &randomBtn, &clearMoveBtn,
           &region, &bufferInfo, &volLbl, &volSlider, &volVal, &rotLbl, &rotSlider, &rotVal, &speedLbl, &speedSlider, &speedVal, &detuneLbl, &detuneSlider, &detuneVal, &chanceLbl, &chanceSlider, &chanceVal, &fillLbl, &fillSwatch, &randomFillBtn });
    fillLbl.setText ("Fill");
    randomFillBtn.setTooltip ("A colour and an opacity at random, and with them the sound (each shape its own). Acts on the selected shapes, or on all of them when none is selected. No fill: right-click the swatch");
    randomFillBtn.onClick = [this] { for (int k : model.cardTargets()) model.randomFill (k); };
    fillSwatch.setTooltip ("The colour inside the shape, with its opacity: dark = darker sound (low-pass), light = brighter "
                           "(high-pass), saturated = drive; the hue chooses what stands out, from red = low to violet = high, and spreads the copies left and right (cyan: the most); "
                           "the more saturated and opaque, the stronger. Click to change it, right-click: no fill. Acts on the selected shapes, or on all of them when none is selected.");
    fillSwatch.setMouseCursor (MouseCursor::PointingHandCursor);
    fillSwatch.onClick = [this] { openFillPicker(); };
    fillSwatch.onClear = [this] { for (int k : model.cardTargets()) model.setFill (k, Colour (0x00000000)); };
    rotLbl.setText ("Rotation");
    rotSlider.setRange (MIN_ROTATION, MAX_ROTATION, 0.0);
    rotSlider.setDoubleClickReturnValue (true, 0.0);
    rotSlider.setTooltip ("Turns the points of the shape round the middle of its window: each one sounds as where it gets to, as if it had been dragged there. The starting point stays. Without points it changes nothing. "
                          "Also Ctrl / Cmd + mouse wheel over a shape. Acts on the selected shapes, or on all of them when none is selected. Double-click: 0");
    rotSlider.onValueChange = [this]
    {
        if (updating) return;
        const float deg = (float) rotSlider.getValue();   // read once: the first change refreshes the slider with the shown shape's
        for (int k : model.cardTargets()) model.setRotation (k, deg);
    };
    chanceLbl.setText ("Chance");
    chanceSlider.setRange (0.0, 100.0, 0.0);   // %, pixel by pixel
    chanceSlider.setDoubleClickReturnValue (true, 100.0);
    chanceSlider.setTooltip ("How many of the repetitions of its loop sound, at random: 100 %, all of them; 33 %, one in three or so. The others are silent and take as long. Double-click: all");
    chanceSlider.onValueChange = [this]
    {
        if (updating) return;
        const float chance = (float) chanceSlider.getValue() / 100.0f;   // read once, as the rotation
        for (int k : model.cardTargets()) model.setChance (k, chance);
    };
    detuneLbl.setText ("Detune");
    detuneSlider.setRange (0.0, DETUNE_MAX_ST * 100.0, 0.0);   // cents
    detuneSlider.setDoubleClickReturnValue (true, 0.0);
    detuneSlider.setTooltip ("Random detune, up to +/- 100 cents around the shape's pitch: a new one every time its loop starts and at every repetition. With the Scale and Harmonic "
                             "grids, around the note that sounds. The loop then lasts a little more or less each time, so it leaves the beat. "
                             "Acts on the selected shapes, or on all of them when none is selected. Double-click: off");
    detuneSlider.onValueChange = [this]
    {
        if (updating) return;
        const float st = (float) detuneSlider.getValue() / 100.0f;
        for (int k : model.cardTargets()) model.setDetune (k, st);
    };
    speedLbl.setText ("Speed");
    speedSlider.setRange (0.0, MAX_MOVE_SPEED, 0.0);
    speedSlider.setDoubleClickReturnValue (true, 1.0);
    speedSlider.setTooltip ("How fast the shape's recorded movements replay, on the field and of its points: x0 (still) to x2, x1 as recorded. "
                            "The loop's sound keeps its speed. Acts on the selected shapes, or on all of them when none is selected. Double-click: x1");
    speedSlider.onValueChange = [this]
    {
        if (updating) return;
        const float times = (float) speedSlider.getValue();
        for (int k : model.cardTargets()) model.setMoveSpeed (k, times);
    };
    volLbl.setText ("Volume");
    volSlider.setRange (0.0, 1.0, 0.0);
    volSlider.setTooltip ("The shape's volume, also its size on the field (mouse wheel over a shape). Acts on the selected shapes, or on all of them when none is selected. "
                          "With several, it shows the loudest and moves them all keeping their differences in dB. "
                          "Double-click: back to the default (all of them)");
    volSlider.onValueChange = [this] { if (! updating) setVolumes ((float) volSlider.getValue()); };
    volSlider.onDoubleClick = [this] { volBase.clear(); for (int k : model.cardTargets()) model.setVolume (k, DEFAULT_VOLUME); };
    for (int i = 0; i < NUM_SHAPES; ++i)
    {
        auto b = std::make_unique<ShapeButton> (model, i);
        b->onMenu = [this] (int k) { if (onShapeMenu) onShapeMenu (k); };
        addAndMakeVisible (*b);
        shapeButtons.push_back (std::move (b));
    }
    // the card acts on the selected shapes, or on all eight when none is selected (guide §3); a toggle is lit only
    // when every one of them is on, and a click sets them all (on, when they are mixed)
    muteBtn.setTooltip ("Mute the shape (also in its right-click menu); lit when every one is muted. Acts on the selected shapes, or on all of them when none is selected.");
    muteBtn.onClick = [this] { toggleOnCard (0); };
    soloBtn.setTooltip ("Only the selected shapes are heard, and it follows the selection; a click on the background changes nothing. The others go on moving and "
                        "recording; a muted one stays silent. Not saved in the sessions");
    soloBtn.onClick = [this] { model.setSolo (! model.solo); };
    reverseBtn.setTooltip ("How the loop plays; a click goes to the next: Forward, Reverse (backwards), Mirror (there and back). Acts on the selected shapes, or on all of them when none is selected.");
    reverseBtn.onClick = [this] { nextWay(); };
    startBtn.setTooltip ("When each repetition of the loop begins; a click goes to the next: Free (as soon as the one before ends), Beat (on a beat, with silence until it comes), Bar (on a bar of 4 beats). Acts on the selected shapes, or on all of them when none is selected.");
    startBtn.onClick = [this] { nextStart(); };
    lockBtn.setTooltip ("Protect the sound: sampling does not record over it, it goes on to the next shape (one at least always stays unprotected); lit when every one is protected. Acts on the selected shapes, or on all of them when none is selected.");
    lockBtn.onClick = [this] { toggleOnCard (2); };
    importBtn.setTooltip ("Import an audio file into the shape's buffer, instead of recording it. The next round of sampling records over it, unless the shape is protected (Protect). Also: drop audio files on the window. Acts on the selected shapes, or on all of them when none is selected.");
    importBtn.onClick = [this] { if (onImport) onImport (model.cardTargets()); };
    clearSoundBtn.setTooltip ("Empty the shape's buffer; the shape, its effect and its movements stay. Acts on the selected shapes, or on all of them when none is selected (then it asks: click twice).");
    clearSoundBtn.asks = [this] { return model.cardActsOnAll(); };
    clearSoundBtn.minGapMs = 600;
    clearSoundBtn.onConfirm = [this] { model.clearSound (model.cardTargets()); };
    resetBtn.setTooltip ("Removes the points: the loop alone (also: double-click the shape). Acts on the selected shapes, or on all of them when none is selected.");
    resetBtn.onClick = [this] { for (int k : model.cardTargets()) model.removePoints (k); };
    randomBtn.setTooltip ("One to four points at random (each shape its own). Acts on the selected shapes, or on all of them when none is selected.");
    randomBtn.onClick = [this] { for (int k : model.cardTargets()) model.randomPoints (k); };
    editPathsBtn.setTooltip ("Draw the movement of the selected shapes on the field, with points to drag: the line follows and keeps its timing (E)");
    editPathsBtn.onClick = [this] { if (onToggleEditPaths) onToggleEditPaths(); };
    clearMoveBtn.setTooltip ("Clear the recorded movement, of the shape on the field and of its points: everything stays where it is now. Acts on the selected shapes, or on all of them when none is selected.");
    clearMoveBtn.onClick = [this]
    {
        int n = 0;
        for (int k : model.cardTargets())
        {
            const auto& t = model.shapes[(size_t) k];
            if (! t.moving() && ! t.vertexMoving()) continue;
            model.stopMovement (k);
            model.stopVertexPaths (k);
            ++n;
        }
        if (n > 0) model.notifyToast ("Movement cleared: " + String (n) + (n == 1 ? " shape stays where it is." : " shapes stay where they are."));
    };
    region.editor.onChange = [this] (float s, float e) { if (! updating) for (int k : model.cardTargets()) model.setRegion (k, s, e); };

    // ---------------- SAMPLING
    add ({ &samplingHead, &recBadge, &recMeter });
    recMeter.setTooltip ("Level of the chosen source");
    recSourceLbl.setText ("Source");
    for (int i = 0; i < kNumRecSources; ++i) recSourceBox.addItem (kRecSourceNames[i], i + 1);
    recSourceBox.setTooltip ("What to sample: an input of the sound card (in a plugin, of the host), Shell's output or both");
    recSourceBox.onChange = [this] { if (! updating) model.setRecSource ((RecSource) recSourceBox.getSelectedItemIndex()); };
    recGainLbl.setText ("Gain");
    recGain.setRange (kRecGainMinDb, kRecGainMaxDb, 0.0);   // pixel by pixel (guide §3); shown to 0.1 dB
    recGain.setTooltip ("The level of what is sampled, before the meter, one value per source. For Shell's output "
                        "it makes up what a shape loses (+11.8 dB: a shape at the default volume plays a recording at its own "
                        "level). Double-click: the default");
    recGain.onValueChange = [this] { if (! updating) model.setRecGainDb (model.recSource(), (float) recGain.getValue()); };
    recBtn.setTooltip (String::fromUTF8 ("Sampling on / off (R, or click sample \xe2\x86\x92 on the field): each slot that is on records as many "
                                         "beats as it is long, and then its sound goes to the next shape that is not protected; round and round, until you stop it. "
                                         "Slot lengths and BPM: the bar at the top of the field"));
    recBtn.onClick = [this] { model.toggleSampling(); };
    overdubBtn.setTooltip ("Sampling adds to the sound that each shape has, instead of replacing it: it builds up round after round, and what was there goes down a little each time. "
                           "The slot says how long it is: a longer sound is cut, a shorter one goes round. Protect a shape to keep its sound as it is");
    overdubBtn.onClick = [this] { model.toggleParam ("overdub"); syncParams(); };
    undoBtn.setTooltip ("Undo the last recording (Ctrl / Cmd + Z): its shape has the sound of before again. Once more: the recording before it, in another shape");
    undoBtn.onClick = [this] { model.undoRecording(); };
    clearBtn.setTooltip ("Empty the eight buffers (click twice)");
    clearBtn.onConfirm = [this] { model.clearAllBuffers(); };
    seqBtn.setTooltip ("Hide or show the sequence bar at the top of the field (S); sampling goes on while it is hidden");
    seqBtn.onClick = [this] { if (onToggleSequence) onToggleSequence(); };
    add ({ &recSourceLbl, &recSourceBox, &recGainLbl, &recGain, &recGainVal, &recBtn, &overdubBtn, &undoBtn, &clearBtn, &seqBtn });

    // ---------------- SESSIONS and SETTINGS (ixi template; both fold, guide §3)
    add ({ &sessionsHead, &sessionsBadge, &settingsHead, &settingsBadge, &sessionRow, &resetDefaultsBtn });
    sessionsBadge.setInterceptsMouseClicks (false, false);   // a click anywhere on the title line folds the card
    settingsBadge.setInterceptsMouseClicks (false, false);
    sessionRow.setNewSessionTooltip ("Start from scratch: empty buffers, shapes at random places, the default settings");
    resetDefaultsBtn.setTooltip ("Back to the default settings (keeps the buffers and the session list). Click twice");
    resetDefaultsBtn.onConfirm = [this] { model.resetToDefault(); };

    // ---------------- SCENES
    add ({ &scenesHead, &scenesBadge, &loadSceneBtn, &saveSceneBtn, &sceneTimeLbl, &sceneTime, &sceneTimeVal, &sceneBarsLbl, &sceneBarsBox });
    for (int i = 0; i < NUM_SCENES; ++i)
    {
        sceneButtons.push_back (std::make_unique<SceneButton> (model, i));
        sceneButtons.back()->setTooltip ("Scene " + String (i + 1) + ": how the eight shapes are (place, points, volume, colour, movements...), without their sounds. Click to choose it, double-click to load it. Right-click: load, save, empty");
        addAndMakeVisible (*sceneButtons.back());
    }
    loadSceneBtn.setTooltip ("The shapes go to the scene chosen, in the time below. Sounds and sampling go on as they are");
    loadSceneBtn.onClick = [this] { model.loadScene (model.scene); };
    saveSceneBtn.setTooltip ("Writes how the shapes are now in the scene chosen (click twice if there is one there). The scenes are saved with the session");
    saveSceneBtn.asks = [this] { return model.scenes[(size_t) model.scene].used; };
    saveSceneBtn.onConfirm = [this] { model.saveScene (model.scene); };
    sceneBarsLbl.setText ("Change");
    for (const int bars : { 0, 1, 2, 4, 8, 16, 32 }) sceneBarsBox.addItem (bars == 0 ? String ("by hand") : bars == 1 ? String ("every bar") : "every " + String (bars) + " bars", bars + 1);
    sceneBarsBox.setTooltip ("By themselves: every so many bars of 4 beats, while it plays, the shapes go to the next scene that is full, and after the last one to the first. The line under a number says which one they are in");
    sceneBarsBox.onChange = [this] { if (! updating && sceneBarsBox.getSelectedId() > 0) model.setSceneBars (sceneBarsBox.getSelectedId() - 1); };
    sceneTimeLbl.setText ("Time");
    {
        // exponential: a quarter of the way is 1.6 s, half 10 s, three quarters 56 s, and the end 5 min
        static constexpr double k = 6.7346, low = (double) MAX_SCENE_SECONDS / 840.0;   // exp (k) = 841 = 29 x 29
        sceneTime.setNormalisableRange ({ 0.0, (double) MAX_SCENE_SECONDS,
                                          [] (double, double, double at) { return jlimit (0.0, (double) MAX_SCENE_SECONDS, low * (std::exp (k * at) - 1.0)); },
                                          [] (double, double, double seconds) { return jlimit (0.0, 1.0, std::log (seconds / low + 1.0) / k); },
                                          [] (double, double, double seconds) { const double step = seconds < 10.0 ? 0.1 : seconds < 60.0 ? 1.0 : 5.0;
                                                                                return jlimit (0.0, (double) MAX_SCENE_SECONDS, std::round (seconds / step) * step); } });
    }
    sceneTime.setDoubleClickReturnValue (true, DEFAULT_SCENE_SECONDS);
    sceneTime.setTooltip ("How long the shapes take to get to the scene: from at once to 5 minutes, finer in the short times. Double-click: 2 s");
    sceneTime.onValueChange = [this] { if (! updating) model.setSceneSeconds ((float) sceneTime.getValue()); };
    imgLbl.setText ("Image");
    imgLbl.setTooltip ("A picture behind the field: a score, a graphic score, a map or a photo to play over. Only seen: it does not change the sound");
    imgBtn.onClick = [this] { if (onLoadImage) onLoadImage(); };
    imgClearBtn.setTooltip ("Remove the background image");
    imgClearBtn.onClick = [this] { model.clearBackgroundImage(); };
    imgAmountLbl.setText ("Amount");
    imgAmount.setRange (0.0, 100.0, 0.0);   // pixel by pixel; shown to 1 %
    imgAmount.setDoubleClickReturnValue (true, Model::kDefaultImageAmount * 100.0);
    imgAmount.setTooltip ("How much of the image shows over the background colour, so that the shapes and the guides read well. Double-click: 35 %");
    imgAmount.onValueChange = [this] { if (! updating) model.setBackgroundImageAmount ((float) imgAmount.getValue() / 100.0f); };
    imgFitLbl.setText ("Fit");
    imgFitLbl.setTooltip ("Stretch: the whole image fills the field, each shape stays on the same point of it. "
                       "Crop: it keeps its proportions and fills the field (the shapes move over it when the window changes shape)");
    imgFit.onChange = [this] (bool crop) { if (! updating) model.setBackgroundImageCrop (crop); };
    add ({ &imgLbl, &imgBtn, &imgClearBtn, &imgAmountLbl, &imgAmount, &imgAmountVal, &imgFitLbl, &imgFit });
    sessionRow.onSelect = [this] (int i) { const auto msg = model.selectSession (i); model.notifyToast (msg, model.store.messageIsError); };
    sessionRow.onRemove = [this] (int i) { const auto msg = model.store.remove (i); model.notifyToast (msg, model.store.messageIsError); rebuildSessions(); };
    sessionRow.onSave = [this] { if (onSaveSession) onSaveSession(); };
    sessionRow.onImport = [this] { if (onImportSession) onImportSession(); };
    sessionRow.onNew = [this] { model.newSession(); };

    pitchLbl.setText ("Pitch Range");
    pitchLbl.setTooltip ("Pitch at the bottom and top edges of the field, in semitones (0 = the buffer as it is)");
    pitchScale.setFont (mono (9.0f));
    pitchScale.setColour (muted);
    pitchRange.setRange (-36, 36, 1);
    pitchRange.setTooltip ("Bottom = minimum, Top = maximum. Drag between the two to move the whole range. Double-click: reset to +/-12 st");
    pitchRange.onValueChange = [this]
    {
        if (updating) return;
        int lo = (int) pitchRange.getMinValue(), hi = (int) pitchRange.getMaxValue();
        if (hi <= lo) { if (pitchRange.getThumbBeingDragged() == 1) lo = hi - 1; else hi = lo + 1; }
        setParam ("pitchMin", (float) lo);
        setParam ("pitchMax", (float) hi);
        syncParams();
    };
    pitchRange.addMouseListener (this, false);
    add ({ &pitchLbl, &pitchVal, &pitchRange, &pitchScale });
    gridLbl.setText ("Grid");
    for (int i = 0; i < kNumPitchGrids; ++i) gridBox.addItem (kPitchGridNames[i], i + 1);
    gridBox.setTooltip ("What a dragged shape sticks to (pitch only). Scale and Harmonic also keep every shape's pitch on the grid");
    gridBox.onChange = [this]
    {
        const int g = gridBox.getSelectedItemIndex();
        if (updating || g < 0) return;
        setParam ("pitchGrid", (float) g);
        static const char* msg[] = { "Pitch grid off: shapes move freely.",
                                     "Shapes snap to the cent marks.",
                                     "Every shape plays in the scale (root = each buffer's own pitch).",
                                     "Every shape plays on the harmonic series of the lowest pitch of the range." };
        model.notifyToast (msg[g]);
        syncParams();
    };
    for (int i = 0; i < kNumScales; ++i) scaleBox.addItem (kScales[i].name, i + 1);
    scaleBox.setTooltip ("Scale of the Scale grid. Its root is each buffer's own pitch (0 st)");
    scaleBox.onChange = [this]
    {
        const int sc = scaleBox.getSelectedItemIndex();
        if (updating || sc < 0) return;
        setParam ("scale", (float) sc);
        syncParams();
    };
    add ({ &gridLbl, &gridBox, &scaleBox });

    bgLbl.setText ("Background");
    bgBtn.onClick = [this]
    {
        auto cs = std::make_unique<ColourSelector> (ColourSelector::showColourspace | ColourSelector::showSliders);
        cs->setCurrentColour (model.background, dontSendNotification);
        cs->setSize (240, 260);
        wheelOnlyScrolls (*cs);
        struct L : ChangeListener
        {
            Model& m;
            explicit L (Model& x) : m (x) {}
            void changeListenerCallback (ChangeBroadcaster* b) override
            {
                m.background = static_cast<ColourSelector*> (b)->getCurrentColour().withAlpha (1.0f);
                m.notifySettings();
            }
        };
        static std::unique_ptr<L> listener;
        listener = std::make_unique<L> (model);
        cs->addChangeListener (listener.get());
        CallOutBox::launchAsynchronously (std::move (cs), bgBtn.getScreenBounds(), nullptr);
    };
    guidesBtn.setTooltip ("Show or hide the pitch lines and their labels (G)");
    guidesBtn.onClick = [this] { if (onToggleGuides) onToggleGuides(); };
    add ({ &bgLbl, &bgBtn, &guidesBtn });
    initRow (pitchRow, "Pitch", "On: down / up on the field = pitch. Off: every buffer plays as it is");
    pitchRow.seg.onChange = [this] (bool on) { if (! updating) setParam ("pitchOn", on ? 1.0f : 0.0f); syncParams(); };
    initRow (syncRow, "Sync to host", "In a plugin: the host's tempo and transport drive the sequence and Play (when the host gives them)");
    syncRow.seg.onChange = [this] (bool on) { if (! updating) setParam ("syncToHost", on ? 1.0f : 0.0f); syncParams(); };
    initRow (smoothRow, "Smooth loops", "On: the end of a loop is fitted to its beginning, so a held tone goes on without a knock (its pitch moves 26 cents at the most, less in long loops). Off: the loop is cut where it ends, at its exact pitch. It lasts the same either way");
    smoothRow.seg.onChange = [this] (bool on) { if (! updating) setParam ("smoothLoops", on ? 1.0f : 0.0f); syncParams(); };
    const String limiterTip ("On: the output never goes over 0 dBFS; what is under it sounds the same. The amber label says how much it turns the volume "
                             "down: with a lower Vol it goes away. The output is 3 ms late, on or off");
    initRow (limiterRow, "Limiter", limiterTip);
    limiterBadge.setTooltip (limiterTip);
    addChildComponent (limiterBadge);
    limiterRow.seg.onChange = [this] (bool on) { if (! updating) setParam ("limiter", on ? 1.0f : 0.0f); syncParams(); };

    // ---------------- the cards (guide §3): they move, and all but SAMPLING fold (owner)
    std::vector<Component*> shapeBody;
    for (auto& b : shapeButtons) shapeBody.push_back (b.get());
    for (Component* c : std::initializer_list<Component*> { &editPathsBtn, &values, &values2, &values3, &values4, &muteBtn, &soloBtn, &reverseBtn, &startBtn, &lockBtn, &importBtn, &clearSoundBtn,
                          &resetBtn, &randomBtn, &clearMoveBtn, &region, &bufferInfo, &volLbl, &volSlider, &volVal, &rotLbl, &rotSlider, &rotVal, &speedLbl, &speedSlider, &speedVal,
                          &detuneLbl, &detuneSlider, &detuneVal, &chanceLbl, &chanceSlider, &chanceVal, &fillLbl, &fillSwatch, &randomFillBtn })
        shapeBody.push_back (c);
    cards.add ("sampling", {}, [this] (Rectangle<int> r) { return laySampling (r); });   // first (owner): sampling is where Shell starts
    cards.add ("shape", shapeBody, [this] (Rectangle<int> r) { return layShape (r); });
    std::vector<Component*> scenesBody { &loadSceneBtn, &saveSceneBtn, &sceneTimeLbl, &sceneTime, &sceneTimeVal, &sceneBarsLbl, &sceneBarsBox };
    for (auto& b : sceneButtons) scenesBody.push_back (b.get());
    cards.add ("scenes", scenesBody, [this] (Rectangle<int> r) { return layScenes (r); });
    cards.add ("sessions", {}, [this] (Rectangle<int> r) { return laySessions (r); });
    cards.add ("settings", {}, [this] (Rectangle<int> r) { return laySettings (r); });
    cards.onHeight = [this] { model.cardOrder = cards.getOrder(); setCardOpen (-1, true); };   // the order first, or the next sync puts the old one back
    cards.onFold = [this] (const String& name)
    {
        if (name == "shape") setCardOpen (2, ! model.shapeOpen);
        else if (name == "scenes") setCardOpen (3, ! model.scenesOpen);
        else if (name == "sessions") setCardOpen (0, ! model.sessionsOpen);
        else if (name == "settings") setCardOpen (1, ! model.settingsOpen);
    };

    shapeBadge.addMouseListener (this, false);
    shapeBadge.setMouseClickGrabsKeyboardFocus (false);

    model.addListener (this);
    rebuildSessions();
    syncSampling();
    syncScenes();
    setSize (300, 900);
    syncFromModel();
    syncParams();
}

InspectorContent::~InspectorContent() { model.removeListener (this); }

void InspectorContent::rebuildSessions()
{
    {
        const ScopedLock sl (model.store.lock);
        sessionRow.setSessions (model.store.displayNames(), model.store.selectedIndex());
    }
    syncFoldBadges();
}

void InspectorContent::syncScenes()
{
    const ScopedValueSetter<bool> svs (updating, true);
    loadSceneBtn.setEnabled (model.scenes[(size_t) model.scene].used);
    if (saveSceneBtn.isArmed() && armedScene != model.scene) saveSceneBtn.disarm();   // Sure? was about another one
    armedScene = model.scene;
    sceneTime.setValue (model.sceneSeconds, dontSendNotification);
    sceneTimeVal.setText (formatSceneTime (model.sceneSeconds));
    sceneBarsBox.setSelectedId (model.sceneBars + 1, dontSendNotification);
    for (auto& b : sceneButtons) b->repaint();
    syncFoldBadges();
}

void InspectorContent::syncFoldBadges()
{
    String name;
    {
        const ScopedLock sl (model.store.lock);
        const auto names = model.store.displayNames();
        const int sel = model.store.selectedIndex();
        name = names.isEmpty() ? String ("No sessions") : sel < 0 ? String ("None selected") : names[sel];
    }
    if (name.length() > 22) name = name.substring (0, 21) + String::fromUTF8 ("\xe2\x80\xa6");
    sessionsBadge.set (name, Badge::Tone::neutral, false);
    const int g = (int) std::lround (model.param ("pitchGrid"));
    const String grid = g == (int) PitchGrid::Scale ? String (kScales[clampScale ((int) std::lround (model.param ("scale")))].name)
                      : g > 0 && g < kNumPitchGrids ? String (kPitchGridNames[g]) : String();
    settingsBadge.set (grid, Badge::Tone::neutral, false);
    scenesBadge.set ("Scene " + String (model.scene + 1), Badge::Tone::neutral, false);
    // the fold state may come from the plugin state: lay out again when it differs from the layout
    cards.setOrder (model.cardOrder);
    if (laidOutOpen != std::array<bool, 4> { { model.sessionsOpen, model.settingsOpen, model.shapeOpen, model.scenesOpen } }) setCardOpen (-1, true);
    else if (getWidth() > 0)
    {
        // the badges' widths, or the order of the cards: only when they change, as it is asked 15 times a second and laying out draws the whole panel again
        String key = model.cardOrder.joinIntoString (",") + "|" + String ((int) model.bgImage.valid()) + String ((int) model.bgImage.has()) + String (imgFit.getIdealWidth());
        for (auto* b : { &shapeBadge, &scenesBadge, &sessionsBadge, &settingsBadge }) key << "|" << b->getIdealWidth();
        if (key != laidOutFor) { laidOutFor = key; resized(); }
    }
}

void InspectorContent::setCardOpen (int card, bool open)
{
    if (card == 0) model.sessionsOpen = open;
    if (card == 1) model.settingsOpen = open;
    if (card == 2) model.shapeOpen = open;
    if (card == 3) model.scenesOpen = open;
    resized();
    if (auto* ic = findParentComponentOfClass<InspectorComponent>()) ic->resized();
}

void InspectorContent::mouseUp (const MouseEvent& e)
{
    if (! e.mouseWasClicked()) return;
    if (e.eventComponent == &shapeBadge) { setCardOpen (2, ! model.shapeOpen); return; }   // it lies on the title line, and keeps its tooltip
    if (e.eventComponent != this) return;
    if (sessionsFold.contains (e.getPosition())) setCardOpen (0, ! model.sessionsOpen);
    else if (settingsFold.contains (e.getPosition())) setCardOpen (1, ! model.settingsOpen);
    else if (shapeFold.contains (e.getPosition())) setCardOpen (2, ! model.shapeOpen);
    else if (scenesFold.contains (e.getPosition())) setCardOpen (3, ! model.scenesOpen);
}

void InspectorContent::placeShapeHead()
{
    const int n = (int) chipColours.size();
    const int w = n == 0 ? 0 : n == 1 ? 14 : n * 9 + (n - 1) * 2;
    shapeHead.setBounds (shapeHeadRow.getX() + (w > 0 ? w + 6 : 0), shapeHeadRow.getY(), shapeHead.getIdealWidth(), 14);
}

void InspectorContent::syncFromModel (bool repaintShapes)
{
    const ScopedValueSetter<bool> svs (updating, true);
    const int i = model.shown;
    const auto& s = model.shapes[(size_t) i];
    // what the card acts on (guide §3): one shape, N shapes, or ALL SHAPES (none selected, or all eight) in amber
    const auto targets = model.cardTargets();
    const bool one = targets.size() == 1, none = model.selected.empty();
    {
        // the colours before the title: one to three selected shapes; more, or all of them: none (guide §3)
        std::vector<Colour> chips;
        if (! none && targets.size() <= 3)
            for (int k : targets) chips.push_back (SHAPE_COLOURS[k]);
        if (chips != chipColours) { chipColours = chips; placeShapeHead(); repaint (shapeHeadRow.expanded (2)); }
    }
    if (model.cardActsOnAll())
    {
        shapeBadge.set ("ALL SHAPES", Badge::Tone::all);
        shapeBadge.setTooltip (none ? "No shape selected: this card acts on all eight (select one to edit its square and region)"
                                    : "All eight shapes are selected: this card acts on all of them");
    }
    else if (one)
    {
        shapeBadge.set ("SHAPE " + String (i + 1) + " " + String (SHAPE_COLOUR_NAMES[i]).toUpperCase(), Badge::Tone::info);
        shapeBadge.setTooltip ("This card acts on shape " + String (i + 1));
    }
    else
    {
        shapeBadge.set (String ((int) targets.size()) + " SHAPES", Badge::Tone::info);
        shapeBadge.setTooltip ("This card acts on the " + String ((int) targets.size()) + " selected shapes; the points and the region show shape "
                               + String (i + 1) + " (" + SHAPE_COLOUR_NAMES[i] + ")");
    }
    bool allMute = true, sameWay = true, allLock = true, anyMoves = false;
    float loudest = 0;
    for (int k : targets)
    {
        const auto& t = model.shapes[(size_t) k];
        allMute = allMute && t.mute;
        sameWay = sameWay && t.way() == model.shapes[(size_t) *targets.begin()].way();
        allLock = allLock && t.lock;
        anyMoves = anyMoves || t.moving() || t.vertexMoving();
        loudest = std::max (loudest, t.volume);
    }
    const auto way = model.shapes[(size_t) *targets.begin()].way();
    togglesLit = { allMute, sameWay && way != Shape::Way::Forward, allLock };
    clearMoveBtn.setEnabled (anyMoves);
    clearSoundBtn.setEnabled (model.anySound (targets));
    undoBtn.setEnabled (model.canUndo());
    if (clearSoundBtn.isArmed() && (! model.cardActsOnAll() || ! clearSoundBtn.isEnabled())) clearSoundBtn.disarm();   // "Sure?" never stays over another target
    muteBtn.setStyle (allMute ? Btn::active() : Btn::normal());
    soloBtn.setStyle (model.solo ? Btn::play() : Btn::normal());
    reverseBtn.setButtonText (! sameWay ? "Mixed" : way == Shape::Way::Mirror ? "Mirror" : way == Shape::Way::Back ? "Reverse" : "Forward");
    reverseBtn.setStyle (togglesLit[1] ? Btn::active() : Btn::normal());
    {
        const auto start = model.shapes[(size_t) *targets.begin()].start;
        bool same = true;
        for (int k : targets) same = same && model.shapes[(size_t) k].start == start;
        startBtn.setButtonText (! same ? "Mixed" : start == Shape::Start::Bar ? "Bar" : start == Shape::Start::Beat ? "Beat" : "Free");
        startBtn.setStyle (same && start != Shape::Start::Free ? Btn::active() : Btn::normal());
    }
    lockBtn.setStyle (allLock ? Btn::locked() : Btn::normal());
    // what needs one shape (its square, its region and buffer) is disabled when none is selected
    for (Component* c : { (Component*) &quad, (Component*) &values, (Component*) &values2, (Component*) &values3, (Component*) &values4, (Component*) &bufferInfo })
    {
        c->setEnabled (! none);
        c->setAlpha (none ? 0.35f : 1.0f);
    }
    region.setEnabled (! none);
    region.setHint (none ? "Select a shape" : "");   // it dims itself
    volSlider.setValue (loudest, dontSendNotification);
    rotSlider.setValue (s.rotation, dontSendNotification);
    speedSlider.setValue (s.moveSpeed, dontSendNotification);
    chanceSlider.setValue (s.chance * 100.0f, dontSendNotification);
    chanceVal.setText (String (roundToInt (s.chance * 100.0f)) + " %");
    detuneSlider.setValue (s.detune * 100.0f, dontSendNotification);
    detuneVal.setText (s.detune <= 0 ? String ("off") : String::fromUTF8 ("\xc2\xb1") + String (roundToInt (s.detune * 100.0f)) + " ct");
    speedVal.setText ("x" + String (s.moveSpeed, 2));
    rotVal.setText (String (roundToInt (s.rotation)) + String::fromUTF8 ("\xc2\xb0"));
    fillSwatch.setColour (s.fill);
    values.setTooltip ("The copy of the loop that each point is: its pitch against the shape's, and how late it comes. off: there is no such point");
    for (auto* t : { &values2, &values3, &values4 }) t->setTooltip (values.getTooltip());
    {
        const float gain = ShellEngine::gainFor (loudest);
        volVal.setText (gain > 0 ? formatDb (Decibels::gainToDecibels (gain)) : formatDb (MIN_DB));
    }
    if (repaintShapes)
    {
        for (auto& b : shapeButtons) b->repaint();
        quad.repaint();
    }

    const double secs = model.bufferSeconds (i);
    if (shownRegionShape != i) { shownRegionShape = i; peaksShown = -1; region.editor.setPeaks (-1, {}); }
    region.setValues (s.regionStart, s.regionEnd, secs);
    const auto& in = model.info[(size_t) i];
    // the shape's buffer (the badge names the shape): length and name, next to Import
    bufferInfo.setText (secs > 0 ? formatSeconds (secs) + (in.name.isNotEmpty() ? String::fromUTF8 (" \xc2\xb7 ") + in.name : String())
                                 : String ("buffer empty"));
    bufferInfo.setTooltip ("Buffer " + String (i + 1) + ": "
                           + (model.bufferIsBuiltIn (i) ? "the sound " + in.builtIn + " of the first Shell, inside the app. Recording, importing or Clear all buffers replaces it"
                              : in.file != File() ? in.file.getFullPathName() : String ("in memory (written next to the session when you save it)")));

    bgBtn.setStyle ({ model.background, model.background.brighter (0.1f), line, slate700 });
    bgBtn.setTooltip ("Field colour #" + model.background.toDisplayString (false).toLowerCase() + ". Click to change it");
    {
        const auto& im = model.bgImage;
        String name = im.has() ? im.name : String ("Load Image");   // also when not found: its name and x (guide §3)
        if (name.length() > 26) name = name.substring (0, 25) + String::fromUTF8 ("\xe2\x80\xa6");
        imgBtn.setButtonText (name);
        imgAmount.setValue (im.amount * 100.0f, dontSendNotification);
        imgAmountVal.setText (String (roundToInt (im.amount * 100.0f)) + " %");
        imgFit.setState (im.crop);
        imgBtn.setTooltip (im.has() && ! im.valid() && ! model.isLoadingImage()
                               ? "Not found: \"" + im.name + "\". Click to choose another (the session keeps the link)"
                               : String ("Choose a PNG or JPG for the field's background (also: drop one on the window). Sessions link it, like the sounds"));
        if (im.has() != laidOutImage && getWidth() > 0)
        {
            resized();   // the Amount and Fit rows come or go
            if (auto* ic = findParentComponentOfClass<InspectorComponent>()) ic->resized();
        }
    }
    guidesBtn.setButtonText (model.guidesVisible ? "Hide Guides (G)" : "Show Guides (G)");
    guidesBtn.setStyle (model.guidesVisible ? Btn::normal() : Btn::active());
    editPathsBtn.setStyle (model.editPaths ? Btn::active() : Btn::normal());
    seqBtn.setButtonText (model.sequenceVisible ? "Hide Sequence (S)" : "Show Sequence (S)");
    seqBtn.setStyle (model.sequenceVisible ? Btn::normal() : Btn::active());
}

void InspectorContent::toggleOnCard (int which)
{
    const auto targets = model.cardTargets();
    auto isOn = [this, which] (int k)
    {
        const auto& s = model.shapes[(size_t) k];
        return which == 0 ? s.mute : s.lock;
    };
    bool all = true;
    for (int k : targets) all = all && isOn (k);
    if (which == 2) { model.setLocks (targets, ! all); return; }
    for (int k : targets) model.setMute (k, ! all);
}

void InspectorContent::nextStart()
{
    // Free, Beat, Bar, and round again; from different ones, all Free
    using Start = Shape::Start;
    const auto targets = model.cardTargets();
    const auto first = model.shapes[(size_t) *targets.begin()].start;
    bool same = true;
    for (int k : targets) same = same && model.shapes[(size_t) k].start == first;
    const auto next = ! same || first == Start::Bar ? Start::Free : first == Start::Free ? Start::Beat : Start::Bar;
    for (int k : targets) model.setLoopStart (k, next);
}

void InspectorContent::nextWay()
{
    // Forward, Reverse, Mirror, and round again; from different ones, all Forward
    using Way = Shape::Way;
    const auto targets = model.cardTargets();
    const auto first = model.shapes[(size_t) *targets.begin()].way();
    bool same = true;
    for (int k : targets) same = same && model.shapes[(size_t) k].way() == first;
    const auto next = ! same || first == Way::Mirror ? Way::Forward : first == Way::Forward ? Way::Back : Way::Mirror;
    for (int k : targets) model.setWay (k, next);
}

void InspectorContent::setVolumes (float loudest)
{
    const auto targets = model.cardTargets();
    if (targets.size() == 1) { volBase.clear(); model.setVolume (*targets.begin(), loudest); return; }
    // start again from the volumes as they are when the shapes changed or something else moved a volume
    bool fresh = volBase.size() != targets.size();
    for (int k : targets)
        fresh = fresh || volBase.count (k) == 0 || volSet.count (k) == 0 || std::abs (volSet[k] - model.volumeOf (k)) > 1.0e-5f;
    if (fresh)
    {
        volBase.clear();
        for (int k : targets) volBase[k] = model.volumeOf (k);
    }
    float top = 0;
    for (auto& [k, v] : volBase) top = std::max (top, v);
    volSet.clear();
    for (auto& [k, v] : volBase)
    {
        // the same ratio of volumes = the same difference in dB (gain = volume³); all silent: all to the slider
        model.setVolume (k, top > 1.0e-6f ? v * loudest / top : loudest);
        volSet[k] = model.volumeOf (k);
    }
}

void InspectorContent::syncParams()
{
    const ScopedValueSetter<bool> svs (updating, true);
    const int lo = (int) std::lround (model.param ("pitchMin")), hi = (int) std::lround (model.param ("pitchMax"));
    pitchRange.setMinAndMaxValues (lo, std::max (hi, lo + 1), dontSendNotification);
    pitchVal.setText ((lo > 0 ? "+" : "") + String (lo) + " to " + (hi > 0 ? "+" : "") + String (hi) + " st");
    const int g = (int) std::lround (model.param ("pitchGrid"));
    gridBox.setSelectedItemIndex (g, dontSendNotification);
    scaleBox.setSelectedItemIndex ((int) std::lround (model.param ("scale")), dontSendNotification);
    ixi::ui::enableMenu (scaleBox, g == (int) PitchGrid::Scale);   // the shortcuts go on working (guide §10)
    pitchRow.seg.setState (model.flag ("pitchOn"));
    syncRow.seg.setState (model.flag ("syncToHost"));
    limiterRow.seg.setState (model.flag ("limiter"));
    smoothRow.seg.setState (model.flag ("smoothLoops"));
    overdubBtn.setStyle (model.flag ("overdub") ? Btn::active() : Btn::normal());
    syncFoldBadges();
}

void InspectorContent::mouseDoubleClick (const MouseEvent& e)
{
    if (e.eventComponent == &pitchRange)
    {
        setParam ("pitchMin", -12.0f);
        setParam ("pitchMax", 12.0f);
        syncParams();
    }
}

void InspectorContent::syncSampling()
{
    const ScopedValueSetter<bool> svs (updating, true);
    recSourceBox.setSelectedItemIndex ((int) model.recSource(), dontSendNotification);
    const float gain = model.recGainDb();
    recGain.setValue (gain, dontSendNotification);
    recGain.setDoubleClickReturnValue (true, kRecGainDefaultDb[jlimit (0, kNumRecSources - 1, (int) model.recSource())]);
    recGainVal.setText ((gain > 0.05f ? "+" : "") + String (gain, 1) + " dB");
    lastRecTick = 0;
    tick();
}

void InspectorContent::updateLimiterBadge (float db, double now)
{
    if (db <= limiterMost || now - limiterWhen > 1000.0) { limiterMost = db; limiterWhen = now; }
    const bool show = model.settingsOpen && limiterMost <= -0.1f;
    if (show)
    {
        limiterBadge.set (String (limiterMost, 1) + " dB", Badge::Tone::warn);
        limiterBadge.setBounds (limiterRow.name.getX() + 48, limiterRow.name.getY() + 2, limiterBadge.getIdealWidth(), 16);
    }
    limiterBadge.setVisible (show);
}

void InspectorContent::tick()
{
    const double now = Time::getMillisecondCounterHiRes();
    float l = 0, r = 0;
    model.takeInputPeaks (l, r);
    const auto src = model.recSource();
    const bool stereo = src == RecSource::Output || src == RecSource::InputPlusOutput || (src == RecSource::Input12 && model.numInputs.load() != 1);
    recMeter.update (l, r, stereo, 1.0 / 15.0);

    updateLimiterBadge (model.takeReductionDb(), now);
    if (const bool on = model.sceneProgress() >= 0.0f; on || sceneMoving) { sceneMoving = on; sceneButtons[(size_t) model.sceneBound()]->repaint(); }

    // the shown shape moves (paths) and its buffer fills while it records
    const int i = model.shown;
    if (model.shapes[(size_t) i].vertexMoving()) for (auto& b : shapeButtons) b->repaint();   // the quad repaints itself
    const auto& peaks = model.peaksOf (i);
    if (const int key = model.info[(size_t) i].peaksKey; key != peaksShown) { peaksShown = key; region.editor.setPeaks (key, peaks); }   // it draws itself again each time, while it is off
    if (model.recSlot() >= 0 || model.isSampling()) for (auto& b : shapeButtons) b->repaint();

    if (now - lastRecTick >= 250)
    {
        lastRecTick = now;
        const auto st = model.samplerState();
        const bool on = model.isSampling();
        recBlink = ! recBlink;
        if (st == SamplerState::Recording)
        {
            const int slot = std::max (0, model.recSlot());
            recBadge.set (String::fromUTF8 ("\xe2\x97\x8f REC ") + String (slot + 1) + "/8", Badge::Tone::bad);
            recBadge.setTooltip ("Recording slot " + String (slot + 1) + ". When it ends, the sound goes to the next shape that is not protected");
        }
        else if (on) { recBadge.set ("NEXT BEAT", Badge::Tone::warn); recBadge.setTooltip ("Starts on the next beat (Play must be on)"); }
        else { recBadge.set ("READY", Badge::Tone::neutral); recBadge.setTooltip ("Sampling is off"); }
        if (on)
        {
            recBtn.setStyle (Btn::rec());
            recBtn.setButtonText (String::fromUTF8 (recBlink ? "\xe2\x96\xa0 " : "   ") + "Stop (R)");
        }
        else
        {
            recBtn.setStyle (Btn::danger());
            recBtn.setButtonText (String::fromUTF8 ("\xe2\x97\x8f Sample (R)"));
        }
        const int bw = recBadge.getIdealWidth();
        if (recBadge.getWidth() != bw && recBadge.getWidth() > 0)
            recBadge.setBounds (recBadge.getRight() - bw, recBadge.getY(), bw, recBadge.getHeight());
        // the vertex values follow vertex paths, and parameters can change from the host (automation)
        Txt* const each[] = { &values, &values2, &values3, &values4 };
        for (int k = 0; k < 4; ++k) each[k]->setText (String (k + 1) + "  " + model.copyText (i, k));
        syncFromModel (false);
        syncParams();
    }
}

void InspectorContent::paint (Graphics& g)
{
    cards.paint (g);
    // the folding cards' triangles: closed ▸, open ▾ (8 px, before the title)
    for (int card = 0; card < 4; ++card)
    {
        const bool open = card == 0 ? model.sessionsOpen : card == 1 ? model.settingsOpen : card == 2 ? model.shapeOpen : model.scenesOpen;
        const auto c = Rectangle<float> ((float) foldLine (card).getX() + 10.0f, (float) foldLine (card).getY() + (float) FoldHead::kPad + 3.0f, 8.0f, 8.0f);
        Path tri;
        if (open) tri.addTriangle (c.getX(), c.getY() + 1.0f, c.getRight(), c.getY() + 1.0f, c.getCentreX(), c.getBottom() - 0.5f);
        else tri.addTriangle (c.getX() + 1.0f, c.getY(), c.getX() + 1.0f, c.getBottom(), c.getRight() - 0.5f, c.getCentreY());
        g.setColour (muted);
        g.fillPath (tri);
    }
    // the colours of the selected shapes before SHAPE (guide §3)
    {
        float x = (float) shapeHeadRow.getX();
        const float w = chipColours.size() == 1 ? 14.0f : 9.0f;
        for (auto c : chipColours)
        {
            const auto r = Rectangle<float> (x, (float) shapeHeadRow.getY(), w, 14.0f);
            g.setColour (c);
            g.fillRoundedRectangle (r, 3.0f);
            g.setColour (c.darker (0.35f).withAlpha (0.6f));   // the near-white shape still shows on the white card
            g.drawRoundedRectangle (r.reduced (0.5f), 2.5f, 1.0f);
            x += w + 2.0f;
        }
    }
    if (! pitchScale.isVisible()) return;
    g.setColour (muted);
    g.setFont (mono (9.0f));
    const auto sr = pitchScale.getBounds();
    g.drawText ("-36", sr, Justification::centredLeft);
    g.drawText ("0 st", sr, Justification::centred);
    g.drawText ("+36", sr, Justification::centredRight);
}

namespace
{
constexpr int cardPad = 8, btnH = 24, rowH = 24;

/** What the cards are laid out with: the card's left edge and width, the same inside it, and how far down it has come. */
struct Column
{
    explicit Column (Rectangle<int> card) : x0 (card.getX()), cw (card.getWidth()), ix (x0 + 10), iw (cw - 20), y (card.getY()) {}
    const int x0, cw, ix, iw;
    int y;

    void labelled (Component& lbl, Component& c, Component* value, int lw, int vw, int h)
    {
        lbl.setBounds (ix, y, lw, h);
        if (value != nullptr) value->setBounds (ix + iw - vw, y, vw, h);
        c.setBounds (ix + lw + 6, y, iw - lw - 6 - (value != nullptr ? vw + 6 : 0), h);
        y += h;
    }
    void rowOf (std::initializer_list<Component*> cs, int h)
    {
        const int n = (int) cs.size(), gap = 6, w = (iw - gap * (n - 1)) / n;
        int x = ix, k = 0;
        for (auto* c : cs) { c->setBounds (x, y, k == n - 1 ? ix + iw - x : w, h); x += w + gap; ++k; }
        y += h;
    }
};
} // namespace

void InspectorContent::resized()
{
    laidOutOpen = { { model.sessionsOpen, model.settingsOpen, model.shapeOpen, model.scenesOpen } };
    cards.setOpen ("shape", model.shapeOpen);
    cards.setOpen ("scenes", model.scenesOpen);
    cards.setOpen ("sessions", model.sessionsOpen);
    cards.setOpen ("settings", model.settingsOpen);
    contentHeight = cards.layOut (8, 6, getWidth() - 16);
    tick();
    repaint();
}

void InspectorContent::foldHead (Heading& h, Badge& b, bool open, Rectangle<int>& line, Rectangle<int> card)
{
    // a click on the title line folds the card; a triangle before the title (guide)
    const int ix = card.getX() + 10, iw = card.getWidth() - 20, y = card.getY() + cardPad;
    line = card.withHeight (cardPad + 14 + (open ? 6 : cardPad));
    h.setBounds (ix + 12, y, h.getIdealWidth(), 14);
    b.setVisible (! open && b.getText().isNotEmpty());   // open: its controls say the same
    const int bw = std::min (b.getIdealWidth(), iw - 12 - h.getIdealWidth() - 8);
    b.setBounds (ix + iw - bw, y - 1, bw, 16);
}

int InspectorContent::layShape (Rectangle<int> area)
{
    Column at (area);
    auto& y = at.y;
    const int x0 = at.x0, cw = at.cw, ix = at.ix, iw = at.iw;
    auto sep = [&] { y += 6; cards.separator (y); y += 5; };
    shapeFold = { x0, y, cw, cardPad + 14 + (model.shapeOpen ? 6 : cardPad) };
    y += cardPad;
    {
        const int bw = shapeBadge.getIdealWidth();
        shapeHeadRow = { ix + 12, y, iw - 12, 14 };
        placeShapeHead();
        shapeBadge.setBounds (ix + iw - std::max (bw, 120), y - 1, std::max (bw, 120), 16);
        y += 14 + 6;
    }
    {
        const int gap = 3, bw = (iw - gap * (NUM_SHAPES - 1)) / NUM_SHAPES;
        for (int i = 0; i < NUM_SHAPES; ++i)
            shapeButtons[(size_t) i]->setBounds (ix + i * (bw + gap), y, i == NUM_SHAPES - 1 ? ix + iw - (ix + i * (bw + gap)) : bw, bw + 2);
        y += bw + 2 + 6;
    }
    // the values of the points, whose window is over the field (ShellEditor::placeSquare)
    values.setBounds (ix, y, iw / 2, 13);
    values2.setBounds (ix + iw / 2, y, iw - iw / 2, 13);
    y += 13;
    values3.setBounds (ix, y, iw / 2, 13);
    values4.setBounds (ix + iw / 2, y, iw - iw / 2, 13);
    y += 13 + 5;
    at.rowOf ({ &editPathsBtn, &clearMoveBtn }, btnH);
    y += 4;
    at.rowOf ({ &muteBtn, &soloBtn, &reverseBtn, &startBtn }, btnH);
    y += 4;
    at.rowOf ({ &lockBtn, &resetBtn, &randomBtn }, btnH);
    y += 4;
    at.labelled (volLbl, volSlider, &volVal, 52, 56, 20);
    y += 1;   // two slider rows next to each other: 1 px (guide §3, "Side panel measures")
    at.labelled (detuneLbl, detuneSlider, &detuneVal, 52, 56, 20);
    y += 1;
    at.labelled (chanceLbl, chanceSlider, &chanceVal, 52, 56, 20);
    y += 1;
    at.labelled (rotLbl, rotSlider, &rotVal, 52, 56, 20);
    y += 1;
    at.labelled (speedLbl, speedSlider, &speedVal, 52, 56, 20);
    y += 3;
    fillLbl.setBounds (ix, y + 2, 52, 20);
    fillSwatch.setBounds (ix + 64, y + 2, 34, 20);
    randomFillBtn.setBounds (ix + 64 + 34 + 8, y, iw - 64 - 34 - 8, btnH);
    y += btnH;
    sep();
    region.setBounds (ix, y, iw, RegionSection::kHeight);
    y += RegionSection::kHeight + 4;
    {
        // the buffer: what it has, and under it Import and Clear sound
        bufferInfo.setBounds (ix, y, iw, 13);
        y += 13 + 3;
        at.rowOf ({ &importBtn, &clearSoundBtn }, btnH);
        y += cardPad;
    }
    return y;
}

int InspectorContent::laySampling (Rectangle<int> area)
{
    Column at (area);
    auto& y = at.y;
    const int ix = at.ix, iw = at.iw;
    auto sep = [&] { y += 6; cards.separator (y); y += 5; };
    y += cardPad;
    {
        const int bw = recBadge.getIdealWidth();
        recBadge.setBounds (ix + iw - bw, y - 1, bw, 16);
        const int titleW = samplingHead.getIdealWidth() + 8;
        samplingHead.setBounds (ix, y, titleW, 14);
        const int slotW = (int) std::ceil (textWidth (mono (9.0f), String::fromUTF8 ("\xe2\x97\x8f REC 8/8"))) + 14;
        recMeter.setBounds (ix + titleW, y + 2, iw - titleW - slotW - 8, 10);
        y += 14 + 6;
    }
    at.labelled (recSourceLbl, recSourceBox, nullptr, 52, 0, 22);
    y += 4;
    at.labelled (recGainLbl, recGain, &recGainVal, 52, 56, 20);
    y += 6;
    recBtn.setBounds (ix, y, iw - 126, 24);
    overdubBtn.setBounds (ix + iw - 120, y, 70, 24);
    undoBtn.setBounds (ix + iw - 44, y, 44, 24);
    y += 24;
    sep();
    at.rowOf ({ &clearBtn, &seqBtn }, btnH);
    y += cardPad;
    return y;
}

int InspectorContent::layScenes (Rectangle<int> area)
{
    Column at (area);
    auto& y = at.y;
    const int ix = at.ix, iw = at.iw;
    foldHead (scenesHead, scenesBadge, model.scenesOpen, scenesFold, area);
    y += cardPad + 14 + 6;
    const int gap = 3, bw = (iw - gap * (NUM_SCENES - 1)) / NUM_SCENES;
    for (int i = 0; i < NUM_SCENES; ++i)
        sceneButtons[(size_t) i]->setBounds (ix + i * (bw + gap), y, i == NUM_SCENES - 1 ? iw - i * (bw + gap) : bw, btnH);
    y += btnH + 4;
    at.rowOf ({ &loadSceneBtn, &saveSceneBtn }, btnH);
    y += 4;
    at.labelled (sceneTimeLbl, sceneTime, &sceneTimeVal, 52, 56, 20);
    at.labelled (sceneBarsLbl, sceneBarsBox, nullptr, 52, 0, 22);
    y += cardPad;
    return y;
}

int InspectorContent::laySessions (Rectangle<int> area)
{
    Column at (area);
    auto& y = at.y;
    const int ix = at.ix, iw = at.iw;
    foldHead (sessionsHead, sessionsBadge, model.sessionsOpen, sessionsFold, area);
    y += cardPad + 14 + (model.sessionsOpen ? 6 : 0);
    sessionRow.setVisible (model.sessionsOpen);
    if (model.sessionsOpen)
    {
        sessionRow.setBounds (ix, y, iw, ixi::SessionRow::idealHeight);
        y += ixi::SessionRow::idealHeight;
    }
    y += cardPad;
    return y;
}

int InspectorContent::laySettings (Rectangle<int> area)
{
    Column at (area);
    auto& y = at.y;
    const int ix = at.ix, iw = at.iw;
    auto sep = [&] { y += 6; cards.separator (y); y += 5; };
    auto row = [&] (ToggleRow& r)
    {
        r.name.setBounds (ix, y + 2, iw - 84, 20);
        r.seg.setBounds (ix + iw - 76, y + 2, 76, 20);
        y += rowH;
    };
    foldHead (settingsHead, settingsBadge, model.settingsOpen, settingsFold, area);
    y += cardPad + 14 + (model.settingsOpen ? 6 : 0);
    for (Component* c : { (Component*) &pitchLbl, (Component*) &pitchVal, (Component*) &pitchRange, (Component*) &pitchScale,
                          (Component*) &gridLbl, (Component*) &gridBox, (Component*) &scaleBox, (Component*) &bgLbl, (Component*) &bgBtn,
                          (Component*) &guidesBtn, (Component*) &pitchRow.name,
                          (Component*) &pitchRow.seg, (Component*) &syncRow.name, (Component*) &syncRow.seg, (Component*) &smoothRow.name, (Component*) &smoothRow.seg, (Component*) &limiterRow.name, (Component*) &limiterRow.seg,
                          (Component*) &resetDefaultsBtn,
                          (Component*) &imgLbl, (Component*) &imgBtn, (Component*) &imgClearBtn, (Component*) &imgAmountLbl, (Component*) &imgAmount,
                          (Component*) &imgAmountVal, (Component*) &imgFitLbl, (Component*) &imgFit })
        c->setVisible (model.settingsOpen);
    if (! model.settingsOpen)
    {
        limiterBadge.setVisible (false);
        return y + cardPad;
    }
    pitchLbl.setBounds (ix, y, iw - 100, 16);
    pitchVal.setBounds (ix + iw - 100, y, 100, 16);
    y += 16;
    pitchRange.setBounds (ix - 5, y, iw + 10, 22);
    y += 21;
    pitchScale.setBounds (ix, y, iw, 12);
    y += 12 + 4;
    {
        auto r = Rectangle<int> (ix, y, iw, 22);
        gridLbl.setBounds (r.removeFromLeft (38));
        r.removeFromLeft (6);
        gridBox.setBounds (r.removeFromLeft (92));
        r.removeFromLeft (6);
        scaleBox.setBounds (r);
        y += 22;
    }
    sep();
    {
        const int half = (iw - 6) / 2;
        bgLbl.setBounds (ix, y, 70, btnH);
        bgBtn.setBounds (ix + 72, y + 2, 28, btnH - 4);
        guidesBtn.setBounds (ix + iw - half, y, half, btnH);
        y += btnH;
    }
    {
        // Image (guide §3): Load Image / its name | x; with an image, Amount and Fit
        const bool has = model.bgImage.has();
        laidOutImage = has;
        y += 5;
        imgLbl.setBounds (ix, y, 52, btnH);
        imgClearBtn.setVisible (has);
        if (has) imgClearBtn.setBounds (ix + iw - 22, y + 1, 22, btnH - 2);
        imgBtn.setBounds (ix + 58, y, iw - 58 - (has ? 28 : 0), btnH);
        y += btnH;
        for (Component* c : { (Component*) &imgAmountLbl, (Component*) &imgAmount, (Component*) &imgAmountVal, (Component*) &imgFitLbl, (Component*) &imgFit })
            c->setVisible (has);
        if (has)
        {
            y += 5;
            imgAmountLbl.setBounds (ix, y, 52, 20);
            imgAmountVal.setBounds (ix + iw - 44, y, 44, 20);
            imgAmount.setBounds (ix + 58, y, iw - 58 - 50, 20);
            y += 20 + 5;
            imgFitLbl.setBounds (ix, y + 2, 52, 20);
            const int fw = std::max (imgFit.getIdealWidth(), 110);
            imgFit.setBounds (ix + iw - fw, y + 2, fw, 20);
            y += rowH;
        }
    }
    sep();
    y -= 2;
    row (pitchRow);
    row (syncRow);
    row (smoothRow);
    row (limiterRow);
    updateLimiterBadge (0.0f, Time::getMillisecondCounterHiRes());
    y += 5;   // between the widgets of a card (no separator: it is a long panel)
    resetDefaultsBtn.setBounds (ix + iw - 104, y, 104, 20);   // the last row (guide §5)
    y += 20 + cardPad;
    return y;
}


} // namespace shell
