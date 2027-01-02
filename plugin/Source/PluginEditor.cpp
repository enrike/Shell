// WireSampler — editor. SPDX-License-Identifier: GPL-3.0-or-later
#include "PluginEditor.h"
#include "ui/HeldKeys.h"

using namespace juce;
using namespace shell;

ShellEditor::ShellEditor (ShellProcessor& p)
    : AudioProcessorEditor (p), proc (p), topBar (p), field (p.model),
      inspector (p.model, p.apvts)
{
    setLookAndFeel (&lnf);
    addAndMakeVisible (topBar);
    addAndMakeVisible (field);
    addAndMakeVisible (inspector);
    addAndMakeVisible (inspector.content.quad);   // over the field, at the top left (owner, as the original) until it is moved
    inspector.content.quad.onMove = [this] (Point<int> to)
    {
        // as a part of the room there is, so that it stays in when the window changes its size
        const auto& sq = inspector.content.quad;
        const auto room = Point<int> (std::max (1, field.getWidth() - sq.getWidth()), std::max (1, field.getHeight() - sq.getHeight())).toFloat();
        const auto at = (to - field.getPosition()).toFloat();
        proc.model.squareAt = { jlimit (0.0f, 1.0f, at.x / room.x), jlimit (0.0f, 1.0f, at.y / room.y) };
        placeSquare();
    };
    inspector.content.quad.onPlaceBack = [this] { proc.model.squareAt = Model::OWN_PLACE; placeSquare(); };
    addChildComponent (help);
    addChildComponent (toastView);
    toastView.relayout = [this] { toastView.placeIn (field.getBounds()); };

    topBar.onHelp = [this] { help.setVisible (! help.isVisible()); if (help.isVisible()) help.toFront (false); };
    topBar.onToggleInspector = [this] { toggleInspector(); };
    topBar.onFullScreen = [this] { setFullView (true); };
    addChildComponent (exitFullBtn);
    exitFullBtn.setTooltip ("Back to the top bar and the panel (Esc, V or F11)");
    exitFullBtn.onClick = [this] { setFullView (false); };
    auto& c = inspector.content;
    c.onToggleGuides = [this] { toggleGuides(); };
    c.onToggleSequence = [this] { toggleSequence(); };
    c.onToggleEditPaths = [this] { toggleEditPaths(); };
    c.onImport = [this] (std::set<int> t) { chooseSound (t); };
    c.onShapeMenu = [this] (int i) { field.showShapeMenu (i); };
    field.onImport = [this] (std::set<int> t) { chooseSound (t); };
    c.onSaveSession = [this] { saveSession(); };
    c.onImportSession = [this] { importSession(); };
    c.sessionRow.setSaveWithSounds ([this]
    {
        SafePointer<ShellEditor> safe (this);
        proc.model.store.saveWithSoundsDialog (chooser, lastSessionDir, "session", [safe, &m = proc.model] (const String& msg)   // twice: as it begins and as it ends
        {
            m.notifySessions();
            if (safe != nullptr) m.notifyToast (msg, m.store.messageIsError);
            else if (m.store.messageIsError) m.notifyProblem (msg);
        });
    });
    c.onLoadImage = [this] { chooseImage(); };
    proc.model.addListener (this);

    setWantsKeyboardFocus (true);
    setResizable (true, true);
    setResizeLimits (820, 560, 4000, 3000);
    // tall enough for the whole right panel without a scroll bar, never bigger than the screen
    int w = 1280, h = 960;
    if (auto* d = Desktop::getInstance().getDisplays().getPrimaryDisplay())
    {
        w = jmin (w, (int) d->userBounds.getWidth() - 40);
        h = jmin (h, (int) d->userBounds.getHeight() - 60);
    }
    ixi::ui::wheelOnlyScrolls (*this);   // over a slider the wheel scrolls the panel, it never changes a value (guide §3)
    setSize (jmax (820, w), jmax (560, h));
    if (const auto problem = proc.model.takeProblem(); problem.isNotEmpty()) toast (problem, true);   // found while there was no window
    startTimerHz (15);
}

ShellEditor::~ShellEditor()
{
    proc.model.removeListener (this);
    setLookAndFeel (nullptr);
}

