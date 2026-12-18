// Shell — right panel. SPDX-License-Identifier: GPL-3.0-or-later
#include "InspectorComponent.h"

namespace shell
{
using namespace juce;
using namespace ixi::ui;

// ---------------------------------------------------------------- look: two-value slider
void ShellLookAndFeel::drawLinearSlider (Graphics& g, int x, int y, int w, int h, float pos, float minPos, float maxPos,
                                            Slider::SliderStyle style, Slider& s)
{
    if (style != Slider::TwoValueHorizontal)
    {
        IxiLookAndFeel::drawLinearSlider (g, x, y, w, h, pos, minPos, maxPos, style, s);
        return;
    }
    const float cy = (float) y + (float) h * 0.5f;
    auto track = Rectangle<float> ((float) x, cy - 2.0f, (float) w, 4.0f);
    g.setColour (slate200);
    g.fillRoundedRectangle (track, 2.0f);
    g.setColour (fg);
    g.fillRect (Rectangle<float> (minPos, cy - 2.0f, maxPos - minPos, 4.0f));
    const float r = 6.5f;
    for (float p : { minPos, maxPos })
    {
        g.setColour (s.isMouseOverOrDragging() ? slate700 : fg);
        g.fillEllipse (p - r, cy - r, r * 2, r * 2);
        g.setColour (Colours::white);
        g.drawEllipse (p - r + 0.5f, cy - r + 0.5f, r * 2 - 1, r * 2 - 1, 1.0f);
    }
}

// ---------------------------------------------------------------- RecMeter (from Lauki)
static constexpr float RM_MIN = -60, RM_MAX = 6, RM_FLOOR = -90, RM_FALL = 22;

float RecMeter::xOf (float db) const
{
    return 1.0f + (jlimit (RM_MIN, RM_MAX, db) - RM_MIN) / (RM_MAX - RM_MIN) * ((float) getWidth() - 2.0f);
}

void RecMeter::update (float pl, float pr, bool st, float thr, double dt)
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
    stereo = st; threshold = thr;
    String key;
    key << (int) st << roundToInt (xOf (thr)) << "|";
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
    if (threshold > kRecThresholdOff + 0.5f)
    {
        g.setColour (Colour (0xfffbbf24));
        g.fillRect (xOf (threshold) - 1.0f, 0.0f, 2.0f, h);
    }
}

