// Shell — quick help. SPDX-License-Identifier: GPL-3.0-or-later
#include "HelpOverlay.h"

namespace shell
{
using namespace juce;
using namespace ixi::ui;

const char* const HELP_TEXT = R"(THE IDEA
Shell is a live looping sampler. It records the sound that comes in, a few beats at a time, into eight buffers, and plays the eight buffers in loops at once. Each buffer belongs to one of the eight shapes on the field. Where a shape is sets how its loop sounds: bottom <-> top = pitch (from the minimum to the maximum of the Pitch Range, -12 to +12 semitones by default), left <-> right = pan. Its size is its volume (mouse wheel over it, or Volume in the SHAPE card). The shape itself, a square whose four corners can be pulled in, is the loop's effect: Flanger + Tremolo, Filter + Delay or Granular / Stutter, chosen per shape. Its fill colour colours the sound (dark = darker, light = brighter, saturated = drive) and its rotation sets how fast the effect moves.

GET STARTED
- Press Play (top bar, or Space). The first time, the eight buffers hold the eight sounds of the first Shell (2003), so it already sounds; sampling records over them, and Clear all buffers empties them. They do not come back by themselves.
- Click sample -> at the top of the field (or press R): on the next beat slot 1 records, and when it ends its sound goes to the black shape; then slot 2, to the red one... round the eight, again and again, until you click it (or R) again. Each buffer loops as soon as it has sound.
- Or right-click a shape and import a sound file into its buffer, or drop an audio file on a shape: it gets the sound (a selected shape: the whole selection). Dropped elsewhere it goes to the selected shapes (all of them when none is selected). One sound per drop.
- With sounds in the buffers, pick a preset in the SESSIONS card (1 Calm to 4 Extreme) to hear what Shell can do with them.
- Move the shapes. Pull the corners of the square in the SHAPE card, pick its Effect, give it a Fill, turn it.

THE SEQUENCE BAR (top of the field, as the original)
- sample -> : sampling on / off (R). Red while on.
- 120 bpm: drag it up / down to change the tempo (30 to 300 bpm). In a plugin with Sync to host on, the host's tempo is used. The dot after it is a silent metronome: it lights up on each beat while Shell plays (red while sampling).
- The eight squares are the eight slots: how long each recording is. They are not tied to the shapes: when a slot ends, its sound goes to the next shape that is not protected (the green line), each round at its own pace. Until then the shape keeps the sound it had; Stop drops a recording that is not complete. Eight slots can feed one shape, or two slots the eight. Drag a square down to make the slot longer: 1 to 12 beats (the number above it). Right-click: the slot off (faint) or on; a slot that is off is skipped. While sampling the numbers are red. The one that records counts down its beats (4, 3, 2, 1) while a red bar falls from it to its square; when it gets there, the square is green for a moment and the green line comes out.
- beat / bar, under the tempo: what the slots' numbers count, beats or bars of 4 beats. Bars give long recordings without a slow tempo: at 120 bpm, 5 to 8 bars last 10 to 16 seconds.
- A new length (or tempo) is used the next time that slot records. Protected shapes keep their sound. One slot at least stays on, and one shape at least unprotected.
- Hide Sequence (S, or the button in the SAMPLING card) hides the bar: it is neither drawn nor clickable, and sampling goes on.

SHAPES
- Click selects a shape (the SHAPE card acts on it); click on empty space: none selected (the card acts on all); Shift / Ctrl / Cmd + click adds or removes; drag on empty space to box-select. Ctrl / Cmd + A selects all. Keys 1 to 8 show and select shape 1 to 8.
- Drag a shape to move it (the selected shapes move together and stop at the edges); Shift + drag keeps to the main direction (only pitch or only pan). Mouse wheel over a shape: its volume and size; Ctrl / Cmd + mouse wheel: its rotation (over a selected one: every selected shape; Shift: finer). Arrow keys move the selection (Shift: faster). With a pitch Grid, a dragged shape sticks to it.
- Hold M and drag a shape to record its movement: let go and the shape replays it in a loop, also with the editor closed. Dragging it again stops it, and so does Clear movement in the SHAPE card; a click only selects it (while it moves, a quick press is always a click: to drag it, hold the button a moment).
- Edit Paths (E, or its button in the SHAPE card): the movement of the selected shapes is drawn on the field with a few points (the solid one is where it starts). Drag a point and the line goes with it; the shape goes on moving and keeps its timing. Esc while dragging: as it was.
- Double-click a shape: back to the square (no effects; its vertices stop moving).
- Drag a shape with the right button (Ctrl + drag on a Mac) onto another to copy its sound (buffer, region and reverse; not its place, volume or pitch); onto a selected shape, every selected shape gets it. With Shift, copy all: the sound and its volume, effect, fill, detune, rotation, speed, square and vertex movements; not its place, its movement on the field, mute or lock. The label next to the pointer says which. Esc cancels.
- Right-click a shape (the menu opens when you let go): mute, reverse sound, import sound, copy sound to or copy all to another shape, clear sound (empties its buffer), protect sound (sampling skips it), effect, snap to pitch 0, stop movement, stop vertex paths, reset shape (the square), random shape; and for all eight: stop / play, stop all movements, random places. On a selected shape the menu (and the double-click) acts on every selected shape; on another shape it selects that one first.
- A muted shape is faint; a protected one has a small umbrella. A green line and frame: it has just got a recording. The line under a shape shows where its loop is playing (red up to the play position in its region) and vibrates with its sound, as an oscilloscope: what you see is what that shape sounds like now, with its effects and volume. Hover a shape to see its pitch, pan, volume, buffer, fill, rotation and effect values.

THE SHAPE CARD
- The card acts on the selected shapes, or on all eight when none is selected. The badge on the right says it: SHAPE 3 GREEN, 3 SHAPES, or ALL SHAPES in amber (none selected, or all eight).
- The eight buttons select a shape (Shift / Ctrl / Cmd + click adds or removes; right-click: its menu).
- With several shapes: Mute, Reverse and Protect are lit only when every one is on, and a click sets them all; Volume shows the loudest and moves them all keeping their differences in dB (double-click: all to the default); Effect says (mixed) when they differ; Reset and Random reset or randomise each one; a drag on the square moves the same vertex (or the four) the same way in each, and the Region is the same part of each buffer. The square and the region show one of the selected shapes; with none selected they are disabled (Region says "Select a shape").
- Effect: what the square drives, per shape. Fill: the colour inside the shape and its opacity (click the swatch; right-click or No fill: none). Its lightness is a tone (dark = low-pass, light = high-pass, mid grey = neutral), its saturation a drive (soft clipping); the more opaque, the stronger. Its hue is the stereo phase of the effect's movement: red = both sides move together, yellow / green = the right side a little behind, cyan = opposite (the tremolo pans, the flanger and the filter turn round you), blue / magenta = the right side a little ahead; in Granular / Stutter it spreads the grains across the stereo. Grey or no fill: no stereo phase; the more saturated and opaque, the stronger.
- The square: the window at the top left of the field, with the selected shape in large; a click on the background puts it away (Q, or Hide Square in the card: never shown). The shapes under it are seen through it; to reach one, hide it. Drag a corner (a vertex) to pull it in from its corner, or drag inside to move the four. The further a vertex is from its corner, the stronger its value (1H = vertex 1 across, 1V = vertex 1 up / down...). The values are in the card; hover the square to see what they do in the shape's effect:
  Flanger + Tremolo: 1H tremolo rate, 1V tremolo depth, 2H flanger delay, 2V feedback, 3H flanger depth, 3V flanger speed, 4H flanger level (4V does nothing, as in the original).
  Filter + Delay: 1H low-pass, 1V resonance, 2H high-pass, 2V filter LFO depth, 3H filter LFO speed, 3V delay time (1/16 to 1 beat), 4H delay level, 4V ping-pong feedback.
  Granular / Stutter: 1H stutter length (beats), 1V stutter amount, 2H grain size, 2V grain density, 3H grain position spread, 3V grain pitch spread, 4H grain level, 4V reversed grains.
  Copies (being tried): each vertex is a copy of the shape's loop, louder the farther from its corner. Across: how late it comes, from 0 at the left to 2 beats at the right. Up / down: its pitch, the shape's own on the middle line, up to an octave over and under (on the notes of the Scale grid, if it is on). The card says what each one is. The fill's hue spreads them left and right; the rotation does nothing.
  An untouched square is dry in every mode. Hold M and drag to record the vertex (or the four) and replay it. Double-click: the square. Right-click a vertex: reset it, stop its movement or start it again.
- Clear movement: clears the recorded movement of the shapes the card acts on, on the field and of their vertices; they stay where they are now. Off when nothing moves. To stop every movement at once, select none (Esc) and click it.
- Isolate: only the selected shapes are heard; select another and you hear that one. A click on the background changes nothing: the last ones go on alone. To find out what each shape does.
- Mute, Reverse, Protect, Reset (the square), Random (a random shape). Volume: the shape's volume, also its size on the field (double-click: the default). Detune: at random, up to +/-100 cents, another at every start and every repetition (so the loop leaves the beat). Rotation: the shape turned, -180 to +180 degrees; the speed of its effect's movement (LFOs, grains), x0.25 to x4 (double-click: 0; also Ctrl / Cmd + mouse wheel). Speed: how fast its recorded movements replay, x0 (still) to x2 (double-click: x1, as recorded).
- Region (Start / End): the part of the buffer that loops. Drag the handles or the band; double-click or Full: the whole buffer. A new recording keeps the region.
- Import sound: a file into the buffers of the shapes the card acts on (all eight when none is selected). Files keep their own length. The next round of sampling records over them; Protect keeps them.
- Clear sound: empties the buffers of the shapes the card acts on; the shape, its effect and its movements stay (all eight when none is selected: click twice).

SAMPLING
- Source: Input 1, Input 2, Input 1+2 (stereo), Shell output or Input + Shell output. The inputs are the ones chosen in Options > Audio/MIDI Settings; in a plugin, the track's input. The input is never heard through Shell: what you hear is the loops.
- Gain: the level of what is sampled, one value per source (double-click: its default). Shell output and Input + Shell output start at +11.8 dB, what a shape loses when it plays a recording (volume 0.8 and the mix of the eight), so sampling the output again and again keeps the level; the inputs start at 0 dB. The meter shows the level after Gain.
- Sample (R) / Stop (R): the same as sample -> on the field. Stop (Space) also stops sampling.
- Clear all buffers (click twice). Hide Sequence (S): the bar at the top of the field.

SESSIONS
- The cards of the panel move: drag one by the small bar at its top. SHAPE, SESSIONS and SETTINGS fold: click their title line, or double-click the bar (the last two start closed). reset to default puts them back. Closed, SESSIONS shows the session's name and SETTINGS the grid or scale. They stay as you leave them. SAMPLING is always open.
- Presets: 1 Calm, 2 Rhythm, 3 Melody and 4 Extreme are in the Session menu from the start. They set the shapes, the effects, the sequence and the settings, but keep your sounds and your background image; with nothing loaded, load or record a sound to hear them. x takes one off the list (to bring it back, import its file from the presets folder of github.com/enrike/Shell); Save after changing one writes a new file.
- Session: Save writes a .json file with the settings, the shapes (place, square, effect, fill, detune, rotation, paths, speed, region), the sequence and the eight buffers: buffers that only exist in Shell are written as WAV next to it (<session>-buffer1.wav...), imported ones are found by their path. Import (or drop the .json files on the window) brings sessions in. Saved and imported sessions go to the menu; pick one to load it; x takes it off the list, its file stays. new session (click twice): empty buffers, shapes at random places and the default settings.
- The plugin state saved by your DAW keeps everything, the buffers included (as WAV files in Music/Shell/state).

SETTINGS
- Pitch Range: the pitch at the bottom and top edges (-36 to +36 st; drag between the two to move the whole range; double-click: +/-12). Grid: what a dragged shape sticks to (Off, Cents, Scale, Harmonic); Scale and Harmonic also keep every shape's pitch on the grid. There are 16 scales: Chromatic, Major, Minor, Dorian, Lydian, Pentatonic, Minor pentatonic, Hirajoshi, Whole tone, Phrygian, Spanish, Harmonic minor, Pelog (its notes lie between the semitones, as in a gamelan), Iwato, Bhairav and Diminished; the root is the sound's own pitch.
- Background image: a picture of yours behind the field, to play over a score, a graphic score, a map or a photo. Image: Load Image (PNG or JPG; or drop one on the window), x removes it. Amount mixes it with the background colour so the shapes and the guides read well (double-click: 35 %). Fit: Stretch (each shape stays on the same point of the image when the window changes size) or Crop (keeps its proportions). It is only seen: it never changes the sound. Sessions keep a link to the file, not a copy, as with imported sounds: keep the picture next to the session file, or where it was. If it is not found, the field shows its plain colour, a red message says which file is missing and the session keeps the link. reset to default and new session remove it.
- Background, Hide Guides (G). Effects off: every buffer plays dry. Pitch off: every buffer at its own pitch. Sync to host (plugin): the host's tempo and transport. Smooth loops: the end of a loop is fitted to its beginning, so a held tone goes on without a knock (its pitch moves a few cents); off, it is cut where it ends. Limiter: the output never goes over 0 dBFS; what is under it sounds the same. An amber label says how much it turns the volume down: with a lower Vol it goes away. On or off, the output is 3 ms late. reset to default (click twice, the last row): the default settings, keeping the buffers and the shapes.

TOP BAR
- Play / Stop; the tempo, or REC n/8 while sampling; L/R meters in dBFS with peaks (click to reset); master Vol (double-click: 0 dB); Rec WAV records the master output (24-bit) to Music/Shell; Help; the panel button (hides or shows the panel); the full screen button (V or F11): only the field, for playing live or projecting (in a plugin, it fills the plugin's window); Esc, V, F11 or Exit Full Screen (top right, with the pointer near the top) come back without stopping anything.

SHORTCUTS
Space ................. Play / stop
R ..................... Sampling on / off
1 ... 8 ............... Select shape 1 ... 8
Arrows (+Shift) ....... Move the selected shapes
Ctrl / Cmd + A ........ Select all shapes
Shift + drag .......... Move only across or only up / down
M + drag .............. Record the movement (shape or vertex)
Double-click .......... Back to the square
Right click ........... Shape menu / slot on-off / vertex menu
Right-drag ............ Copy a shape's sound onto another shape (or the selection); + Shift: copy all
Mouse wheel ........... Volume (size) of the shape under it
Ctrl / Cmd + wheel .... Rotation (effect speed) of the shape under it
G ..................... Show / hide guides
Q ..................... Show / hide the square
S ..................... Show / hide the sequence bar
V / F11 ............... Full screen (only the field) / back
Esc ................... One step back: cancel a drag / close this help / leave a text box / leave full screen / select none
H / ? ................. This help
In a narrow window the top bar leaves out the peaks, the value of Vol and the tempo, in that order.
Esc never stops the sound, a recording or a movement: Space stops the sound.

Shell was first made by ixi software in 2003 (Macromedia Director and Pure Data); this is its JUCE version, by www.ixi-audio.net.
Shell is free software under the GNU GPL v3 or later.)";

HelpOverlay::HelpOverlay()
{
    body.setMultiLine (true, true);
    body.setReadOnly (true);
    body.setScrollbarsShown (true);
    body.setCaretVisible (false);
    body.setFont (sans (12.5f));
    body.setColour (TextEditor::backgroundColourId, Colours::white);
    body.setColour (TextEditor::outlineColourId, Colours::transparentBlack);
    body.setColour (TextEditor::focusedOutlineColourId, Colours::transparentBlack);
    body.setColour (TextEditor::textColourId, slate700);
    body.setText (String::fromUTF8 (HELP_TEXT), false);
    body.setWantsKeyboardFocus (false);
    addAndMakeVisible (body);
    closeBtn.onClick = [this] { setVisible (false); };
    addAndMakeVisible (closeBtn);
}

void HelpOverlay::paint (Graphics& g)
{
    g.fillAll (slate900.withAlpha (0.45f));
    g.setColour (Colours::white); g.fillRoundedRectangle (panelArea.toFloat(), 8.0f);
    g.setColour (slate800); g.drawRoundedRectangle (panelArea.toFloat().reduced (0.5f), 8.0f, 1.0f);
    g.setColour (slate900); g.setFont (sans (15.0f, true));
    g.drawText ("Shell", panelArea.getX() + 16, panelArea.getY() + 10, 100, 22, Justification::centredLeft);
    g.setColour (muted); g.setFont (sans (11.0f));
    g.drawText ("quick help", panelArea.getX() + 66, panelArea.getY() + 10, 100, 22, Justification::centredLeft);
    g.setFont (mono (9.0f));
    g.drawText ("Esc to close", panelArea.getRight() - 116, panelArea.getY() + 10, 100, 22, Justification::centredRight);
    g.setColour (slate200);
    g.fillRect (panelArea.getX(), panelArea.getY() + 40, panelArea.getWidth(), 1);
    g.fillRect (panelArea.getX(), panelArea.getBottom() - 48, panelArea.getWidth(), 1);
}

void HelpOverlay::resized()
{
    panelArea = getLocalBounds().reduced (16).withSizeKeepingCentre (std::min (680, getWidth() - 32), std::min (760, (int) (getHeight() * 0.88)));
    body.setBounds (panelArea.getX() + 12, panelArea.getY() + 44, panelArea.getWidth() - 24, panelArea.getHeight() - 96);
    closeBtn.setBounds (panelArea.getRight() - 16 - 70, panelArea.getBottom() - 38, 70, 28);
}

} // namespace shell