void ShellEditor::paint (Graphics& g) { g.fillAll (ixi::ui::panel); }

void ShellEditor::paintOverChildren (Graphics& g)
{
    if (! dragging) return;
    g.fillAll (Colour (0xe6e5e7eb));
    g.setColour (ixi::ui::slate900);
    g.setFont (ixi::ui::sans (18.0f));
    g.drawText ("Drop an audio file on a shape (elsewhere: into the selected shapes), sessions or a PNG / JPG background image",
                getLocalBounds(), Justification::centred);
}

void ShellEditor::resized()
{
    auto r = getLocalBounds();
    if (fullView)
    {
        field.setBounds (r);
        placeSquare();
        exitFullBtn.setBounds (r.getRight() - 12 - 128, 10, 128, 26);
        help.setBounds (r);
        if (toastView.isVisible()) toastView.placeIn (field.getBounds());
        return;
    }
    topBar.setBounds (r.removeFromTop (44));
    if (inspectorVisible)
    {
        const int w = jlimit (300, 350, (int) (getWidth() * 0.25));
        inspector.setBounds (r.removeFromRight (w));
        r.removeFromRight (1);
    }
    field.setBounds (r);
    placeSquare();
    help.setBounds (getLocalBounds());
    if (toastView.isVisible()) toastView.placeIn (field.getBounds());
}

void ShellEditor::toggleInspector()
{
    inspectorVisible = ! inspectorVisible;
    inspector.setVisible (inspectorVisible);
    topBar.setInspectorVisible (inspectorVisible);
    resized();
}

void ShellEditor::setFullView (bool on)
{
    if (on == fullView) return;
    fullView = on;
    topBar.setVisible (! on);
    inspector.setVisible (! on && inspectorVisible);
    exitFullBtn.setVisible (false);
    field.cancelSoundDrag();
    inspector.content.cards.cancelDrag();
    resized();
    // the real full screen for the standalone's window (on Linux also _NET_WM_STATE_FULLSCREEN, guide template);
    // a plugin's window belongs to the host
    ixi::setWindowFullScreen (*this, proc.wrapperType, on);
    repaint();
    if (on) proc.model.notifyToast (String::fromUTF8 ("Full screen \xc2\xb7 Esc or V: back"));
    grabKeyboardFocus();
}

void ShellEditor::updateExitFullButton()
{
    if (fullView && isShowing()) updateExitFullButton (getMouseXYRelative(), ModifierKeys::currentModifiers.isAnyMouseButtonDown());
    else if (exitFullBtn.isVisible()) exitFullBtn.setVisible (false);
}

void ShellEditor::updateExitFullButton (Point<int> p, bool buttonDown)
{
    const bool show = fullView && ! dragging && ! buttonDown && getLocalBounds().contains (p) && p.y < 60;
    if (show != exitFullBtn.isVisible())
    {
        exitFullBtn.setVisible (show);
        if (show) exitFullBtn.toFront (false);
    }
}

void ShellEditor::toggleGuides()
{
    proc.model.guidesVisible = ! proc.model.guidesVisible;
    proc.model.notifySettings();
}

void ShellEditor::toggleSequence()
{
    proc.model.sequenceVisible = ! proc.model.sequenceVisible;
    proc.model.notifySettings();
}

void ShellEditor::toggleSquare()
{
    inspector.content.quad.cancelDrag();
    proc.model.squareVisible = ! proc.model.squareVisible;
    if (! proc.model.squareVisible) proc.model.notifyToast ("The points' window is hidden (Q shows it).");
    proc.model.notifySettings();
}

void ShellEditor::toggleEditPaths()
{
    auto& m = proc.model;
    field.cancelDrag();
    m.editPaths = ! m.editPaths;
    bool any = false;
    for (int i : m.selected) any = any || m.shapes[(size_t) i].moving();
    if (m.editPaths && ! any) m.notifyToast ("Edit Paths: select a shape that moves (hold Ctrl / Cmd and drag one to record its movement).");
    m.notifySettings();
}