// ---------------------------------------------------------------- ShapeButton
void ShapeButton::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (1.0f);
    const bool isShown = model.shown == index;
    g.setColour (isShown ? Colours::white : slate50);
    g.fillRoundedRectangle (r, 3.0f);
    g.setColour (isShown ? slate700 : slate200);
    g.drawRoundedRectangle (r, 3.0f, isShown ? 1.5f : 1.0f);
    const float s = std::min (r.getWidth(), r.getHeight()) - 10.0f;
    drawShape (g, Rectangle<float> (s, s).withCentre (r.getCentre()), model.quadOf (index),
               SHAPE_COLOURS[index].withAlpha (model.shapes[(size_t) index].mute ? 0.25f : 1.0f), 1.2f);
    if (model.selected.count (index) > 0)
    {
        g.setColour (Colour (0xff2563eb));
        g.fillRect (r.getX() + 4, r.getBottom() - 3, r.getWidth() - 8, 2.0f);
    }
    if (model.recSlot() == index)
    {
        g.setColour (Colour (0xff00c000));
        g.drawRoundedRectangle (r.reduced (1.5f), 3.0f, 1.5f);
    }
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
    add ({ &shapeHead, &shapeBadge, &quad, &values, &values2, &muteBtn, &reverseBtn, &lockBtn, &importBtn, &resetBtn, &randomBtn,
           &region, &bufferInfo, &volLbl, &volSlider, &volVal });
    volLbl.setText ("Volume");
    volSlider.setRange (0.0, 1.0, 0.0);
    volSlider.setDoubleClickReturnValue (true, DEFAULT_VOLUME);
    volSlider.setTooltip ("This shape's volume, also its size on the field (mouse wheel over a shape). "
                          "With the shape selected, every selected shape. Double-click: back to the default");
    volSlider.onValueChange = [this]
    {
        if (updating) return;
        const auto targets = model.selected.count (model.shown) > 0 ? model.selected : std::set<int> { model.shown };
        for (int k : targets) model.setVolume (k, (float) volSlider.getValue());
    };
    for (int i = 0; i < NUM_SHAPES; ++i)
    {
        auto b = std::make_unique<ShapeButton> (model, i);
        b->onMenu = [this] (int k) { if (onShapeMenu) onShapeMenu (k); };
        addAndMakeVisible (*b);
        shapeButtons.push_back (std::move (b));
    }
    values.setTooltip ("Each vertex's distance in from its own corner. 1H tremolo rate, 1V tremolo depth, 2H flanger delay, "
                       "2V flanger feedback, 3H flanger depth, 3V flanger speed, 4H flanger level (4V does nothing, as the original)");
    values2.setTooltip (values.getTooltip());
    muteBtn.setTooltip ("Mute this shape (also in its right-click menu)");
    muteBtn.onClick = [this] { model.setMute (model.shown, ! model.shapes[(size_t) model.shown].mute); };
    reverseBtn.setTooltip ("Play its buffer backwards");
    reverseBtn.onClick = [this] { model.setReverse (model.shown, ! model.shapes[(size_t) model.shown].reverse); };
    lockBtn.setTooltip ("Lock its sound: sampling skips this buffer (without taking time)");
    lockBtn.onClick = [this] { model.setLock (model.shown, ! model.shapes[(size_t) model.shown].lock); };
    importBtn.setTooltip ("Import an audio file into this shape's buffer (into every selected shape if it is one of them). "
                          "Also: drop audio files on the window");
    importBtn.onClick = [this]
    {
        if (onImport) onImport (model.selected.count (model.shown) > 0 ? model.selected : std::set<int> { model.shown });
    };
    resetBtn.setTooltip ("Back to the square: no effects (also: double-click the shape or the square)");
    resetBtn.onClick = [this] { model.resetQuad (model.shown); };
    randomBtn.setTooltip ("Four random vertices: random effects");
    randomBtn.onClick = [this] { model.randomQuad (model.shown); };
    region.editor.onChange = [this] (float s, float e) { if (! updating) model.setRegion (model.shown, s, e); };

    // ---------------- SAMPLING
    add ({ &samplingHead, &recBadge, &recMeter });
    recMeter.setTooltip ("Level of the chosen source (the amber mark is the Start at level)");
    recSourceLbl.setText ("Source");
    for (int i = 0; i < kNumRecSources; ++i) recSourceBox.addItem (kRecSourceNames[i], i + 1);
    recSourceBox.setTooltip ("What to sample: an input of the sound card (in a plugin, of the host), Shell's output or both");
    recSourceBox.onChange = [this] { if (! updating) model.setRecSource ((RecSource) recSourceBox.getSelectedItemIndex()); };
    recStartLbl.setText ("Start at");
    recThreshold.setRange (kRecThresholdOff, 0.0, 1.0);
    recThreshold.setTooltip ("Wait until the sound reaches this level, then start at once (all the way left = off: start on the next beat)");
    recThreshold.onValueChange = [this] { if (! updating) model.setRecThresholdDb ((float) recThreshold.getValue()); };
    recBtn.setTooltip (String::fromUTF8 ("Sampling on / off (R, or click sample \xe2\x86\x92 on the field): slot 1 records into buffer 1 "
                                         "as many beats as it is long, then slot 2 into buffer 2... round the eight, until you stop it"));
    recBtn.onClick = [this] { model.toggleSampling(); };
    clearBtn.setTooltip ("Empty the eight buffers (click twice)");
    clearBtn.onConfirm = [this] { model.clearAllBuffers(); };
    recHelp.setText (String::fromUTF8 ("Slot lengths and BPM: the bar at the top of the field."));
    add ({ &recSourceLbl, &recSourceBox, &recStartLbl, &recThreshold, &recStartVal, &recBtn, &clearBtn, &recHelp });

    // ---------------- SETTINGS & SESSIONS (ixi template)
    add ({ &settingsHead, &sessionRow });
    sessionRow.onSelect = [this] (int i) { model.notifyToast (model.selectSession (i)); };
    sessionRow.onRemove = [this] (int i) { model.notifyToast (model.store.remove (i)); rebuildSessions(); };
    sessionRow.onSave = [this] { if (onSaveSession) onSaveSession(); };
    sessionRow.onImport = [this] { if (onImportSession) onImportSession(); };
    sessionRow.onNew = [this] { model.newSession(); };
    sessionRow.onReset = [this] { model.resetToDefault(); };

    pitchLbl.setText ("Pitch Range");
    pitchLbl.setTooltip ("Pitch at the left and right edges of the field, in semitones (0 = the buffer as it is)");
    pitchScale.setFont (mono (9.0f));
    pitchScale.setColour (muted);
    pitchRange.setRange (-36, 36, 1);
    pitchRange.setTooltip ("Bottom = minimum, Top = maximum. Double-click: reset to +/-12 st");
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
    initRow (effectsRow, "Effects", "On: each shape's quad drives its flanger and tremolo. Off: every buffer plays dry");
    effectsRow.seg.onChange = [this] (bool on) { if (! updating) setParam ("effectsOn", on ? 1.0f : 0.0f); syncParams(); };
    initRow (pitchRow, "Pitch", "On: left / right on the field = pitch. Off: every buffer plays as it is");
    pitchRow.seg.onChange = [this] (bool on) { if (! updating) setParam ("pitchOn", on ? 1.0f : 0.0f); syncParams(); };
    initRow (syncRow, "Sync to host", "In a plugin: the host's tempo and transport drive the sequence and Play (when the host gives them)");
    syncRow.seg.onChange = [this] (bool on) { if (! updating) setParam ("syncToHost", on ? 1.0f : 0.0f); syncParams(); };

    model.addListener (this);
    rebuildSessions();
    syncSampling();
    setSize (300, 900);
    syncFromModel();
    syncParams();
}

