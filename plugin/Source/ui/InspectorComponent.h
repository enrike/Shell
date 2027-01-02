// WireSampler — right panel in cards: SHAPE, SAMPLING, SESSIONS, SETTINGS (docs/DESIGN.md §5).
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <JuceHeader.h>
#include "../Model.h"
#include "../ixi/look/IxiUiKit.h"
#include "../ixi/session/SessionRow.h"
#include "../ixi/ui/RegionEditor.h"
#include "../ixi/ui/CardStack.h"
#include "QuadEditor.h"

namespace shell
{

/** SAMPLING card meter: the chosen source (one bar if mono) (from Lauki). */
class RecMeter : public juce::Component, public juce::SettableTooltipClient
{
public:
    void update (float peakL, float peakR, bool stereo, double dtSec);
    void paint (juce::Graphics&) override;
private:
    struct Ch { float disp = -90, hold = -90; double holdUntil = 0; };
    Ch chans[2];
    bool stereo = true;
    juce::String lastKey;
    float xOf (float db) const;
};

/** One of the eight shape buttons of the SHAPE card (the original's dock): the shape's thumbnail. */
class ShapeButton : public juce::Component, public juce::SettableTooltipClient
{
public:
    ShapeButton (Model& m, int i) : model (m), index (i)
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        setTooltip (juce::String ("Shape ") + juce::String (i + 1) + " (" + SHAPE_COLOUR_NAMES[i] + "): click to select it (key "
                    + juce::String (i + 1) + "). Right-click: its menu");
    }
    std::function<void (int)> onMenu;
    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
        {
            // the menu acts on the selection if the shape is in it; otherwise it selects that shape alone first
            if (model.selected.count (index) == 0) model.selectOnly (index);
            else model.show (index);
            if (onMenu) onMenu (index);
            return;
        }
        if (e.mods.isShiftDown() || e.mods.isCommandDown() || e.mods.isCtrlDown()) model.toggleSelected (index);
        else model.selectOnly (index);
    }
private:
    Model& model;
    int index;
};

/** The SHAPE card's Fill swatch: the fill colour over a checkerboard (its alpha), a slash when there is none. */
class FillSwatch : public juce::Component, public juce::SettableTooltipClient
{
public:
    juce::Colour colour { 0x00000000 };
    std::function<void()> onClick, onClear;
    void setColour (juce::Colour c) { if (c != colour) { colour = c; repaint(); } }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) { if (onClear) onClear(); }
        else if (onClick) onClick();
    }
};

/** One of the eight scenes of the SCENES card: full or empty, the one chosen, and how far the shapes have got on their way to it. */
class SceneButton : public juce::Component, public juce::SettableTooltipClient
{
public:
    SceneButton (Model& m, int i) : model (m), index (i) { setMouseCursor (juce::MouseCursor::PointingHandCursor); }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent& e) override { if (! e.mods.isPopupMenu()) model.loadScene (index); }
private:
    Model& model;
    int index;
};