void ShellEditor::placeSquare()
{
    // the original's edit window: 200 of the field's 600 units, at its top left. Right of the pitch ruler, under the "+ PITCH" label,
    // and left of the sequence bar; where that leaves no room, under the bar
    auto& square = inspector.content.quad;
    square.setVisible (proc.model.squareVisible && ! proc.model.selected.empty());   // a click on the background puts it away (owner)
    const float x = 46.0f, u = field.unitPx();
    float y = 36.0f, size = std::min (320.0f, 200.0f * u);
    if (const float room = field.barLeft() - x - 14.0f; field.barVisible() && room < size)
    {
        if (room >= 150.0f) size = room;
        else y = std::max (y, 165.0f * u);
    }
    auto r = Rectangle<float> (x, y, size, size + (float) QuadEditor::BAR).toNearestInt();
    if (const auto at = proc.model.squareAt; at.x >= 0)   // where the user has put it
        r.setPosition (roundToInt (at.x * (float) std::max (0, field.getWidth() - r.getWidth())), roundToInt (at.y * (float) std::max (0, field.getHeight() - r.getHeight())));
    square.setBounds (r + field.getPosition());
}

void ShellEditor::timerCallback()
{
    topBar.tick();
    inspector.content.tick();
    if (! fullView) maximise.remember (*this);   // kiosk bounds are not the window's own (guide §3)
    updateExitFullButton();
    keyStateChanged (false);
    const bool menuNow = Component::getNumCurrentlyModalComponents() > 0;
    if (menuOpen && ! menuNow && escapeReallyDown()) escDown = true;   // it closed the menu: its auto-repeat does nothing more
    menuOpen = menuNow;
    if (! focusedOnce && isShowing())   // once: the keys work without clicking first
    {
        focusedOnce = true;
        grabKeyboardFocus();
    }
}

// ---------------------------------------------------------------- keys
bool ShellEditor::keyStateChanged (bool)
{
    if (spaceDown && ! isKeyReallyDown (' ')) spaceDown = false;
    if (vDown && ! isKeyReallyDown ('v') && ! isKeyReallyDown ('V')) vDown = false;
    if (escDown && ! escapeReallyDown()) escDown = false;
    if (rDown && ! isKeyReallyDown ('r') && ! isKeyReallyDown ('R')) rDown = false;
    return false;
}

bool ShellEditor::keyPressed (const KeyPress& k)
{
    auto& model = proc.model;
    const auto mods = k.getModifiers();
    if (k == KeyPress::escapeKey)
    {
        // Esc never stops the sound nor a movement (guide §3): each press does one thing, the first that applies
        if (escDown) return true;   // held: its auto-repeat does not go on to the next step
        escDown = true;
        if (menuOpen) { menuOpen = false; return true; }   // the Esc that closed a menu, before the timer saw it
        const bool inTextBox = dynamic_cast<TextEditor*> (Component::getCurrentlyFocusedComponent()) != nullptr;
        grabKeyboardFocus();   // not unfocusAllComponents(): the keys would go to the window, not here (guide §10)
        if (field.cancelDrag() || inspector.content.quad.cancelDrag() || inspector.content.cards.cancelDrag()) return true;   // everything back as it was
        if (ModifierKeys::currentModifiers.isAnyMouseButtonDown()) return true;       // a slider being dragged: leave it
        if (help.isVisible()) { help.setVisible (false); return true; }
        if (inTextBox) return true;                                                   // left, keeping the selection
        if (fullView) { setFullView (false); return true; }
        model.clearSelection();
        return true;
    }
    if (dynamic_cast<TextEditor*> (Component::getCurrentlyFocusedComponent()) != nullptr && ! help.isVisible()) return false;
    const juce_wchar ch = CharacterFunctions::toLowerCase (k.getTextCharacter());
    if (help.isVisible())
    {
        if (ch == 'h' || ch == '?') { help.setVisible (false); return true; }
        return false;
    }
    if (k.isKeyCode (KeyPress::F11Key) && ! mods.isAnyModifierKeyDown()) { setFullView (! fullView); return true; }
    if ((mods.isCommandDown() || mods.isCtrlDown()) && CharacterFunctions::toUpperCase ((juce_wchar) k.getKeyCode()) == 'A') { model.selectAll(); return true; }
    if ((mods.isCommandDown() || mods.isCtrlDown()) && ! mods.isShiftDown() && ! mods.isAltDown() && CharacterFunctions::toUpperCase ((juce_wchar) k.getKeyCode()) == 'Z') { model.undoRecording(); return true; }
    if (mods.isCommandDown() || mods.isCtrlDown() || mods.isAltDown()) return false;

    const float step = (mods.isShiftDown() ? 5.0f : 1.0f);
    const float fw = field.stage().getWidth(), fh = field.stage().getHeight();
    if (k.isKeyCode (KeyPress::leftKey))  { model.nudgeSelected (-step / fw, 0); return true; }
    if (k.isKeyCode (KeyPress::rightKey)) { model.nudgeSelected (step / fw, 0); return true; }
    if (k.isKeyCode (KeyPress::upKey))    { model.nudgeSelected (0, step / fh); return true; }
    if (k.isKeyCode (KeyPress::downKey))  { model.nudgeSelected (0, -step / fh); return true; }
    if (k.getKeyCode() == KeyPress::spaceKey)
    {
        if (! spaceDown)   // auto-repeat does not toggle again
        {
            spaceDown = true;
            model.pressPlay();
            topBar.tick();
        }
        return true;
    }
    if (ch >= '1' && ch <= '8') { model.selectOnly ((int) (ch - '1')); return true; }
    switch (ch)
    {
        case 'h': case '?': help.setVisible (true); help.toFront (false); return true;
        case 'g': toggleGuides(); return true;
        case 'v':
            if (! vDown) { vDown = true; setFullView (! fullView); }   // held: the auto-repeat does not toggle again
            return true;
        case 's': toggleSequence(); return true;
        case 'q': toggleSquare(); return true;
        case 'e': toggleEditPaths(); return true;
        case 'r':
            if (! rDown) { rDown = true; model.toggleSampling(); }   // held: it does not start and stop again and again
            return true;
        default: break;
    }
    return false;
}

