// WireSampler — plugin integration tests (processor + model + editor) without an audio device.
// A JUCE app with a real message loop: the steps advance on a Timer (as in the other ixi apps).
// Usage: shell_plugin_tests [screenshot_folder]
// SPDX-License-Identifier: GPL-3.0-or-later
#include "PathEdit.h"
#include "BinaryData.h"
#include <thread>
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "recording_tests.h"

using namespace juce;
using namespace shell;

static int failures = 0;
static void check (bool ok, const String& what)
{
    std::cout << (ok ? "  [ok]   " : "  [FAIL] ") << what.toStdString() << std::endl;
    if (! ok) ++failures;
}

constexpr int CTRL = juce::ModifierKeys::commandModifier;   // Ctrl; Cmd on a Mac, where a click with Ctrl is the right button's
static MouseEvent mouseAt (Component& c, Point<float> p, ModifierKeys mods = {}, int clicks = 1)
{
    auto src = Desktop::getInstance().getMainMouseSource();
    if (! mods.isAnyMouseButtonDown()) mods = mods.withFlags (ModifierKeys::leftButtonModifier);
    return MouseEvent (src, p, mods, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, Time::getCurrentTime(), p, Time::getCurrentTime(), clicks, false);
}

/** A drag event: the button held since `down`; `laterMs`, as if that much time had gone by. */
static MouseEvent dragAt (Component& c, Point<float> down, Point<float> p, ModifierKeys mods = {}, int laterMs = 0)
{
    auto src = Desktop::getInstance().getMainMouseSource();
    mods = mods.withFlags (ModifierKeys::leftButtonModifier);
    return MouseEvent (src, p, mods, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, Time::getCurrentTime() + RelativeTime::milliseconds (laterMs), down, Time::getCurrentTime(), 1, true);
}

/** The points of a square with its vertices pulled in from their corners, as the sessions from before the points have them. */
static void setSquare (Model& m, int i, const std::array<float, 8>& q) { m.setPoints (i, q, Model::pulledIn (q)); }

static void pullFrom (Component& q, Point<float> a, Point<float> b) { q.mouseDown (mouseAt (q, a)); q.mouseDrag (dragAt (q, a, b)); q.mouseUp (dragAt (q, a, b)); }

struct Runner : private Timer
{
    File dir, shots, data, sessFile;
    std::unique_ptr<ShellProcessor> proc, proc2, monoProc, presetProc, imgProc, imgProc2, rateProc, firstBack, firstOdd;
    File imgPng, imgBig, imgDark, imgBad;
    int imgRowsH = 0;
    Colour imgBgWas;
    File hugeWav;
    double cancelMs = 0;
    std::unique_ptr<ShellEditor> editor;
    AudioBuffer<float> buf { 2, 512 };
    MidiBuffer midi;
    int step = 0, waited = 0;
    MemoryBlock state;
    double locked2 = 0;
    double phase = 0;
    std::array<int, NUM_SHAPES> lens {};
    std::function<void()> onDone;
    std::unique_ptr<RecordingTests> recordingTests;   // recording_tests.h; alone with SHELL_ONLY=recordings
    const bool onlyRecordings = SystemStats::getEnvironmentVariable ("SHELL_ONLY", {}) == "recordings";
    struct ToastCatcher : Model::Listener
    {
        String last;
        bool lastIsError = false;
        void toast (const String& t, bool isError) override { last = t; lastIsError = isError; }
    } toasts, rateToasts;

    /** Renders blocks with a 330 Hz sine on the input; returns the output rms. */
    float render (int blocks, ShellProcessor& p, float inputLevel = 0.3f)
    {
        double sum = 0;
        int n = 0;
        for (int b = 0; b < blocks; ++b)
        {
            for (int i = 0; i < buf.getNumSamples(); ++i)
            {
                const float v = inputLevel * (float) std::sin (phase);
                phase += 2.0 * MathConstants<double>::pi * 330.0 / 48000.0;
                buf.setSample (0, i, v);
                buf.setSample (1, i, v);
            }
            p.processBlock (buf, midi);
            for (int i = 0; i < buf.getNumSamples(); ++i)
            {
                sum += buf.getSample (0, i) * buf.getSample (0, i) + buf.getSample (1, i) * buf.getSample (1, i);
                ++n;
            }
        }
        return (float) std::sqrt (sum / std::max (1, n));
    }

    void start()
    {
        dir = File::getSpecialLocation (File::tempDirectory).getChildFile ("shell_plugin_tests_" + Uuid().toString().substring (0, 8));   // its own: two at once deleted each other's files
        dir.createDirectory();
        data = File (SHELL_TEST_DATA);
        check (data.getChildFile ("newset0_0.wav").existsAsFile(), "the original's demo sounds are there");
        proc = std::make_unique<ShellProcessor>();
        proc->prepareToPlay (48000, 512);
        proc->recordDir = dir.getChildFile ("rec");
        proc->model.stateDir = dir.getChildFile ("state");
        proc->model.addListener (&toasts);
        {
            // the SCENES card is hidden for now; the rest of these tests look at it all the same
            std::unique_ptr<ShellEditor> ed (static_cast<ShellEditor*> (proc->createEditor()));
            auto& c = ed->getInspector().content;
            check (! shell::InspectorContent::withScenes && ! c.sceneButtons[0]->isVisible() && c.loadSceneBtn.getParentComponent() == nullptr && ! c.cards.getShown().contains ("scenes") && c.cards.getShown().size() == 4, "no SCENES card, for now");
            if (shots != File()) { auto f = shots.getChildFile ("no_scenes.png"); f.deleteFile(); FileOutputStream os (f); PNGImageFormat().writeImageToStream (ed->createComponentSnapshot (ed->getLocalBounds()), os); }
        }
        shell::InspectorContent::withScenes = true;
        editor.reset (static_cast<ShellEditor*> (proc->createEditor()));
        editor->setSize (1280, 960);
        for (int i = 0; i < NUM_SHAPES; ++i) proc->model.importInto ({ i }, data.getChildFile ("newset0_" + String (i) + ".wav"));
        startTimer (20);
    }

    bool waitFor (bool cond, const String& what)
    {
        if (cond) { waited = 0; return true; }
        if (++waited > 300) { check (false, "timeout: " + what); waited = 0; return true; }
        return false;
    }

    bool allLoaded (Model& m) const
    {
        if (m.isLoading()) return false;
        for (int i = 0; i < NUM_SHAPES; ++i) if (m.bufferSeconds (i) <= 0) return false;
        return true;
    }

    void snapshot (const String& name, float scale = 1.0f)
    {
        if (shots == File()) return;
        auto img = editor->createComponentSnapshot (editor->getLocalBounds(), true, scale);
        auto f = shots.getChildFile (name);
        f.deleteFile();
        FileOutputStream os (f);
        PNGImageFormat().writeImageToStream (img, os);
    }

    void finish()
    {
        recordingTests.reset();
        if (proc != nullptr) proc->model.removeListener (&toasts);
        if (monoProc != nullptr) monoProc->model.removeListener (&toasts);
        editor.reset();
        monoProc.reset();
        proc2.reset();
        proc.reset();
        dir.deleteRecursively();
        stopTimer();
        if (onDone) onDone();
    }