InspectorContent::~InspectorContent() { model.removeListener (this); }

void InspectorContent::rebuildSessions()
{
    const ScopedLock sl (model.store.lock);
    sessionRow.setSessions (model.store.displayNames(), model.store.selectedIndex());
}

void InspectorContent::syncFromModel()
{
    const ScopedValueSetter<bool> svs (updating, true);
    const int i = model.shown;
    const auto& s = model.shapes[(size_t) i];
    shapeBadge.set ("SHAPE " + String (i + 1) + " " + String (SHAPE_COLOUR_NAMES[i]).toUpperCase(), Badge::Tone::info);
    shapeBadge.setTooltip ("The shape shown here (the last one clicked)" + String (model.selected.size() > 1 ? ": " + String ((int) model.selected.size()) + " shapes selected" : String()));
    muteBtn.setStyle (s.mute ? Btn::active() : Btn::normal());
    reverseBtn.setStyle (s.reverse ? Btn::active() : Btn::normal());
    lockBtn.setStyle (s.lock ? Btn::locked() : Btn::normal());
    volSlider.setValue (s.volume, dontSendNotification);
    {
        const float gain = ShellEngine::gainFor (s.volume);
        volVal.setText (gain > 0 ? formatDb (Decibels::gainToDecibels (gain)) : formatDb (MIN_DB));
    }
    for (auto& b : shapeButtons) b->repaint();
    quad.repaint();

    const double secs = model.bufferSeconds (i);
    if (shownRegionShape != i) { shownRegionShape = i; region.editor.setPeaks (-1, {}); }
    region.setValues (s.regionStart, s.regionEnd, secs);
    const auto& in = model.info[(size_t) i];
    bufferInfo.setText ("buffer " + String (i + 1) + ": " + (secs > 0 ? formatSeconds (secs) + (in.name.isNotEmpty() ? String::fromUTF8 (" \xc2\xb7 ") + in.name : String())
                                                                    : String ("empty")));
    bufferInfo.setTooltip (in.file != File() ? in.file.getFullPathName() : String ("In memory (written next to the session when you save it)"));

    bgBtn.setStyle ({ model.background, model.background.brighter (0.1f), line, slate700 });
    bgBtn.setTooltip ("Field colour #" + model.background.toDisplayString (false).toLowerCase() + ". Click to change it");
    guidesBtn.setButtonText (model.guidesVisible ? "Hide Guides (G)" : "Show Guides (G)");
    guidesBtn.setStyle (model.guidesVisible ? Btn::normal() : Btn::active());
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
    scaleBox.setEnabled (g == (int) PitchGrid::Scale);
    effectsRow.seg.setState (model.flag ("effectsOn"));
    pitchRow.seg.setState (model.flag ("pitchOn"));
    syncRow.seg.setState (model.flag ("syncToHost"));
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
    const float thr = model.recThresholdDb();
    recThreshold.setValue (thr, dontSendNotification);
    recStartVal.setText (thr <= kRecThresholdOff + 0.5f ? String ("off") : String (roundToInt (thr)) + " dB");
    lastRecTick = 0;
    tick();
}