// ---------------------------------------------------------------- files
bool ShellEditor::isInterestedInFileDrag (const StringArray& files)
{
    for (auto& f : files)
        if (File (f).hasFileExtension ("json;ixisession;wav;mp3;ogg;flac;aiff;aif;m4a;aac;opus;webm;png;jpg;jpeg") || File (f).isDirectory()) return true;
    return false;
}

std::set<int> ShellEditor::dropTargetsAt (const StringArray& files, int x, int y)
{
    bool audio = false;
    for (auto& f : files)
        audio = audio || (! File (f).isDirectory() && ! ixi::SessionStore::isSessionFile (File (f)) && ! Model::isImageFile (File (f)) && isInterestedInFileDrag ({ f }));
    if (! audio || ! field.isVisible()) return {};
    const auto p = field.getLocalPoint (this, Point<int> (x, y)).toFloat();
    if (auto& square = inspector.content.quad; square.isVisible() && square.getBounds().contains (x, y)) return {};   // not a shape hidden under it
    if (! field.getLocalBounds().toFloat().contains (p) || field.slotAt (p) >= 0) return {};
    const int i = field.shapeAt (p);
    return i >= 0 ? proc.model.targetsFor (i) : std::set<int> {};
}

void ShellEditor::fileDragMove (const StringArray& files, int x, int y)
{
    const auto targets = dropTargetsAt (files, x, y);
    String label;
    if (targets.size() == 1)
        label = "Drop here: shape " + String (*targets.begin() + 1) + " (" + SHAPE_COLOUR_NAMES[*targets.begin()] + ") gets this sound";
    else if (targets.size() > 1)
        label = "Drop here: the " + String ((int) targets.size()) + " selected shapes get this sound";
    field.showDropTargets (targets, label);
    // over a shape the field stays visible (rings and a label); elsewhere the full-window overlay
    const bool overlay = targets.empty();
    if (overlay != dragging) { dragging = overlay; repaint(); }
}

void ShellEditor::filesDropped (const StringArray& paths, int x, int y)
{
    const auto targets = dropTargetsAt (paths, x, y);
    dragging = false;
    field.showDropTargets ({}, {});
    repaint();
    Array<File> files;
    for (auto& p : paths)
    {
        File f (p);
        if (! f.isDirectory()) { files.add (f); continue; }
        for (auto& c : f.findChildFiles (File::findFiles, false))
            if (! Model::isImageFile (c)) files.add (c);   // a sample folder's cover is not a background (guide §3)
    }
    openFiles (files, targets);
}