class InspectorContent : public juce::Component, private Model::Listener
{
public:
    InspectorContent (Model&, juce::AudioProcessorValueTreeState&);
    ~InspectorContent() override;
    void tick();                       // ~15 Hz
    void syncFromModel (bool repaintShapes = true);   // the periodic tick does not repaint the shape thumbnails
    void syncParams();
    int idealHeight() const { return contentHeight; }
    std::function<void()> onToggleGuides, onToggleSequence, onSaveSession, onImportSession, onLoadImage;
    std::function<void (std::set<int>)> onImport;
    std::function<void (int)> onShapeMenu;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics& g) override { cards.paintOver (g); }
    void resized() override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;   // a click on the title line of a card folds it
    void setCardOpen (int card, bool open);            // 0 SESSIONS, 1 SETTINGS, 2 SHAPE, 3 SCENES (guide §3, "Cards that fold")
    juce::Rectangle<int> foldLine (int card) const { return card == 0 ? sessionsFold : card == 1 ? settingsFold : card == 2 ? shapeFold : scenesFold; }
    ixi::ui::CardStack cards { *this };                // "sampling", "shape", "scenes", "sessions", "settings", in the user's order
    // for the tests
    const ixi::ui::Badge& foldBadge (int card) const { return card == 0 ? sessionsBadge : settingsBadge; }
    const juce::Component& resetDefaultsButton() const { return resetDefaultsBtn; }
    const std::vector<juce::Colour>& shapeColourChips() const { return chipColours; }

    // for the tests
    ixi::ui::Badge shapeBadge;                                   // SHAPE 3 GREEN / 3 SHAPES / ALL SHAPES
    std::vector<std::unique_ptr<ShapeButton>> shapeButtons;
    /** The SCENES card is hidden for now (owner, 2027-01-01: to think well about it later). What it does stays in the model, and the sessions keep the scenes that they have. Before the editor is made. */
    static inline bool withScenes = false;
    std::vector<std::unique_ptr<SceneButton>> sceneButtons;
    ixi::ui::StyledButton loadSceneBtn { "Load", ixi::ui::StyledButton::dark(), 11.0f };
    ixi::ui::ConfirmButton saveSceneBtn { "Save", ixi::ui::StyledButton::normal(), 11.0f };   // asks before it writes over one
    juce::Slider sceneTime { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    ixi::SessionRow sessionRow { "WireSampler" };
    QuadEditor quad;   // the shape's square: ShellEditor puts it over the field, not in the panel
    std::function<void()> onToggleEditPaths;
    ixi::ui::StyledButton editPathsBtn { "Edit Paths (E)", ixi::ui::StyledButton::normal(), 11.0f };
    ixi::ui::RegionSection region;
    /** A slider whose double-click runs onDoubleClick (Volume: every shape of the card back to the default). */
    struct ResetSlider : juce::Slider
    {
        using juce::Slider::Slider;
        std::function<void()> onDoubleClick;
        void mouseDoubleClick (const juce::MouseEvent& e) override { if (onDoubleClick) onDoubleClick(); else juce::Slider::mouseDoubleClick (e); }
    };
    ResetSlider volSlider { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };   // the loudest of the card's shapes
    /** Volume of several shapes, relative (guide §3): every one moves by the same dB as the loudest, from the volumes
        they had when this began; remembered while nothing else changes them, so ones that reached silence come back. */
    void setVolumes (float loudest);
    void toggleOnCard (int which);   // 0 Mute, 2 Protect
    void nextWay();
    void nextStart();
    std::array<bool, 3> togglesLit {};   // Mute, the loop's way (not forwards), Protect: lit when all of the card's shapes are
    std::map<int, float> volBase, volSet;
    juce::Slider rotSlider { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };   // its rotation: its points turned
    juce::Slider speedSlider { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };   // how fast its movements replay
    juce::Slider chanceSlider { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };  // how many repetitions sound
    juce::Slider detuneSlider { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };  // its random detune, in cents
    ixi::ui::ConfirmButton clearSoundBtn { "Clear sound", ixi::ui::StyledButton::danger(), 11.0f };   // enabled while a shape of the card has sound
    juce::ComboBox recSourceBox;   // SAMPLING
    juce::ComboBox scaleBox;   // SETTINGS: on only with the Scale grid
    FillSwatch fillSwatch;
    ixi::ui::StyledButton randomFillBtn { "Random Colour", ixi::ui::StyledButton::normal(), 11.0f };
    juce::Slider recGain { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };   // SAMPLING: the source's Gain
    ixi::ui::StyledButton seqBtn { "Hide Sequence (S)", ixi::ui::StyledButton::normal(), 11.0f };
    ixi::ui::StyledButton overdubBtn { "Overdub", ixi::ui::StyledButton::normal(), 11.0f }, undoBtn { "Undo", ixi::ui::StyledButton::normal(), 11.0f };   // SAMPLING
    ixi::ui::StyledButton muteBtn { "Mute", ixi::ui::StyledButton::normal(), 11.0f }, soloBtn { "Isolate", ixi::ui::StyledButton::normal(), 11.0f }, reverseBtn { "Forward", ixi::ui::StyledButton::normal(), 11.0f }, startBtn { "Free", ixi::ui::StyledButton::normal(), 11.0f },
        lockBtn { "Protect", ixi::ui::StyledButton::normal(), 11.0f }, resetBtn { "Reset", ixi::ui::StyledButton::normal(), 11.0f },
        randomBtn { "Random", ixi::ui::StyledButton::normal(), 11.0f },
        clearMoveBtn { "Clear movement", ixi::ui::StyledButton::normal(), 11.0f };   // enabled while a shape of the card moves
    // the background image (guide §3): Image row, then Amount and Fit only with an image (public for the tests)
    ixi::ui::TextItem imgLbl, imgAmountLbl, imgFitLbl, imgAmountVal { ixi::ui::mono (10.0f), ixi::ui::slate700, juce::Justification::centredRight };
    ixi::ui::StyledButton imgBtn { "Load Image", ixi::ui::StyledButton::normal(), 11.0f },
        imgClearBtn { ixi::ui::u8 (IXI_TIMES), ixi::ui::StyledButton::danger(), 12.0f };
    juce::Slider imgAmount { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    ixi::ui::SegmentedToggle imgFit { "Stretch", "Crop", juce::Colour (0xff2563eb) };
    void openFillPicker();
    void updateLimiterBadge (float db, double now);
    const juce::String& detuneText() const { return detuneVal.getText(); }
    const ixi::ui::Badge& getLimiterBadge() const { return limiterBadge; }   // for the tests
    ixi::ui::RangeSlider& getPitchRange() { return pitchRange; }

private:
    void shapesChanged() override { syncFromModel(); }
    void selectionChanged() override { syncFromModel(); }
    void buffersChanged() override { syncFromModel(); }
    void settingsChanged() override { syncFromModel(); syncParams(); }
    void sessionsChanged() override { rebuildSessions(); }
    void samplingChanged() override { syncSampling(); }
    void scenesChanged() override { syncScenes(); }

    void rebuildSessions();
    void syncSampling();
    void syncScenes();
    void setParam (const char* id, float v) { model.setParam (id, v); }

    Model& model;
    juce::AudioProcessorValueTreeState& apvts;
    bool updating = false;

    using Btn = ixi::ui::StyledButton;
    using Txt = ixi::ui::TextItem;
    struct ToggleRow
    {
        Txt name { ixi::ui::sans (11.0f), ixi::ui::slate700 };
        ixi::ui::SegmentedToggle seg;
        explicit ToggleRow (juce::Colour c) : seg ("OFF", "ON", c) {}
    };

    // SHAPE
    ixi::ui::Heading shapeHead { "Shape" };
    // each vertex's two values, in its colour
    Txt values { ixi::ui::mono (9.5f), QuadEditor::vertexColour (0) }, values2 { ixi::ui::mono (9.5f), QuadEditor::vertexColour (1) },
        values3 { ixi::ui::mono (9.5f), QuadEditor::vertexColour (2) }, values4 { ixi::ui::mono (9.5f), QuadEditor::vertexColour (3) };
    Btn importBtn { juce::String::fromUTF8 ("Import sound\xe2\x80\xa6"), Btn::dark(), 11.0f };
    Txt bufferInfo { ixi::ui::mono (9.0f), ixi::ui::muted };
    Txt volLbl, volVal { ixi::ui::mono (10.0f), ixi::ui::slate700, juce::Justification::centredRight };
    Txt chanceLbl, chanceVal { ixi::ui::mono (10.0f), ixi::ui::slate700, juce::Justification::centredRight };
    Txt detuneLbl, detuneVal { ixi::ui::mono (10.0f), ixi::ui::slate700, juce::Justification::centredRight };
    Txt speedLbl, speedVal { ixi::ui::mono (10.0f), ixi::ui::slate700, juce::Justification::centredRight };
    Txt rotLbl, rotVal { ixi::ui::mono (10.0f), ixi::ui::slate700, juce::Justification::centredRight };
    Txt fillLbl;
    Txt pointsHead { ixi::ui::sans (9.5f), ixi::ui::muted }, movementHead { ixi::ui::sans (9.5f), ixi::ui::muted };   // the parts of the card
    int shownRegionShape = -1;

    // SAMPLING
    ixi::ui::Heading samplingHead { "Sampling" };
    ixi::ui::Badge recBadge;
    RecMeter recMeter;
    Txt recSourceLbl;
    Txt recGainLbl, recGainVal { ixi::ui::mono (10.0f), ixi::ui::slate700, juce::Justification::centredRight };
    Btn recBtn { {}, Btn::danger(), 12.0f };
    ixi::ui::ConfirmButton clearBtn { "Clear all buffers", Btn::danger(), 11.0f };
    double lastRecTick = 0;
    bool recBlink = false;

    // the cards that fold: all but SAMPLING (sampling is WireSampler's centre)
    ixi::ui::Heading scenesHead { "Scenes" };
    ixi::ui::Badge scenesBadge;                        // closed: the one chosen
    Txt sceneTimeLbl, sceneTimeVal { ixi::ui::mono (10.0f), ixi::ui::slate700, juce::Justification::centredRight };
    bool sceneMoving = false;
    int armedScene = 0;   // the one chosen at the last sync
    ixi::ui::Heading sessionsHead { "Sessions" }, settingsHead { "Settings" };
    ixi::ui::Badge sessionsBadge, settingsBadge;       // closed: the session's name; the scale or the grid
    ixi::ui::ConfirmButton resetDefaultsBtn { "reset to default", Btn::danger(), 10.0f };   // the last row of SETTINGS
    juce::Rectangle<int> sessionsFold, settingsFold, shapeFold, scenesFold;   // the title lines
    std::array<bool, 4> laidOutOpen { { false, false, true, true } };   // as setCardOpen's numbers
    juce::String laidOutFor;   // the badges' widths and the cards' order of the last layout
    int peaksShown = -1;
    void foldHead (ixi::ui::Heading&, ixi::ui::Badge&, bool open, juce::Rectangle<int>& line, juce::Rectangle<int> card);
    int layShape (juce::Rectangle<int>), layScenes (juce::Rectangle<int>), laySampling (juce::Rectangle<int>), laySessions (juce::Rectangle<int>), laySettings (juce::Rectangle<int>);   // each card's bottom
    void syncFoldBadges();
    // SHAPE: the colours of the selected shapes before its title (one: 14 x 14; two or three: 9 wide each)
    juce::Rectangle<int> shapeHeadRow;
    std::vector<juce::Colour> chipColours;
    void placeShapeHead();
    Txt pitchLbl, pitchVal { ixi::ui::mono (10.0f), ixi::ui::slate700, juce::Justification::centredRight }, pitchScale;
    ixi::ui::RangeSlider pitchRange;
    Txt gridLbl;
    juce::ComboBox gridBox;
    Txt bgLbl;
    Btn bgBtn { {}, Btn::normal(), 10.0f }, guidesBtn { "Hide Guides (G)", Btn::normal(), 11.0f };
    bool laidOutImage = false;
    ToggleRow pitchRow { juce::Colour (0xff059669) }, syncRow { juce::Colour (0xff2563eb) }, smoothRow { juce::Colour (0xff059669) }, limiterRow { juce::Colour (0xff059669) };
    ixi::ui::Badge limiterBadge;      // how much it takes off, the most of the last second
    float limiterMost = 0;
    double limiterWhen = 0;

    int contentHeight = 900;
};

class InspectorComponent : public juce::Component
{
public:
    InspectorComponent (Model& m, juce::AudioProcessorValueTreeState& a) : content (m, a)
    {
        viewport.setViewedComponent (&content, false);
        viewport.setScrollBarsShown (true, false);
        viewport.setScrollBarThickness (8);
        addAndMakeVisible (viewport);
        // or a click on an empty part gives the keyboard to the panel's first menu, which takes the arrows (guide §10)
        for (juce::Component* c : { (juce::Component*) this, (juce::Component*) &viewport, (juce::Component*) &content })
            c->setMouseClickGrabsKeyboardFocus (false);
    }
    void paint (juce::Graphics& g) override { g.fillAll (ixi::ui::panel); }
    void resized() override
    {
        viewport.setBounds (getLocalBounds());
        content.setSize (getWidth() - (getHeight() < content.idealHeight() ? 8 : 0), content.idealHeight());
    }
    InspectorContent content;
private:
    juce::Viewport viewport;
};

} // namespace shell