void InspectorContent::tick()
{
    const double now = Time::getMillisecondCounterHiRes();
    float l = 0, r = 0;
    model.takeInputPeaks (l, r);
    const auto src = model.recSource();
    const bool stereo = src == RecSource::Output || src == RecSource::InputPlusOutput || (src == RecSource::Input12 && model.numInputs.load() != 1);
    recMeter.update (l, r, stereo, model.recThresholdDb(), 1.0 / 15.0);

    // the shown shape moves (paths) and its buffer fills while it records
    const int i = model.shown;
    if (model.shapes[(size_t) i].vertexMoving()) { quad.repaint(); for (auto& b : shapeButtons) b->repaint(); }
    const auto& peaks = model.peaksOf (i);
    region.editor.setPeaks (model.info[(size_t) i].peaksKey, peaks);
    if (model.recSlot() >= 0 || model.isSampling()) for (auto& b : shapeButtons) b->repaint();

    if (now - lastRecTick >= 250)
    {
        lastRecTick = now;
        const auto st = model.samplerState();
        const bool on = model.isSampling();
        recBlink = ! recBlink;
        if (st == SamplerState::Recording)
        {
            const int slot = model.recSlot();
            recBadge.set (String::fromUTF8 ("\xe2\x97\x8f REC ") + String (slot + 1) + "/8", Badge::Tone::bad);
            recBadge.setTooltip (String ("Recording slot ") + String (slot + 1) + " into buffer " + String (slot + 1) + " (" + SHAPE_COLOUR_NAMES[slot] + ")");
        }
        else if (on && st == SamplerState::WaitingInput) { recBadge.set ("WAITING", Badge::Tone::warn); recBadge.setTooltip ("Waiting for the source to reach the Start at level"); }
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
        if (recBadge.getWidth() != bw && ! cards.empty())
            recBadge.setBounds (recBadge.getRight() - bw, recBadge.getY(), bw, recBadge.getHeight());
        // the vertex values follow vertex paths, and parameters can change from the host (automation)
        const auto v = ShellEngine::quadValues (model.quadOf (i).data());
        auto f = [] (float x) { return String (roundToInt (x)).paddedLeft (' ', 3); };
        values.setText ("1H " + f (v[0]) + "  1V " + f (v[1]) + "  2H " + f (v[2]) + "  2V " + f (v[3]));
        values2.setText ("3H " + f (v[4]) + "  3V " + f (v[5]) + "  4H " + f (v[6]) + "  4V " + f (v[7]));
        syncFromModel();
        syncParams();
    }
}

void InspectorContent::paint (Graphics& g)
{
    for (auto& c : cards) paintCard (g, c);
    for (auto& [ci, y] : separators) if (ci < (int) cards.size()) paintSeparator (g, cards[(size_t) ci], y);
    g.setColour (muted);
    g.setFont (mono (9.0f));
    const auto sr = pitchScale.getBounds();
    g.drawText ("-36", sr, Justification::centredLeft);
    g.drawText ("0 st", sr, Justification::centred);
    g.drawText ("+36", sr, Justification::centredRight);
}