void ShellEditor::openFiles (const Array<File>& files, std::set<int> soundTargets)
{
    auto& model = proc.model;
    Array<File> audio, sessions;
    for (auto& f : files)
    {
        if (Model::isImageFile (f)) { model.loadBackgroundImage (f); continue; }   // the field's background image (guide §3)
        if (ixi::SessionStore::isSessionFile (f)) sessions.add (f);
        else audio.add (f);
    }
    if (! sessions.isEmpty())
    {
        int index = -1;
        const String imported = model.store.importFiles (sessions, index);
        bool isError = model.store.messageIsError;
        String msg = imported;
        if (index >= 0)
        {
            msg = model.selectSession (index);
            isError = isError || model.store.messageIsError;
            if (imported.contains ("Not WireSampler sessions")) msg << " " << imported.fromFirstOccurrenceOf ("Not WireSampler sessions", true, false);
        }
        model.notifySessions();
        model.notifyToast (msg, isError);
    }
    if (! audio.isEmpty())
    {
        // one sound per drop: dropped on a shape, it (or its selection); elsewhere the selected shapes (all of them
        // when none is selected, guide §3). The targets go with the asynchronous load, so a selection change meanwhile does not move it.
        model.importInto (soundTargets.empty() ? model.cardTargets() : soundTargets, audio.getFirst());   // none selected: all
        if (audio.size() > 1) model.notifyToast ("Only the first file was imported (" + audio.getFirst().getFileName() + ").");
    }
}

void ShellEditor::chooseSound (std::set<int> targets)
{
    chooser = std::make_unique<FileChooser> ("Import a sound", File::getSpecialLocation (File::userMusicDirectory),
                                             // both cases: zenity / kdialog (Linux) match the patterns case-sensitively
                                             "*.wav;*.mp3;*.ogg;*.flac;*.aiff;*.aif;*.m4a;*.aac;"
                                             "*.WAV;*.MP3;*.OGG;*.FLAC;*.AIFF;*.AIF;*.M4A;*.AAC");
    SafePointer<ShellEditor> safe (this);
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                          [safe, targets] (const FileChooser& fc)
                          {
                              if (safe != nullptr && fc.getResult() != File()) safe->proc.model.importInto (targets, fc.getResult());
                          });
}

void ShellEditor::chooseImage()
{
    chooser = std::make_unique<FileChooser> ("Background image (a score, a map, a photo...)", File::getSpecialLocation (File::userPicturesDirectory),
                                             ixi::BackImage::kPatterns);
    SafePointer<ShellEditor> safe (this);
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                          [safe] (const FileChooser& fc)
                          {
                              if (safe != nullptr && fc.getResult() != File()) safe->proc.model.loadBackgroundImage (fc.getResult());
                          });
}

void ShellEditor::saveSession()
{
    // as SessionStore::saveWithDialog, but the buffers are written as WAV next to the session (Model::saveSessionTo)
    auto& model = proc.model;
    chooser = std::make_unique<FileChooser> ("Save WireSampler session", lastSessionDir.getChildFile (model.store.suggestedFileName ("session")),
                                             "*.json;*.JSON");
    SafePointer<ShellEditor> safe (this);
    chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::warnAboutOverwriting,
                          [safe] (const FileChooser& fc)
                          {
                              if (safe == nullptr || fc.getResult() == File()) return;
                              safe->lastSessionDir = fc.getResult().getParentDirectory();
                              const auto msg = safe->proc.model.saveSessionTo (fc.getResult());
                              safe->proc.model.notifyToast (msg, safe->proc.model.store.messageIsError);
                          });
}

void ShellEditor::importSession()
{
    SafePointer<ShellEditor> safe (this);
    proc.model.store.importWithDialog (chooser, lastSessionDir, [safe] (int index, const String& msg)
    {
        if (safe == nullptr) return;
        auto& m = safe->proc.model;
        String text = msg;
        bool isError = m.store.messageIsError;   // of the import; selecting sets it again
        if (index >= 0)
        {
            text = m.selectSession (index) + " " + msg;
            isError = isError || m.store.messageIsError;
        }
        m.notifySessions();
        m.notifyToast (text, isError);
    });
}