    void timerCallback() override
    {
        auto& m = proc->model;
        auto& field = editor->getField();
        switch (step)
        {
            case 0:
            {
                if (recordingTests == nullptr) recordingTests = std::make_unique<RecordingTests> (dir.getChildFile ("recordings"), check);
                if (! recordingTests->finished()) return;
                if (onlyRecordings) { finish(); return; }
                if (! waitFor (allLoaded (m), "demo sounds load")) return;
                check (std::abs (m.bufferSeconds (0) - 2.5) < 0.01 && std::abs (m.bufferSeconds (3) - 5.0) < 0.01,
                       "the eight demo sounds in the eight buffers (2.5 s, 5 s...)");
                check (m.info[0].name == "newset0_0.wav", "buffer named after its file");
                check (! m.isPlaying(), "starts stopped");
                check (render (20, *proc) < 1.0e-9f, "stopped: silence (the input is never heard)");
                m.setPlaying (true);
                const float rms = render (60, *proc);
                check (rms > 0.001f, "Play: the eight loops sound (rms " + String (rms, 4) + ")");
                m.setPlaying (false);
                const float fade = render (10, *proc);
                render (90, *proc);   // getTailLengthSeconds
                const float after = render (20, *proc);
                check (fade < rms && after < 1.0e-6f, "Stop: silence after the fade and the effects' tail (rms " + String (after, 8) + ")");
                ++step; return;
            }
            case 1:
            {
                // ---- the screenshot: the original's demo set, a few quads pulled in, one selected, sampling on
                const float places[8][2] = { { 0.18f, 0.32f }, { 0.36f, 0.55f }, { 0.52f, 0.40f }, { 0.63f, 0.62f },
                                             { 0.75f, 0.30f }, { 0.86f, 0.48f }, { 0.28f, 0.18f }, { 0.45f, 0.70f } };
                std::vector<std::pair<int, Point<float>>> pos;
                for (int i = 0; i < 8; ++i) pos.push_back ({ i, { places[i][0], places[i][1] } });
                m.moveShapes (pos);
                setSquare (m, 1, { 40, 30, 199, 0, 160, 150, 0, 199 });
                setSquare (m, 2, { 60, 90, 150, 20, 199, 199, 30, 170 });
                setSquare (m, 3, { 0, 0, 120, 70, 199, 199, 80, 120 });
                setSquare (m, 5, { 90, 20, 199, 60, 140, 199, 0, 150 });
                setSquare (m, 7, { 30, 60, 170, 40, 150, 160, 60, 199 });
                const int beats[8] = { 1, 1, 4, 6, 3, 3, 1, 1 };   // the original's saved sequence
                for (int i = 0; i < 8; ++i) m.setBeats (i, beats[i]);
                m.setSlotOn (6, false);
                m.setMute (4, true);
                m.setLock (6, true);
                m.setRegion (2, 0.1f, 0.8f);
                // the second round: fills, effect modes, rotations
                m.setFill (1, Colour (0x55ffb4b4));
                m.setFill (2, Colour (0x7022a0e0));
                m.setFill (5, Colour (0x40303030));
                m.setRotation (3, 30.0f);
                m.setRotation (7, -20.0f);
                m.setSelection ({ 2 });
                m.setRecSource (RecSource::Output);
                m.setSampling (true);
                render (40, *proc);
                step = 100; return;
            }
            case 100:
            {
                // let the editor's timers catch up (top bar, panel) before the screenshot
                render (2, *proc);
                if (++waited < 25) return;
                waited = 0;
                field.repaint();
                snapshot ("editor.png");
                snapshot ("editor@2x.png", 2.0f);
                check (m.recSlot() >= 0, "sampling the output: a slot records (" + String (m.recSlot() + 1) + ")");
                check (m.shapes[4].mute && m.levelOf (4) < 1.0e-6f, "a muted shape is silent");
                m.setSampling (false);
                m.setPlaying (false);
                render (200, *proc);
                step = 2; return;
            }
            case 2:
            {
                // ---- keys
                editor->keyPressed (KeyPress (KeyPress::spaceKey, {}, ' '));
                check (m.isPlaying(), "Space plays");
                editor->keyStateChanged (false);
                editor->keyPressed (KeyPress ('r', {}, 'r'));
                check (m.isSampling(), "R: sampling on");
                editor->keyPressed (KeyPress ('r', {}, 'r'));   // the auto-repeat of a held R
                check (m.isSampling(), "R held: counts once");
                editor->keyStateChanged (false);
                editor->keyPressed (KeyPress ('r', {}, 'r'));
                editor->keyStateChanged (false);
                check (! m.isSampling(), "R: sampling off");
                editor->keyPressed (KeyPress ('5', {}, '5'));
                check (m.shown == 4 && m.selected == std::set<int> { 4 }, "5: shape 5 shown and selected");
                const auto p0 = m.positionOf (4);
                editor->keyPressed (KeyPress (KeyPress::rightKey));
                editor->keyPressed (KeyPress (KeyPress::upKey, ModifierKeys::shiftModifier, 0));
                check (m.positionOf (4).x > p0.x && m.positionOf (4).y > p0.y, "arrows move the selection");
                editor->keyPressed (KeyPress ('a', CTRL, 'a'));
                check ((int) m.selected.size() == NUM_SHAPES, "Ctrl+A selects all");
                editor->keyPressed (KeyPress ('a', CTRL, 'a'));
                check ((int) m.selected.size() == NUM_SHAPES, "Ctrl+A again keeps all selected (sets, not toggles)");
                const bool g0 = m.guidesVisible;
                editor->keyPressed (KeyPress ('g', {}, 'g'));
                check (m.guidesVisible != g0, "G: guides");
                editor->keyPressed (KeyPress ('h', {}, 'h'));
                check (editor->getHelp().isVisible(), "H: help");
                editor->keyPressed (KeyPress (KeyPress::escapeKey));
                check (! editor->getHelp().isVisible(), "Esc closes the help");
                ++step; return;
            }
            case 3:
            {
                // ---- the field: drag a shape, Shift + drag keeps the main direction, the slots, the bpm
                m.selectOnly (0);
                const auto from = field.toPx (m.positionOf (0));
                field.mouseDown (mouseAt (field, from));
                field.mouseDrag (dragAt (field, from, from + Point<float> (30, -5)));
                field.mouseDrag (dragAt (field, from, from + Point<float> (60, -10)));
                field.mouseUp (dragAt (field, from, from + Point<float> (60, -10)));
                const auto moved = field.toPx (m.positionOf (0));
                check (std::abs (moved.x - from.x - 60) < 1.5f && std::abs (moved.y - from.y + 10) < 1.5f, "drag moves the shape");
                field.mouseDown (mouseAt (field, moved, ModifierKeys::shiftModifier));
                field.mouseDrag (dragAt (field, moved, moved + Point<float> (20, 6), ModifierKeys::shiftModifier));
                field.mouseDrag (dragAt (field, moved, moved + Point<float> (40, 12), ModifierKeys::shiftModifier));
                field.mouseUp (dragAt (field, moved, moved + Point<float> (40, 12), ModifierKeys::shiftModifier));
                const auto locked = field.toPx (m.positionOf (0));
                check (std::abs (locked.y - moved.y) < 0.5f && locked.x > moved.x + 30, "Shift + drag: only across");
                check (m.selected == std::set<int> { 0 }, "Shift + drag on a selected shape keeps the selection");
                field.mouseDown (mouseAt (field, field.toPx (m.positionOf (3)), ModifierKeys::shiftModifier));
                field.mouseUp (mouseAt (field, field.toPx (m.positionOf (3)), ModifierKeys::shiftModifier));
                check (m.selected == std::set<int> { 0, 3 }, "Shift + click adds");

                // slots: drag down = longer, right-click = off
                const auto s1 = field.slotArea (1).getCentre();
                const float u = field.unitPx();
                field.mouseDown (mouseAt (field, s1));
                field.mouseDrag (dragAt (field, s1, s1 + Point<float> (0, 52 * u)));
                field.mouseUp (dragAt (field, s1, s1 + Point<float> (0, 52 * u)));
                check (m.beats[1] == 1 + 5, "slot drag: 52 units down = 5 beats more (" + String (m.beats[1]) + ")");
                check (FieldComponent::beatsForY (35) == 1 && FieldComponent::beatsForY (140) == 11 && FieldComponent::beatsForY (150) == 11
                           && FieldComponent::beatsForY (144.9f) == 11,
                       "the original's formula: integer ((y - 35) x 0.1 + 1)");
                field.mouseDown (mouseAt (field, field.slotArea (1).getCentre(), ModifierKeys::rightButtonModifier));
                check (! m.slotOn[1], "right-click: slot off");
                field.mouseDown (mouseAt (field, field.slotArea (1).getCentre(), ModifierKeys::rightButtonModifier));
                check (m.slotOn[1], "right-click: slot on again");
                {
                    // beat / bar, under the tempo
                    const auto bar = field.unitArea (true), beatWord = field.unitArea (false);
                    check (! bar.intersects (beatWord) && ! bar.intersects (field.bpmArea().reduced (0, 2)) && bar.getRight() < field.slotArea (0).getX(), "beat and bar have their own place");
                    const bool plain = ! m.toSessionJson (File(), {}, false).hasProperty ("sequenceUnit");
                    field.mouseDown (mouseAt (field, bar.getCentre()));
                    field.mouseUp (mouseAt (field, bar.getCentre()));
                    check (plain && m.slotBars && proc->engine.shapes.slotUnit.load() == 4 && m.toSessionJson (File(), {}, false)["sequenceUnit"].toString() == "bar"
                               && proc->engine.buffers.blankSize.load() == ShellEngine::slotSamples (*std::max_element (m.beats.begin(), m.beats.end()), m.param ("bpm"), proc->engine.sampleRate(), 4),
                           "bar: the slots count bars, with room for them, and the session says it");
                    snapshot ("bars@2x.png", 2.0f);
                    MemoryBlock st;
                    proc->getStateInformation (st);
                    const auto other = std::make_unique<ShellProcessor>();
                    other->setStateInformation (st.getData(), (int) st.getSize());
                    check (other->model.slotBars && other->engine.shapes.slotUnit.load() == 4, "bar: kept in the state");
                    field.mouseDown (mouseAt (field, beatWord.getCentre()));
                    field.mouseUp (mouseAt (field, beatWord.getCentre()));
                    check (! m.slotBars && proc->engine.shapes.slotUnit.load() == 1, "beat: back to beats");
                }
                const auto b = field.bpmArea().getCentre();
                field.mouseDown (mouseAt (field, b));
                field.mouseDrag (dragAt (field, b, b + Point<float> (0, -20 * u)));
                field.mouseUp (dragAt (field, b, b + Point<float> (0, -20 * u)));
                check (std::abs (m.param ("bpm") - 140.0f) < 0.5f, "bpm drag: up = faster (" + String (m.param ("bpm")) + ")");
                m.setParam ("bpm", 120.0f);
                field.mouseDown (mouseAt (field, field.sampleLabelArea().getCentre()));
                check (m.isSampling(), "sample -> starts sampling");
                field.mouseDown (mouseAt (field, field.sampleLabelArea().getCentre()));
                check (! m.isSampling(), "and stops it");
                // double-click a shape: the square
                setSquare (m, 0, { 50, 50, 150, 50, 150, 150, 50, 150 });
                field.mouseDoubleClick (mouseAt (field, field.toPx (m.positionOf (0)), {}, 2));
                check (m.shapes[0].on == std::array<bool, 4> {}, "double-click: no points");
                // the mouse wheel: volume and size; over a selected shape, every selected one
                {
                    m.setSelection ({});
                    m.setVolume (0, 0.5f);
                    m.setVolume (3, 0.5f);
                    const float size0 = field.shapePx (0);
                    MouseWheelDetails wd {};
                    wd.deltaY = 0.4f;
                    field.mouseWheelMove (mouseAt (field, field.toPx (m.positionOf (0))), wd);
                    check (std::abs (m.volumeOf (0) - 0.6f) < 1e-4f && field.shapePx (0) > size0 && std::abs (m.volumeOf (3) - 0.5f) < 1e-6f,
                           "mouse wheel over a shape: louder and bigger (" + String (m.volumeOf (0), 2) + ")");
                    m.setSelection ({ 0, 3 });
                    wd.deltaY = -0.8f;
                    field.mouseWheelMove (mouseAt (field, field.toPx (m.positionOf (0))), wd);
                    check (std::abs (m.volumeOf (0) - 0.4f) < 1e-4f && std::abs (m.volumeOf (3) - 0.3f) < 1e-4f, "over a selected shape: every selected shape");
                    m.selectOnly (3);
                    auto& vs = editor->getInspector().content.volSlider;
                    vs.setValue (0.9, sendNotificationSync);
                    check (std::abs (m.volumeOf (3) - 0.9f) < 1e-4f, "the SHAPE card's Volume slider");
                    m.setVolume (0, DEFAULT_VOLUME);
                    m.setVolume (3, DEFAULT_VOLUME);
                    m.selectOnly (0);
                }
                (void) field.getTooltip();
                ++step; return;
            }
            case 4:
            {
                // ---- a recorded movement replays on the audio thread
                PathData p;
                p.t = { 0.0f, 1.0f };
                p.x = { 0.2f, 0.8f };
                p.y = { 0.5f, 0.5f };
                p.duration = 2.0;
                m.setMovePath (5, p);
                render (47, *proc);   // ~0.5 s
                const auto at = m.positionOf (5);
                check (std::abs (at.x - 0.5f) < 0.03f, "movement path: replayed in real time (x " + String (at.x, 3) + ")");
                editor->keyPressed (KeyPress (KeyPress::escapeKey));
                editor->keyStateChanged (false);
                editor->keyPressed (KeyPress (KeyPress::escapeKey));
                editor->keyStateChanged (false);
                check (m.shapes[5].moving(), "Esc does not stop a movement");
                m.stopMovement (5);
                check (! m.shapes[5].moving() && std::abs (m.positionOf (5).x - at.x) < 0.05f, "stop movement: it stays where it is");
                // Ctrl + drag records a movement; Alt + drag does not (Linux window managers take it)
                {
                    const auto anyMoving = [&m] { for (auto& sh : m.shapes) if (sh.moving()) return true; return false; };
                    const auto recordDrag = [&field, &m] (int shape, ModifierKeys mods)
                    {
                        const auto a = field.toPx (m.positionOf (shape));
                        field.mouseDown (mouseAt (field, a, mods));
                        Thread::sleep (20);
                        field.mouseDrag (dragAt (field, a, a + Point<float> (25, 0), mods));
                        Thread::sleep (20);
                        field.mouseDrag (dragAt (field, a, a + Point<float> (50, 0), mods));
                        field.mouseUp (dragAt (field, a, a + Point<float> (50, 0), mods));
                    };
                    m.stopAllPaths();
                    recordDrag (4, ModifierKeys::altModifier);
                    check (! anyMoving(), "Alt + drag no longer records a movement");
                    recordDrag (4, CTRL);
                    check (anyMoving(), "Ctrl + drag records the movement");
                    m.stopAllPaths();
                    {
                        // Ctrl held: a drag records, a click adds or takes out as always
                        const auto selWas = m.selected;
                        m.selectOnly (2);
                        recordDrag (4, CTRL);
                        check (m.shapes[4].moving() && ! m.shapes[2].moving() && m.selected == std::set<int> { 4 }, "Ctrl + drag records the movement, of that shape alone");
                        m.stopAllPaths();
                        m.setSelection ({ 2, 4 });
                        recordDrag (4, CTRL);
                        check (m.shapes[4].moving() && m.shapes[2].moving(), "Ctrl + drag of a selected shape: every selected one");
                        const auto ctrlClick = [&field, &m] (int i)
                        {
                            const auto a = field.toPx (m.positionOf (i));
                            field.mouseDown (mouseAt (field, a, CTRL));
                            field.mouseUp (mouseAt (field, a, CTRL));
                        };
                        ctrlClick (4);
                        const bool out = m.selected == std::set<int> { 2 } && m.shapes[4].moving();
                        ctrlClick (4);
                        check (out && m.selected == std::set<int> { 2, 4 } && m.shapes[4].moving() && m.shapes[2].moving(), "Ctrl + click: out of the selection and in again, still moving");
                        m.stopAllPaths();
                        m.setSelection (selWas);
                    }
                    {
                        // the eight selected, Ctrl + drag by each of them in turn: all of them move (owner: one stayed still)
                        const auto selWas = m.selected;
                        std::vector<std::pair<int, Point<float>>> were, spread;
                        for (int i = 0; i < NUM_SHAPES; ++i)
                        {
                            were.push_back ({ i, m.positionOf (i) });
                            spread.push_back ({ i, { 0.15f + 0.2f * (float) (i % 4), 0.3f + 0.3f * (float) (i / 4) } });
                        }
                        String still;
                        float apart = 0;
                        for (int by = 0; by < NUM_SHAPES; ++by)
                        {
                            m.stopAllPaths();
                            m.moveShapes (spread);
                            m.selectAll();
                            recordDrag (by, CTRL);
                            render (1, *proc);
                            std::array<float, NUM_SHAPES> lo {}, hi {};
                            lo.fill (2.0f);
                            hi.fill (-1.0f);
                            for (int k = 0; k < 40; ++k)
                            {
                                render (1, *proc);
                                for (int i = 0; i < NUM_SHAPES; ++i)
                                {
                                    const auto d = (m.positionOf (i) - spread[(size_t) i].second) - (m.positionOf (0) - spread[0].second);
                                    apart = std::max (apart, std::abs (d.x));
                                    lo[(size_t) i] = std::min (lo[(size_t) i], m.positionOf (i).x);
                                    hi[(size_t) i] = std::max (hi[(size_t) i], m.positionOf (i).x);
                                }
                            }
                            for (int i = 0; i < NUM_SHAPES; ++i)
                                if (! m.shapes[(size_t) i].moving() || hi[(size_t) i] - lo[(size_t) i] < 0.01f)
                                    still << " " << i + 1 << " (by " << by + 1 << ", x" << m.shapes[(size_t) i].moveSpeed << ", " << m.shapes[(size_t) i].movePath.t.size() << ")";
                        }
                        check (still.isEmpty(), "the eight selected, Ctrl + drag by each: all move" + still);
                        check (apart < 1.0e-3f, "and they go on moving together (" + String (apart, 4) + ")");
                        {
                            // a click (with or without M) on one that moves: it goes on with its movement; a drag stops it
                            const auto points = m.shapes[2].movePath.t.size();
                            auto press = [&] (float dx)
                            {
                                const auto a = field.toPx (m.positionOf (2));
                                field.mouseDown (mouseAt (field, a));
                                Thread::sleep (30);
                                if (dx > 0) field.mouseDrag (dragAt (field, a, a + Point<float> (dx, 0)));
                                field.mouseUp (dragAt (field, a, a + Point<float> (dx, 0)));
                            };
                            m.selectAll();
                            press (0);
                            const bool withM = m.shapes[2].movePath.t.size() == points && m.shapes[5].moving();
                            press (0);
                            check (withM && m.shapes[2].moving() && m.shapes[2].movePath.t.size() == points && m.shapes[5].moving(), "a click on a shape that moves: it goes on moving");
                            m.selectOnly (2);
                            press (30);   // quick: the pointer that chases it moves during the click
                            check (m.shapes[2].moving(), "a quick press on it is a click, also if the pointer moves 30 px");
                            // held for a moment: a drag from there on, and it comes to the pointer
                            const auto a = field.toPx (m.positionOf (2));
                            field.mouseDown (mouseAt (field, a));
                            render (4, *proc);
                            field.mouseDrag (dragAt (field, a, a + Point<float> (12, 0), {}, 300));
                            const bool goesOn = m.shapes[2].moving();
                            field.mouseDrag (dragAt (field, a, a + Point<float> (14, 0), {}, 320));
                            const bool little = m.shapes[2].moving();
                            field.mouseDrag (dragAt (field, a, a + Point<float> (40, 0), {}, 340));
                            field.mouseUp (dragAt (field, a, a + Point<float> (40, 0), {}, 350));
                            check (goesOn && little && ! m.shapes[2].moving() && m.shapes[5].moving(), "held and dragged, it stops");
                            check (field.toPx (m.positionOf (2)).getDistanceFrom (a + Point<float> (40, 0)) < 1.5f, "and it is under the pointer");
                        }
                        {
                            // ---- Copies: the card says what each vertex is, and the session keeps the mode
                            const auto quadWas = m.shapes[1].quad;
                            const auto onWas = m.shapes[1].on;
                            m.stopVertexPaths (1);
                            m.shapes[1].quad = { EDIT_SIZE * 0.25f, EDIT_SIZE * 0.5f, EDIT_SIZE, 0, EDIT_SIZE * 0.65f, EDIT_SIZE * (0.5f + 5.0f / 24.0f), 0, EDIT_SIZE * (0.5f - 7.0f / 24.0f) };
                            m.shapes[1].on = { true, false, true, true };
                            m.pushShape (1);
                            m.selectOnly (1);
                            render (4, *proc);
                            check (m.copyText (1, 0) == "0 st  1 1/4 beat" && m.copyText (1, 1) == "off" && m.copyText (1, 2) == "-5 st  3 1/4 beat" && m.copyText (1, 3) == "+7 st  on time",
                                   "Copies: what each vertex is (" + m.copyText (1, 0) + ", " + m.copyText (1, 1) + ", " + m.copyText (1, 2) + ", " + m.copyText (1, 3) + ")");
                            check (editor->getInspector().content.quad.getTooltip().contains ("copy of the shape's loop"), "Copies: in the window's tooltip");
                            const auto upright = m.copyText (1, 0) + m.copyText (1, 2) + m.copyText (1, 3);
                            m.setRotation (1, 25.0f);
                            check (m.copyText (1, 0) + m.copyText (1, 2) + m.copyText (1, 3) != upright, "Copies: the rotation changes them");
                            Thread::sleep (300);
                            editor->getInspector().content.tick();
                            snapshot ("copies@2x.png", 2.0f);
                            m.setRotation (1, 0);
                            m.shapes[1].quad = quadWas;
                            m.shapes[1].on = onWas;
                            m.pushShape (1);
                        }
                        {
                            // ---- the edges of the field: not more than a quarter of a shape goes out, with the whole range of pan and pitch
                            const auto all = field.getLocalBounds().toFloat();
                            const auto low = field.toPx ({ 0.0f, 0.0f }), high = field.toPx ({ 1.0f, 1.0f });
                            const float size = SHAPE_UNITS * field.unitPx() * shapeScaleFor (1.0f);
                            check (std::abs (low.x - 0.25f * size) < 0.01f && std::abs (all.getBottom() - low.y - 0.25f * size) < 0.01f
                                       && std::abs (all.getRight() - high.x - 0.25f * size) < 0.01f && std::abs (high.y - 0.25f * size) < 0.01f, "a quarter of a shape at most out of the field");
                            const auto back = field.toNorm (field.toPx ({ 0.3f, 0.8f })), out = field.toNorm ({ -50.0f, all.getBottom() + 50.0f });
                            check (std::abs (back.x - 0.3f) < 1.0e-5f && std::abs (back.y - 0.8f) < 1.0e-5f && out.x == 0.0f && out.y == 0.0f, "from pixels and back; outside is the edge");
                            m.stopAllPaths();
                            m.selectOnly (4);
                            const auto from = field.toPx (m.positionOf (4));
                            field.mouseDown (mouseAt (field, from));
                            field.mouseDrag (dragAt (field, from, { 0.15f * all.getWidth(), all.getBottom() + 80.0f }));
                            field.mouseUp (dragAt (field, from, { 0.15f * all.getWidth(), all.getBottom() + 80.0f }));
                            check (m.positionOf (4).y == 0.0f, "dragged past the bottom: it stays on it, at the lowest pitch");
                            const Rectangle<float> atBottom (100.0f, all.getBottom() - 40.0f, 50.0f, 50.0f), higher (100.0f, 200.0f, 50.0f, 50.0f);
                            check (field.playheadY (atBottom, 9.0f) < atBottom.getY() && field.playheadY (higher, 9.0f) > higher.getBottom(), "the line of a shape at the bottom is over it");
                            snapshot ("field_edge@2x.png", 2.0f);
                        }
                        {
                            // ---- Edit Paths: a line with a corner and a wobble too small for a handle; drag the corner
                            m.stopAllPaths();
                            PathData p;
                            for (int i = 0; i <= 200; ++i)
                            {
                                const float u = (float) i / 200.0f;
                                p.t.push_back (u * 4.0f);
                                p.x.push_back (0.3f + 0.3f * u);
                                p.y.push_back ((i < 100 ? 0.4f + 0.3f * u * 2.0f : 0.7f - 0.3f * (u - 0.5f) * 2.0f) + 0.002f * std::sin ((float) i));
                            }
                            p.duration = 4.1;
                            m.setMovePath (2, p);
                            m.selectOnly (2);
                            const auto corner = field.toPx ({ p.x[100], p.y[100] });
                            check (field.pathPointAt (corner).shape < 0, "Edit Paths off: no points");
                            editor->keyPressed (KeyPress ('e', ModifierKeys(), 'e'));
                            const auto at = field.pathHandles (2);
                            const auto hit = field.pathPointAt (corner);
                            check (m.editPaths && at.size() == 3 && at.front() == 0 && at.back() == 200 && std::abs (at[1] - 100) <= 2 && hit.shape == 2 && hit.handle == 1,
                                   "Edit Paths (E): the ends and the corner (" + String ((int) at.size()) + " points)");
                            render (60, *proc);
                            const auto before = m.positionOf (2);
                            field.mouseDown (mouseAt (field, corner));
                            field.mouseDrag (dragAt (field, corner, corner + Point<float> (50, 40)));
                            render (1, *proc);
                            const auto after = m.positionOf (2);
                            check (std::abs (after.x - before.x) < 0.05f && before.x > 0.305f, "it goes on from where it was (" + String (before.x, 3) + " to " + String (after.x, 3) + ")");
                            const auto& now = m.shapes[2].movePath;
                            const auto cornerNow = field.toPx ({ now.x[(size_t) at[1]], now.y[(size_t) at[1]] });
                            check (cornerNow.getDistanceFrom (field.toPx ({ p.x[(size_t) at[1]], p.y[(size_t) at[1]] }) + Point<float> (50, 40)) < 1.0f && now.t == p.t
                                       && now.x.front() == p.x.front() && now.y.back() == p.y.back(), "the point goes with the pointer; the ends and the times stay");
                            snapshot ("edit_paths@2x.png", 2.0f);
                            check (field.cancelDrag() && m.shapes[2].movePath.x == p.x && m.shapes[2].movePath.y == p.y, "Esc: the path as it was");
                            field.mouseUp (dragAt (field, corner, corner + Point<float> (50, 40)));
                            field.mouseDown (mouseAt (field, corner));
                            field.mouseUp (dragAt (field, corner, corner));
                            check (m.shapes[2].moving() && m.shapes[2].movePath.x == p.x && m.selected == std::set<int> { 2 }, "a click on a point changes nothing");
                            // a closed path: its two ends go together; a scribble does not fill with points
                            PathData loop, scribble;
                            for (int i = 0; i <= 100; ++i)
                            {
                                const float a = 6.2831853f * (float) i / 100.0f;
                                loop.t.push_back ((float) i * 0.02f);
                                loop.x.push_back (0.5f + 0.2f * std::cos (a));
                                loop.y.push_back (0.5f + 0.2f * std::sin (a));
                            }
                            loop.duration = 2.02;
                            Random dice (5);
                            for (int i = 0; i < 900; ++i) { scribble.t.push_back ((float) i * 0.02f); scribble.x.push_back (dice.nextFloat()); scribble.y.push_back (dice.nextFloat()); }
                            scribble.duration = 18.1;
                            const auto h = pathedit::handles (loop, 1.3f), many = pathedit::handles (scribble, 1.3f);
                            const auto pulled = pathedit::moved (loop, h, 0, 0.1f, 0.0f, 1.3f);
                            check (h.size() >= 6 && (int) h.size() <= pathedit::MAX_HANDLES && std::abs (pulled.x.front() - 0.8f) < 0.001f && std::abs (pulled.x.back() - 0.8f) < 0.001f,
                                   "a closed path (" + String ((int) h.size()) + " points): its ends go together");
                            check ((int) many.size() == pathedit::MAX_HANDLES && std::adjacent_find (many.begin(), many.end(), std::greater_equal<int>()) == many.end(), "a scribble: " + String ((int) many.size()) + " points");
                            editor->keyPressed (KeyPress ('e', ModifierKeys(), 'e'));
                            check (! m.editPaths, "E again: off");
                        }
                        m.stopAllPaths();
                        m.moveShapes (were);
                        m.setSelection (selWas);
                    }
                }
                // the quad editor
                auto& q = editor->getInspector().content.quad;
                m.selectOnly (1);
                m.removePoints (1);
                const auto v3 = q.toPx (START_X, START_Y);   // where a point is pulled out
                const auto pull = [&] (Point<float> to) { q.mouseDown (mouseAt (q, v3)); q.mouseDrag (dragAt (q, v3, to)); q.mouseUp (dragAt (q, v3, to)); };
                const auto points = [&m] (int i) { int n = 0; for (bool on : m.shapes[(size_t) i].on) n += on ? 1 : 0; return n; };
                const auto stepOf = [&m] (int i) { return 0.25f / (float) m.windowBeats (i) * EDIT_SIZE; };   // a quarter of a beat, where points go across
                const auto stepPx = [&] { return q.toPx (stepOf (1), 0).x - q.toPx (0, 0).x; };
                pull (v3 + Point<float> (60, -40));
                check (points (1) == 1 && std::abs (m.shapes[1].quad[0] - q.toEdit (v3 + Point<float> (60, 0)).x) < 0.51f * stepOf (1) && std::abs (m.shapes[1].quad[1] - (START_Y - 40.0f / q.scale())) < 1.0f
                           && proc->engine.shapes.pointVolume[1][0].load() > 0.99f, "points: a drag from the starting point pulls one out");
                {
                    pull (v3 + Point<float> (120, -40));
                    pull (v3 + Point<float> (150, 60));
                    pull (v3 + Point<float> (40, 70));
                    const bool four = points (1) == 4;
                    pull (v3 + Point<float> (90, 20));
                    check (four && points (1) == 4 && toasts.last == "Four points at most.", "points: four at most (" + toasts.last + ")");
                    snapshot ("points_window@2x.png", 2.0f);
                    {
                        // while one is dragged, its pitch and how late it is, beside it; not before nor after
                        const auto at = v3 + Point<float> (120, -40), to = at + Point<float> (-20, -30);
                        q.mouseDown (mouseAt (q, at));
                        const bool still = ! q.carries (1);
                        q.mouseDrag (dragAt (q, at, to));
                        const bool carried = q.carries (1) && ! q.carries (0);
                        snapshot ("point_values.png");
                        q.mouseDrag (dragAt (q, at, at));
                        q.mouseUp (dragAt (q, at, at));
                        check (still && carried && ! q.carries (1), "points: the values of the one that is dragged, only meanwhile");
                    }
                    // the second one back to the start: the others keep their numbers, and the next one takes its place
                    const auto p2 = v3 + Point<float> (120, -40);
                    q.mouseDown (mouseAt (q, p2)); q.mouseDrag (dragAt (q, p2, v3 + Point<float> (3, 2))); q.mouseUp (dragAt (q, p2, v3 + Point<float> (3, 2)));
                    const auto on = m.shapes[1].on;
                    check (on == std::array<bool, 4> { true, false, true, true } && proc->engine.shapes.pointVolume[1][1].load() <= 0, "points: one that goes back to the start is removed");
                    pull (p2);
                    check (points (1) == 4, "points: and another takes its number");
                    MouseWheelDetails w {};
                    w.deltaY = -0.4f;
                    q.mouseWheelMove (mouseAt (q, p2), w);
                    check (std::abs (m.shapes[1].pointVolume[1] - 0.9f) < 1e-4f && std::abs (m.shapes[1].pointVolume[0] - 1.0f) < 1e-6f
                               && std::abs (proc->engine.shapes.pointVolume[1][1].load() - 0.9f) < 1e-4f, "points: the wheel over one is its volume");
                    q.mouseDoubleClick (mouseAt (q, p2, {}, 2));
                    const bool one = points (1) == 3;
                    q.mouseDoubleClick (mouseAt (q, q.toPx (EDIT_SIZE * 0.95f, EDIT_SIZE * 0.05f), {}, 2));
                    check (one && points (1) == 0, "points: a double-click removes one, or all of them on an empty part");
                    {
                        // the rotation moves the points in the window; the starting point stays, and what is dragged is under the pointer
                        pull (q.toPx (150, 60));
                        const String was = m.copyText (1, 0);
                        m.setRotation (1, 90.0f);
                        const auto now = m.pointsOf (1);
                        check (std::abs (now[0] - (EDIT_SIZE - 60)) < 1.0f && std::abs (now[1] - 150) < 1.0f && m.copyText (1, 0) != was && q.pointAt (v3) == QuadEditor::START,
                               "rotation: the point goes to another place, and is another copy (" + was + " -> " + m.copyText (1, 0) + ")");
                        const auto grab = q.toPx (now[0], now[1]);
                        pullFrom (q, grab, grab + Point<float> (-30, -25));
                        const auto to = m.pointsOf (1);
                        check (q.toPx (to[0], to[1]).getDistanceFrom (grab + Point<float> (-30, -25)) < 1.0f + 0.5f * stepPx() && points (1) == 1, "rotation: a point of a turned shape goes where it is dragged");
                        pull (q.toPx (120, 170));
                        const auto new2 = m.pointsOf (1);
                        check (std::abs (new2[2] - 120) < 1.0f && std::abs (new2[3] - 170) < 1.0f, "rotation: and a new one too");
                        m.setRotation (1, 0);
                        check (std::abs (m.pointsOf (1)[0] - m.shapes[1].quad[0]) < 1e-6f, "rotation: 0 = where they were put");
                        // one from a corner stays at the edge while it would be out, and comes back to its place
                        {
                            const auto put = m.shapes[1].quad;
                            m.movePoint (1, 1, EDIT_SIZE, EDIT_SIZE);
                            m.setRotation (1, 45.0f);
                            const auto at = m.pointsOf (1);
                            check (std::abs (at[2] - EDIT_SIZE * 0.5f) < 1.0f && std::abs (at[3] - EDIT_SIZE) < 0.01f, "rotation: a corner at 45 degrees is at the edge, in the middle");
                            pullFrom (q, q.toPx (at[2], at[3]), q.toPx (EDIT_SIZE, EDIT_SIZE));   // to a corner that is outside before the rotation
                            const auto saved = m.shapes[1].quad;
                            const auto json = m.shapes[1].quad[2];
                            m.setRotation (1, 0);
                            check (std::abs (m.pointsOf (1)[2] - EDIT_SIZE) < 1.0f && json > EDIT_SIZE + 5 && json <= POINT_MAX && saved[3] < EDIT_SIZE, "rotation: dragged to a corner while turned");
                            m.setPoints (1, put, m.shapes[1].on);
                        }
                        m.setRotation (1, 35.0f);
                        snapshot ("points_turned@2x.png", 2.0f);
                        m.removePoints (1);
                        m.setRotation (1, 0);
                    }
                    // Esc while one is pulled out
                    q.mouseDown (mouseAt (q, v3)); q.mouseDrag (dragAt (q, v3, p2));
                    const bool out = points (1) == 1;
                    q.cancelDrag();
                    q.mouseDrag (dragAt (q, v3, p2 + Point<float> (9, 9)));
                    q.mouseUp (dragAt (q, v3, p2));
                    check (out && points (1) == 0, "points: Esc puts it back");
                }
                {
                    const auto recordVertex = [&q, v3] (ModifierKeys mods)
                    {
                        q.mouseDown (mouseAt (q, v3, mods));
                        Thread::sleep (20);
                        q.mouseDrag (dragAt (q, v3, v3 + Point<float> (30, -20), mods));
                        Thread::sleep (20);
                        q.mouseDrag (dragAt (q, v3, v3 + Point<float> (60, -40), mods));
                        q.mouseUp (dragAt (q, v3, v3 + Point<float> (60, -40), mods));
                    };
                    m.removePoints (1);
                    recordVertex (ModifierKeys::altModifier);
                    check (! m.shapes[1].vertexMoving(), "quad editor: Alt + drag no longer records");
                    m.removePoints (1);
                    recordVertex (CTRL);
                    check (m.shapes[1].vertexPaths[0].valid(), "quad editor: Ctrl + drag records a new point");
                    {
                        // it moves: a quick press is a click, held it is a drag and the vertex comes to the pointer
                        const auto vertexNow = [&] { const auto n = m.quadOf (1); return q.toPx (n[0], n[1]); };
                        auto a = vertexNow();
                        q.mouseDown (mouseAt (q, a));
                        q.mouseDrag (dragAt (q, a, a + Point<float> (20, 0)));
                        q.mouseUp (dragAt (q, a, a + Point<float> (20, 0)));
                        const bool goesOn = m.shapes[1].vertexPaths[0].valid();
                        a = vertexNow();
                        q.mouseDown (mouseAt (q, a));
                        render (3, *proc);
                        q.mouseDrag (dragAt (q, a, a + Point<float> (5, 0), {}, 300));
                        q.mouseDrag (dragAt (q, a, a + Point<float> (25, 0), {}, 320));
                        q.mouseUp (dragAt (q, a, a + Point<float> (25, 0), {}, 330));
                        check (goesOn && ! m.shapes[1].vertexPaths[0].valid(), "quad editor: a vertex that moves goes on after a quick press, a held drag stops it");
                        check (vertexNow().getDistanceFrom (a + Point<float> (25, 0)) < 1.5f + 0.5f * stepPx(), "quad editor: and it is under the pointer (" + String (vertexNow().getDistanceFrom (a + Point<float> (25, 0)), 1) + " px)");
                    }
                    m.removePoints (1);
                }
                // several selected shapes edit together (the SHAPE card, the quad editor, the field's double-click)
                {
                    auto& c = editor->getInspector().content;
                    const auto square = [&] (int i) { return points (i) == 0; };
                    std::array<Shape, NUM_SHAPES> before;
                    for (size_t k = 0; k < before.size(); ++k) before[k] = m.shapes[k];
                    for (int k : { 1, 2, 3 }) { m.setReverse (k, false); m.setLock (k, false); }
                    m.setSelection ({ 1, 2 });
                    m.show (1);
                    m.setMute (1, false);
                    m.setMute (2, true);
                    c.muteBtn.onClick();
                    check (m.shapes[1].mute && m.shapes[2].mute && ! m.shapes[3].mute, "selection: Mute takes the shown shape's new value in each selected shape");
                    c.muteBtn.onClick();
                    c.reverseBtn.onClick();
                    c.lockBtn.onClick();
                    check (! m.shapes[1].mute && ! m.shapes[2].mute && m.shapes[1].reverse && m.shapes[2].reverse && m.shapes[1].lock && m.shapes[2].lock
                               && ! m.shapes[3].reverse && ! m.shapes[3].lock, "selection: Reverse and Lock too, not the others");
                    const String back = c.reverseBtn.getButtonText();
                    const bool lit = c.togglesLit[1];
                    c.reverseBtn.onClick();
                    const bool mirrored = m.shapes[1].mirror && m.shapes[2].mirror && ! m.shapes[1].reverse && ! m.shapes[3].mirror && proc->engine.shapes.mirror[1].load() == 1 && proc->engine.shapes.reverse[1].load() == 0;
                    const String both = c.reverseBtn.getButtonText();
                    {
                        MemoryBlock st;
                        proc->getStateInformation (st);
                        const auto otherPtr = std::make_unique<ShellProcessor>();   // not on the stack: Windows gives 1 MB, and its compiler adds up every scope
                        auto& other = *otherPtr;
                        other.setStateInformation (st.getData(), (int) st.getSize());
                        check (other.model.shapes[1].way() == Shape::Way::Mirror && other.model.shapes[3].way() == Shape::Way::Forward, "loop: there and back is in the session");
                    }
                    m.setWay (2, Shape::Way::Back);
                    const String mixed = c.reverseBtn.getButtonText();
                    c.reverseBtn.onClick();
                    check (back == "Reverse" && lit && mirrored && both == "Mirror" && mixed == "Mixed" && ! c.togglesLit[1] && c.reverseBtn.getButtonText() == "Forward" && m.shapes[1].way() == Shape::Way::Forward && m.shapes[2].way() == Shape::Way::Forward,
                           "loop: the button goes Forward, Reverse, Mirror, and from different ones to Forward (" + back + ", " + both + ", " + mixed + ", " + c.reverseBtn.getButtonText() + ")");
                    c.lockBtn.onClick();
                    c.randomBtn.onClick();
                    check (! square (1) && ! square (2) && square (3), "selection: Random gives each selected shape its points");
                    c.resetBtn.onClick();
                    check (square (1) && square (2), "selection: Reset");
                    pull (v3 + Point<float> (60, -40));
                    check (points (1) == 1 && points (2) == 1 && std::abs (m.shapes[1].quad[0] - m.shapes[2].quad[0]) <= 0.51f * (stepOf (1) + stepOf (2)) && square (3), "selection: a new point comes out in each");
                    const auto p1 = v3 + Point<float> (60, -40);
                    q.mouseDown (mouseAt (q, p1)); q.mouseDrag (dragAt (q, p1, p1 + Point<float> (30, 10))); q.mouseUp (dragAt (q, p1, p1 + Point<float> (30, 10)));
                    check (std::abs (m.shapes[2].quad[0] - q.toEdit (v3 + Point<float> (90, 0)).x) < stepOf (2) + 0.5f * stepOf (1) && std::abs (m.shapes[1].quad[1] - m.shapes[2].quad[1]) < 0.01f && points (2) == 1, "selection: a drag moves the same point in each");
                    q.mouseDown (mouseAt (q, v3, CTRL));
                    Thread::sleep (20);
                    q.mouseDrag (dragAt (q, v3, v3 + Point<float> (40, 30), CTRL));
                    Thread::sleep (20);
                    q.mouseDrag (dragAt (q, v3, v3 + Point<float> (80, 50), CTRL));
                    q.mouseUp (dragAt (q, v3, v3 + Point<float> (80, 50), CTRL));
                    check (m.shapes[1].vertexPaths[1].valid() && m.shapes[2].vertexPaths[1].valid() && ! m.shapes[3].vertexMoving(),
                           "selection: Ctrl + drag in the quad editor records the vertex in each");
                    c.region.editor.onChange (0.25f, 0.75f);
                    check (std::abs (m.shapes[2].regionStart - 0.25f) < 1e-6f && std::abs (m.shapes[2].regionEnd - 0.75f) < 1e-6f
                               && std::abs (m.shapes[3].regionStart) < 1e-6f, "selection: the same Region in each");
                    c.region.editor.onChange (0.0f, 1.0f);
                    field.mouseDoubleClick (mouseAt (field, field.toPx (m.positionOf (2)), {}, 2));
                    check (square (1) && square (2) && ! m.shapes[1].vertexMoving() && ! m.shapes[2].vertexMoving(),
                           "selection: double-click on a selected shape resets each");
                    // guide §3: the card acts on the selected shapes, or on all of them when none is selected
                    m.setSelection ({ 2, 3 });
                    check (c.shapeBadge.getText() == "2 SHAPES" && m.selected.count (m.shown) == 1 && c.quad.isEnabled(),
                           "card: the badge says 2 SHAPES, and the square shows one of them (" + c.shapeBadge.getText() + ")");
                    m.setMute (2, true);
                    m.setMute (3, false);
                    check (! c.togglesLit[0], "card: Mute with mixed states is not lit");
                    c.muteBtn.onClick();
                    check (m.shapes[2].mute && m.shapes[3].mute && ! m.shapes[1].mute, "card: a click on a mixed Mute mutes them all");
                    c.muteBtn.onClick();
                    check (! m.shapes[2].mute && ! m.shapes[3].mute, "card: and again unmutes them all");
                    {
                        // Volume of several: relative, keeps the mix; back from silence; double-click: all to the default
                        m.setVolume (2, 0.8f);
                        m.setVolume (3, 0.4f);
                        c.syncFromModel (false);
                        const bool showsLoudest = std::abs (c.volSlider.getValue() - 0.8) < 1e-6;
                        c.volSlider.setValue (0.4, sendNotificationSync);
                        const bool halved = std::abs (m.volumeOf (2) - 0.4f) < 1e-5f && std::abs (m.volumeOf (3) - 0.2f) < 1e-5f;
                        c.volSlider.setValue (0.0, sendNotificationSync);
                        c.volSlider.setValue (0.8, sendNotificationSync);
                        check (showsLoudest && halved && std::abs (m.volumeOf (2) - 0.8f) < 1e-5f && std::abs (m.volumeOf (3) - 0.4f) < 1e-5f,
                               "card: Volume of several keeps their differences in dB, also back from silence");
                        c.volSlider.onDoubleClick();
                        check (std::abs (m.volumeOf (2) - DEFAULT_VOLUME) < 1e-6f && std::abs (m.volumeOf (3) - DEFAULT_VOLUME) < 1e-6f,
                               "card: Volume double-click: every one to the default");
                    }
                    m.clearSelection();
                    check (c.shapeBadge.getText() == "ALL SHAPES" && ! c.quad.isEnabled() && ! c.region.isEnabled(),
                           "card: none selected = ALL SHAPES; the square and the region are disabled");
                    check (c.region.editor.getHint() == "Select a shape", "card: Region says that a shape has to be selected");
                    std::array<bool, NUM_SHAPES> muteWas {};
                    for (int k = 0; k < NUM_SHAPES; ++k) muteWas[(size_t) k] = m.shapes[(size_t) k].mute;
                    c.muteBtn.onClick();
                    bool allMuted = true;
                    for (int k = 0; k < NUM_SHAPES; ++k) allMuted = allMuted && m.shapes[(size_t) k].mute;
                    check (allMuted, "card: with none selected, Mute acts on all eight");
                    for (int k = 0; k < NUM_SHAPES; ++k) m.setMute (k, muteWas[(size_t) k]);
                    m.selectAll();
                    check (c.shapeBadge.getText() == "ALL SHAPES" && c.quad.isEnabled(), "card: all eight selected = ALL SHAPES too (the square works)");
                    m.selectOnly (2);
                    check (c.shapeBadge.getText().startsWith ("SHAPE 3"), "card: one shape: its number and colour");
                    c.shapeButtons[5]->mouseDown (mouseAt (*c.shapeButtons[5], Point<float> (4.0f, 4.0f), ModifierKeys::rightButtonModifier));
                    PopupMenu::dismissAllActiveMenus();
                    check (m.selected == std::set<int> { 5 } && m.shown == 5, "card: right-click on a shape button outside the selection selects it");
                    for (int k : { 1, 2, 3 })
                    {
                        const auto& b = before[(size_t) k];
                        m.setMute (k, b.mute);
                        m.setReverse (k, b.reverse);
                        m.setLock (k, b.lock);
                        m.setRegion (k, b.regionStart, b.regionEnd);
                        m.setPoints (k, b.quad, b.on);
                        m.setVolume (k, b.volume);
                    }
                    m.selectOnly (1);
                }
                // the right button (guide §3): a drag copies the sound (buffer, region, reverse) onto another shape
                {
                    const auto right = ModifierKeys::rightButtonModifier;
                    std::vector<std::pair<int, Point<float>>> before, places;
                    for (int k = 0; k < NUM_SHAPES; ++k) before.push_back ({ k, m.positionOf (k) });
                    const float px[NUM_SHAPES][2] = { { 0.1f, 0.15f }, { 0.3f, 0.15f }, { 0.5f, 0.15f }, { 0.2f, 0.5f }, { 0.5f, 0.5f }, { 0.8f, 0.5f }, { 0.8f, 0.2f }, { 0.8f, 0.85f } };
                    for (int k = 0; k < NUM_SHAPES; ++k) places.push_back ({ k, { px[k][0], px[k][1] } });
                    m.stopAllPaths();
                    m.moveShapes (places);
                    const auto centre = [&] (int k) { return field.toPx (m.positionOf (k)); };
                    check (field.shapeAt (centre (3)) == 3 && field.shapeAt (centre (5)) == 5 && field.shapeAt (centre (7)) == 7, "sound drag: the shapes can be hit");
                    m.setRegion (3, 0.1f, 0.6f);
                    m.setReverse (3, true);
                    m.setSelection ({ 5, 6 });
                    const float vol5 = m.volumeOf (5);
                    field.mouseDown (mouseAt (field, centre (3), right));
                    check (m.selected == std::set<int> { 5, 6 }, "sound drag: the right-button press selects nothing");
                    field.mouseDrag (dragAt (field, centre (3), centre (3) + Point<float> (2, 1), right));
                    check (! field.soundDragging(), "sound drag: less than 4 px is still a click");
                    field.mouseDrag (dragAt (field, centre (3), centre (5), right));
                    check (field.soundDragging() && field.soundDragTargets() == std::set<int> { 5, 6 }, "sound drag: over a selected shape, the selection is the target");
                    snapshot ("sound_drag.png");
                    field.mouseDrag (dragAt (field, centre (3), centre (7), right));
                    check (field.soundDragTargets() == std::set<int> { 7 }, "sound drag: over a shape that is not selected, it alone");
                    field.mouseDrag (dragAt (field, centre (3), centre (5), right));
                    field.mouseUp (dragAt (field, centre (3), centre (5), right));
                    const auto& s3 = m.shapes[3];
                    bool same = true;
                    for (int k : { 5, 6 })
                    {
                        const auto& sk = m.shapes[(size_t) k];
                        same = same && std::abs (m.bufferSeconds (k) - m.bufferSeconds (3)) < 1e-6 && m.info[(size_t) k].name == m.info[3].name
                            && std::abs (sk.regionStart - s3.regionStart) < 1e-6f && std::abs (sk.regionEnd - s3.regionEnd) < 1e-6f && sk.reverse;
                    }
                    check (same && ! field.soundDragging() && m.selected == std::set<int> { 5, 6 } && std::abs (m.volumeOf (5) - vol5) < 1e-6f
                               && std::abs (m.positionOf (5).x - 0.5f) > 0.1f,
                           "sound drag onto the selection: each gets buffer, region and reverse; not place or volume");
                    // Esc, the source itself, empty space: nothing
                    const double len7 = m.bufferSeconds (7);
                    const auto name7 = m.info[7].name;
                    field.mouseDown (mouseAt (field, centre (3), right));
                    field.mouseDrag (dragAt (field, centre (3), centre (7), right));
                    check (editor->keyPressed (KeyPress (KeyPress::escapeKey)) && ! field.soundDragging(), "sound drag: Esc cancels it");
                    field.mouseUp (dragAt (field, centre (3), centre (7), right));
                    field.mouseDown (mouseAt (field, centre (3), right));
                    field.mouseDrag (dragAt (field, centre (3), centre (3) + Point<float> (8, 8), right));
                    field.mouseUp (dragAt (field, centre (3), centre (3) + Point<float> (8, 8), right));
                    field.mouseDown (mouseAt (field, centre (3), right));
                    field.mouseDrag (dragAt (field, centre (3), Point<float> (field.getWidth() * 0.5f, field.getHeight() * 0.95f), right));
                    field.mouseUp (dragAt (field, centre (3), Point<float> (field.getWidth() * 0.5f, field.getHeight() * 0.95f), right));
                    check (std::abs (m.bufferSeconds (7) - len7) < 1e-9 && m.info[7].name == name7 && m.shapes[3].reverse,
                           "sound drag: cancelled, dropped on itself or on empty space, nothing is copied");
                    // a right click (no drag): the menu, on the selection if the shape is in it, else that shape alone
                    field.mouseDown (mouseAt (field, centre (7), right));
                    field.mouseUp (mouseAt (field, centre (7), right));
                    check (m.selected == std::set<int> { 7 } && m.shown == 7 && PopupMenu::dismissAllActiveMenus(), "right click on a shape outside the selection: selects it, opens its menu at mouse up");
                    m.setSelection ({ 5, 6 });
                    field.mouseDown (mouseAt (field, centre (5), right));
                    field.mouseUp (mouseAt (field, centre (5), right));
                    check (m.selected == std::set<int> { 5, 6 } && PopupMenu::dismissAllActiveMenus(), "right click on a selected shape: the selection stays (the menu says 2 shapes)");
                    // the menu's copy sound to: the same sound (region and reverse too)
                    m.setReverse (3, false);
                    m.copySound (3, 7);
                    check (! m.shapes[7].reverse && std::abs (m.shapes[7].regionStart - 0.1f) < 1e-6f, "copy sound to: region and reverse too");
                    // ---- copy all (guide §3): the menu and the right-drag with Shift
                    auto itemOf = [] (const PopupMenu& menu, const String& text)
                    {
                        for (PopupMenu::MenuItemIterator it (menu, true); it.next();) if (it.getItem().text == text) return it.getItem();
                        return PopupMenu::Item();
                    };
                    {
                        const bool playWas = m.isPlaying();
                        m.setPlaying (false);
                        const auto stopped = field.shapeMenu (3);
                        m.setPlaying (true);
                        const auto playingMenu = field.shapeMenu (3);
                        m.setPlaying (playWas);
                        check (itemOf (stopped, "play").itemID == 12 && itemOf (playingMenu, "stop").itemID == 12 && itemOf (playingMenu, "copy sound to").subMenu != nullptr
                                   && itemOf (playingMenu, "copy all to").subMenu != nullptr && ! itemOf (playingMenu, "stop all movements").isEnabled,
                               "shape menu: play / stop, copy sound to, copy all to, stop all movements (off: nothing moves)");
                        const Shape was7 = m.shapes[7];
                        const auto place7 = m.positionOf (7);
                        PathData walk, bend;
                        walk.t = { 0.0f, 1.0f }; walk.x = { 0.7f, 0.8f }; walk.y = { 0.2f, 0.2f }; walk.duration = 2.0;
                        bend.t = { 0.0f, 1.0f }; bend.x = { 10.0f, 60.0f }; bend.y = { 10.0f, 60.0f }; bend.duration = 2.0;
                        const Shape was3 = m.shapes[3];
                        m.setVolume (3, 0.41f); m.setFill (3, Colour (0x80ff8800)); m.setRotation (3, 33.0f); m.setMoveSpeed (3, 1.7f); m.setDetune (3, 0.6f); m.setReverse (3, true);
                        setSquare (m, 3, { 0, 0, 150, 20, 200, 200, 0, 200 });
                        m.setVertexPath (3, 0, bend);
                        m.setMovePath (3, walk);
                        m.setMute (7, true); m.setLock (7, true);
                        m.setSelection ({ 5 });
                        const auto from = centre (3);
                        const ModifierKeys rightShift (ModifierKeys::rightButtonModifier | ModifierKeys::shiftModifier);
                        field.mouseDown (mouseAt (field, from, right));
                        field.mouseDrag (dragAt (field, from, centre (7), right));
                        const String l1 = field.copyLabel();
                        field.mouseDrag (dragAt (field, from, centre (7), rightShift));
                        const String l2 = field.copyLabel();
                        snapshot ("copy_all_drag.png");
                        field.mouseUp (dragAt (field, from, centre (7), rightShift));
                        const auto& a = m.shapes[3];
                        const auto& z = m.shapes[7];
                        check (l1 == "copy sound" && l2 == "copy all" && toasts.last.startsWith ("Shape 4") && toasts.last.contains ("copied to"),
                               "right-drag: the label follows Shift (" + l1 + ", " + l2 + "; " + toasts.last + ")");
                        check (std::abs (z.volume - a.volume) < 1e-6f && z.fill == a.fill && std::abs (z.rotation - 33.0f) < 1e-4f && std::abs (z.moveSpeed - 1.7f) < 1e-4f && std::abs (z.detune - 0.6f) < 1e-4f && z.reverse
                                   && z.quad == a.quad && z.on == a.on && z.vertexPaths[0].valid() && ! z.vertexPaths[1].valid() && m.info[7].name == m.info[3].name,
                               "copy all: sound, volume, fill, rotation, vertices and their movements");
                        check (! z.moving() && m.positionOf (7).getDistanceFrom (place7) < 1e-4f && z.mute && z.lock && m.selected == std::set<int> { 5 },
                               "copy all: place, mute, lock and selection stay, and the movement on the field is not copied");
                        for (auto* w : { &was3, &was7 })
                        {
                            const int k = w->index;
                            m.stopMovement (k); m.stopVertexPaths (k);
                            m.setVolume (k, w->volume); m.setFill (k, w->fill); m.setRotation (k, w->rotation); m.setMoveSpeed (k, w->moveSpeed); m.setDetune (k, w->detune);
                            m.setPoints (k, w->quad, w->on); m.setMute (k, w->mute); m.setLock (k, w->lock);
                        }
                    }
                    for (int k : { 3, 5, 6, 7 }) { m.setRegion (k, 0.0f, 1.0f); m.setReverse (k, false); }
                    m.moveShapes (before);
                    m.selectOnly (1);
                }
                {
                    PathData vp;
                    vp.t = { 0.0f, 1.0f };
                    vp.x = { 20.0f, 80.0f };
                    vp.y = { 20.0f, 20.0f };
                    vp.duration = 1.0;
                    m.setVertexPath (1, 0, vp);
                    m.stopVertexPath (1, 0);
                    check (! m.shapes[1].vertexPaths[0].valid() && m.shapes[1].stoppedVertexPaths[0].valid(), "vertex menu: Stop keeps the path for Start");
                    m.startVertexPath (1, 0);
                    check (m.shapes[1].vertexPaths[0].valid(), "vertex menu: Start replays it again");
                    m.removePoint (1, 0);
                    check (! m.shapes[1].vertexPaths[0].valid() && ! m.shapes[1].stoppedVertexPaths[0].valid(), "Reset forgets it");
                }
                step = 40; return;
            }
            case 40:
            {
                // ---- the second round of the review: fill, rotation, Hide Sequence (S)
                auto& c = editor->getInspector().content;
                auto& t = proc->engine.shapes;
                for (int i = 0; i < NUM_SHAPES; ++i) { m.setFill (i, Colour (0x00000000)); m.setRotation (i, 0); }
                m.selectOnly (2);

                // fill: lightness -> tone, saturation -> drive, both scaled by the alpha
                auto near = [] (float a, float b) { return std::abs (a - b) < 0.01f; };
                m.setFill (2, Colours::white);
                check (near (t.tone[2].load(), 1.0f) && near (t.drive[2].load(), 0.0f), "white fill: high-pass tone, no drive");
                m.setFill (2, Colour (0x80000000));
                check (near (t.tone[2].load(), -128.0f / 255.0f) && near (t.drive[2].load(), 0.0f), "black fill at half alpha: half the low-pass tone");
                m.setFill (2, Colour (0xffff0000));
                check (near (t.tone[2].load(), 0.0f) && near (t.drive[2].load(), 1.0f) && near (t.stereo[2].load(), 0.0f) && near (t.peak[2].load(), 1.0f) && near (t.peakAt[2].load(), 0.0f),
                       "pure red fill: no tone, full drive, no spread, the lows forward");
                m.setFill (2, Colour (0xff00ffff));
                check (near (std::abs (t.stereo[2].load()), 1.0f) && near (t.drive[2].load(), 1.0f), "cyan fill: the most spread");
                m.setFill (2, Colour (0x8080ff00));   // chartreuse (hue 0.25) at half alpha
                check (near (t.stereo[2].load(), 0.25f), "chartreuse at half alpha: a quarter of the spread");
                field.mouseMove (mouseAt (field, field.toPx (m.positionOf (2))));
                check (field.getTooltip().contains ("spreads the copies 25 %") && field.getTooltip().contains (" (resonance at "), "the shape's tooltip shows what the hue does");
                m.setFill (2, Colour (0xff808080));
                check (std::abs (t.tone[2].load()) < 0.01f && near (t.drive[2].load(), 0.0f) && near (t.stereo[2].load(), 0.0f) && near (t.peak[2].load(), 0.0f), "mid grey: neutral");
                m.setSelection ({ 2, 5 });
                m.show (2);
                m.setFill (5, Colour (0xffff0000));
                {
                    const auto selWas = m.selected;
                    const Colour were[2] = { m.shapes[2].fill, m.shapes[3].fill }, other = m.shapes[4].fill;
                    m.setSelection ({ 2, 3 });
                    c.randomFillBtn.onClick();
                    check (m.shapes[2].fill != were[0] && m.shapes[3].fill != were[1] && m.shapes[2].fill != m.shapes[3].fill && m.shapes[2].fill.getFloatAlpha() > 0.39f && m.shapes[4].fill == other, "Random Colour: each selected shape its own");
                    m.setFill (2, were[0]);
                    m.setFill (3, were[1]);
                    m.setSelection (selWas);
                }
                c.fillSwatch.mouseDown (mouseAt (c.fillSwatch, c.fillSwatch.getLocalBounds().getCentre().toFloat(), ModifierKeys::rightButtonModifier));
                check (m.shapes[2].fill.getAlpha() == 0 && m.shapes[5].fill.getAlpha() == 0 && near (t.drive[5].load(), 0.0f),
                       "right-click the Fill swatch: no fill (every selected shape)");

                // rotation: Ctrl / Cmd + wheel, the slider, double-click = 0, clamped
                m.selectOnly (2);
                const float vol = m.volumeOf (2);
                MouseWheelDetails wd {};
                wd.deltaY = 0.2f;
                field.mouseWheelMove (mouseAt (field, field.toPx (m.positionOf (2)), CTRL), wd);
                check (near (m.rotationOf (2), 18.0f) && std::abs (m.volumeOf (2) - vol) < 1e-6f,
                       "Ctrl + wheel turns the shape (" + String (m.rotationOf (2), 1) + " deg), the volume stays");
                m.setSelection ({ 2, 6 });
                field.mouseWheelMove (mouseAt (field, field.toPx (m.positionOf (2)), ModifierKeys (CTRL | ModifierKeys::shiftModifier)), wd);
                check (near (m.rotationOf (2), 21.6f) && near (m.rotationOf (6), 3.6f), "over a selected shape: every selected one (Shift: finer)");
                m.selectOnly (2);
                c.rotSlider.setValue (270.0, sendNotificationSync);
                check (near (m.rotationOf (2), 270.0f) && c.rotSlider.isDoubleClickReturnEnabled() && std::abs (c.rotSlider.getDoubleClickReturnValue()) < 1e-9,
                       "the Rotation slider (double-click: 0)");
                m.setRotation (2, 500.0f);
                const float over = m.rotationOf (2);
                m.setRotation (2, -60.0f);
                check (near (over, 140.0f) && near (m.rotationOf (2), 300.0f), "rotation: 0..360, and it goes on round");
                m.setRotation (2, 45.0f);
                {
                    // its box stays upright
                    const auto ctr = field.toPx (m.positionOf (2));
                    const float half = field.shapePx (2) * 0.5f;
                    check (field.shapeAt (ctr + Point<float> (half, half)) == 2 && field.shapeAt (ctr + Point<float> (half * 1.4f, 0)) != 2, "a turned shape is hit in its box");
                }
                m.setRotation (2, 0.0f);
                m.setRotation (6, 0.0f);

                // Hide Sequence (S): neither drawn nor clickable; sampling goes on
                const auto slot0 = field.slotArea (0).getCentre();
                editor->keyPressed (KeyPress ('s', {}, 's'));
                check (! m.sequenceVisible && field.slotAt (slot0) < 0, "S hides the sequence bar: its slots take no clicks");
                check (c.seqBtn.getButtonText() == "Show Sequence (S)", "and the SAMPLING card's button says Show Sequence");
                const bool wasSampling = m.isSampling();
                field.mouseDown (mouseAt (field, field.sampleLabelArea().getCentre()));
                field.mouseUp (mouseAt (field, field.sampleLabelArea().getCentre()));
                check (m.isSampling() == wasSampling, "nor does sample ->");
                editor->keyPressed (KeyPress ('s', {}, 's'));
                check (m.sequenceVisible && field.slotAt (slot0) == 0 && c.seqBtn.getButtonText() == "Hide Sequence (S)", "S shows it again");
                {
                    // SAMPLING's Gain: one value per source, the slider shows the chosen source's, double-click = its default
                    const auto srcWas = m.recSource();
                    m.setRecSource (RecSource::Output);
                    check (std::abs (c.recGain.getValue() - kRecGainOutputDb) < 1e-4 && std::abs (c.recGain.getDoubleClickReturnValue() - kRecGainOutputDb) < 1e-4,
                           "Gain: WireSampler output starts at +11.8 dB (its double-click value)");
                    c.recGain.setValue (3.0, sendNotificationSync);
                    check (std::abs (m.recGainDb (RecSource::Output) - 3.0f) < 1e-4f && std::abs (m.engineParams().recGainDb - 3.0f) < 1e-4f,
                           "Gain: the slider sets the source's gain (and the engine's)");
                    m.setRecSource (RecSource::Input12);
                    check (std::abs (c.recGain.getValue()) < 1e-4 && std::abs (c.recGain.getDoubleClickReturnValue()) < 1e-4
                               && std::abs (m.recGainDb (RecSource::Output) - 3.0f) < 1e-4f,
                           "Gain: another source shows its own (inputs: 0 dB), the output keeps its own");
                    m.setRecGainDb (RecSource::Output, 40.0f);
                    check (std::abs (m.recGainDb (RecSource::Output) - kRecGainMaxDb) < 1e-4f, "Gain: clamped to +24 dB");
                    m.setRecGainDb (RecSource::Output, kRecGainOutputDb);
                    m.setRecSource (srcWas);
                }
                m.selectOnly (0);
                (void) field.getTooltip();
                step = 5; return;
            }
            case 5:
            {
                // ---- the sampler records the input round the buffers
                m.selectOnly (0);
                m.setRecSource (RecSource::Input12);
                for (int i = 0; i < NUM_SHAPES; ++i) { m.setBeats (i, 1); m.setLock (i, false); m.setSlotOn (i, true); }
                m.setLock (1, true);
                locked2 = m.bufferSeconds (1);
                m.setPlaying (true);
                render (2, *proc);
                if (! waitFor (proc->engine.buffers.blankSize.load() >= 24000, "blank buffers")) return;
                m.setSampling (true);
                // it starts on the next beat; slot 1 (0.5 s at 120 bpm) goes to shape 1; shape 2 is locked, slot 2 goes to shape 3
                for (int k = 0; k < 200 && m.recSlot() != 0; ++k) render (1, *proc);
                for (int k = 0; k < 200 && m.recSlot() == 0; ++k) render (1, *proc);
                render (2, *proc);
                const uint32_t placed3 = m.placed (2);
                check (m.lastRecorded() == 0 && m.recSlot() == 1 && m.placed (0) > 0 && m.recFrom (0) == 0, "slot 1 recorded and shape 1 has it; slot 2 records (last "
                                                                       + String (m.lastRecorded()) + ", now " + String (m.recSlot()) + ")");
                check (std::abs (m.bufferSeconds (0) - 0.5) < 0.001, "buffer 1: one beat at 120 bpm (" + String (m.bufferSeconds (0), 3) + " s)");
                check (std::abs (m.bufferSeconds (1) - locked2) < 0.001, "buffer 2 (locked) kept its sound");
                m.setSampling (false);
                render (60, *proc);
                check (m.recSlot() == -1, "sampling off: the slot being recorded finishes");
                check (m.placed (2) == placed3 + 1 && m.recFrom (2) == 1 && m.placed (1) == 0, "slot 2 went to shape 3: shape 2 is locked");
                ++step; return;
            }
            case 6:
            {
                if (! waitFor (m.info[0].name == "recorded" && m.info[2].name == "recorded", "recorded names (" + m.info[0].name + ", " + m.info[2].name + ")")) return;
                // ---- plugin state: buffers that only exist in memory go to the state folder (in the background)
                setSquare (m, 7, { 10, 20, 180, 30, 170, 160, 20, 190 });
                m.setMute (6, true);
                m.setVolume (6, 0.33f);
                m.setFill (4, Colour (0x80ffeedd));
                m.setRotation (4, -45.5f);
                m.setMoveSpeed (4, 1.5f);
                m.setDetune (4, 0.35f);
                m.sequenceVisible = false;
                m.copySound (3, 5);
                m.setRecGainDb (RecSource::Output, 7.5f);
                m.setRecGainDb (RecSource::Input1, -3.24f);
                m.sessionsOpen = true;    // the folding cards are plugin state (the opposite of their defaults)
                m.settingsOpen = true;
                m.shapeOpen = false;
                m.cardOrder = { "shape", "sampling", "sessions", "settings" };
                m.setParam ("masterVolume", -6.0f);
                m.background = Colour (0xff334455);
                for (int i = 0; i < NUM_SHAPES; ++i) lens[(size_t) i] = (int) std::lround (m.bufferSeconds (i) * 1000);
                proc->getStateInformation (state);
                m.sessionsOpen = false;
                m.settingsOpen = false;
                m.shapeOpen = true;
                m.cardOrder.clear();
                m.setRecGainDb (RecSource::Output, kRecGainOutputDb);
                m.setRecGainDb (RecSource::Input1, 0.0f);
                ++step; return;
            }
            case 7:
            {
                if (! waitFor (dir.getChildFile ("state").findChildFiles (File::findFiles, true, "*.wav").size() >= 2, "state buffers written")) return;
                proc2 = std::make_unique<ShellProcessor>();
                proc2->prepareToPlay (44100, 256);
                proc2->setStateInformation (state.getData(), (int) state.getSize());
                ++step; return;
            }
            case 8:
            {
                auto& m2 = proc2->model;
                if (! waitFor (allLoaded (m2), "state buffers load")) return;
                check (std::abs (m2.param ("masterVolume") + 6.0f) < 0.01f, "state: master volume");
                check (m2.background == Colour (0xff334455), "state: background");
                check (m2.recSource() == RecSource::Input12, "state: the SAMPLING source (plugin state)");
                check (m2.sessionsOpen && m2.settingsOpen && ! m2.shapeOpen && m2.cardOrder.joinIntoString (" ") == "shape sampling sessions settings", "state: the cards as they were left, folded and in order");
                check (std::abs (m2.recGainDb (RecSource::Output) - 7.5f) < 1e-4f && std::abs (m2.recGainDb (RecSource::Input1) + 3.24f) < 1e-4f
                           && std::abs (m2.recGainDb (RecSource::Input12)) < 1e-4f && std::abs (m2.recGainDb (RecSource::InputPlusOutput) - kRecGainOutputDb) < 1e-4f,
                       "state: SAMPLING's Gain, one per source, not rounded: " + String (m2.recGainDb (RecSource::Output)) + " " + String (m2.recGainDb (RecSource::Input1)) + " " + String (m2.recGainDb (RecSource::Input12)) + " " + String (m2.recGainDb (RecSource::InputPlusOutput)));
                bool same = true;
                for (int i = 0; i < NUM_SHAPES; ++i)
                    same = same && lens[(size_t) i] == (int) std::lround (m2.bufferSeconds (i) * 1000)
                           && m.positionOf (i).getDistanceFrom (m2.positionOf (i)) < 1e-3f;
                check (same, "state: each shape's place and buffer (recorded ones from the state folder)");
                check (std::abs (m2.shapes[7].quad[0] - 10.0f) < 0.01f && m2.shapes[6].mute && m2.shapes[1].lock && std::abs (m2.volumeOf (6) - 0.33f) < 1e-3f,
                       "state: quads, mute, lock, volume");
                check (m2.shapes[4].fill == Colour (0x80ffeedd) && std::abs (m2.rotationOf (4) - 314.5f) < 1e-3f && std::abs (m2.shapes[4].moveSpeed - 1.5f) < 1e-3f && std::abs (m2.shapes[4].detune - 0.35f) < 1e-3f,
                       "state: fill, rotation");
                check (! m2.sequenceVisible, "state: the sequence bar hidden");
                AudioBuffer<float> b2 (2, 256);
                double sum = 0;
                m2.setPlaying (true);
                for (int k = 0; k < 200; ++k) { b2.clear(); proc2->processBlock (b2, midi); for (int i = 0; i < 256; ++i) sum += std::abs (b2.getSample (0, i)); }
                check (sum > 1.0, "state: the restored shapes play");
                proc2.reset();

                // ---- sessions: buffers in memory are written next to the session; imported ones by path
                sessFile = dir.getChildFile ("sess").getChildFile ("shell-test.json");
                sessFile.getParentDirectory().createDirectory();
                std::array<bool, NUM_SHAPES> imported {};
                for (int i = 0; i < NUM_SHAPES; ++i) imported[(size_t) i] = m.info[(size_t) i].name.endsWithIgnoreCase (".wav");
                const auto msg = m.saveSessionTo (sessFile);
                check (sessFile.existsAsFile(), "session saved: " + msg);
                {
                    const auto txt = sessFile.loadFileAsString();
                    check (txt.contains ("\"backgroundColor\": \"#334455\"") && ! txt.contains ("\"source\"") && ! txt.contains ("startAt"),
                           "session: backgroundColor; the SAMPLING settings stay out (plugin state)");
                    check (! txt.contains ("\"effect\":") && txt.contains ("\"fill\": \"#80ffeedd\"") && txt.contains ("\"rotation\": 314.5")
                               && txt.contains ("\"sequenceVisible\": false"),
                           "session keys: fill (#aarrggbb), rotation, sequenceVisible");
                }
                bool written = true, byPath = true;
                for (int i = 0; i < NUM_SHAPES; ++i)
                {
                    const bool wav = sessFile.getParentDirectory().findChildFiles (File::findFiles, false, "shell-test-buffer" + String (i + 1) + "-*.wav").size() == 1;
                    if (imported[(size_t) i]) byPath = byPath && ! wav;
                    else written = written && wav;
                }
                check (written && ! imported[0] && ! imported[2], "recorded buffers written as WAV next to it");
                check (byPath && imported[3], "imported buffers referenced by path, not copied");
                check (m.store.sessions.count ("shell-test.json") == 1, "and in the session menu");
                m.newSession();
                bool empty = true;
                for (int i = 0; i < NUM_SHAPES; ++i) empty = empty && m.bufferSeconds (i) <= 0;
                check (empty, "new session: empty buffers");
                check (m.sequenceVisible && m.shapes[4].fill.getAlpha() == 0 && std::abs (m.rotationOf (4)) < 1e-6f,
                       "new session: no fill, no rotation, the bar shown");
                check (m.selectSession (m.store.displayNames().indexOf ("shell-test")).contains ("loaded"), "pick the session again");
                {
                    // it was called Shell until 2027-01-02: those sessions open, and what they say is not taken for another app's; the recordings of its folder go with a session that is saved
                    const auto oldHeap = std::make_unique<ShellProcessor>();
                    auto& o = oldHeap->model;
                    auto was = JSON::parse (sessFile);
                    const bool now = was["app"].toString() == "WireSampler";
                    was.getDynamicObject()->setProperty ("app", "Shell");
                    auto other = was.clone();
                    other.getDynamicObject()->setProperty ("app", "Slicer");
                    check (now && o.store.isSessionObject (was) && o.applySessionJson (was, sessFile), "a session of when the app was called Shell opens");
                    check (! o.store.isSessionObject (other) && ! o.applySessionJson (other, sessFile), "and another app's still does not");
                    o.oldStateFolder = dir.getChildFile ("old-shell").getChildFile ("state");
                    const auto before = o.oldStateFolder.getChildFile ("a").getChildFile ("buffer1-x.wav");
                    check (o.inStateFolder (before) && ! o.inStateFolder (sessFile), "its recordings are known as the app's own");
                }
                ++step; return;
            }
            case 9:
            {
                render (1, *proc);
                if (! waitFor (allLoaded (m), "session buffers load")) return;
                bool same = true;
                for (int i = 0; i < NUM_SHAPES; ++i) same = same && lens[(size_t) i] == (int) std::lround (m.bufferSeconds (i) * 1000);
                check (same, "session: the eight buffers back, same lengths");
                check (std::abs (m.shapes[7].quad[0] - 10.0f) < 0.01f && m.shapes[6].mute && m.beats[3] == 1 && m.shapes[1].lock,
                       "session: quads, mute, slots, lock");
                check (std::abs (m.volumeOf (6) - 0.33f) < 1e-3f, "session: volume");
                check (m.shapes[4].fill == Colour (0x80ffeedd) && std::abs (m.rotationOf (4) - 314.5f) < 1e-3f && std::abs (m.shapes[4].moveSpeed - 1.5f) < 1e-3f && std::abs (m.shapes[4].detune - 0.35f) < 1e-3f && ! m.sequenceVisible,
                       "session: fill, rotation, the sequence bar hidden");
                m.sequenceVisible = true;
                m.notifySettings();
                // the session menu is part of the plugin state
                MemoryBlock st;
                proc->getStateInformation (st);
                const auto p3Heap = std::make_unique<ShellProcessor>();
                auto& p3 = *p3Heap;
                p3.setStateInformation (st.getData(), (int) st.getSize());
                check (p3.model.store.sessions.count ("shell-test.json") == 1, "state: the session menu");
                ++step; return;
            }
            case 10:
            {
                // ---- Rec WAV
                File out;
                String err;
                check (proc->startRecording (out, err), "Rec WAV starts " + err);
                render (40, *proc);
                const auto frames = proc->stopRecording();
                check (out.getSize() > 40 * 512 * 6, "Rec WAV wrote " + String (out.getSize()) + " bytes");
                {
                    std::unique_ptr<AudioFormatReader> rd (m.formats.createReaderFor (out));
                    check (rd != nullptr && rd->bitsPerSample == 24 && rd->numChannels == 2 && frames == 40 * 512 && (int64) rd->lengthInSamples == frames,
                           "Robustness: Rec WAV is 24-bit stereo with every frame counted (" + String (frames) + ")");
                }
                {
                    File none;
                    proc->startRecording (none, err);
                    check (proc->stopRecording() == 0 && ! none.existsAsFile(), "Robustness: Rec WAV with nothing rendered leaves no file");
                }
                {
                    // another sample rate ends Rec WAV and the sampling (told in the next step, by the model's timer)
                    rateProc = std::make_unique<ShellProcessor>();
                    rateProc->prepareToPlay (48000, 512);
                    check (rateProc->getLatencySamples() == ixi::Limiter::latency (48000), "limiter: the host is told its latency (" + String (rateProc->getLatencySamples()) + ")");
                    rateProc->recordDir = dir.getChildFile ("rec");
                    rateProc->model.addListener (&rateToasts);
                    File cutFile;
                    check (rateProc->startRecording (cutFile, err), "Rec WAV starts");
                    render (20, *rateProc);
                    rateProc->prepareToPlay (48000, 512);
                    check (rateProc->isRecording(), "Rec WAV: the same sample rate again does not end it");
                    rateProc->prepareToPlay (96000, 512);
                    std::unique_ptr<AudioFormatReader> rd (m.formats.createReaderFor (cutFile));
                    check (! rateProc->isRecording() && rd != nullptr && rd->lengthInSamples == 20 * 512 && std::abs (rd->sampleRate - 48000.0) < 0.5
                               && rateProc->getLatencySamples() == ixi::Limiter::latency (96000),
                           "Rec WAV: another sample rate ends it, with what came before");
                    rateProc->model.setSampling (true);
                    rateProc->model.recordingCut.fetch_or (2);
                }
                {
                    // the pending state (guide §6): who asks from another thread while a state is being applied gets the new one
                    auto p = std::make_unique<ShellProcessor>();
                    p->model.setParam ("bpm", 77.0f);
                    MemoryBlock newer, got;
                    p->getStateInformation (newer);
                    p->model.setParam ("bpm", 120.0f);
                    struct Asks : AudioProcessorValueTreeState::Listener
                    {
                        std::function<void()> f;
                        void parameterChanged (const String&, float) override { if (f) { auto g = std::move (f); f = nullptr; g(); } }
                    } asks;
                    asks.f = [&] { std::thread t ([&] { p->getStateInformation (got); }); t.join(); };
                    p->apvts.addParameterListener ("bpm", &asks);
                    p->setStateInformation (newer.getData(), (int) newer.getSize());
                    p->apvts.removeParameterListener ("bpm", &asks);
                    check (got == newer && std::abs (p->model.param ("bpm") - 77.0f) < 0.01f, "state asked for while another is applied: the new one");
                }
                {
                    // the panel: the wheel changes no value, the whole Pitch Range by dragging between its thumbs, the limiter's label
                    auto& c = editor->getInspector().content;
                    auto wheel = [] (Component& comp)
                    {
                        MouseWheelDetails w; w.deltaX = 0; w.deltaY = 0.5f; w.isReversed = w.isInertial = false; w.isSmooth = false;
                        comp.mouseWheelMove (mouseAt (comp, comp.getLocalBounds().getCentre().toFloat()), w);
                    };
                    const bool openWas = m.settingsOpen;
                    m.settingsOpen = true;
                    m.notifySettings();
                    c.resized();
                    const double vol = c.volSlider.getValue();
                    const float lo = m.param ("pitchMin"), hi = m.param ("pitchMax");
                    {
                        const auto selWas = m.selected;
                        // several shapes, the one shown not the first: every one gets the slider's value
                        m.setSelection ({ 5 });
                        m.setSelection ({ 3, 5 });
                        const float rotWas3 = m.rotationOf (3), rotWas5 = m.rotationOf (5);
                        c.rotSlider.setValue (77.0, sendNotificationSync);
                        check (m.shown == 5 && std::abs (m.rotationOf (3) - 77.0f) < 1e-3f && std::abs (m.rotationOf (5) - 77.0f) < 1e-3f, "Rotation: all of the selected shapes");
                        m.setRotation (3, rotWas3);
                        m.setRotation (5, rotWas5);
                        m.setSelection ({ 1, 2 });
                        c.speedSlider.setValue (1.6, sendNotificationSync);
                        c.detuneSlider.setValue (40.0, sendNotificationSync);
                        check (std::abs (m.shapes[1].detune - 0.4f) < 1e-4f && std::abs (m.shapes[2].detune - 0.4f) < 1e-4f && m.shapes[0].detune <= 0.0f, "Detune: the selected shapes, in cents");
                        snapshot ("detune_speed@2x.png", 2.0f);
                        check (c.detuneText() == String::fromUTF8 ("\xc2\xb1") + "40 ct" && std::abs (proc->engine.shapes.detune[1].load() - 0.4f) < 1e-5f,
                               "Detune: its range in the card, whole cents (" + c.detuneText() + ")");
                        m.setDetune (1, 0); m.setDetune (2, 0);
                        const bool two = std::abs (m.shapes[1].moveSpeed - 1.6f) < 1e-4f && std::abs (m.shapes[2].moveSpeed - 1.6f) < 1e-4f && std::abs (m.shapes[0].moveSpeed - 1.0f) < 1e-4f;
                        m.setSelection ({});
                        c.speedSlider.setValue (0.0, sendNotificationSync);
                        bool all = true;
                        for (auto& s : m.shapes) all = all && s.moveSpeed <= 0.0f;
                        check (two && all && std::abs (c.speedSlider.getDoubleClickReturnValue() - 1.0) < 1e-9 && std::abs (c.speedSlider.valueToProportionOfLength (1.0) - 0.5) < 1e-6 && std::abs (c.speedSlider.getMaximum() - 2.0) < 1e-9,
                               "Speed: the selected shapes, or all with none; x1 in the middle");
                        for (int k = 0; k < NUM_SHAPES; ++k) m.setMoveSpeed (k, 1.0f);
                        m.setSelection (selWas);
                    }
                    wheel (c.volSlider);
                    wheel (c.getPitchRange());
                    check (std::abs (c.volSlider.getValue() - vol) < 1e-9 && std::abs (m.param ("pitchMin") - lo) + std::abs (m.param ("pitchMax") - hi) < 1e-6f,
                           "the wheel over a slider changes nothing");
                    m.setParam ("pitchMin", -12.0f);
                    m.setParam ("pitchMax", 12.0f);
                    m.notifySettings();
                    auto& pr = c.getPitchRange();
                    const auto mid = pr.getLocalBounds().getCentre().toFloat();
                    auto drag = [&] (float dx) { pr.mouseDown (mouseAt (pr, mid)); pr.mouseDrag (dragAt (pr, mid, mid + Point<float> (dx, 0))); pr.mouseUp (dragAt (pr, mid, mid + Point<float> (dx, 0))); };
                    drag (30.0f);
                    const float lo1 = m.param ("pitchMin"), hi1 = m.param ("pitchMax");
                    drag (2000.0f);
                    check (lo1 > -12.0f && std::abs (hi1 - lo1 - 24.0f) < 1e-4f && std::abs (m.param ("pitchMax") - 36.0f) < 1e-4f && std::abs (m.param ("pitchMin") - 12.0f) < 1e-4f,
                           "Pitch Range: dragged between the thumbs it moves whole and stops at the end (" + String (lo1) + " to " + String (hi1) + ")");
                    m.setParam ("pitchMin", lo);
                    m.setParam ("pitchMax", hi);
                    m.notifySettings();
                    const double t0 = Time::getMillisecondCounterHiRes() + 2000.0;   // past what really played
                    c.updateLimiterBadge (0.0f, t0 - 1.0);
                    c.updateLimiterBadge (-3.24f, t0);
                    c.updateLimiterBadge (-0.5f, t0 + 500.0);
                    check (c.getLimiterBadge().isVisible() && c.getLimiterBadge().getText() == "-3.2 dB", "limiter: the most of the last second (" + c.getLimiterBadge().getText() + ")");
                    snapshot ("limiter@2x.png", 2.0f);
                    c.updateLimiterBadge (0.0f, t0 + 1100.0);
                    check (! c.getLimiterBadge().isVisible(), "limiter: the label goes away");
                    m.settingsOpen = openWas;
                    m.notifySettings();
                }
                // host bypass: silence, the input is not passed through
                {
                    for (int i = 0; i < buf.getNumSamples(); ++i) { buf.setSample (0, i, 0.3f); buf.setSample (1, i, -0.3f); }
                    proc->processBlockBypassed (buf, midi);
                    check (buf.getMagnitude (0, buf.getNumSamples()) <= 0.0f, "Robustness: host bypass = silence");
                }
                {
                    // ---- full screen (guide §3): V / F11 / the top bar's button; Esc leaves without stopping anything
                    auto& fld = editor->getField();
                    const bool playWas = m.isPlaying();
                    check (editor->getTopBar().fullScreenButtonShown(), "Full Screen button in the top bar at 1280 px (" + String (editor->getTopBar().getWidth()) + ")");
                    editor->keyPressed (KeyPress ('v', {}, 'v'));
                    check (editor->isFullView() && ! editor->getTopBar().isVisible() && ! editor->getInspector().isVisible()
                               && fld.getBounds() == editor->getLocalBounds(),
                           "V: only the field, filling the window");
                    check (toasts.last.startsWith (String::fromUTF8 ("Full screen \xc2\xb7 Esc or V: back")), "a toast says how to come back (" + toasts.last + ")");
                    editor->updateExitFullButton ({ editor->getWidth() / 2, 30 }, false);
                    const bool nearTop = editor->getExitFullButton().isVisible();
                    editor->updateExitFullButton ({ editor->getWidth() / 2, 30 }, true);
                    const bool dragged = editor->getExitFullButton().isVisible();
                    editor->updateExitFullButton ({ editor->getWidth() / 2, 300 }, false);
                    check (nearTop && ! dragged && ! editor->getExitFullButton().isVisible()
                               && editor->getExitFullButton().getRight() <= editor->getWidth() && editor->getExitFullButton().getY() < 20,
                           "Exit Full Screen at the top right, only near the top and not while dragging");
                    snapshot ("full_screen.png");
                    editor->keyPressed (KeyPress ('h', {}, 'h'));
                    m.selectOnly (4);
                    m.setPlaying (true);
                    editor->keyPressed (KeyPress (KeyPress::escapeKey));
                    check (editor->isFullView() && ! editor->getHelp().isVisible(), "Esc closes the help first");
                    editor->keyPressed (KeyPress (KeyPress::escapeKey));   // the auto-repeat of a held Esc
                    check (editor->isFullView(), "Esc held does not go on to the next step");
                    editor->keyStateChanged (false);
                    editor->keyPressed (KeyPress (KeyPress::escapeKey));
                    editor->keyStateChanged (false);
                    check (m.selected == std::set<int> { 4 }, "Esc leaves full screen keeping the selection");
                    check (! editor->isFullView() && editor->getTopBar().isVisible() && editor->getInspector().isVisible()
                               && fld.getY() == 44 && fld.getRight() < editor->getInspector().getX(),
                           "Esc leaves full screen: top bar and panel back");
                    PathData loop;
                    loop.t = { 0.0f, 1.0f }; loop.x = { 0.3f, 0.6f }; loop.y = { 0.5f, 0.5f }; loop.duration = 2.0;
                    m.setMovePath (4, loop);
                    m.setVertexPath (4, 0, [] { PathData v; v.t = { 0.0f, 1.0f }; v.x = { 10.0f, 60.0f }; v.y = { 10.0f, 60.0f }; v.duration = 2.0; return v; }());
                    auto esc = [&] { editor->keyPressed (KeyPress (KeyPress::escapeKey)); editor->keyStateChanged (false); };
                    esc();
                    check (m.selected.empty(), "Esc: then it clears the selection");
                    for (int k = 0; k < 4; ++k) esc();
                    check (m.isPlaying() && m.shapes[4].moving() && m.shapes[4].vertexMoving(), "Esc, again and again: the sound and the movements go on");
                    // ---- Esc cancels a drag: everything back as it was, what moved goes on moving
                    {
                        auto centreOf = [&] (int i) { const auto p = m.positionOf (i); return Point<float> (p.x * (float) fld.getWidth(), (1.0f - p.y) * (float) fld.getHeight()); };
                        const auto c4 = centreOf (4);
                        const int grabbed = fld.shapeAt (c4);
                        fld.mouseDown (mouseAt (fld, c4));
                        const auto from = m.positionOf (grabbed);
                        fld.mouseDrag (dragAt (fld, c4, c4 + Point<float> (10, 0), {}, 300));   // it moves: held for a moment
                        fld.mouseDrag (dragAt (fld, c4, c4 + Point<float> (60, 40), {}, 320));
                        const bool dragged = std::abs (m.positionOf (grabbed).x - from.x) > 0.01f;
                        const auto selWas = m.selected;
                        esc();
                        fld.mouseDrag (dragAt (fld, c4, c4 + Point<float> (90, 40)));   // the button is still down
                        fld.mouseUp (dragAt (fld, c4, c4 + Point<float> (90, 40)));
                        check (grabbed == 4 && dragged && m.shapes[4].moving() && m.selected == selWas, "Esc cancels a drag: the shape goes on with its movement");
                        m.stopMovement (4);
                        const auto at4 = m.positionOf (4);
                        const auto q4 = centreOf (4);
                        fld.mouseDown (mouseAt (fld, q4, CTRL));
                        fld.mouseDrag (dragAt (fld, q4, q4 + Point<float> (50, 30), CTRL));
                        esc();
                        fld.mouseUp (dragAt (fld, q4, q4 + Point<float> (50, 30), CTRL));
                        check (! m.shapes[4].moving() && std::abs (m.positionOf (4).x - at4.x) < 1e-4f && std::abs (m.positionOf (4).y - at4.y) < 1e-4f,
                               "Esc cancels a Ctrl + drag: nothing recorded, the shape back in its place");
                        auto& sq = editor->getInspector().content.quad;
                        m.selectOnly (4);
                        m.stopVertexPaths (4);
                        setSquare (m, 4, { 50, 50, 150, 50, 150, 150, 50, 150 });   // with room to move
                        const auto quadWas = m.shapes[4].quad;
                        const auto mid = sq.getLocalBounds().getCentre().toFloat();
                        sq.mouseDown (mouseAt (sq, mid));
                        sq.mouseDrag (dragAt (sq, mid, mid + Point<float> (9, 9)));
                        const bool quadMoved = m.shapes[4].quad != quadWas;
                        esc();
                        sq.mouseDrag (dragAt (sq, mid, mid + Point<float> (20, 20)));
                        sq.mouseUp (dragAt (sq, mid, mid + Point<float> (20, 20)));
                        check (quadMoved && m.shapes[4].quad == quadWas && m.selected == std::set<int> { 4 }, "Esc cancels a drag in the square");
                        check (m.isPlaying(), "Esc in a drag: the sound goes on");
                    }
                    m.setPlaying (playWas);
                    editor->keyPressed (KeyPress (KeyPress::F11Key));
                    check (editor->isFullView(), "F11: full screen");
                    editor->getExitFullButton().onClick();
                    check (! editor->isFullView(), "Exit Full Screen comes back");
                    editor->keyStateChanged (false);
                    editor->keyPressed (KeyPress ('v', {}, 'v'));
                    editor->keyPressed (KeyPress ('v', {}, 'v'));   // the auto-repeat of a held V
                    check (editor->isFullView(), "V held: its auto-repeat does not toggle again");
                    editor->keyStateChanged (false);                // V let go
                    editor->keyPressed (KeyPress ('v', {}, 'v'));
                    check (! editor->isFullView(), "V again comes back");
                    editor->setSize (1180, 800);
                    check (editor->getTopBar().fullScreenButtonShown(), "Full Screen button still there at 1180 px (no site text)");
                    check (editor->getTopBar().numbersShown() == 3, "top bar at 1180 px: every number");
                    bool fit = true;
                    int last = 3;
                    for (int w = 1180; w >= 820; w -= 10)   // down to the smallest window
                    {
                        editor->setSize (w, 800);
                        const auto& bar = editor->getTopBar();
                        fit = fit && bar.fullScreenButtonShown() && bar.buttonsFit() && bar.numbersShown() <= last;
                        last = bar.numbersShown();
                    }
                    {
                        // a font with wider letters (Windows): the version goes too, before Play touches the logo
                        auto& bar = editor->getTopBar();
                        const int h = bar.getHeight();
                        int w = 820;
                        while (bar.isVersionShown() && w > 700) bar.setSize (--w, h);
                        check (w > 700 && bar.buttonsFit() && bar.numbersShown() == 0, "top bar: the version goes last, at " + String (w) + " px here, and the buttons fit");
                        editor->setSize (821, 800);
                        editor->setSize (820, 800);
                    }
                    check (fit && last < 3, "top bar in narrow windows: the buttons stay and the numbers go one by one (" + String (last) + " left at 820 px)");
                    snapshot ("narrow.png");
                    editor->setSize (1280, 960);
                }
                {
                    // guide §3: SESSIONS and SETTINGS fold (a click on the title line); SAMPLING stays open
                    auto& c = editor->getInspector().content;
                    check (! m.sessionsOpen && ! m.settingsOpen && ! c.sessionRow.isVisible() && c.foldBadge (0).isVisible()
                               && ! c.resetDefaultsButton().isVisible(),
                           "fold: SESSIONS (badge " + c.foldBadge (0).getText() + ") and SETTINGS closed at first (WireSampler)");
                    const int h0 = c.idealHeight();
                    c.mouseUp (mouseAt (c, c.foldLine (0).getCentre().toFloat()));
                    check (m.sessionsOpen && c.sessionRow.isVisible() && ! c.foldBadge (0).isVisible() && c.idealHeight() > h0,
                           "fold: a click on its title line opens SESSIONS");
                    c.mouseUp (mouseAt (c, c.foldLine (0).getCentre().toFloat()));
                    c.mouseUp (mouseAt (c, c.foldLine (1).getCentre().toFloat()));
                    check (! m.sessionsOpen && m.settingsOpen && c.resetDefaultsButton().isVisible() && c.idealHeight() > h0,
                           "fold: SETTINGS open, reset to default its last row");
                    c.mouseUp (mouseAt (c, c.foldLine (1).getCentre().toFloat()));
                    check (! m.settingsOpen && ! c.resetDefaultsButton().isVisible() && c.idealHeight() == h0, "fold: both closed again");
                    c.mouseUp (mouseAt (c, c.foldLine (2).getCentre().toFloat()));
                    check (! m.shapeOpen && c.volSlider.getBounds().isEmpty() && ! c.shapeBadge.getBounds().isEmpty() && c.idealHeight() < h0 - 300, "fold: SHAPE closes, its badge stays");
                    snapshot ("shape_folded.png");
                    c.mouseUp (mouseAt (c, c.foldLine (2).getCentre().toFloat()));
                    check (m.shapeOpen && ! c.volSlider.getBounds().isEmpty() && c.idealHeight() == h0, "fold: SHAPE open again");
                    {
                        // guide §3: the cards move by their bar
                        auto shown = [&c] { return c.cards.getShown().joinIntoString (" "); };
                        auto dragBar = [&c] (const String& name, int toY, bool drop)
                        {
                            auto* bar = c.cards.getGrip (name);
                            c.cards.pointerY = [toY] { return toY; };
                            bar->mouseDown (mouseAt (*bar, { 36.0f, 8.0f }));
                            bar->mouseDrag (dragAt (*bar, { 36.0f, 8.0f }, { 36.0f, 60.0f }));
                            if (drop) { bar->mouseUp (dragAt (*bar, { 36.0f, 8.0f }, { 36.0f, 60.0f })); c.cards.pointerY = nullptr; }
                        };
                        check (shown() == "sampling shape scenes sessions settings" && m.cardOrder.isEmpty(), "cards: the app's order at first");
                        dragBar ("shape", 2, true);
                        c.syncFromModel();   // the order must not jump back with the next sync
                        check (shown() == "shape sampling scenes sessions settings" && m.cardOrder.size() == 5 && c.cards.getBounds ("shape").getY() < c.cards.getBounds ("sampling").getY()
                                   && c.volSlider.getY() < c.recGain.getY() && c.idealHeight() == h0, "cards: SHAPE dragged over SAMPLING stays there");
                        snapshot ("cards_moved.png");
                        c.mouseUp (mouseAt (c, c.foldLine (0).getCentre().toFloat()));
                        check (m.sessionsOpen, "cards: the title lines go with them");
                        c.setCardOpen (0, false);
                        dragBar ("sampling", 2, false);
                        editor->keyPressed (KeyPress (KeyPress::escapeKey));
                        editor->keyStateChanged (false);
                        c.cards.getGrip ("sampling")->mouseUp (dragAt (*c.cards.getGrip ("sampling"), { 36.0f, 8.0f }, { 36.0f, 60.0f }));
                        c.cards.pointerY = nullptr;
                        check (shown() == "shape sampling scenes sessions settings", "cards: Esc cancels the drag");
                        c.cards.onFold ("sampling");
                        check (c.cards.isOpen ("sampling") && c.recGain.getHeight() > 0, "cards: SAMPLING does not fold (owner)");
                        c.cards.onFold ("shape");
                        check (! m.shapeOpen, "cards: a double-click on the bar folds SHAPE");
                        m.cardOrder.clear();
                        m.shapeOpen = true;
                        m.notifySettings();
                        check (shown() == "sampling shape scenes sessions settings" && c.idealHeight() == h0, "cards: back to the app's order, as reset to default does");
                    }
                    const float gridWas = m.param ("pitchGrid");
                    m.setParam ("pitchGrid", (float) (int) PitchGrid::Cents);
                    c.syncParams();
                    check (c.foldBadge (1).isVisible() && c.foldBadge (1).getText() == "Cents", "fold: closed SETTINGS shows the grid (" + c.foldBadge (1).getText() + ")");
                    m.setParam ("pitchGrid", (float) (int) PitchGrid::Off);
                    c.syncParams();
                    check (! c.foldBadge (1).isVisible(), "fold: and nothing when the grid is Off");
                    m.setParam ("pitchGrid", gridWas);
                    c.syncParams();
                    check (c.idealHeight() == h0, "fold: the panel as before");
                    // the colours of the selected shapes before SHAPE: one to three, none for more or all
                    const auto selWas = m.selected;
                    m.selectOnly (2);
                    const bool one = c.shapeColourChips().size() == 1 && c.shapeColourChips()[0] == SHAPE_COLOURS[2];
                    m.setSelection ({ 1, 2, 5 });
                    const bool three = c.shapeColourChips().size() == 3;
                    m.setSelection ({ 1, 2, 5, 6 });
                    const bool four = c.shapeColourChips().empty();
                    m.clearSelection();
                    check (one && three && four && c.shapeColourChips().empty(), "SHAPE: the colours of one to three selected shapes, none for more or all");
                    m.setSelection ({ 2, 3 });
                    snapshot ("colour_chips@2x.png", 2.0f);
                    m.setSelection (selWas);
                }
                {
                    // guide §3: sliders move pixel by pixel (no step), but Pitch Range (whole semitones)
                    auto& ins = editor->getInspector().content;
                    check (ins.volSlider.getInterval() == 0 && ins.rotSlider.getInterval() == 0 && ins.recGain.getInterval() == 0
                               && ins.imgAmount.getInterval() == 0,
                           "sliders: Volume, Rotation, Gain and Amount move pixel by pixel");
                }
                {
                    // the guide's scales (§3, 16 now): the old ones keep their index and id; Pelog's notes lie between
                    // semitones, and its grid line, a drag and the sound agree
                    check (kNumScales == 16 && String (kScales[6].id) == "minpenta" && String (kScales[12].id) == "pelog"
                               && String (kScales[0].id) == "chromatic" && String (kScales[8].id) == "whole",
                           "scales: sixteen, the old ones where they were");
                    const float gridWas = m.param ("pitchGrid"), scaleWas = m.param ("scale"), loWas = m.param ("pitchMin"), hiWas = m.param ("pitchMax");
                    const bool guidesWas = m.guidesVisible;
                    const Colour bgWas = m.background;
                    m.setParam ("pitchGrid", (float) (int) PitchGrid::Scale);
                    m.setParam ("scale", 12.0f);
                    m.setParam ("pitchMin", -12.0f);
                    m.setParam ("pitchMax", 12.0f);
                    m.background = Colours::white;
                    m.guidesVisible = true;
                    m.notifySettings();
                    auto yFor = [] (double st) { return (float) ((st + 12.0) / 24.0); };
                    {
                        // what stands still goes to its note: seen there, while the height given, the sound and the session stay
                        const auto was = std::make_pair (m.shapes[3].x, m.shapes[3].y);
                        const auto selWas = m.selected;
                        const int shownWas = m.shown;
                        m.stopMovement (3);
                        m.setParam ("pitchGrid", (float) (int) PitchGrid::Off);
                        m.moveShapes ({ { 3, { 0.5f, yFor (3.3) } } });
                        const float off = m.positionOf (3).y;
                        m.setParam ("pitchGrid", (float) (int) PitchGrid::Cents);
                        const float cents = m.positionOf (3).y;
                        m.setParam ("pitchGrid", (float) (int) PitchGrid::Scale);
                        m.setParam ("scale", 1.0f);   // Major: 2, 4, 5
                        const float first = m.positionOf (3).y;
                        const bool onItsWay = m.gliding();
                        // on the way: tried again, as a busy machine can sleep over the whole glide (macOS in the CI, on the v0.1.0 tag)
                        float half = first;
                        for (int tries = 0; tries < 20 && ! (half > off && half < yFor (4.0) - 1e-4f); ++tries)
                        {
                            m.setParam ("pitchGrid", (float) (int) PitchGrid::Off);
                            m.positionOf (3);   // it sets off when it is asked for
                            Thread::sleep (200);
                            m.setParam ("pitchGrid", (float) (int) PitchGrid::Scale);
                            m.positionOf (3);
                            Thread::sleep (40);
                            half = m.positionOf (3).y;
                        }
                        Thread::sleep (200);
                        const float there = m.positionOf (3).y;
                        check (off == yFor (3.3) && cents == off && std::abs (first - off) < 0.002f && onItsWay && half > off && half < there && std::abs (there - yFor (4.0)) < 1e-4f && ! m.gliding(),
                               "still shapes: +3.3 st in Major glides to +4; Cents does not move it (" + String (first, 4) + ", " + String (half, 4) + ", " + String (there, 4) + ")");
                        check (m.shapes[3].y == off && std::abs (m.pitchOfShape (3) - 4.0) < 1e-6 && std::abs (m.pitchOf (there) - 4.0) < 1e-6 && proc->engine.shapes.y[3].load() == off,
                               "still shapes: the sound is the one it had, the engine keeps the height given");
                        auto settled = [&m] (float scale) { m.setParam ("scale", scale); m.positionOf (3); Thread::sleep (160); return m.positionOf (3).y; };
                        for (int sc = 0; sc < kNumScales; ++sc) m.setParam ("scale", (float) sc), m.positionOf (3);
                        check (std::abs (settled (1.0f) - yFor (4.0)) < 1e-4f && m.shapes[3].y == off, "still shapes: trying every scale does not carry it away");
                        m.moveShapes ({ { 3, { 0.7f, m.positionOf (3).y } } });
                        check (m.shapes[3].x == 0.7f && m.shapes[3].y == off, "still shapes: moved sideways, the height given stays");
                        m.selectOnly (3);
                        m.nudgeSelected (0, 0.001f);
                        const double up = m.pitchOfShape (3);
                        m.nudgeSelected (0, -0.001f);
                        m.nudgeSelected (0, -0.001f);
                        check (std::abs (up - 5.0) < 1e-4 && std::abs (m.pitchOfShape (3) - 2.0) < 1e-4, "still shapes: the arrows go from note to note (" + String (up) + ", " + String (m.pitchOfShape (3)) + ")");
                        for (int k = 0; k < 20; ++k) m.nudgeSelected (0, 0.01f);
                        check (std::abs (m.positionOf (3).y - 1.0f) < 1e-4f, "still shapes: the arrows stop at the top");
                        m.moveShapes ({ { 3, { 0.5f, off } } }, true);
                        {
                            // Esc in a drag: back to the height given, not to the note's
                            auto& fd = editor->getField();
                            const auto a = fd.toPx (m.positionOf (3));
                            fd.mouseDown (mouseAt (fd, a));
                            fd.mouseDrag (dragAt (fd, a, a + Point<float> (30, 120)));
                            const bool went = m.shapes[3].y < off - 0.05f;
                            const bool esc = fd.cancelDrag();
                            check (went && esc && m.shapes[3].y == off, "still shapes: Esc in a drag brings back the height given");
                        }
                        {
                            MemoryBlock st;
                            proc->getStateInformation (st);
                            const auto otherPtr = std::make_unique<ShellProcessor>();
                            auto& other = *otherPtr;
                            other.setStateInformation (st.getData(), (int) st.getSize());
                            check (std::abs (other.model.shapes[3].y - off) < 1e-3f && std::abs (other.model.positionOf (3).y - yFor (4.0)) < 1e-4f, "still shapes: the state has the height given, and it opens at its note");
                        }
                        m.setParam ("pitchOn", 0.0f);
                        m.positionOf (3); Thread::sleep (160);
                        const bool pitchOff = m.positionOf (3).y == off;
                        m.setParam ("pitchOn", 1.0f);
                        m.positionOf (3);
                        m.setParam ("pitchGrid", (float) (int) PitchGrid::Off);
                        m.positionOf (3); Thread::sleep (160);
                        check (pitchOff && m.positionOf (3).y == off, "still shapes: Pitch OFF and Grid Off bring it back");
                        m.moveShapes ({ { 3, { was.first, was.second } } }, true);
                        m.setSelection (selWas);
                        m.shown = shownWas;
                        m.setParam ("pitchGrid", (float) (int) PitchGrid::Scale);
                        m.setParam ("scale", 12.0f);
                    }
                    const float dragged = m.snapY (yFor (1.4));
                    const double heard = m.pitchOf (yFor (1.4));
                    check (std::abs (m.pitchOf (dragged) - 1.2) < 1e-4 && std::abs (heard - 1.2) < 1e-4,
                           "scales: Pelog, a drag to +1.4 st sticks to +1.2 st, and +1.4 sounds at +1.2 (" + String (m.pitchOf (dragged), 3) + ", " + String (heard, 3) + ")");
                    auto& fld = editor->getField();
                    const auto img = fld.createComponentSnapshot (fld.getLocalBounds(), true, 1.0f);
                    auto rowInk = [&img] (int y)
                    {
                        int n = 0;
                        for (int x = img.getWidth() / 4; x < img.getWidth() * 3 / 4; ++x)
                            if (img.getPixelAt (x, y).getBrightness() < 0.9f) ++n;
                        return (float) n / (img.getWidth() / 2);
                    };
                    const int yLine = (int) std::round (fld.toPx ({ 0.0f, yFor (1.2) }).y);
                    const int yNot = (int) std::round (fld.toPx ({ 0.0f, yFor (1.6) }).y);
                    check (rowInk (yLine) > 0.6f && rowInk (yNot) < 0.3f,
                           "scales: Pelog's line at +1.2 st, between semitones (" + String (rowInk (yLine), 2) + " / " + String (rowInk (yNot), 2) + ")");
                    m.setParam ("pitchGrid", gridWas);
                    m.setParam ("scale", scaleWas);
                    m.setParam ("pitchMin", loWas);
                    m.setParam ("pitchMax", hiWas);
                    m.background = bgWas;
                    m.guidesVisible = guidesWas;
                    m.notifySettings();
                }
                {
                    // guide §3: none selected, the card acts on ALL SHAPES (amber badge; square and region disabled)
                    const auto selWas = m.selected;
                    m.clearSelection();
                    snapshot ("all_shapes@2x.png", 2.0f);
                    m.setSelection (selWas);
                }
                {
                    // ---- the square: a window over the field, right of the pitch ruler and clear of the sequence bar
                    auto& sq = editor->getInspector().content.quad;
                    const auto sizeWas = editor->getBounds();
                    bool clear = true, big = sq.getWidth() > 200;
                    for (auto wh : { Point<int> (1280, 960), Point<int> (820, 560), Point<int> (1800, 700), Point<int> (900, 1000) })
                    {
                        editor->setSize (wh.x, wh.y);
                        const auto r = sq.getBounds() - editor->getField().getPosition();
                        bool over = false;
                        for (int k = 0; k < NUM_SHAPES; ++k) over = over || editor->getField().slotArea (k).intersects (r.toFloat());
                        over = over || editor->getField().bpmArea().intersects (r.toFloat()) || editor->getField().sampleLabelArea().intersects (r.toFloat());
                        clear = clear && ! over && editor->getField().getLocalBounds().contains (r) && r.getWidth() >= 124;
                    }
                    editor->setSize (sizeWas.getWidth(), sizeWas.getHeight());
                    check (big && clear, "the square's window: on the field, not over the sequence bar, at four window sizes (" + String (sq.getWidth()) + " px)");
                    {
                        const auto placeWas = Point<float> (m.shapes[3].x, m.shapes[3].y);
                        const auto selWas = m.selected;
                        const auto bgWas = m.background;
                        m.selectOnly (2);
                        auto& f = editor->getField();
                        const auto centre = (sq.getBounds().getCentre() - f.getPosition()).toFloat();
                        m.moveShapes ({ { 3, f.toNorm (centre) } });
                        snapshot ("square_window@2x.png", 2.0f);
                        m.background = Colour (0xff202020);
                        m.notifySettings();
                        snapshot ("square_window_dark@2x.png", 2.0f);
                        const auto edge = sq.getBounds().getTopLeft().translated (4, 4);
                        const float under = editor->createComponentSnapshot (editor->getLocalBounds()).getPixelAt (edge.x, edge.y).getBrightness();
                        check (under < 0.3f, "the square's window takes the field's colour (" + String (under, 2) + " on a dark one)");
                        m.background = bgWas;
                        m.moveShapes ({ { 3, placeWas } });
                        m.setSelection (selWas);
                        m.notifySettings();
                    }
                    {
                        // the strip at its top moves the window, within the field; its place is in the state; double-click: back
                        auto& f = editor->getField();
                        const auto home = sq.getBounds();
                        const auto pointsWas = m.shapes[(size_t) m.shown].quad;
                        const Point<float> grip (30.0f, 5.0f);
                        sq.mouseDown (mouseAt (sq, grip));
                        sq.mouseDrag (dragAt (sq, grip, grip + Point<float> (200, 150)));
                        const auto moved = sq.getBounds();
                        sq.mouseDrag (dragAt (sq, grip, grip + Point<float> (5000, 5000)));
                        const auto corner = sq.getBounds();
                        editor->keyPressed (KeyPress (KeyPress::escapeKey));
                        editor->keyStateChanged (false);
                        const auto escaped = sq.getBounds();
                        sq.mouseUp (mouseAt (sq, grip));
                        check (moved.getPosition().getDistanceFrom (home.getPosition() + Point<int> (200, 150)) <= 2 && moved.getWidth() == home.getWidth() && corner.getBottomRight() == f.getBounds().getBottomRight()
                                   && escaped.getPosition().getDistanceFrom (home.getPosition()) <= 2 && m.shapes[(size_t) m.shown].quad == pointsWas, "the points' window is moved by its strip, within the field; Esc: back");
                        sq.mouseDown (mouseAt (sq, grip));
                        sq.mouseDrag (dragAt (sq, grip, grip + Point<float> (300, 200)));
                        sq.mouseUp (mouseAt (sq, grip));
                        snapshot ("points_window_moved@2x.png", 2.0f);
                        MemoryBlock st;
                        proc->getStateInformation (st);
                        const auto otherPtr = std::make_unique<ShellProcessor>();
                        auto& other = *otherPtr;
                        other.setStateInformation (st.getData(), (int) st.getSize());
                        check (m.squareAt.x > 0 && other.model.squareAt.getDistanceFrom (m.squareAt) < 1e-4f, "the points' window: its place is in the state");
                        sq.mouseDoubleClick (mouseAt (sq, grip));
                        check (sq.getBounds() == home && m.squareAt.x < 0, "the points' window: double-click its strip, back to its place");
                    }
                    editor->keyPressed (KeyPress ('q', ModifierKeys(), 'q'));
                    const bool hidden = ! sq.isVisible() && ! m.squareVisible;
                    {
                        // shown while a shape is selected: a click on the background puts it away (owner)
                        const auto selWas = m.selected;
                        m.squareVisible = true;
                        m.clearSelection();
                        const bool away = ! sq.isVisible();
                        m.selectOnly (4);
                        check (away && sq.isVisible() && m.squareVisible, "the square's window goes with the selection");
                        m.setSelection (selWas);
                        m.squareVisible = false;
                        m.notifySettings();
                    }
                    editor->keyPressed (KeyPress ('q', {}, 'q'));
                    check (hidden && sq.isVisible(), "Q hides and shows the points' window");
                }
                // ---- layout: the whole panel fits at the default size
                const int need = editor->getInspector().content.idealHeight();
                check (need <= 960 - 44, "the panel fits without scrolling at 1280x960, SETTINGS closed (" + String (need) + " px)");
                {
                    // the SHAPE card in parts (owner): what acts on the points under POINTS, and on the movements under MOVEMENT
                    auto& c = editor->getInspector().content;
                    const int chance = c.chanceSlider.getY(), turn = c.rotSlider.getY(), edit = c.editPathsBtn.getY(), speed = c.speedSlider.getY(), region = c.region.getY();
                    check (c.randomFillBtn.getBottom() < chance && chance < turn && turn < c.resetBtn.getY() && c.resetBtn.getY() == c.randomBtn.getY() && c.randomBtn.getY() < edit && edit == c.clearMoveBtn.getY() && edit < speed && speed < region, "the SHAPE card: the points, the movement and the sound, each in its part");
                }
                // ---- a dark background
                m.background = Colour (0xff202020);
                m.notifySettings();
                snapshot ("editor_dark.png");
                {
                    auto& f = editor->getField();
                    const bool samplingWas = m.isSampling(), slotWas = m.slotOn[3];
                    m.setSampling (false);
                    m.setSlotOn (3, false);
                    const auto img = f.createComponentSnapshot (f.getLocalBounds());
                    bool white = true;
                    for (int k = 0; k < NUM_SHAPES; ++k)
                    {
                        const auto c = f.slotArea (k).getCentre().roundToInt();
                        white = white && (m.recSlot() == k || img.getPixelAt (c.x, c.y) == Colours::white);
                    }
                    check (white, "the sequence's squares are solid white on a dark background, an off one too");
                    {
                        // ---- the metronome: the dot on the beat and before the next one, the countdown over the slot that records
                        using F = FieldComponent;
                        check (F::pulseAt (4.0, 120) >= 1.0f && F::pulseAt (4.1, 120) >= 1.0f && F::pulseAt (4.5, 120) < 0.3f && F::pulseAt (4.99, 120) < 0.01f, "the dot is lit on the beat and fades");
                        check (F::beatsLeft (4, 0) == 4 && F::beatsLeft (4, 0.24f) == 4 && F::beatsLeft (4, 0.26f) == 3 && F::beatsLeft (4, 0.8f) == 1 && F::beatsLeft (4, 1) == 1 && F::beatsLeft (1, 0.5f) == 1,
                               "the countdown: 4, 3, 2, 1");
                        auto& st = proc->engine.status;
                        const bool playWas = m.isPlaying();
                        const double beatWas = st.beat.load();
                        const int slotRec = st.recSlot.load();
                        m.setPlaying (true);
                        auto dotAt = [&] (double beat)
                        {
                            st.beat = beat;
                            const auto im = f.createComponentSnapshot (f.getLocalBounds());
                            const auto c = f.pulseArea().getCentre().roundToInt();
                            return im.getPixelAt (c.x, c.y).getBrightness();
                        };
                        {
                            // only the parts that change are drawn again: nothing else may differ from one frame to the next, still or moving
                            const Shape was2 = m.shapes[2];
                            PathData go;
                            go.t = { 0.0f, 0.5f, 1.0f }; go.x = { 0.2f, 0.7f, 0.2f }; go.y = { 0.3f, 0.6f, 0.3f }; go.duration = 1.0;
                            m.setMovePath (2, go);
                            m.setRotation (2, 40.0f);
                            m.setLock (2, true);
                            int outside = 0, changed = 0;
                            while (m.gliding()) Thread::sleep (20);   // to its note: those frames are drawn whole
                            render (4, *proc);
                            auto before = f.createComponentSnapshot (f.getLocalBounds(), true, 1.0f);
                            for (int k = 0; k < 6; ++k)
                            {
                                render (5, *proc);
                                const auto parts = f.movingParts();
                                const auto after = f.createComponentSnapshot (f.getLocalBounds(), true, 1.0f);
                                const Image::BitmapData a (before, Image::BitmapData::readOnly), b (after, Image::BitmapData::readOnly);
                                for (int y = 0; y < a.height; ++y)
                                    for (int x = 0; x < a.width; ++x)
                                        if (a.getPixelColour (x, y) != b.getPixelColour (x, y)) { ++changed; if (! parts.containsPoint (x, y)) ++outside; }
                                before = after;
                            }
                            int64 area = 0;
                            for (const auto& r : f.movingParts()) area += (int64) r.getWidth() * r.getHeight();
                            check (changed > 500 && outside == 0 && area < (int64) f.getWidth() * f.getHeight() / 5, "the field draws again only what changes (" + String (changed) + " pixels, " + String (outside) + " outside; "
                                   + String (100.0 * (double) area / (f.getWidth() * f.getHeight()), 1) + " % of the field)");
                            m.stopMovement (2);
                            m.moveShapes ({ { 2, { was2.x, was2.y } } });
                            m.setRotation (2, was2.rotation);
                            m.setLock (2, was2.lock);
                        }
                        const float lit = dotAt (8.0), dim = dotAt (8.95);
                        check (lit > dim + 0.3f, "the dot is painted: " + String (lit, 2) + " on the beat, " + String (dim, 2) + " before the next");
                        check (f.pulseArea().getRight() < f.slotArea (0).getX() && f.bpmArea().contains (f.pulseArea()), "the dot stays before the slots");
                        st.beat = 8.0;
                        st.recSlot = 2;
                        st.recBeats = 4;
                        st.recProgress = 0.3f;
                        const auto redAt = [&] (float progress)
                        {
                            st.recProgress = progress;
                            const auto im = f.createComponentSnapshot (f.getLocalBounds());
                            const auto r = f.slotArea (2);
                            const float u = r.getHeight() / 13.0f;
                            const int y = roundToInt (F::fallAt (r.getY() / u, progress) * u);
                            for (int k = -3; k <= 1; ++k)
                                if (const auto p = im.getPixelAt (roundToInt (r.getCentreX()), y + k); p.getRed() > 200 && p.getGreen() < 60) return true;
                            return false;
                        };
                        check (redAt (0.3f) && redAt (0.6f) && redAt (1.0f) && std::abs (F::fallAt (65, 0) - 27) < 0.01f && std::abs (F::fallAt (65, 1) - 78) < 0.01f,
                               "a bar falls from the number and crosses the square as the slot records");
                        st.recProgress = 0.6f;
                        const bool wasOn = m.isSampling();
                        m.setSampling (true);
                        snapshot ("metronome@2x.png", 2.0f);
                        m.setSampling (wasOn);
                        st.recSlot = slotRec;
                        st.recProgress = 0.0f;
                        st.beat = beatWas;
                        m.setPlaying (playWas);
                        const float up[] = { 0.2f, -0.1f, -0.2f, 0.1f, 0.3f }, dc[] = { 0.2f, 0.2f, 0.2f };
                        check (F::scopeStart (up, 5) == 3 && F::scopeStart (dc, 3) == 0, "the oscilloscope starts on a rising zero");
                    }
                    m.setSlotOn (3, slotWas);
                    if (samplingWas) m.setSampling (true);
                }
                {
                    // a 1-semitone pitch range: the numbered references go down to 10 cents (guide §3)
                    const float pMin = m.param ("pitchMin"), pMax = m.param ("pitchMax"), pGrid = m.param ("pitchGrid"), pOn = m.param ("pitchOn");
                    const bool guidesWere = m.guidesVisible;
                    m.guidesVisible = true;
                    m.setParam ("pitchOn", 1.0f);
                    m.background = DEFAULT_BACKGROUND;
                    m.setParam ("pitchMin", 4.0f);
                    m.setParam ("pitchMax", 5.0f);
                    m.setParam ("pitchGrid", 1.0f);
                    field.repaint();
                    snapshot ("pitch_narrow_cents.png");
                    m.setParam ("pitchGrid", 2.0f);
                    field.repaint();
                    snapshot ("pitch_narrow_scale.png");
                    m.setParam ("pitchMin", pMin);
                    m.setParam ("pitchMax", pMax);
                    m.setParam ("pitchGrid", pGrid);
                    m.setParam ("pitchOn", pOn);
                    m.guidesVisible = guidesWere;
                    m.background = Colour (0xff202020);
                }
                m.background = DEFAULT_BACKGROUND;
                m.notifySettings();
                {
                    // ---- clear sound: the shape's buffer, in the menu and in the card
                    auto& c = editor->getInspector().content;
                    auto clearItem = [&] (int k)
                    {
                        const auto menu = field.shapeMenu (k);
                        for (PopupMenu::MenuItemIterator it (menu); it.next();) if (it.getItem().text == "clear sound") return it.getItem().itemID == 13 ? (it.getItem().isEnabled ? 1 : 0) : -1;
                        return -1;
                    };
                    auto count = [&] { int n = 0; for (int k = 0; k < NUM_SHAPES; ++k) n += m.bufferSeconds (k) > 0 ? 1 : 0; return n; };
                    for (int k = 0; k < NUM_SHAPES; ++k) if (m.bufferSeconds (k) <= 0) m.copySound (3, k);
                    const Shape was = m.shapes[1];
                    const bool sound = count() == NUM_SHAPES && clearItem (1) == 1;
                    m.setSelection ({ 1 });
                    c.syncFromModel();
                    const bool on = c.clearSoundBtn.isEnabled();
                    c.clearSoundBtn.onClick();
                    c.syncFromModel();
                    check (sound && on && m.bufferSeconds (1) <= 0 && count() == NUM_SHAPES - 1 && clearItem (1) == 0 && ! c.clearSoundBtn.isEnabled()
                               && m.shapes[1].quad == was.quad && toasts.last == "Cleared the sound of shape 2 (red).",
                           "clear sound: only the selected shape's buffer, at once; off when it is empty (" + toasts.last + ")");
                    m.setSelection ({ 2, 5 });
                    m.clearSound (m.targetsFor (5));
                    check (m.bufferSeconds (2) <= 0 && m.bufferSeconds (5) <= 0 && count() == NUM_SHAPES - 3, "clear sound: every selected shape (" + toasts.last + ")");
                    m.setSelection ({});
                    c.syncFromModel();
                    const int gap = std::exchange (c.clearSoundBtn.minGapMs, 0);   // the test clicks at once
                    c.clearSoundBtn.onClick();
                    c.clearSoundBtn.minGapMs = gap;
                    const bool asked = c.clearSoundBtn.isArmed() && count() == NUM_SHAPES - 3;
                    m.setSelection ({ 6 });
                    c.syncFromModel();
                    check (asked && ! c.clearSoundBtn.isArmed() && count() == NUM_SHAPES - 3, "clear sound: with none selected it asks, and a selection takes the question back");
                    snapshot ("clear_sound@2x.png", 2.0f);
                }
                {
                    // ---- Solo: only the selected shapes are heard, as in Clinamen
                    const auto selWas = m.selected;
                    auto& c = editor->getInspector().content;
                    auto& em = proc->engine.shapes.mute;
                    std::array<bool, NUM_SHAPES> mutes {};
                    for (int k = 0; k < NUM_SHAPES; ++k) { mutes[(size_t) k] = m.shapes[(size_t) k].mute; m.setMute (k, k == 5); }
                    auto only = [&] (std::set<int> on) { bool ok = true; for (int k = 0; k < NUM_SHAPES; ++k) ok = ok && (em[(size_t) k].load() == 0) == (on.count (k) > 0); return ok; };
                    m.clearSelection();
                    c.soloBtn.onClick();
                    check (m.solo && only ({ 0, 1, 2, 3, 4, 6, 7 }) && toasts.last.startsWith ("Isolate: select a shape"), "Solo with none selected: all are heard");
                    m.selectOnly (2);
                    const bool one = only ({ 2 });
                    m.toggleSelected (5);
                    check (one && only ({ 2 }) && ! m.shapes[3].mute, "Solo follows the selection; Mute wins and does not change");
                    m.selectOnly (3);
                    m.setVolume (0, m.shapes[0].volume);   // a change of one that is left out does not bring it back
                    check (only ({ 3 }), "Solo: another selected, that one is heard");
                    m.clearSelection();
                    check (m.solo && only ({ 3 }), "Solo: the selection cleared, the last one goes on alone");
                    const var js = JSON::parse (JSON::toString (m.toSessionJson ({}, {}, false)));
                    check (! (bool) js["shapes"][0]["mute"], "Solo is not saved, nor as Mute");
                    c.soloBtn.onClick();
                    check (! m.solo && only ({ 0, 1, 2, 3, 4, 6, 7 }), "Solo off: all again");
                    const auto other = std::make_unique<ShellProcessor>();
                    other->model.selectOnly (1);
                    other->model.setSolo (true);
                    other->model.applySessionJson (js, {});
                    check (! other->model.solo, "opening a session turns Solo off");
                    for (int k = 0; k < NUM_SHAPES; ++k) m.setMute (k, mutes[(size_t) k]);
                    m.setSelection (selWas);
                }
                {
                    // ---- one slot always on, one shape always unprotected
                    std::array<bool, NUM_SHAPES> on {}, locks {};
                    for (int k = 0; k < NUM_SHAPES; ++k) { on[(size_t) k] = m.slotOn[(size_t) k]; locks[(size_t) k] = m.shapes[(size_t) k].lock; m.setLock (k, false); m.setSlotOn (k, true); }
                    for (int k = 0; k < NUM_SHAPES; ++k) m.setSlotOn (k, false);
                    check (m.slotOn[7] && ! m.slotOn[6] && toasts.last.startsWith ("One slot"), "the last slot that is on stays on (" + toasts.last + ")");
                    for (int k = 0; k < NUM_SHAPES; ++k) m.setLock (k, true);
                    check (m.shapes[6].lock && ! m.shapes[7].lock && toasts.last.startsWith ("One shape"), "the last unprotected shape stays so (" + toasts.last + ")");
                    const var all = JSON::parse (JSON::toString (m.toSessionJson ({}, {}, false)));
                    for (int k = 0; k < NUM_SHAPES; ++k) m.setLock (k, false);
                    m.setSelection ({});
                    editor->getInspector().content.lockBtn.onClick();
                    bool none = true;
                    for (auto& s : m.shapes) none = none && ! s.lock;
                    check (none, "Protect over all eight: nothing changes");
                    (*all["shapes"].getArray())[7].getDynamicObject()->setProperty ("lock", true);
                    (*all["sequence"].getArray())[7].getDynamicObject()->setProperty ("on", false);
                    const auto odd = std::make_unique<ShellProcessor>();
                    odd->model.applySessionJson (all, {});
                    check (odd->model.slotOn[0] && ! odd->model.shapes[0].lock && odd->model.shapes[7].lock && ! odd->model.slotOn[7], "a session with everything off and protected leaves one of each");
                    for (int k = 0; k < NUM_SHAPES; ++k) m.setSlotOn (k, true);
                    for (int k = 0; k < NUM_SHAPES; ++k) { m.setLock (k, locks[(size_t) k]); m.setSlotOn (k, on[(size_t) k]); }
                }
                // ---- clear everything while it plays; then drop a wav onto two selected shapes
                m.clearAllBuffers();
                render (10, *proc);
                m.setSelection ({ 2, 4 });
                editor->filesDropped ({ data.getChildFile ("newset0_3.wav").getFullPathName() }, 300, 300);
                ++step; return;
            }
            case 11:
            {
                if (rateProc != nullptr)
                {
                    if (! waitFor (rateToasts.last.isNotEmpty(), "the toast of another sample rate")) return;
                    check (rateToasts.lastIsError && rateToasts.last.contains ("Rec WAV and sampling ended") && ! rateProc->model.isSampling(), "another sample rate is told in red (" + rateToasts.last + ")");
                    rateProc->model.removeListener (&rateToasts);
                    rateProc.reset();
                }
                if (! waitFor (m.bufferSeconds (2) > 0 && m.bufferSeconds (4) > 0, "dropped sound")) return;
                check (std::abs (m.bufferSeconds (2) - 5.0) < 0.01 && m.bufferSeconds (0) <= 0, "dropped wav: into the selected shapes only (" + String (m.bufferSeconds (2)) + ", " + String (m.bufferSeconds (0)) + ")");
                // audio files dropped on a shape (guide §3): it alone, or its selection; the selection does not change
                {
                    const StringArray one { data.getChildFile ("newset0_1.wav").getFullPathName() };
                    const auto overShape = [&] (int k) { return editor->getLocalPoint (&field, field.toPx (m.positionOf (k)).toInt()); };
                    check (field.shapeAt (field.toPx (m.positionOf (6))) == 6 && field.shapeAt (field.toPx (m.positionOf (2))) == 2, "file drop: the shapes can be hit");
                    const auto p6 = overShape (6), p2 = overShape (2);
                    editor->fileDragEnter (one, p2.x, p2.y);
                    check (field.fileDropTargets() == std::set<int> { 2, 4 } && field.fileDropLabel() == "Drop here: the 2 selected shapes get this sound",
                           "file drag over a selected shape: the selection ringed, the label says it");
                    snapshot ("file_drop.png");
                    editor->fileDragMove (one, p6.x, p6.y);
                    check (field.fileDropTargets() == std::set<int> { 6 } && field.fileDropLabel().startsWith ("Drop here: shape 7 ("),
                           "file drag over another shape: it alone (" + field.fileDropLabel() + ")");
                    editor->fileDragMove ({ data.getFullPathName() + "/notes.json" }, p6.x, p6.y);
                    check (field.fileDropTargets().empty(), "a .json session dragged over a shape: no ring");
                    editor->filesDropped (one, p6.x, p6.y);
                    check (field.fileDropTargets().empty() && m.selected == std::set<int> { 2, 4 }, "dropped: the rings go, the selection stays");
                }
                render (30, *proc);
                (void) field.getTooltip();
                field.repaint();
                ++step; return;
            }
            case 12:
            {
                if (! waitFor (m.bufferSeconds (6) > 0, "sound dropped on shape 7")) return;
                check (std::abs (m.bufferSeconds (2) - 5.0) < 0.01 && std::abs (m.bufferSeconds (4) - 5.0) < 0.01 && m.bufferSeconds (6) > 0
                           && m.info[6].name == "newset0_1.wav", "file dropped on a shape that is not selected: it alone gets it");
                render (4, *proc);
                // ---- robustness: a mono output with a stereo input; a WAV whose header claims hours
                monoProc = std::make_unique<ShellProcessor>();
                AudioProcessor::BusesLayout lay;
                lay.inputBuses.add (AudioChannelSet::stereo());
                lay.outputBuses.add (AudioChannelSet::mono());
                check (monoProc->setBusesLayout (lay) && monoProc->getTotalNumOutputChannels() == 1, "Robustness: a mono output with a stereo input is accepted");
                monoProc->prepareToPlay (48000, 512);
                monoProc->model.stateDir = dir.getChildFile ("state-mono");
                monoProc->model.addListener (&toasts);
                monoProc->model.importInto ({ 0 }, data.getChildFile ("newset0_0.wav"));
                // a short FLAC whose STREAMINFO claims five hours (JUCE 9 already refuses a WAV chunk longer than the file)
                hugeWav = dir.getChildFile ("huge.flac");
                {
                    std::unique_ptr<OutputStream> os = std::make_unique<FileOutputStream> (hugeWav);
                    auto w = FlacAudioFormat().createWriterFor (os, AudioFormatWriterOptions {}.withSampleRate (44100).withNumChannels (2).withBitsPerSample (16));
                    AudioBuffer<float> b (2, 4410);
                    for (int i = 0; i < b.getNumSamples(); ++i) { b.setSample (0, i, 0.2f); b.setSample (1, i, 0.2f); }
                    w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
                }
                {
                    // "fLaC", the block header, then STREAMINFO: bytes 18..25 hold rate (20 bits), channels (3), bits (5),
                    // total samples (36), big-endian
                    MemoryBlock mb;
                    hugeWav.loadFileAsData (mb);
                    auto* bytes = static_cast<uint8*> (mb.getData());
                    uint64 v = 0;
                    for (int k = 18; k < 26; ++k) v = (v << 8) | bytes[k];
                    v = (v & ~((((uint64) 1) << 36) - 1)) | (uint64) (44100.0 * 3600.0 * 5.0);
                    for (int k = 25; k >= 18; --k) { bytes[k] = (uint8) (v & 0xff); v >>= 8; }
                    hugeWav.replaceWithData (mb.getData(), mb.getSize());
                }
                {
                    std::unique_ptr<AudioFormatReader> rd (proc->model.formats.createReaderFor (hugeWav));
                    check (rd != nullptr && rd->lengthInSamples > (int64) (44100.0 * 3600.0), "the damaged FLAC claims hours ("
                           + String (rd != nullptr ? (double) rd->lengthInSamples / 44100.0 / 3600.0 : 0.0, 1) + " h)");
                }
                monoProc->model.importInto ({ 1 }, hugeWav);
                // the loader stops between chunks when the processor goes away
                {
                    auto p2 = std::make_unique<ShellProcessor>();
                    p2->model.stateDir = dir.getChildFile ("state-cancel");
                    p2->model.importInto ({ 0 }, hugeWav);
                    Thread::sleep (20);
                    const double t0 = Time::getMillisecondCounterHiRes();
                    p2.reset();
                    cancelMs = Time::getMillisecondCounterHiRes() - t0;
                }
                check (cancelMs < 3000.0, "Robustness: a processor destroyed while loading stops the loader (" + String (cancelMs, 0) + " ms)");
                ++step; return;
            }
            case 13:
            {
                auto& mm = monoProc->model;
                if (! waitFor (! mm.isLoading(), "mono processor loads")) return;
                check (std::abs (mm.bufferSeconds (1) - MAX_IMPORT_S) < 0.01 && toasts.last.contains ("cut to 120 s"),
                       "Robustness: a FLAC claiming hours is cut to " + String ((int) MAX_IMPORT_S) + " s (" + String (mm.bufferSeconds (1), 1) + " s)");
                mm.moveShapes ({ { 0, { 1.0f, 0.5f } } });   // right only: the downmix is half of it
                mm.setPlaying (true);
                float ch0 = 0, ch1 = 0;
                for (int b = 0; b < 40; ++b)
                {
                    for (int i = 0; i < buf.getNumSamples(); ++i) { buf.setSample (0, i, 0.3f); buf.setSample (1, i, 0.3f); }
                    monoProc->processBlock (buf, midi);
                    ch0 = std::max (ch0, buf.getMagnitude (0, 0, buf.getNumSamples()));
                    ch1 = std::max (ch1, buf.getMagnitude (1, 0, buf.getNumSamples()));
                }
                check (ch0 > 0.001f && ch1 <= 0.0f, "Robustness: mono output: the downmix on channel 0 (" + String (ch0, 3) + "), the input not passed on channel 1");
                ++step; return;
            }
            case 14:
            {
                // ---- the four presets (guide §5 "Presets")
                {
                    // ---- the first time it is opened (guide §4): the original's eight sounds, stopped, and Play sounds
                    const double t0 = Time::getMillisecondCounterHiRes();
                    const auto freshHeap = std::make_unique<ShellProcessor>();
                    auto& fresh = *freshHeap;
                    const double ms = Time::getMillisecondCounterHiRes() - t0;
                    auto& f = fresh.model;
                    fresh.prepareToPlay (48000, 512);
                    bool all = true;
                    for (int i = 0; i < NUM_SHAPES; ++i) all = all && f.bufferIsBuiltIn (i) && f.info[(size_t) i].name == "newset0_" + String (i) && f.bufferSeconds (i) > 2.4;
                    const float quiet = render (10, fresh, 0.0f);
                    f.setPlaying (true);
                    const float rms = render (100, fresh, 0.0f);
                    check (all && ! (quiet > 0) && rms > 0.005f, "first time: the eight sounds are in, stopped, and Play sounds (rms " + String (rms, 4) + ", " + String (ms, 0) + " ms to open)");
                    // in the state and in a session by name, no WAV written
                    MemoryBlock st0;
                    fresh.getStateInformation (st0);
                    const var js = f.toSessionJson (dir.getChildFile ("first"), "x-", false);
                    check (js["shapes"][3]["buffer"]["path"].toString() == "builtin:newset0_3" && ! dir.getChildFile ("first").exists(), "first time: sessions keep the sounds inside by name, without WAV files");
                    f.copySound (3, { 0 });
                    check (f.bufferIsBuiltIn (0) && f.info[0].builtIn == "newset0_3", "a copy of a sound inside is one too");
                    // recorded over it is a recording; the state goes to another instance (checked in the next step)
                    fresh.model.stateDir = dir.getChildFile ("state-first");
                    f.setLock (0, true);
                    f.setRecSource (RecSource::Input12);
                    f.setSampling (true);
                    for (int k = 0; k < 300 && f.placed (1) == 0; ++k) render (1, fresh);
                    check (! f.bufferIsBuiltIn (1) && f.bufferIsBuiltIn (0) && f.bufferIsBuiltIn (5), "sampling records over the sounds inside");
                    fresh.getStateInformation (st0);
                    {
                        // a state given to another instance at once, and its own gone: what was recorded is not lost (it was, now and then)
                        String wrong;
                        for (int n = 0; n < 12; ++n)
                        {
                            MemoryBlock st;
                            auto from = std::make_unique<ShellProcessor>();
                            from->prepareToPlay (48000, 512);
                            from->model.stateDir = dir.getChildFile ("state-race" + String (n));
                            from->setStateInformation (st0.getData(), (int) st0.getSize());
                            for (int k = 0; k < NUM_SHAPES; ++k) { auto b = std::make_unique<BufferData> (48000 * 4, 48000.0); b->len = 48000 * 4; from->model.publishBuffer (k, std::move (b), "recorded", {}, {}); }
                            from->getStateInformation (st);
                            const auto toPtr = std::make_unique<ShellProcessor>();
                            auto& to = *toPtr;
                            to.setStateInformation (st.getData(), (int) st.getSize());
                            if (to.model.lastSessionNote.contains ("missing")) wrong << " " << to.model.lastSessionNote;
                            from.reset();
                            if (const int files = dir.getChildFile ("state-race" + String (n)).findChildFiles (File::findFiles, true, "*.wav").size(); files != NUM_SHAPES) wrong << " " << files << " files";
                            dir.getChildFile ("state-race" + String (n)).deleteRecursively();
                        }
                        check (wrong.isEmpty(), "a state opened at once in another instance has every recording, and closing WireSampler writes them all" + wrong);
                    }
                    firstBack = std::make_unique<ShellProcessor>();
                    firstBack->prepareToPlay (48000, 512);
                    firstBack->setStateInformation (st0.getData(), (int) st0.getSize());
                    {
                        // the app opens with its last state: the audio starts before its sounds have been read, and nothing is heard until then (owner: a noise of 1 or 2 ms)
                        firstBack->model.setParam ("play", 1.0f);
                        AudioBuffer<float> b (2, 512);
                        MidiBuffer midi;
                        float loudest = 0;
                        for (int k = 0; k < 20; ++k) { b.clear(); firstBack->processBlock (b, midi); loudest = std::max (loudest, b.getMagnitude (0, 512)); }
                        check (firstBack->model.isLoading() && loudest < 1e-6f, "opening: silence until the sounds of the state have come (" + String (loudest, 4) + ")");
                        const var early = firstBack->model.toSessionJson();
                        bool named = true;
                        for (int i = 0; i < NUM_SHAPES; ++i) named = named && early["shapes"][i]["buffer"]["path"].toString().isNotEmpty();
                        check (named && early["shapes"][0]["buffer"]["path"].toString() == "builtin:newset0_3", "opening: a state saved meanwhile loses none of them");
                        firstBack->model.setParam ("play", 0.0f);
                    }
                    // cleared, they do not come back; a sound that this version does not have is told, and is an empty buffer
                    const auto clearedHeap = std::make_unique<ShellProcessor>();
                    auto& cleared = *clearedHeap;
                    const auto againHeap = std::make_unique<ShellProcessor>();
                    auto& again = *againHeap;
                    cleared.model.clearAllBuffers();
                    cleared.getStateInformation (st0);
                    again.setStateInformation (st0.getData(), (int) st0.getSize());
                    bool none = true;
                    for (int i = 0; i < NUM_SHAPES; ++i) none = none && again.model.bufferSeconds (i) <= 0;
                    check (none && ! again.model.isLoading(), "first time: cleared, the sounds inside do not come back with the state");
                    var odd = JSON::parse (JSON::toString (js));
                    odd["shapes"][2]["buffer"].getDynamicObject()->setProperty ("path", "builtin:nothing");
                    firstOdd = std::make_unique<ShellProcessor>();
                    firstOdd->model.applySessionJson (odd, {});
                    check (firstOdd->model.lastSessionNote.contains ("missing: nothing") && firstOdd->model.bufferSeconds (2) <= 0, "a sound inside that is not there is told (" + firstOdd->model.lastSessionNote + ")");
                }
                {
                    // the peak of the first Play, limiter off, over many random places
                    float worst = 0;
                    StringArray peaks;
                    const int tries = SystemStats::getEnvironmentVariable ("SHELL_LEVELS", "4").getIntValue();
                    for (int t = 0; t < tries; ++t)
                    {
                        const auto qHeap = std::make_unique<ShellProcessor>();
                        auto& q = *qHeap;
                        q.prepareToPlay (48000, 512);
                        q.model.setParam ("limiter", 0.0f);
                        q.model.setPlaying (true);
                        float peak = 0;
                        for (int b = 0; b < 48000 * 8 / 512; ++b) { render (1, q, 0.0f); peak = std::max (peak, buf.getMagnitude (0, 512)); }
                        peaks.add (String (Decibels::gainToDecibels (peak), 1));
                        worst = std::max (worst, peak);
                    }
                    check (worst < 1.0f, "first time: Play stays under 0 dBFS, limiter off (" + peaks.joinIntoString (" ") + ")");
                }
                {
                    // ---- the middle line of the points' window is seen on any background (owner: on some it was not)
                    const auto qHeap = std::make_unique<ShellProcessor>();
                    auto& q = *qHeap;
                    std::unique_ptr<ShellEditor> ed (static_cast<ShellEditor*> (q.createEditor()));
                    ed->setSize (1280, 960);
                    std::vector<std::pair<int, Point<float>>> aside;
                    for (int i = 0; i < NUM_SHAPES; ++i) aside.push_back ({ i, { 0.9f, 0.1f + 0.1f * (float) i } });
                    q.model.moveShapes (aside);
                    q.model.selectOnly (0);
                    auto& sq = ed->getInspector().content.quad;
                    float worst = 100;
                    String where;
                    for (const uint32 argb : { 0xffffffffu, 0xff000000u, 0xff505050u, 0xff6b7280u, 0xff707070u, 0xff808080u, 0xff94a3b8u, 0xffa0a0a0u, 0xffc8c8c8u, 0xffff0000u, 0xff00ff00u, 0xff0000ffu, 0xffffff00u, 0xff336699u, 0xffdc8c50u })
                    {
                        q.model.background = Colour (argb);
                        q.model.notifySettings();
                        const auto im = ed->createComponentSnapshot (sq.getBounds());
                        const int x = roundToInt (sq.area().getX() + sq.area().getWidth() * 3.0f / 16.0f), y = roundToInt (sq.area().getCentreY());   // between two marks
                        float best = 0;
                        for (int dy = -1; dy <= 1; ++dy) best = std::max (best, QuadEditor::contrast (im.getPixelAt (x, y + dy), im.getPixelAt (x, y + 6)));
                        if (best < worst) { worst = best; where = Colour (argb).toDisplayString (false); }
                        if (shots != File()) { auto f = shots.getChildFile ("window-" + Colour (argb).toDisplayString (false) + ".png"); f.deleteFile(); FileOutputStream os (f); PNGImageFormat().writeImageToStream (im, os); }
                    }
                    {
                        // ---- what is written by a point is read on any colour of the shape (owner), dragged or not
                        q.model.background = DEFAULT_BACKGROUND;
                        q.model.removePoints (0);
                        const float places[3][2] = { { 90, 50 }, { 160, 60 }, { 150, 160 } };
                        for (const auto& at : places)
                        {
                            sq.mouseDown (mouseAt (sq, sq.toPx (START_X, START_Y)));
                            sq.mouseDrag (dragAt (sq, sq.toPx (START_X, START_Y), sq.toPx (at[0], at[1])));
                            sq.mouseUp (dragAt (sq, sq.toPx (START_X, START_Y), sq.toPx (at[0], at[1])));
                        }
                        q.model.shapes[0].pointVolume[1] = 0.6f;
                        const auto fill = q.model.shapes[0].fill;
                        float least = 100;
                        const auto p2 = sq.toPx (q.model.shapes[0].quad[4], q.model.shapes[0].quad[5]);
                        sq.mouseDown (mouseAt (sq, p2));
                        sq.mouseDrag (dragAt (sq, p2, p2.translated (-6.0f, -6.0f)));
                        check (sq.carries (2), "the third point is being dragged");
                        for (const uint32 argb : { 0xffffffffu, 0xff000000u, 0xff475569u, 0xff808080u, 0xffd97706u, 0xffdb2777u, 0xff0891b2u, 0xff8b5cf6u, 0xffff0000u, 0xffffff00u })
                        {
                            q.model.shapes[0].fill = Colour (argb);
                            const auto im = ed->createComponentSnapshot (sq.getBounds(), true, 2.0f);
                            for (int k = 0; k < 3; ++k)
                            {
                                const auto r = (sq.labelArea (k) * 2.0f).getSmallestIntegerContainer().reduced (4, 4);
                                float dark = 2, light = -1;
                                Colour lo, hi;
                                for (int y = r.getY(); y < r.getBottom(); ++y)
                                    for (int x = r.getX(); x < r.getRight(); ++x)
                                    {
                                        const auto c = im.getPixelAt (x, y);
                                        const float b = c.getPerceivedBrightness();
                                        if (b < dark) { dark = b; lo = c; }
                                        if (b > light) { light = b; hi = c; }
                                    }
                                least = std::min (least, QuadEditor::contrast (lo, hi));
                            }
                            if (shots != File()) { auto f = shots.getChildFile ("labels-" + Colour (argb).toDisplayString (false) + ".png"); f.deleteFile(); FileOutputStream os (f); PNGImageFormat().writeImageToStream (im, os); }
                        }
                        check (least >= 4.5f, "what is written by the points is read on any colour of the shape (" + String (least, 2) + ")");
                        sq.mouseUp (dragAt (sq, p2, p2));
                        q.model.shapes[0].fill = fill;
                        q.model.shapes[0].pointVolume[1] = 1.0f;
                        q.model.removePoints (0);
                    }
                    {
                        // ---- the window measures beats (owner): as many whole ones as the sound needs, and where it ends. Half way is half the sound
                        q.prepareToPlay (48000, 512);
                        q.model.background = DEFAULT_BACKGROUND;
                        auto sound = [&] (double beatsLong) { const int n = (int) (beatsLong * 24000); auto b = std::make_unique<BufferData> (n, 48000.0); b->len = n; q.model.publishBuffer (0, std::move (b), "x", {}); q.model.notifyBuffers(); };
                        auto ruler = [&] (double beatsLong) { sound (beatsLong); return sq.ruler(); };
                        const auto r2 = ruler (2), r4 = ruler (4), r35 = ruler (3.5), r1 = ruler (0.5), r40 = ruler (37), near4 = ruler (4.0 + 1.0 / 24000);
                        auto is = [] (double a, double b) { return std::abs (a - b) < 1e-3; };
                        check (is (r2.beats, 2) && is (r4.beats, 4) && is (r35.beats, 4) && is (r35.end, 3.5) && is (r1.beats, 0.5) && is (r40.beats, 40) && is (near4.beats, 4), "the points' window: the beats that the sound needs");
                        int k = 0;
                        for (const double each : { 2.0, 4.0, 3.5, 0.5, 37.0 })
                        {
                            sound (each);
                            q.model.removePoints (0);
                            sq.mouseDown (mouseAt (sq, sq.toPx (START_X, START_Y)));
                            const auto to = sq.soundArea().getCentre().translated (1.0f, -40.0f);
                            sq.mouseDrag (dragAt (sq, sq.toPx (START_X, START_Y), to));
                            sq.mouseUp (dragAt (sq, sq.toPx (START_X, START_Y), to));
                            const float at = q.model.shapes[0].quad[0] / EDIT_SIZE;
                            check (std::abs (at - 0.5f) < 1e-3f + (each > 30 ? 0.01f : 0.0f), "half way in a sound of " + String (each) + " beats: " + q.model.copyText (0, 0));
                            if (shots != File()) { auto f = shots.getChildFile ("beats-" + String (++k) + ".png"); f.deleteFile(); FileOutputStream os (f); PNGImageFormat().writeImageToStream (ed->createComponentSnapshot (sq.getBounds(), true, 2.0f), os); }
                        }
                        {
                            // Mirror: the sound, and the playhead goes back over it. Beat and Bar: the repetition with its silence, where a point can be; higher up the sound ends before
                            auto shot = [&] (const char* name) { if (shots == File()) return; auto f = shots.getChildFile (name); f.deleteFile(); FileOutputStream os (f); PNGImageFormat().writeImageToStream (ed->createComponentSnapshot (sq.getBounds(), true, 2.0f), os); };
                            auto run = [&] (double beatsOn) { AudioBuffer<float> b (2, 480); MidiBuffer none; for (int n = 0; n < (int) (beatsOn * 50); ++n) { b.clear(); q.processBlock (b, none); } };
                            q.model.moveShapes ({ { 0, { 0.9f, 0.5f } } });
                            sound (3.5);
                            q.model.setWay (0, Shape::Way::Mirror);
                            const auto there = sq.ruler();
                            q.model.setPlaying (true);
                            run (3.0);
                            const float going = q.model.passPosOf (0);
                            run (1.5);
                            const float coming = q.model.passPosOf (0);
                            sq.moveRuler();
                            shot ("mirror-window.png");
                            check (is (there.end, 3.5) && is (there.beats, 4) && std::abs (going - 3.0f / 3.5f) < 0.02f && std::abs (coming - 2.5f / 3.5f) < 0.02f, "the window with Mirror: the sound once, and the playhead goes and comes back (" + String (going, 2) + ", " + String (coming, 2) + ")");
                            q.model.setPlaying (false);
                            run (0.5);
                            q.model.setWay (0, Shape::Way::Forward);
                            sound (1);
                            q.model.setLoopStart (0, Shape::Start::Bar);
                            const auto bar = sq.ruler();
                            q.model.moveShapes ({ { 0, { 0.9f, 1.0f } } });   // +12 st
                            const auto high = sq.ruler();
                            q.model.moveShapes ({ { 0, { 0.9f, 0.5f } } });
                            q.model.removePoints (0);
                            for (int k = 0; k < 3; ++k) q.model.movePoint (0, k, EDIT_SIZE * 0.26f * (float) (k + 1), 60);
                            q.model.setPlaying (true);
                            run (2.5);
                            const float silent = q.model.passPosOf (0);
                            sq.moveRuler();
                            shot ("bar-window.png");
                            check (is (bar.beats, 4) && is (bar.end, 1) && is (high.end, 0.5) && q.model.copyText (0, 1).endsWith ("  2 beat") && q.model.copyText (0, 2).endsWith ("  3 beat") && std::abs (silent - 2.5f / 4.0f) < 0.02f && sq.playheadX() > 0,
                                   "the window in Bar: the whole bar, points in the silence, and the playhead goes through it (" + q.model.copyText (0, 2) + ", " + String (silent, 2) + ")");
                            q.model.setLoopStart (0, Shape::Start::Beat);
                            sound (1.5);
                            check (is (sq.ruler().beats, 2) && is (sq.ruler().end, 1.5), "the window in Beat: up to the next beat");
                            q.model.setPlaying (false);
                            run (0.5);
                            q.model.setLoopStart (0, Shape::Start::Free);
                            q.model.removePoints (0);
                            q.model.movePoint (0, 0, EDIT_SIZE * 0.5f, 60);
                        }
                        {
                            // the region: the window measures what sounds of it, in every way and start, and the points stay where they were in it
                            String wrongRegion;
                            sound (8);
                            q.model.movePoint (0, 0, EDIT_SIZE * 0.5f, 60);
                            for (const auto start : { Shape::Start::Free, Shape::Start::Beat, Shape::Start::Bar })
                                for (const auto way : { Shape::Way::Forward, Shape::Way::Back, Shape::Way::Mirror })
                                    for (const float end : { 1.0f, 0.5f, 0.4375f, 0.3125f })   // from a quarter on: 6, 2, 1 1/2 and 1/2 beats
                                    {
                                        q.model.setLoopStart (0, start);
                                        q.model.setWay (0, way);
                                        q.model.setRegion (0, 0.25f, end);
                                        const double beatsIn = (end - 0.25) * 8;
                                        const bool silence = start != Shape::Start::Free && way != Shape::Way::Mirror;
                                        const double whole = ! silence ? (beatsIn < 1 ? 0.5 : std::ceil (beatsIn)) : start == Shape::Start::Bar ? 4 * std::ceil (beatsIn / 4) : std::ceil (beatsIn);
                                        const auto r = sq.ruler();
                                        if (! is (r.end, beatsIn) || ! is (r.beats, whole) || std::abs (q.model.shapes[0].quad[0] / EDIT_SIZE - 0.5f) > 1e-3f)
                                            wrongRegion << " [" << (int) start << " " << (int) way << " " << end << ": " << r.end << " of " << r.beats << "]";
                                    }
                            q.model.setLoopStart (0, Shape::Start::Free);
                            q.model.setWay (0, Shape::Way::Forward);
                            q.model.setRegion (0, 0.0f, 1.0f);
                            check (wrongRegion.isEmpty(), "the window measures the region, in the 36 cases" + wrongRegion);
                            auto line = [&] (double each)   // is there one where the sound ends?
                            {
                                sound (each);
                                const auto im = ed->createComponentSnapshot (sq.getBounds());
                                const int x = (int) sq.soundArea().getRight();
                                return QuadEditor::contrast (im.getPixelAt (x, 30), im.getPixelAt (x - 5, 30)) > 1.5f;
                            };
                            const bool whole = line (4), half = line (3.5), nearly = line (4.0 + 1.0 / 24000);
                            check (! whole && half && ! nearly, "the line where the sound ends, only when it ends before the last beat");
                        }
                        sound (3.5);
                        sq.mouseDown (mouseAt (sq, sq.toPx (EDIT_SIZE * 0.5f, q.model.shapes[0].quad[1])));
                        sq.mouseDrag (dragAt (sq, sq.toPx (EDIT_SIZE * 0.5f, 100), { (float) sq.getWidth() - 4.0f, 60.0f }));
                        sq.mouseUp (dragAt (sq, sq.toPx (EDIT_SIZE * 0.5f, 100), { (float) sq.getWidth() - 4.0f, 60.0f }));
                        check (q.model.shapes[0].quad[0] <= EDIT_SIZE, "no point after the end of the sound");
                        q.model.movePoint (0, 0, EDIT_SIZE * 0.5f, 60);
                        sound (4);
                        q.model.setParam ("bpm", 97);
                        check (std::abs (q.model.shapes[0].quad[0] / EDIT_SIZE - 0.5f) < 1e-3f, "half way stays half way with another sound and another tempo");
                        q.model.setParam ("bpm", 120);
                        // the playhead: where the loop is in its pass
                        q.model.setPlaying (true);
                        AudioBuffer<float> b (2, 480);
                        MidiBuffer none;
                        q.model.moveShapes ({ { 0, { 0.9f, 0.5f } } });
                        for (int n = 0; n < 100; ++n) { b.clear(); q.processBlock (b, none); }   // 1 s, of a sound of 2
                        check (std::abs (q.model.passPosOf (0) - 0.5f) < 0.01f && std::abs (sq.playheadX() - sq.soundArea().getCentreX()) < 4.0f, "the playhead of the window is where the loop is (" + String (q.model.passPosOf (0), 3) + ")");
                        {
                            // it moves only when its place is told to be painted: painting something else meanwhile left a trace of it (owner)
                            sq.moveRuler();
                            const float was = sq.paintedPlayhead();
                            for (int n = 0; n < 20; ++n) { b.clear(); q.processBlock (b, none); }
                            const auto im = ed->createComponentSnapshot (sq.getBounds());
                            auto red = [&] (float x) { const auto c = im.getPixelAt ((int) x, 30); return c.getRed() > 200 && c.getGreen() < 60; };
                            check (was > 0 && std::abs (sq.playheadX() - was) > 5.0f && red (was) && ! red (sq.playheadX()) && exactlyEqual (sq.paintedPlayhead(), was), "the playhead: painting the window does not move it, or it would leave traces");
                            sq.moveRuler();
                            const auto im2 = ed->createComponentSnapshot (sq.getBounds());
                            check (std::abs (sq.paintedPlayhead() - sq.playheadX()) < 0.6f && im2.getPixelAt ((int) was, 30).getGreen() > 200, "the playhead: and then it goes on");
                        }
                        {
                            // what it costs: its two strips, with the field that is seen through them, against the whole window
                            Image im (Image::ARGB, ed->getWidth(), ed->getHeight(), true);
                            auto cost = [&] (Rectangle<int> r)
                            {
                                const double t0 = Time::getMillisecondCounterHiRes();
                                for (int n = 0; n < 200; ++n) { Graphics g (im); g.reduceClipRegion (r); ed->paintEntireComponent (g, true); }
                                return (Time::getMillisecondCounterHiRes() - t0) / 200.0;
                            };
                            const auto w = sq.getBounds();
                            const double strip = cost (w.withX (w.getCentreX()).withWidth (4)), whole = cost (w);
                            std::cout << "  the playhead in the window: " << strip << " ms each time, " << strip * 30 / 10 << " % of a core at 30 a second; the whole window " << whole << " ms" << std::endl;
                            check (strip < whole, "the playhead draws only where it was and is");
                        }
                        q.model.setPlaying (false);
                    }
                    check (worst > 1.8f, "the middle line of the points' window is seen on every background (the worst " + String (worst, 2) + ", on " + where + ")");
                }
                {
                    // ---- the line under each shape: timeline and oscilloscope, 30 frames a second while a shape sounds
                    const auto qHeap = std::make_unique<ShellProcessor>();
                    auto& q = *qHeap;
                    q.prepareToPlay (48000, 512);
                    std::unique_ptr<ShellEditor> ed (static_cast<ShellEditor*> (q.createEditor()));
                    ed->setSize (1280, 960);
                    auto& f = ed->getField();
                    auto look = [&] { return f.createComponentSnapshot (f.getLocalBounds()); };
                    auto rateNow = [&] { f.mouseMove (mouseAt (f, { 20.0f, 200.0f })); return f.frameInterval(); };
                    auto rows = [&] (const Image& im)   // rows with red in the band under shape 1: 2 when the line is straight
                    {
                        const auto c = f.toPx (q.model.positionOf (0));
                        const int half = roundToInt (f.shapePx (0) * 0.5f), y0 = roundToInt (c.y) + half + 3;
                        int count = 0;
                        for (int y = y0; y < jmin (im.getHeight(), y0 + 24); ++y)
                        {
                            bool red = false;
                            for (int x = roundToInt (c.x) - half; x < roundToInt (c.x) + half; ++x)
                                if (im.getBounds().contains (x, y)) { const auto p = im.getPixelAt (x, y); red = red || (p.getRed() > 190 && p.getGreen() < 120 && p.getBlue() < 140); }
                            count += red ? 1 : 0;
                        }
                        return count;
                    };
                    for (int i = 0; i < NUM_SHAPES; ++i) q.model.moveShapes ({ { i, { 0.1f + 0.11f * (float) i, 0.5f } } });
                    const int slow = rateNow();
                    q.model.setPlaying (true);
                    render (140, q, 0.0f);
                    const int playing = rateNow(), wavy = rows (look());
                    if (shots != File())
                    {
                        const File out = shots.getChildFile ("oscilloscope@2x.png");
                        out.deleteFile();
                        FileOutputStream os (out);
                        PNGImageFormat().writeImageToStream (ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f), os);
                    }
                    for (int i = 0; i < NUM_SHAPES; ++i) q.model.setMute (i, true);
                    render (60, q, 0.0f);
                    const int mutedRate = rateNow(), stillRows = rows (look());
                    check (slow == 1000 / 15 && playing == 1000 / 30 && mutedRate == 1000 / 15, "the field: 30 frames a second while a shape sounds, 15 when stopped or all muted");
                    check (wavy > 4 && stillRows <= 3, "the line under a shape vibrates with its sound (" + String (wavy) + " rows), straight when muted (" + String (stillRows) + ")");
                }
                presetProc = std::make_unique<ShellProcessor>();
                presetProc->prepareToPlay (48000, 512);
                auto& pm = presetProc->model;
                const StringArray names { "1 Calm", "2 Rhythm", "3 Melody", "4 Extreme" };
                const std::pair<const char*, int> files[] = { { BinaryData::_1_Calm_json, BinaryData::_1_Calm_jsonSize },
                                                              { BinaryData::_2_Rhythm_json, BinaryData::_2_Rhythm_jsonSize },
                                                              { BinaryData::_3_Melody_json, BinaryData::_3_Melody_jsonSize },
                                                              { BinaryData::_4_Extreme_json, BinaryData::_4_Extreme_jsonSize } };
                bool allThere = true;
                for (auto& n : names) allThere = allThere && pm.store.displayNames().contains (n);
                check (allThere && pm.store.selectedIndex() < 0, "presets: the four in the Session menu from the first start, none picked");
                pm.clearAllBuffers();
                const String first = pm.selectSession (pm.store.displayNames().indexOf ("1 Calm"));
                check (first == "Preset \"1 Calm\" loaded. Load a sample to hear it.", "presets: with nothing loaded the toast says so (" + first + ")");
                bool clean = true, sameBack = true;
                String notBack;
                for (int k = 0; k < 4; ++k)
                {
                    const String text = String::fromUTF8 (files[k].first, files[k].second);
                    const var preset = JSON::parse (text);
                    // no buffer, image, samples or anybody's paths
                    bool paths = false;
                    for (auto& tok : StringArray::fromTokens (text, "\"", {}))
                        paths = paths || tok.containsChar ('/') || tok.containsChar ('\\');
                    clean = clean && ! text.contains ("\"buffer\"") && ! text.contains ("\"image\"") && ! text.contains ("\"samples\"") && ! paths
                            && preset["app"].toString() == "WireSampler";
                    // a session of the app: WireSampler writes it back unchanged (but for the buffers and the date)
                    pm.selectSession (pm.store.displayNames().indexOf (names[k]));
                    var back = pm.toSessionJson ({}, {}, false);
                    auto strip = [] (var v)
                    {
                        if (auto* o = v.getDynamicObject()) o->removeProperty ("savedAt");
                        if (const auto* arr = v["shapes"].getArray())
                            for (auto& sh : *arr) if (auto* so = sh.getDynamicObject()) so->removeProperty ("buffer");
                        return JSON::toString (v, true);
                    };
                    var copy = JSON::parse (text);
                    if (strip (back) != strip (copy))
                    {
                        sameBack = false;
                        notBack << names[k] << " ";
                        if (shots != File())
                        {
                            shots.getChildFile ("preset-" + String (k + 1) + "-file.json").replaceWithText (strip (copy));
                            shots.getChildFile ("preset-" + String (k + 1) + "-app.json").replaceWithText (strip (back));
                        }
                    }
                }
                check (clean, "presets: none has a buffer, an image, samples or a path");
                check (sameBack, "presets: WireSampler writes each back unchanged " + notBack);
                // a removed one stays removed; a state from before the presets shows them
                pm.notifyToast (pm.store.remove (pm.store.displayNames().indexOf ("2 Rhythm")));
                MemoryBlock st;
                presetProc->getStateInformation (st);
                {
                    const auto againHeap = std::make_unique<ShellProcessor>();
                    auto& again = *againHeap;
                    again.prepareToPlay (48000, 512);
                    again.setStateInformation (st.getData(), (int) st.getSize());
                    const auto shown = again.model.store.displayNames();
                    check (! shown.contains ("2 Rhythm") && shown.contains ("1 Calm") && shown.contains ("4 Extreme"),
                           "presets: one removed with x stays removed after save / restore");
                }
                {
                    auto xml = AudioProcessor::getXmlFromBinary (st.getData(), (int) st.getSize());
                    std::function<void (XmlElement&)> forget = [&forget] (XmlElement& e)
                    {
                        e.removeAttribute ("removedPresets");
                        for (auto* c : e.getChildIterator()) forget (*c);
                    };
                    if (xml != nullptr) forget (*xml);
                    MemoryBlock old;
                    if (xml != nullptr) AudioProcessor::copyXmlToBinary (*xml, old);
                    const auto olderHeap = std::make_unique<ShellProcessor>();
                    auto& older = *olderHeap;
                    older.prepareToPlay (48000, 512);
                    older.setStateInformation (old.getData(), (int) old.getSize());
                    bool four = true;
                    for (auto& n : names) four = four && older.model.store.displayNames().contains (n);
                    check (xml != nullptr && four, "presets: a state saved before them shows the four");
                }
                // the demo sounds in the eight buffers, for what follows
                for (int i = 0; i < NUM_SHAPES; ++i) pm.importInto ({ i }, data.getChildFile ("newset0_" + String (i) + ".wav"));
                {
                    Image img (Image::RGB, 64, 32, true);
                    Graphics (img).fillAll (Colours::orange);
                    const File png = dir.getChildFile ("preset-bg.png");
                    png.deleteFile();
                    FileOutputStream os (png);
                    PNGImageFormat().writeImageToStream (img, os);
                    os.flush();
                    pm.loadBackgroundImage (png);
                }
                ++step; return;
            }
            case 15:
            {
                if (firstBack != nullptr)
                {
                    if (! waitFor (! firstBack->model.isLoading() && ! firstOdd->model.isLoading(), "the sounds inside come back")) return;
                    auto& b = firstBack->model;
                    check (b.bufferIsBuiltIn (0) && b.info[0].name == "newset0_3" && b.bufferIsBuiltIn (5) && b.bufferSeconds (5) > 3.4 && ! b.bufferIsBuiltIn (1) && b.bufferSeconds (1) > 0.4
                               && firstOdd->model.bufferIsBuiltIn (3),
                           "first time: the state brings back the sounds inside by name, and what was recorded over them");
                    firstBack.reset();
                    firstOdd.reset();
                }
                auto& pm = presetProc->model;
                if (! waitFor (! pm.isLoading() && pm.bufferSeconds (7) > 0 && ! pm.isLoadingImage(), "preset sounds and image load")) return;
                // the user's background image stays too (loaded in the step before)
                pm.setBackgroundImageAmount (0.6f);
                pm.setBackgroundImageCrop (true);
                const String imgId = pm.bgImage.id;
                std::array<double, NUM_SHAPES> soundLens {};
                for (int i = 0; i < NUM_SHAPES; ++i) soundLens[(size_t) i] = pm.bufferSeconds (i);
                pm.store.addPreset ("2 Rhythm.json", BinaryData::_2_Rhythm_json, BinaryData::_2_Rhythm_jsonSize);   // back, as after importing it
                bool keeps = true, playKept = true, imageKept = true, limiterOn = true;
                String peaks;
                float worst = 0;
                int k = 0;
                for (auto& n : StringArray { "1 Calm", "2 Rhythm", "3 Melody", "4 Extreme" })
                {
                    const bool playing = (k++ % 2) == 0;
                    pm.setPlaying (playing);
                    const String msg = pm.selectSession (pm.store.displayNames().indexOf (n));
                    playKept = playKept && pm.flag ("play") == playing && msg == "Preset \"" + n + "\" loaded.";
                    for (int i = 0; i < NUM_SHAPES; ++i) keeps = keeps && std::abs (pm.bufferSeconds (i) - soundLens[(size_t) i]) < 1e-9;
                    imageKept = imageKept && pm.bgImage.valid() && pm.bgImage.id == imgId && std::abs (pm.bgImage.amount - 0.6f) < 1e-6f && pm.bgImage.crop;
                    // the output of each with eight sounds, 10 s
                    pm.setPlaying (true);
                    limiterOn = limiterOn && pm.flag ("limiter");
                    pm.setParam ("limiter", 0.0f);   // or the peaks would always pass
                    float peak = 0;
                    std::unique_ptr<AudioFormatWriter> wav;   // to listen to or measure, next to the snapshots
                    if (shots != File())
                    {
                        const File f = shots.getChildFile ("preset " + n + ".wav");
                        f.deleteFile();
                        std::unique_ptr<OutputStream> os = f.createOutputStream();
                        if (os != nullptr)
                            wav = WavAudioFormat().createWriterFor (os, AudioFormatWriterOptions().withSampleRate (48000).withNumChannels (2).withBitsPerSample (24));
                    }
                    for (int b = 0; b < 48000 * 10 / 512; ++b)
                    {
                        buf.clear();
                        presetProc->processBlock (buf, midi);
                        if (wav != nullptr) wav->writeFromAudioSampleBuffer (buf, 0, buf.getNumSamples());
                        peak = std::max ({ peak, buf.getMagnitude (0, 0, buf.getNumSamples()), buf.getMagnitude (1, 0, buf.getNumSamples()) });
                    }
                    worst = std::max (worst, peak);
                    peaks << n << " " << String (Decibels::gainToDecibels (peak), 1) << " dBFS  ";
                }
                check (keeps, "presets: every shape keeps its sound");
                check (limiterOn, "presets: with the limiter on");
                {
                    const var saved = pm.toSessionJson();
                    auto* o = saved.getDynamicObject();
                    (*saved["shapes"].getArray())[0].getDynamicObject()->removeProperty ("moveSpeed");
                    pm.setMoveSpeed (0, 1.8f);
                    check (! (bool) o->getProperty ("settings")["limiter"], "session: the limiter's switch is saved");
                    o->getProperty ("settings").getDynamicObject()->removeProperty ("limiter");
                    pm.applySessionJson (saved, File());
                    check (pm.flag ("limiter"), "session: an older one, without the limiter, opens with it on");
                    {
                        pm.setParam ("smoothLoops", 0.0f);
                        const bool toEngine = ! pm.engineParams().smoothLoops;
                        const var off = pm.toSessionJson();
                        pm.setParam ("smoothLoops", 1.0f);
                        pm.applySessionJson (off, File());
                        const bool kept = ! pm.flag ("smoothLoops");
                        off["settings"].getDynamicObject()->removeProperty ("smoothLoops");
                        pm.applySessionJson (off, File());
                        auto& ins = editor->getInspector().content;
                        m.setParam ("overdub", 0.0f);
                        ins.overdubBtn.onClick();
                        check (m.engineParams().overdub, "overdub: its button");
                        ins.overdubBtn.onClick();
                        check (! m.engineParams().overdub, "overdub: off again");
                        {
                            // Undo: recordings in two shapes, back in the order they came; names, files and the toast with them
                            const auto upPtr = std::make_unique<ShellProcessor>();
                            auto& up = *upPtr;
                            up.setRateAndBufferSizeDetails (48000.0, 512);
                            up.prepareToPlay (48000.0, 512);
                            auto& um = up.model;
                            const File wav = dir.getChildFile ("before undo.wav");
                            um.newSession();
                            for (int k = 0; k < NUM_SHAPES; ++k) um.shapes[(size_t) k].lock = k >= 2;
                            um.setLock (7, true);
                            for (int k = 0; k < NUM_SHAPES; ++k) { um.setBeats (k, 1); um.pushShape (k); }
                            um.setParam ("syncToHost", 0.0f);
                            um.setParam ("bpm", 240.0f);
                            auto imp = std::make_unique<BufferData> (4800, 48000.0);
                            imp->len = 4800;
                            imp->imported = true;
                            const auto impId = imp->id;
                            um.publishBuffer (0, std::move (imp), "before undo.wav", wav);
                            um.lookAtRecordings();
                            um.setPlaying (true);
                            auto go = [&] (double seconds)
                            {
                                AudioBuffer<float> b (2, 512);
                                MidiBuffer midi;
                                for (int k = 0; k < (int) (seconds * 48000.0 / 512.0); ++k) { b.clear(); up.processBlock (b, midi); if (k % 10 == 0) { um.lookAtRecordings(); } }
                            };
                            go (0.1);
                            const bool none = ! um.canUndo();
                            um.setParam ("sampling", 1.0f);
                            for (int k = 0; k < 400 && up.engine.status.placed[1].load() == 0; ++k) go (0.0107);
                            um.setParam ("sampling", 0.0f);
                            um.setPlaying (false);   // the one that had begun is dropped
                            go (0.1);
                            um.lookAtRecordings();
                            const bool both = um.info[0].name == "recorded" && um.info[1].name == "recorded" && um.bufferSeconds (1) > 0.2 && up.engine.status.placed[0].load() == 1;
                            um.undoRecording(); go (0.05); um.lookAtRecordings();
                            const bool second = um.bufferSeconds (1) <= 0 && um.info[0].name == "recorded";
                            um.undoRecording(); go (0.05); um.lookAtRecordings();
                            check (none && both && second && ! um.canUndo(), "undo: the last recording first, and a shape that was empty is empty again");
                            check (um.bufferId (0) == impId && um.info[0].name == "before undo.wav" && um.info[0].file == wav, "undo: an imported sound comes back with its name and its file (" + um.info[0].name + ")");
                            um.undoRecording();
                            up.releaseResources();
                        }
                        {
                            // the lines of a shape never cross, wherever its points are; while they do not, they go as they were pulled out
                            Random rnd (7);
                            int crossed = 0, kept = 0, changed = 0;
                            auto side = [] (Point<double> a, Point<double> b, Point<double> c) { return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); };
                            auto crossings = [&] (const std::array<float, 8>& q, const std::array<int, 4>& o, int n)
                            {
                                std::vector<Point<double>> line { { (double) START_X, (double) START_Y } };
                                for (int k = 0; k <= n; ++k) { const auto i = (size_t) o[(size_t) (k % n)]; line.push_back ({ (double) q[2 * i], (double) q[2 * i + 1] }); }
                                int c = 0;
                                for (size_t a = 0; a + 1 < line.size(); ++a)
                                    for (size_t b = a + 1; b + 1 < line.size(); ++b)
                                        c += side (line[a], line[a + 1], line[b]) * side (line[a], line[a + 1], line[b + 1]) < 0 && side (line[b], line[b + 1], line[a]) * side (line[b], line[b + 1], line[a + 1]) < 0;
                                return c;
                            };
                            for (int t = 0; t < 4000; ++t)
                            {
                                std::array<float, 8> q {};
                                for (auto& v : q) v = EDIT_SIZE * rnd.nextFloat();
                                std::array<bool, 4> on { true, true, true, true };
                                if (t % 2) on[(size_t) rnd.nextInt (4)] = false;
                                std::array<int, 4> order {}, plain {};
                                const int n = joinOrder (q, on, order);
                                int k = 0;
                                for (int i = 0; i < 4; ++i) if (on[(size_t) i]) plain[(size_t) k++] = i;
                                crossed += n != k || crossings (q, order, n) > 0;
                                if (order == plain) ++kept; else { ++changed; crossed += crossings (q, plain, n) == 0; }
                            }
                            check (crossed == 0 && kept > 500 && changed > 500, "the lines between the points never cross (" + String (crossed) + " wrong; " + String (kept) + " as pulled out, " + String (changed) + " joined otherwise)");
                            const auto was = m.shapes[2];
                            m.selectOnly (2);
                            setSquare (m, 2, { EDIT_SIZE * 0.3f, EDIT_SIZE * 0.25f, EDIT_SIZE * 0.8f, EDIT_SIZE * 0.8f, EDIT_SIZE * 0.8f, EDIT_SIZE * 0.2f, EDIT_SIZE * 0.3f, EDIT_SIZE * 0.75f });
                            snapshot ("no_crossing.png");
                            {
                                // a point flashes when it begins to sound, only that one, and not with the shape muted
                                auto& qe = editor->getInspector().content.quad;
                                const bool was = m.param ("play") > 0.5f;
                                auto& starts = proc->engine.status.pointStarts[2];
                                m.setPlaying (true);
                                qe.lookForStarts (true);
                                const bool before = ! qe.flash (1);
                                ++starts[1];
                                const bool goesOn = qe.lookForStarts (true);
                                const bool one = qe.flash (1) && ! qe.flash (0) && ! qe.flash (2);
                                Thread::sleep (10);
                                snapshot ("point_flash.png");
                                Thread::sleep (250);
                                m.setMute (2, true);
                                ++starts[1];
                                const bool rests = ! qe.lookForStarts (true) && ! qe.flash (1);
                                m.setMute (2, false);
                                check (before && goesOn && one && rests, "points: one flashes when it begins to sound, and none with the shape muted (" + String ((int) before) + String ((int) goesOn) + String ((int) one) + String ((int) rests) + ")");
                                {
                                    // and the starting point when the loop itself begins, in the window and on the field
                                    editor->getField().lookForStarts();
                                    const bool quietNow = ! qe.flash (QuadEditor::START) && ! editor->getField().blinks (2, Model::START);
                                    ++proc->engine.status.loopStarts[2];
                                    qe.lookForStarts (true);
                                    editor->getField().lookForStarts();
                                    const bool both = qe.flash (QuadEditor::START) && ! qe.flash (1) && editor->getField().blinks (2, Model::START) && ! editor->getField().blinks (3, Model::START);
                                    snapshot ("loop_start.png");
                                    check (quietNow && both, "the loop: the starting point shows when it begins, in the window and on the field");
                                }
                                // and on the field a small square blinks there: nothing else is painted for it
                                auto& fc = editor->getField();
                                fc.lookForStarts();   // those of before
                                Thread::sleep (130);
                                fc.lookForStarts();
                                fc.lookForStarts();
                                const bool quiet = fc.blinked.isEmpty() && ! fc.blinks (2, 1);
                                const auto off = fc.createComponentSnapshot (fc.getLocalBounds(), true, 1.0f);
                                ++starts[1];
                                fc.lookForStarts();
                                const auto r = fc.blinked.getBounds();
                                const auto lit = fc.createComponentSnapshot (fc.getLocalBounds(), true, 1.0f);
                                snapshot ("field_blink.png");
                                int in = 0;
                                for (int y = r.getY(); y < r.getBottom(); ++y)
                                    for (int x = r.getX(); x < r.getRight(); ++x) in += off.getPixelAt (x, y) != lit.getPixelAt (x, y);
                                const bool on = fc.blinks (2, 1) && ! fc.blinks (2, 0) && r.getWidth() <= 14 && r.getHeight() <= 14 && fc.movingParts().containsRectangle (r);
                                fc.lookForStarts();
                                const bool once = fc.blinked.isEmpty() && fc.blinks (2, 1);
                                Thread::sleep (130);
                                fc.lookForStarts();
                                check (quiet && on && once && in > 25 && ! fc.blinks (2, 1) && fc.blinked.getBounds() == r, "points: on the field a small square appears and goes, and only it is painted (" + String (r.getWidth()) + " x " + String (r.getHeight()) + ", " + String (in) + " pixels)");
                                {
                                    // what it costs, against the lines under the shapes, which are painted in every frame
                                    auto cost = [&fc] (const RectangleList<int>& list)
                                    {
                                        const double t = Time::getMillisecondCounterHiRes();
                                        for (int n = 0; n < 200; ++n) for (const auto& each : list) fc.createComponentSnapshot (each, true, 1.0f);
                                        return (Time::getMillisecondCounterHiRes() - t) / 200.0;
                                    };
                                    RectangleList<int> lines;
                                    for (const auto& l : fc.movingParts()) if (! l.intersects (r)) lines.addWithoutMerging (l);
                                    std::cout << "  a frame: the lines " << cost (lines) << " ms, a square that blinks " << cost (fc.blinked) << " ms" << std::endl;
                                }
                                m.setPlaying (was);
                            }
                            m.setPoints (2, was.quad, was.on);
                        }
                        {
                            // the card's sliders with every shape selected: all of them take the value, also the one shown
                            auto& lc = editor->getInspector().content;
                            m.setSelection ({ 0, 1, 2, 3, 4, 5, 6, 7 });
                            struct { const char* name; Slider& s; float Shape::* value; double to; float expected; } const all[] = {
                                { "Chance", lc.chanceSlider, &Shape::chance, 40.0, 0.4f }, { "Detune", lc.detuneSlider, &Shape::detune, 30.0, 0.3f } };
                            for (auto& c : all)
                            {
                                const double was = c.s.getValue();
                                c.s.setValue (c.to, sendNotificationSync);
                                int right = 0;
                                for (auto& sh : m.shapes) right += std::abs (sh.*c.value - c.expected) < 0.001f;
                                check (right == NUM_SHAPES && std::abs (c.s.getValue() - c.to) < 0.01, String (c.name) + " with every shape selected: all of them take it (" + String (right) + " of 8)");
                                c.s.setValue (was, sendNotificationSync);
                            }
                            m.selectOnly (2);
                        }
                        {
                            // loops in time: the button, the engine, the session and a scene
                            auto& lc = editor->getInspector().content;
                            m.selectOnly (2);
                            const String at0 = lc.startBtn.getButtonText();
                            lc.startBtn.onClick();
                            const String at1 = lc.startBtn.getButtonText();
                            const int grid1 = proc->engine.shapes.loopStart[2].load();
                            lc.startBtn.onClick();
                            const String at2 = lc.startBtn.getButtonText();
                            const int grid2 = proc->engine.shapes.loopStart[2].load();
                            const var js = m.toSessionJson();
                            snapshot ("in_time.png");
                            m.setSelection ({ 2, 3 });
                            const String mixed = lc.startBtn.getButtonText();
                            lc.startBtn.onClick();
                            check (at0 == "Free" && at1 == "Beat" && at2 == "Bar" && mixed == "Mixed" && lc.startBtn.getButtonText() == "Free" && grid1 == 1 && grid2 == 4 && proc->engine.shapes.loopStart[2].load() == 0,
                                   "in time: the button goes Free, Beat, Bar, and from different ones to Free (" + at0 + ", " + at1 + ", " + at2 + ", " + mixed + ")");
                            const auto otherPtr = std::make_unique<ShellProcessor>();
                            auto& other = *otherPtr;
                            other.model.applySessionJson (js, {});
                            check (js["shapes"][2]["loopStart"].toString() == "bar" && js["shapes"][3]["loopStart"].isVoid() && other.model.shapes[2].start == Shape::Start::Bar && other.model.shapes[3].start == Shape::Start::Free
                                       && other.engine.shapes.loopStart[2].load() == 4, "in time: in the session, only when it is on");
                            other.model.setSceneSeconds (0.0f);
                            other.model.saveScene (0);
                            other.model.setLoopStart (2, Shape::Start::Free);
                            other.model.loadScene (0);
                            check (other.model.shapes[2].start == Shape::Start::Bar, "in time: in the scenes");
                            m.selectOnly (2);
                        }
                        {
                            // scenes, in an app of their own
                            const auto spPtr = std::make_unique<ShellProcessor>();
                            auto& sp = *spPtr;
                            sp.setRateAndBufferSizeDetails (48000.0, 512);
                            sp.prepareToPlay (48000.0, 512);
                            auto& sm = sp.model;
                            auto blocks = [&sp] (int count) { AudioBuffer<float> b (2, 512); MidiBuffer midi; for (int k = 0; k < count; ++k) { b.clear(); sp.processBlock (b, midi); } };
                            auto wait = [&] (int ms) { const auto until = Time::getMillisecondCounter() + (uint32) ms; while (Time::getMillisecondCounter() < until) { Thread::sleep (4); sm.stepScene(); blocks (1); } };
                            auto arrive = [&] { for (int k = 0; k < 400 && sm.sceneProgress() >= 0.0f; ++k) wait (10); };
                            auto near1 = [] (float a, float b) { return std::abs (a - b) < 1e-4f; };
                            sm.newSession();
                            sm.setParam ("syncToHost", 0.0f);
                            check (! sm.toSessionJson().hasProperty ("scenes") && ! sm.scenes[0].used, "scenes: none at first, and the session says nothing of them");
                            PathData going;
                            going.t = { 0.0f, 0.5f }; going.x = { 0.2f, 0.4f }; going.y = { 0.3f, 0.5f }; going.duration = 1.0;
                            PathData turn = going;
                            turn.x = { 60.0f, 90.0f }; turn.y = { 20.0f, 30.0f };
                            sm.moveShapes ({ { 0, { 0.1f, 0.2f } }, { 1, { 0.1f, 0.2f } } }, true);
                            sm.setRotation (0, 350.0f);
                            sm.setVolume (3, 0.5f);
                            sm.setMovePath (2, going);
                            sm.saveScene (0);
                            sm.moveShapes ({ { 0, { 0.9f, 0.6f } }, { 1, { 0.9f, 0.6f } } }, true);
                            sm.setRotation (0, 10.0f);
                            sm.movePoint (0, 1, 80.0f, 30.0f);
                            sm.setMute (3, true);
                            sm.setMovePath (4, going);
                            sm.setVertexPath (5, 0, turn);
                            sm.setFill (0, Colour (0xff00ff00));
                            sm.setChance (0, 0.5f);
                            sm.saveScene (1);
                            check (sm.scenes[0].used && sm.scenes[1].used && sm.scene == 1, "scenes: two saved");
                            sm.setLock (6, true);
                            const auto sound = sm.bufferId (0);

                            sm.setSceneSeconds (0.0f);
                            sm.loadScene (0);
                            check (sm.sceneProgress() < 0 && near1 (sm.shapes[0].x, 0.1f) && near1 (sm.shapes[0].rotation, 350.0f) && ! sm.shapes[0].on[1] && ! sm.shapes[3].mute && ! sm.shapes[4].moving()
                                       && ! sm.shapes[5].on[0] && sm.shapes[2].moving() && sm.shapes[0].fill == Colour (0x00000000) && near1 (sm.shapes[0].chance, 1.0f),
                                   "scenes: at once with a time of 0");
                            check (sm.shapes[6].lock && sm.bufferId (0) == sound, "scenes: Protect and the sounds stay as they are");

                            sm.setSceneSeconds (0.5f);
                            const auto kept = sp.engine.shapes.movePath[2].load();
                            sm.loadScene (1);
                            float mostJump = 0, lastX = sm.shapes[0].x;
                            bool round = true, fades = true;
                            float between = 0;
                            while (sm.sceneProgress() >= 0.0f)
                            {
                                const float p = sm.sceneProgress();
                                const float rot = sm.shapes[0].rotation;
                                round = round && (rot >= 349.9f || rot <= 10.1f);
                                if (p > 0.05f && p < 0.9f) fades = fades && ! sm.shapes[3].mute && sm.shapes[3].volume < 0.5f && sm.shapes[0].on[1];
                                if (p > 0.3f && p < 0.7f) between = sm.shapes[0].x;
                                wait (4);
                                mostJump = std::max (mostJump, std::abs (sm.shapes[0].x - lastX));
                                lastX = sm.shapes[0].x;
                            }
                            check (between > 0.15f && between < 0.85f && near1 (sm.shapes[0].x, 0.9f) && near1 (sm.shapes[0].y, 0.6f), "scenes: the shapes glide there (" + String (between, 2) + " on the way, steps of " + String (mostJump, 2) + ")");
                            check (round && near1 (sm.shapes[0].rotation, 10.0f), "scenes: the rotation takes the short way round");
                            check (fades && sm.shapes[3].mute && near1 (sm.shapes[3].volume, 0.5f), "scenes: a shape that is muted in it fades out first, and keeps its volume");
                            check (sm.shapes[0].on[1] && sm.shapes[0].quad == sm.scenes[1].shapes[0].quad && sm.shapes[0].quad[2] > 40.0f && near1 (sm.shapes[0].pointVolume[1], sm.scenes[1].shapes[0].pointVolume[1]) && sm.shapes[0].fill == Colour (0xff00ff00) && near1 (sm.shapes[0].chance, 0.5f),
                                   "scenes: the points, the colour and the chance get there");
                            check (sm.shapes[4].moving() && sm.shapes[5].vertexPaths[0].valid() && sp.engine.shapes.movePath[4].load() != nullptr && sp.engine.shapes.vertexPath[5][0].load() != nullptr, "scenes: its movements start at the end");
                            check (sm.shapes[2].moving() && sp.engine.shapes.movePath[2].load() == kept, "scenes: a movement that is in both goes on without a break");

                            // the user's hand comes first
                            sm.loadScene (0);
                            wait (100);
                            sm.moveShapes ({ { 0, { 0.77f, 0.11f } } }, true);
                            sm.setMute (3, true);
                            arrive();
                            check (near1 (sm.shapes[0].x, 0.77f) && near1 (sm.shapes[0].y, 0.11f) && near1 (sm.shapes[0].rotation, 350.0f) && near1 (sm.shapes[1].x, 0.1f), "scenes: a shape dragged on the way stays where it is put; the rest goes on");
                            check (sm.shapes[3].mute && near1 (sm.shapes[3].volume, 0.5f), "scenes: and Mute, without leaving the volume half way");

                            // another one in the middle, and a session
                            sm.loadScene (1);
                            wait (100);
                            sm.loadScene (0);
                            arrive();
                            check (near1 (sm.shapes[0].x, 0.1f) && ! sm.shapes[0].on[1] && ! sm.shapes[4].moving() && ! sm.shapes[3].mute, "scenes: another one in the middle of the way");
                            const var js = JSON::parse (JSON::toString (sm.toSessionJson()));
                            check (js["scenes"].size() == 8 && js["scenes"][0].size() == 8 && js["scenes"][2].isVoid() && js["scenes"][0][0]["lock"].isVoid() && js["scenes"][0][0]["buffer"].isVoid(), "scenes: in the session");
                            const auto sp2Ptr = std::make_unique<ShellProcessor>();
                            auto& sp2 = *sp2Ptr;
                            auto& s2 = sp2.model;
                            s2.applySessionJson (js, {});
                            check (s2.scenes[0].used && s2.scenes[1].used && ! s2.scenes[2].used && s2.scene == 0 && near1 (s2.sceneSeconds, 0.5f) && near1 (s2.scenes[1].shapes[0].x, 0.9f) && s2.scenes[1].shapes[4].moving()
                                       && s2.scenes[1].shapes[3].mute, "scenes: and back from it");
                            MemoryBlock mb;
                            sm.scenesOpen = false;
                            sp.getStateInformation (mb);
                            const auto sp3Ptr = std::make_unique<ShellProcessor>();
                            auto& sp3 = *sp3Ptr;
                            sp3.setStateInformation (mb.getData(), (int) mb.getSize());
                            check (sp3.model.scenes[1].used && ! sp3.model.scenesOpen, "scenes: in the plugin state, the card folded");
                            var preset = JSON::parse (JSON::toString (js));
                            preset.getDynamicObject()->removeProperty ("scenes");
                            for (auto& each : *preset["shapes"].getArray()) each.getDynamicObject()->removeProperty ("buffer");
                            sm.loadScene (1);
                            sm.applySessionJson (preset, {});
                            check (sm.scenes[0].used && sm.scenes[1].used && sm.sceneProgress() < 0, "scenes: a preset keeps them, and nothing is on its way any more");
                            sm.emptyScene (0);
                            sm.loadScene (0);
                            check (! sm.scenes[0].used && sm.sceneProgress() < 0 && sm.scene == 0, "scenes: an empty one cannot be loaded");
                            sm.newSession();
                            check (! sm.scenes[1].used && near1 (sm.sceneSeconds, DEFAULT_SCENE_SECONDS), "scenes: a new session has none");
                            sp.releaseResources();
                        }
                        {
                            // the card
                            auto& sc = editor->getInspector().content;
                            const auto was = m.toSessionJson();
                            check (! sc.loadSceneBtn.isEnabled(), "scenes card: nothing to load at first");
                            sc.sceneButtons[2]->mouseDown (mouseAt (*sc.sceneButtons[2], { 5.0f, 5.0f }));
                            sc.saveSceneBtn.onClick();
                            check (m.scene == 2 && m.scenes[2].used && sc.loadSceneBtn.isEnabled(), "scenes card: an empty one is written with one click");
                            m.setSceneSeconds (0.0f);
                            m.moveShapes ({ { 0, { 0.33f, 0.33f } } }, true);
                            sc.saveSceneBtn.onClick();
                            check (sc.saveSceneBtn.isArmed() && ! juce::approximatelyEqual (m.scenes[2].shapes[0].x, 0.33f), "scenes card: over a full one, it asks");
                            sc.sceneButtons[3]->mouseDown (mouseAt (*sc.sceneButtons[3], { 5.0f, 5.0f }));
                            check (! sc.saveSceneBtn.isArmed() && m.scene == 3, "scenes card: and choosing another one calls it off");
                            sc.saveSceneBtn.onClick();
                            sc.sceneButtons[2]->mouseDown (mouseAt (*sc.sceneButtons[2], { 5.0f, 5.0f }));
                            sc.loadSceneBtn.onClick();
                            const float back = m.shapes[0].x;
                            sc.sceneButtons[3]->mouseDoubleClick (mouseAt (*sc.sceneButtons[3], { 5.0f, 5.0f }));
                            check (std::abs (back - 0.33f) > 1e-3f && std::abs (m.shapes[0].x - 0.33f) < 1e-4f, "scenes card: Load, and a double-click on its number");
                            {
                                auto& t = sc.sceneTime;
                                auto at = [&t] (double x) { return t.proportionOfLengthToValue (x); };
                                check (at (0.0) <= 0.0 && std::abs (at (0.25) - 1.6) < 0.1 && std::abs (at (0.5) - 10.0) < 0.1 && std::abs (at (1.0) - 300.0) < 0.1 && std::abs (t.valueToProportionOfLength (10.0) - 0.5) < 0.001,
                                       "scenes card: Time is exponential (" + String (at (0.25), 1) + " " + String (at (0.5), 1) + " " + String (at (0.75), 1) + " " + String (at (1.0), 1) + " s)");
                                t.setValue (151.7, sendNotificationSync);
                                check (std::abs (m.sceneSeconds - 150.0f) < 1e-3f && formatSceneTime (m.sceneSeconds) == "2m 30s" && formatSceneTime (0.0f) == "at once" && formatSceneTime (2.5f) == "2.5 s" && formatSceneTime (45.0f) == "45 s",
                                       "scenes card: up to minutes (" + formatSceneTime (m.sceneSeconds) + ")");
                            }
                            m.setSceneSeconds (DEFAULT_SCENE_SECONDS);
                            snapshot ("scenes.png");
                            const int open = sc.idealHeight();
                            sc.mouseUp (mouseAt (sc, sc.foldLine (3).getCentre().toFloat()));
                            check (! m.scenesOpen && sc.idealHeight() < open - 60, "scenes card: it folds");
                            sc.mouseUp (mouseAt (sc, sc.foldLine (3).getCentre().toFloat()));
                            m.emptyScene (2);
                            m.emptyScene (3);
                            m.chooseScene (0);
                            m.moveShapes ({ { 0, { (float) (double) was["shapes"][0]["x"], (float) (double) was["shapes"][0]["y"] } } }, true);
                        }
                        {
                            auto& uc = editor->getInspector().content;
                            m.selectOnly (2);
                            uc.chanceSlider.setValue (40.0, sendNotificationSync);
                            const var js = m.toSessionJson();
                            check (std::abs (m.shapes[2].chance - 0.4f) < 1e-4f && std::abs (proc->engine.shapes.chance[2].load() - 0.4f) < 1e-4f && std::abs ((double) js["shapes"][2]["chance"] - 0.4) < 1e-4 && js["shapes"][3]["chance"].isVoid(),
                                   "chance: the card, the engine and the session, where it says nothing when it is 100 %");
                            uc.chanceSlider.setValue (100.0, sendNotificationSync);
                        }
                        check (toEngine && kept && pm.flag ("smoothLoops"), "session: Smooth loops is saved; an older one opens with it on");
                    }
                    check (std::abs (pm.shapes[0].moveSpeed - 1.0f) < 1e-6f, "session: an older one, without Speed, moves as recorded");
                    pm.selectSession (pm.store.displayNames().indexOf ("4 Extreme"));
                }
                bool allMove = true;   // 4 Extreme is the one still loaded
                for (auto& sh : pm.shapes)
                {
                    allMove = allMove && sh.movePath.valid();
                    for (size_t v = 0; v < 4; ++v) allMove = allMove && sh.vertexPaths[v].valid() == sh.on[v];
                }
                check (allMove, "presets: in 4 Extreme every shape and every point moves");
                {
                    // everything moving: 60 frames a second, not 15, also while the mouse moves over the field
                    std::unique_ptr<ShellEditor> moving (static_cast<ShellEditor*> (presetProc->createEditor()));
                    moving->setSize (1280, 960);
                    auto& f = moving->getField();
                    for (int k = 0; k < 5; ++k) f.mouseMove (mouseAt (f, { 20.0f + (float) k, 200.0f }));
                    check (f.frameInterval() == 1000 / 60, "movements are drawn 60 times a second (" + String (f.frameInterval()) + " ms)");
                    f.setBounds (0, 0, 1600, 900);
                    Image frame (Image::RGB, 1600, 900, true);
                    Graphics fg (frame);
                    f.paintEntireComponent (fg, true);   // the guides' layer is made once
                    const double t0 = Time::getMillisecondCounterHiRes();
                    for (int k = 0; k < 60; ++k) f.paintEntireComponent (fg, true);
                    std::cout << ("  a frame of the field at 1600 x 900 takes " + String ((Time::getMillisecondCounterHiRes() - t0) / 60.0, 2) + " ms") << std::endl;
                }
                {
                    // ---- Clear movement: the selected shapes, or all when none is selected; they stay where they are
                    std::unique_ptr<ShellEditor> ed (static_cast<ShellEditor*> (presetProc->createEditor()));
                    ed->setSize (1280, 960);
                    auto& card = ed->getInspector().content;
                    auto still = [&] (int i) { return ! pm.shapes[(size_t) i].moving() && ! pm.shapes[(size_t) i].vertexMoving(); };
                    pm.selectOnly (2);
                    card.syncFromModel();
                    check (card.clearMoveBtn.isEnabled(), "Clear movement: enabled while the shape moves");
                    const auto at = pm.positionOf (2);
                    card.clearMoveBtn.onClick();
                    int others = 0;
                    for (int i = 0; i < NUM_SHAPES; ++i) others += i != 2 && ! still (i) ? 1 : 0;
                    check (still (2) && others == NUM_SHAPES - 1, "Clear movement: only the selected shape, on the field and its vertices");
                    check (std::abs (pm.shapes[2].x - at.x) < 1e-4f && std::abs (pm.shapes[2].y - at.y) < 1e-4f, "Clear movement: the shape stays where it is");
                    check (! card.clearMoveBtn.isEnabled(), "Clear movement: disabled when nothing moves");
                    if (shots != File())
                    {
                        const File f = shots.getChildFile ("clear_movement@2x.png");
                        f.deleteFile();
                        FileOutputStream os (f);
                        pm.selectOnly (3);
                        PNGImageFormat().writeImageToStream (ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f), os);
                    }
                    pm.clearSelection();
                    card.clearMoveBtn.onClick();
                    bool all = true;
                    for (int i = 0; i < NUM_SHAPES; ++i) all = all && still (i);
                    check (all, "Clear movement: every shape when none is selected");
                }
                check (playKept, "presets: they do not start or stop playback; the toast names the preset");
                check (imageKept, "presets: the background image stays, with its Amount and Fit");
                check (worst < 1.0f && worst > 0.001f, "presets: each stays under 0 dBFS with eight sounds (" + peaks.trim() + ")");
                pm.setPlaying (false);
                ++step; return;
            }
            case 16:
            {
                // ---- the background image (guide §3): a score, a map, a photo, only seen; linked in sessions
                auto& c = editor->getInspector().content;
                auto writePng = [this] (const String& name, int w, int h, Colour from, Colour to) -> File
                {
                    Image img (Image::RGB, w, h, true);
                    {
                        Graphics g (img);
                        g.setGradientFill (ColourGradient (from, 0, 0, to, (float) w, (float) h, false));
                        g.fillAll();
                    }
                    const File f = dir.getChildFile (name);
                    f.deleteFile();
                    FileOutputStream os (f);
                    PNGImageFormat().writeImageToStream (img, os);
                    os.flush();
                    return f;
                };
                imgPng = writePng ("score.png", 400, 200, Colours::red, Colours::blue);
                imgBig = writePng ("big.png", 4400, 60, Colours::white, Colours::grey);
                imgDark = writePng ("dark.png", 64, 64, Colours::black, Colours::black);
                imgBad = dir.getChildFile ("broken.png");
                imgBad.replaceWithText ("not an image");
                c.setCardOpen (1, true);
                check (c.imgBtn.isVisible() && c.imgBtn.getButtonText() == "Load Image" && ! c.imgClearBtn.isVisible() && ! c.imgAmount.isVisible(),
                       "image: SETTINGS has Load Image, no x and no Amount / Fit without an image");
                imgRowsH = c.idealHeight();
                m.loadBackgroundImage (imgPng);
                ++step; return;
            }
            case 17:
            {
                auto& c = editor->getInspector().content;
                if (! waitFor (! m.isLoadingImage(), "image loads")) return;
                check (m.bgImage.valid() && m.bgImage.name == "score.png" && m.bgImage.path == imgPng.getFullPathName() && m.bgImage.data.isEmpty()
                           && std::abs (m.bgImage.amount - 0.35f) < 1e-6f && ! m.bgImage.crop && toasts.last.startsWith ("Background image: \"score.png\""),
                       "image: a PNG becomes the background, linked (35 %, Stretch)");
                check (c.imgBtn.getButtonText() == "score.png" && c.imgClearBtn.isVisible() && c.imgAmount.isVisible() && c.imgFit.isVisible()
                           && c.imgAmountVal.getText() == "35 %" && c.idealHeight() > imgRowsH,
                       "image: its name on the button, x, Amount and Fit rows");
                // the field: colour and image mixed by Amount, under the guides
                const bool guidesWas = m.guidesVisible;
                imgBgWas = m.background;
                m.guidesVisible = false;
                m.background = Colour (0xff000000);
                m.setBackgroundImageAmount (1.0f);
                auto& fld = editor->getField();
                auto shotA = fld.createComponentSnapshot ({ 0, 0, 4, 4 }, true, 1.0f);
                m.setBackgroundImageAmount (0.5f);
                auto shotB = fld.createComponentSnapshot ({ 0, 0, 4, 4 }, true, 1.0f);
                const auto pa = shotA.getPixelAt (1, 1), pb = shotB.getPixelAt (1, 1);
                check (pa.getRed() > 230 && std::abs ((int) pb.getRed() - pa.getRed() / 2) <= 8,
                       "image: the field shows it, Amount mixes it with the colour (" + pa.toDisplayString (false) + " / " + pb.toDisplayString (false) + ")");
                m.guidesVisible = guidesWas;
                m.setBackgroundImageCrop (true);
                check (c.imgFit.getState(), "image: Fit Crop");
                // sessions link it: { path, name, amount, fit }, no image data
                const var js = m.toSessionJson ({}, {}, false);
                const var im = js["settings"]["image"];
                check (im["path"].toString() == imgPng.getFullPathName() && im["name"].toString() == "score.png" && im["fit"].toString() == "crop"
                           && std::abs ((double) im["amount"] - 0.5) < 1e-6 && ! im.hasProperty ("data") && ! JSON::toString (js).contains ("data:image"),
                       "image: the session links it {path, name, amount, fit}, without image data");
                m.clearBackgroundImage();
                check (! m.bgImage.has() && ! c.imgClearBtn.isVisible() && ! c.imgAmount.isVisible(), "image: x removes it");
                // into other processors: the linked one, a session saved with the copy inside, one that is not there
                imgProc = std::make_unique<ShellProcessor>();
                imgProc->prepareToPlay (48000, 512);
                imgProc->model.applySessionJson (js, {});
                MemoryBlock bytes;
                imgPng.loadFileAsData (bytes);
                var old = JSON::parse (JSON::toString (js));
                if (auto* o = old["settings"]["image"].getDynamicObject())
                {
                    o->removeProperty ("path");
                    o->setProperty ("data", "data:image/png;base64," + Base64::toBase64 (bytes.getData(), bytes.getSize()));
                }
                imgProc2 = std::make_unique<ShellProcessor>();
                imgProc2->prepareToPlay (48000, 512);
                imgProc2->model.applySessionJson (old, {});
                m.loadBackgroundImage (imgBig);
                ++step; return;
            }
            case 18:
            {
                auto& a = imgProc->model;
                auto& b = imgProc2->model;
                if (! waitFor (! m.isLoadingImage() && ! a.isLoadingImage() && ! b.isLoadingImage(), "images load")) return;
                check (a.bgImage.valid() && a.bgImage.crop && std::abs (a.bgImage.amount - 0.5f) < 1e-6f && a.bgImage.image.getWidth() == 400
                           && a.bgImage.name == "score.png", "image: a session brings it back from its file");
                const var again = b.toSessionJson ({}, {}, false)["settings"]["image"];
                check (b.bgImage.valid() && b.bgImage.image.getWidth() == 400 && again["data"].toString().startsWith ("data:image/png;base64,")
                           && ! again.hasProperty ("path"),
                       "image: a session saved with the copy inside still opens, and keeps it when saved again");
                check (m.bgImage.valid() && std::max (m.bgImage.image.getWidth(), m.bgImage.image.getHeight()) <= ixi::BackImage::kMaxSide,
                       "image: a big one is made no larger than a screen needs (" + String (m.bgImage.image.getWidth()) + " px)");
                // a session whose image is not there: the plain colour, a red toast with its name, the link kept
                var missing = a.toSessionJson ({}, {}, false);
                if (auto* o = missing["settings"]["image"].getDynamicObject())
                {
                    o->setProperty ("path", dir.getChildFile ("gone.png").getFullPathName());
                    o->setProperty ("name", "gone.png");
                }
                {
                    const ScopedLock sl (a.store.lock);
                    a.store.sessions["with-gone.json"] = { File(), missing };
                }
                const String msg = a.selectSession (a.store.displayNames().indexOf ("with-gone"));
                const var kept = a.toSessionJson ({}, {}, false)["settings"]["image"];
                check (msg.contains ("background image not found: gone.png") && a.store.messageIsError && a.bgImage.has() && ! a.bgImage.valid()
                           && kept["name"].toString() == "gone.png" && kept["path"].toString().endsWith ("gone.png"),
                       "image: not found, the plain colour, a red toast and the link stays (" + msg + ")");
                m.loadBackgroundImage (imgBad);
                ++step; return;
            }
            case 19:
            {
                if (! waitFor (! m.isLoadingImage(), "broken image read")) return;
                check (m.bgImage.name == "big.png" && m.bgImage.valid() && toasts.last.contains ("Could not read") && toasts.lastIsError,
                       "image: one that cannot be read: a red toast, the image there was stays");
                // dropped on the window, also over a shape; a folder's pictures are not taken
                auto& fld = editor->getField();
                const auto sc = editor->getLocalPoint (&fld, fld.toPx (m.positionOf (0)).toInt());
                const String nameWas = m.info[0].name;
                editor->filesDropped ({ imgPng.getFullPathName() }, sc.x, sc.y);
                const File folder = dir.getChildFile ("cover-folder");
                folder.createDirectory();
                imgDark.copyFileTo (folder.getChildFile ("cover.png"));
                editor->filesDropped ({ folder.getFullPathName() }, 300, 300);
                check (m.info[0].name == nameWas, "image: dropped over a shape it does not touch the shape's sound");
                ++step; return;
            }
            case 20:
            {
                if (! waitFor (! m.isLoadingImage() && m.bgImage.name == "score.png", "dropped image loads")) return;
                check (m.bgImage.name == "score.png", "image: dropped on the window it is the background; a folder's cover is not");
                // the plugin state links it too, and brings it back
                MemoryBlock st;
                proc->getStateInformation (st);
                const auto xml = AudioProcessor::getXmlFromBinary (st.getData(), (int) st.getSize());
                const String text = xml != nullptr ? xml->toString() : String();
                check (text.contains ("score.png") && ! text.contains ("data:image"), "image: the plugin state links it, without image data");
                imgProc = std::make_unique<ShellProcessor>();
                imgProc->prepareToPlay (48000, 512);
                imgProc->setStateInformation (st.getData(), (int) st.getSize());
                imgProc2->model.loadBackgroundImage (imgDark);
                // for the screenshot: something like a graphic score, at the default Amount, with the guides
                Image score (Image::RGB, 1200, 800, true);
                {
                    Graphics g (score);
                    g.fillAll (Colour (0xfff4efe2));
                    g.setColour (Colour (0xff222222));
                    for (int staff = 0; staff < 4; ++staff)
                        for (int l = 0; l < 5; ++l) g.fillRect (60.0f, 120.0f + staff * 170 + l * 14, 1080.0f, 2.0f);
                    Random r (3);
                    for (int n = 0; n < 60; ++n)
                    {
                        const float x = 90.0f + r.nextFloat() * 1020, y = 110.0f + (float) (r.nextInt (4) * 170 + r.nextInt (9) * 7);
                        g.fillEllipse (x, y, 16, 12);
                        g.fillRect (x + 14, y - 40, 2.0f, 46.0f);
                    }
                    g.setColour (Colour (0xffb91c1c));
                    for (int k = 0; k < 6; ++k) g.drawLine (100.0f + k * 180, 760, 180.0f + k * 180, 700, 6.0f);
                }
                const File sf2 = dir.getChildFile ("graphic-score.png");
                sf2.deleteFile();
                {
                    FileOutputStream os (sf2);
                    PNGImageFormat().writeImageToStream (score, os);
                }
                m.loadBackgroundImage (sf2);
                ++step; return;
            }
            case 21:
            {
                auto& a = imgProc->model;
                auto& b = imgProc2->model;
                if (! waitFor (! m.isLoadingImage() && ! a.isLoadingImage() && ! b.isLoadingImage(), "state image and dark image load")) return;
                check (a.bgImage.valid() && a.bgImage.name == "score.png", "image: the plugin state brings it back");
                // ink: guides and texts go light by the colour and the image together
                b.background = Colours::white;
                b.setBackgroundImageAmount (1.0f);
                const bool darkWith = b.isFieldDark();
                b.setBackgroundImageAmount (0.0f);
                check (darkWith && ! b.isFieldDark(), "image: a dark image on a white colour makes the ink light");
                b.resetToDefault();
                check (! b.bgImage.has() && b.background == DEFAULT_BACKGROUND, "image: reset to default removes it");
                a.newSession();
                check (! a.bgImage.has(), "image: new session removes it");
                m.setBackgroundImageAmount (Model::kDefaultImageAmount);
                m.setBackgroundImageCrop (false);
                m.background = imgBgWas;
                m.guidesVisible = true;
                m.notifySettings();
                snapshot ("background_image@2x.png", 2.0f);
                m.clearBackgroundImage();
                editor->getInspector().content.setCardOpen (1, false);
                imgProc.reset();
                imgProc2.reset();
                ++step; return;
            }
            case 22:
            {
                // ---- a click on an empty part of the panel gives the keyboard to no menu (guide §10)
                auto& insp = editor->getInspector();
                check (! insp.getMouseClickGrabsKeyboardFocus() && ! insp.content.getMouseClickGrabsKeyboardFocus()
                           && ! insp.content.getParentComponent()->getParentComponent()->getMouseClickGrabsKeyboardFocus(),
                       "panel, viewport and content: a click does not give the keyboard away");
               #if JUCE_LINUX   // real clicks need a window with the focus: sure under Xvfb only
                editor->setVisible (true);
                editor->addToDesktop (ComponentPeer::windowHasTitleBar);
                editor->toFront (true);
                ++step; return;
               #else
                finish();
                return;
               #endif
            }
            case 23:
            {
                auto* peer = editor->getPeer();
                if (! waitFor (peer != nullptr && peer->isFocused() && editor->hasKeyboardFocus (false), "the editor's window has the keyboard")) return;
                auto& c = editor->getInspector().content;
                auto click = [&] (Component& on, Point<int> p)
                {
                    const auto at = editor->getLocalPoint (&on, p).toFloat();
                    for (int down : { 0, 1, 0 })
                        peer->handleMouseEvent (MouseInputSource::mouse, at, ModifierKeys (down != 0 ? ModifierKeys::leftButtonModifier : 0),
                                                MouseInputSource::defaultPressure, MouseInputSource::defaultOrientation, Time::currentTimeMillis());
                };
                m.selectOnly (2);
                // the arrows reach the shapes, not a menu
                auto arrowsMove = [&]
                {
                    const float x = m.shapes[2].x;
                    const int source = c.recSourceBox.getSelectedItemIndex();
                    peer->handleKeyPress (KeyPress (KeyPress::rightKey));
                    const bool moved = m.shapes[2].x > x;
                    peer->handleKeyPress (KeyPress (KeyPress::downKey));
                    return moved && c.recSourceBox.getSelectedItemIndex() == source && editor->hasKeyboardFocus (false);
                };
                m.shapes[2].x = 0.5f;
                Point<int> empty (-1, -1);
                for (int y = 2; y < c.getHeight() && empty.x < 0; y += 2)
                    for (int x = 2; x < c.getWidth() && empty.x < 0; x += 2)
                        if (c.getComponentAt (x, y) == &c && ! c.foldLine (0).contains (x, y) && ! c.foldLine (1).contains (x, y) && ! c.foldLine (2).contains (x, y) && ! c.foldLine (3).contains (x, y)) empty = { x, y };
                check (empty.x >= 0, "panel: an empty part to click");
                click (c, empty);
                check (arrowsMove(), "panel: after a click on an empty part the arrows still move the shape");
                click (c, c.shapeBadge.getBounds().getCentre());
                check (arrowsMove(), "panel: the same after a click on a text");
                const bool seqWas = m.sequenceVisible;
                click (c.seqBtn, c.seqBtn.getLocalBounds().getCentre());
                const bool seqClicked = m.sequenceVisible != seqWas;
                click (c.seqBtn, c.seqBtn.getLocalBounds().getCentre());
                check (seqClicked && m.sequenceVisible == seqWas && arrowsMove(), "panel: the same after a click on a button");
                click (c, c.foldLine (0).getCentre());
                check (arrowsMove(), "panel: the same after folding a card");
                c.recSourceBox.grabKeyboardFocus();
                click (c, empty);
                check (c.recSourceBox.hasKeyboardFocus (true), "panel: a menu in use keeps the keyboard after a click on an empty part");
                click (editor->getField(), { 5, editor->getField().getHeight() - 5 });
                check (editor->hasKeyboardFocus (false), "a click on the field takes the keyboard back");
                {
                    // ---- the points' window under real mouse events, in many small steps: it stays under the pointer (2027-01-01: it ran away, as JUCE gives the press in the
                    // coordinates of the window that has moved, which events made by hand do not do)
                    m.selectOnly (2);
                    m.squareAt = Model::OWN_PLACE;
                    auto& sq = editor->getInspector().content.quad;
                    editor->resized();
                    const auto home = sq.getPosition();
                    auto send = [&] (Point<int> inEditor, bool down)
                    {
                        peer->handleMouseEvent (MouseInputSource::mouse, editor->getPeer()->getComponent().getLocalPoint (editor.get(), inEditor.toFloat()), ModifierKeys (down ? ModifierKeys::leftButtonModifier : 0),
                                                MouseInputSource::defaultPressure, MouseInputSource::defaultOrientation, Time::currentTimeMillis());
                    };
                    const auto press = home + Point<int> (40, 5);
                    send (press, false);
                    send (press, true);
                    int worst = 0;
                    for (int k = 1; k <= 60; ++k)
                    {
                        send (press + Point<int> (3 * k, 2 * k), true);
                        worst = std::max (worst, (sq.getPosition() - home - Point<int> (3 * k, 2 * k)).getDistanceFromOrigin());
                    }
                    send (press + Point<int> (180, 120), false);
                    check (worst <= 1, "the points' window stays under the pointer while it is dragged (" + String (worst) + " px off at most)");
                    m.squareAt = Model::OWN_PLACE;
                    editor->resized();
                }
                // ---- after Esc the shortcuts go on working (guide §10), also from a menu that had the keyboard
                m.selectOnly (2);   // the click on the field selected none
                auto escape = [&]
                {
                    editor->keyStateChanged (false);
                    peer->handleKeyPress (KeyPress (KeyPress::escapeKey));
                    editor->keyStateChanged (false);
                    m.selectOnly (2);   // Esc selects none
                };
                escape();
                check (arrowsMove(), "Esc: the arrows still move the shape afterwards");
                c.recSourceBox.grabKeyboardFocus();
                escape();
                check (arrowsMove(), "Esc: the same when a menu had the keyboard");
                // ---- a menu switched off while it has the keyboard gives it back to the editor (guide §10): the scale, when the grid changes under it
                const float gridWas = m.param ("pitchGrid");
                c.setCardOpen (1, true);   // folded, its menus cannot have the keyboard
                m.setParam ("pitchGrid", (float) PitchGrid::Scale);
                m.notifySettings();
                c.scaleBox.grabKeyboardFocus();
                const bool had = c.scaleBox.isEnabled() && c.scaleBox.hasKeyboardFocus (true);
                m.setParam ("pitchGrid", (float) PitchGrid::Off);
                m.notifySettings();
                m.selectOnly (2);
                check (had, "the scale menu can have the keyboard");
                check (! c.scaleBox.isEnabled() && arrowsMove(), "the scale menu switched off while it had the keyboard: the arrows still move the shape");
                m.setParam ("pitchGrid", gridWas);
                editor->removeFromDesktop();
                finish();
                return;
            }
            default: return;
        }
    }
};

class TestApp : public JUCEApplication
{
public:
    const String getApplicationName() override { return "shell_plugin_tests"; }
    const String getApplicationVersion() override { return "1"; }
    void initialise (const String& cmd) override
    {
        runner.shots = cmd.trim().isNotEmpty() ? File (cmd.trim().unquoted()) : File();
        if (runner.shots != File()) runner.shots.createDirectory();
        runner.onDone = [this]
        {
            std::cout << (failures == 0 ? String ("ALL OK") : String (failures) + " FAILURES").toStdString() << std::endl;
            setApplicationReturnValue (failures == 0 ? 0 : 1);
            quit();
        };
        std::cout << "WireSampler plugin tests" << std::endl;
        runner.start();
    }
    void shutdown() override {}
private:
    Runner runner;
};

START_JUCE_APPLICATION (TestApp)