void InspectorContent::resized()
{
    const int W = getWidth();
    cards.clear();
    separators.clear();
    constexpr int cardGap = 6, cardPad = 8, btnH = 24, btnGap = 5, rowH = 24;
    int y = cardGap;
    const int x0 = 8, cw = W - 16, ix = x0 + 10, iw = cw - 20;
    auto sep = [&] { y += 6; separators.push_back ({ (int) cards.size(), y }); y += 5; };
    auto head = [&] (Heading& h, Badge* b)
    {
        h.setBounds (ix, y, h.getIdealWidth(), 14);
        if (b != nullptr) { const int bw = b->getIdealWidth(); b->setBounds (ix + iw - bw, y - 1, bw, 16); }
        y += 14 + 6;
    };
    auto row = [&] (ToggleRow& r)
    {
        r.name.setBounds (ix, y + 2, iw - 84, 20);
        r.seg.setBounds (ix + iw - 76, y + 2, 76, 20);
        y += rowH;
    };
    auto labelled = [&] (Txt& lbl, Component& c, Component* value, int lw, int vw, int h)
    {
        lbl.setBounds (ix, y, lw, h);
        if (value != nullptr) value->setBounds (ix + iw - vw, y, vw, h);
        c.setBounds (ix + lw + 6, y, iw - lw - 6 - (value != nullptr ? vw + 6 : 0), h);
        y += h;
    };
    auto rowOf = [&] (std::initializer_list<Component*> cs, int h)
    {
        const int n = (int) cs.size(), gap = 6, w = (iw - gap * (n - 1)) / n;
        int x = ix, k = 0;
        for (auto* c : cs) { c->setBounds (x, y, k == n - 1 ? ix + iw - x : w, h); x += w + gap; ++k; }
        y += h;
    };

    // ---- SHAPE
    int top = y;
    y += cardPad;
    {
        const int bw = shapeBadge.getIdealWidth();
        shapeHead.setBounds (ix, y, shapeHead.getIdealWidth(), 14);
        shapeBadge.setBounds (ix + iw - std::max (bw, 120), y - 1, std::max (bw, 120), 16);
        y += 14 + 6;
    }
    {
        const int gap = 3, bw = (iw - gap * (NUM_SHAPES - 1)) / NUM_SHAPES;
        for (int i = 0; i < NUM_SHAPES; ++i)
            shapeButtons[(size_t) i]->setBounds (ix + i * (bw + gap), y, i == NUM_SHAPES - 1 ? ix + iw - (ix + i * (bw + gap)) : bw, bw + 2);
        y += bw + 2 + 6;
    }
    const int qs = std::min (iw, 166);
    quad.setBounds (ix + (iw - qs) / 2, y, qs, qs);
    y += qs + 2;
    values.setBounds (ix, y, iw, 13);
    y += 13;
    values2.setBounds (ix, y, iw, 13);
    y += 13 + 6;
    rowOf ({ &muteBtn, &reverseBtn, &lockBtn, &resetBtn, &randomBtn }, btnH);
    y += 4;
    labelled (volLbl, volSlider, &volVal, 52, 56, 20);
    sep();
    region.setBounds (ix, y, iw, RegionSection::kHeight);
    y += RegionSection::kHeight + 4;
    bufferInfo.setBounds (ix, y, iw, 13);
    y += 13 + 6;
    importBtn.setBounds (ix, y, iw, btnH);
    y += btnH + cardPad;
    cards.push_back ({ x0, top, cw, y - top });
    y += cardGap;

    // ---- SAMPLING
    top = y;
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
    labelled (recSourceLbl, recSourceBox, nullptr, 52, 0, 22);
    y += 6;
    labelled (recStartLbl, recThreshold, &recStartVal, 52, 50, 20);
    y += 6;
    recBtn.setBounds (ix, y, iw, 26);
    y += 26 + 4;
    recHelp.setBounds (ix, y, iw, 13);
    y += 13;
    sep();
    clearBtn.setBounds (ix, y, iw, btnH);
    y += btnH + cardPad;
    cards.push_back ({ x0, top, cw, y - top });
    y += cardGap;

    // ---- SETTINGS & SESSIONS (guide: sessions, Pitch Range + Grid, Background | Hide Guides, the app's switches)
    top = y;
    y += cardPad;
    head (settingsHead, nullptr);
    sessionRow.setBounds (ix, y, iw, ixi::SessionRow::idealHeight);
    y += ixi::SessionRow::idealHeight;
    sep();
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
    sep();
    y -= 2;
    row (effectsRow);
    row (pitchRow);
    row (syncRow);
    y += cardPad - 4;
    cards.push_back ({ x0, top, cw, y - top });
    y += cardGap;
    contentHeight = y;
    ignoreUnused (btnGap);
    tick();
    repaint();
}

} // namespace shell
