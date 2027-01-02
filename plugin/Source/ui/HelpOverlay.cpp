// WireSampler — quick help. SPDX-License-Identifier: GPL-3.0-or-later
#include "HelpOverlay.h"

namespace shell
{
using namespace juce;
using namespace ixi::ui;

const char* const HELP_TEXT = R"(THE IDEA
WireSampler is a live looping sampler. It records the sound that comes in, a few beats at a time, into eight buffers, and plays the eight buffers in loops at once. There are eight shapes on the field, and each one plays its own buffer. How long each recording is comes from the sequence at the top, eight slots that are not tied to the shapes: two slots can feed the eight shapes, or eight slots two shapes. Where a shape is sets how its loop sounds: bottom <-> top = pitch (from the minimum to the maximum of the Pitch Range, -12 to +12 semitones by default), left <-> right = pan. Its size is its volume (mouse wheel over it, or Volume in the SHAPE card). Up to four points can be pulled out of each shape, and each one adds a voice: the same sound, coming in later and at another pitch. Its fill colour colours the sound (dark = darker, light = brighter, saturated = drive; from red to violet, low or high frequencies stand out).

GET STARTED
- Press Play (top bar, or Space). The first time, the eight buffers hold the eight sounds of the first Shell (2003), so it already sounds; sampling records over them, and Clear all buffers empties them. They do not come back by themselves.
- Click sample -> at the top of the field (or press R): on the next beat the first slot records, and when it ends its sound goes to the first shape; then the next slot, to the next shape, again and again, until you click it (or R) again. The slots that are off and the protected shapes are skipped, and slots and shapes go round each at their own pace. A shape loops as soon as its buffer has sound.
- Or right-click a shape and import a sound file into its buffer, or drop an audio file on a shape: it gets the sound (a selected shape: the whole selection). Dropped elsewhere it goes to the selected shapes (all of them when none is selected). One sound per drop.
- With sounds in the buffers, pick a preset in the SESSIONS card (1 Calm to 4 Extreme) to hear what WireSampler can do with them.
- Move the shapes. Select one and pull points out of it in the window at the top left, give it a Fill, turn it.

THE SEQUENCE BAR (top of the field, as the original)
- sample -> : sampling on / off (R). Red while on.
- 120 bpm: drag it up / down to change the tempo (30 to 300 bpm). In a plugin with Sync to host on, the host's tempo is used. The dot after it is a silent metronome: it lights up on each beat while WireSampler plays (red while sampling).
- The eight squares are the eight slots: how long each recording is. They are not tied to the shapes: when a slot ends, its sound goes to the next shape that is not protected (the green line), each round at its own pace. Until then the shape keeps the sound it had; Stop drops a recording that is not complete. Eight slots can feed one shape, or two slots the eight. Drag a square down to make the slot longer: 1 to 12 beats (the number above it). Right-click: the slot off (faint) or on; a slot that is off is skipped. While sampling the numbers are red. The one that records counts down its beats (4, 3, 2, 1) while a red bar falls from it to its square; when it gets there, the square is green for a moment and the green line comes out.
- beat / bar, under the tempo: what the slots' numbers count, beats or bars of 4 beats. Bars give long recordings without a slow tempo: at 120 bpm, 5 to 8 bars last 10 to 16 seconds.
- A new length (or tempo) is used the next time that slot records. Protected shapes keep their sound. One slot at least stays on, and one shape at least unprotected.
- Hide Sequence (S, or the button in the SAMPLING card) hides the bar: it is neither drawn nor clickable, and sampling goes on.

SHAPES
- Click selects a shape (the SHAPE card acts on it); click on empty space: none selected (the card acts on all); Shift / Ctrl / Cmd + click adds or removes; drag on empty space to box-select. Ctrl / Cmd + A selects all. Keys 1 to 8 show and select shape 1 to 8.
- Drag a shape to move it (the selected shapes move together and stop at the edges); Shift + drag keeps to the main direction (only pitch or only pan). Mouse wheel over a shape: its volume and size; Ctrl / Cmd + mouse wheel: its rotation (over a selected one: every selected shape; Shift: finer). Arrow keys move the selection (Shift: faster). With a pitch Grid, a dragged shape sticks to it (Scale, Harmonic: up / down go from note to note).
- Hold Ctrl (Cmd on a Mac) and drag a shape to record its movement: let go and the shape replays it in a loop, also with the editor closed. Dragging it again stops it, and so does Clear movement in the SHAPE card; a click only selects it (while it moves, a quick press is always a click: to drag it, hold the button a moment).
- Edit Paths (E, or its button in the SHAPE card): the movement of the selected shapes is drawn on the field with a few points (the solid one is where it starts). Drag a point and the line goes with it; the shape goes on moving and keeps its timing. Esc while dragging: as it was.
- Double-click a shape: removes its points, the loop alone.
- Drag a shape with the right button (Ctrl + drag on a Mac) onto another to copy its sound (buffer, region and the loop's way; not its place, volume or pitch); onto a selected shape, every selected shape gets it. With Shift, copy all: the sound and its volume, fill, detune, rotation, speed, points and their movements; not its place, its movement on the field, mute or Protect. The label next to the pointer says which. Esc cancels.
- Right-click a shape (the menu opens when you let go): mute, loop (forward, reverse, mirror; free, on a beat, on a bar), import sound, copy sound to or copy all to another shape, clear sound (empties its buffer), protect sound (sampling skips it), snap to pitch 0, stop movement, stop the points' movement, remove all points, random points; and for all eight: stop / play, stop all movements, random places. On a selected shape the menu (and the double-click) acts on every selected shape; on another shape it selects that one first.
- A muted shape is faint; a protected one has a small umbrella. A green line and frame: it has just got a recording. The line under a shape shows where its loop is playing (red up to the play position in its region) and vibrates with its sound, as an oscilloscope: what you see is what that shape sounds like now, with its points, fill and volume. Hover a shape to see its pitch, pan, volume, buffer, fill, rotation and points.

SAMPLING
- Source: Input 1, Input 2, Input 1+2 (stereo), WireSampler output or Input + WireSampler output. The inputs are the ones chosen in Options > Audio/MIDI Settings; in a plugin, the track's input. The input is never heard through WireSampler: what you hear is the loops. Without an audio input only WireSampler output can be sampled; WireSampler says so and keeps the loops.
- Gain: the level of what is sampled, one value per source (double-click: its default). WireSampler output and Input + WireSampler output start at +11.8 dB, what a shape loses when it plays a recording (volume 0.8 and the mix of the eight), so sampling the output again and again keeps the level; the inputs start at 0 dB. The meter shows the level after Gain.
- Sample (R) / Stop (R): the same as sample -> on the field. Stop (Space) also stops sampling.
- Overdub: what is sampled is added to the sound that the shape has, instead of replacing it, so that it builds up round after round. What was there goes down a little each time (1.4 dB), or it would end up too loud. The slot says how long the result is, as always: what was there is cut if it is longer, and goes round if it is shorter. Protect a shape to keep its sound. With WireSampler output as the source, what you hear is added to itself: lower the Gain.
- Undo (Ctrl / Cmd + Z): the last recording goes, and its shape has the sound of before again. Once more: the recording before it, in another shape (one for each shape). An import, or emptying a shape, is not undone.
- Clear all buffers (click twice). Hide Sequence (S): the bar at the top of the field.

)"   // in parts: the Windows compiler takes some 16000 bytes in each
R"(THE POINTS' WINDOW
- It is at the top left of the field, with the selected shape in large; the shapes under it are seen through it. Click the background and it goes away (Q: never shown, or shown again). Drag it by the strip at its top to put it anywhere on the field; double-click the strip: back to its place.
- A shape starts with no points: its loop alone. Drag from the starting point, the dot with a + at the left, to pull a point out, up to four. Each point is one more voice: the same sound, coming in later and at its own pitch.
- Up / down: its pitch. The line across the middle is the shape's own; up to an octave over and under (on the notes of the Scale grid, if it is on).
- Across: when it comes in. The window measures beats, with their numbers at the bottom, and a point goes from one quarter of a beat to the next. Half way in the sound is half the sound, whatever the pitch of the shape, its length and the tempo. While you drag a point, its pitch and its time are written beside it.
- The red line is where the loop is. A point sounds when the line goes by it, once in each repetition. A voice higher than the shape ends before, and there is silence until the next time; a lower one is cut when it comes in again. What sounds already goes on while you drag its point: the new time counts from the next one.
- What begins to sound is a square on its corner for a moment, here and on the field: a point, or the starting point for the loop itself.
- Free: the window has the beats that the sound needs. If the sound ends before the last of them, it is grey after it, and no point can be there.
- Beat, Bar: the window has the whole repetition, and the grey is the silence until the next one. Points can be there too: with a short sound and Bar, they make a rhythm.
- Mirror: the red line goes, and comes back over the same sound. A point sounds both times, the second one backwards.
- Drag a point to move it, or drag inside to move them all. Mouse wheel over a point: its volume, also its size (Shift: finer). To remove it, drag it back to the starting point, or double-click it; double-click anywhere else: remove them all.
- Hold Ctrl / Cmd and drag to record the movement of a point (or of them all) and replay it; a red ring round it = it replays one. Up and down it changes its note; across, what counts is where it is when it meets the red line (with Beat and Bar, where it is when the repetition begins). Right-click a point: remove it, full volume, start or stop its movement.

THE SHAPE CARD
- The card acts on the selected shapes, or on all eight when none is selected. The badge on the right says it: SHAPE 3 GREEN, 3 SHAPES, or ALL SHAPES in amber (none selected, or all eight).
- The eight buttons select a shape (Shift / Ctrl / Cmd + click adds or removes; right-click: its menu).
- With several shapes: Mute and Protect are lit only when every one is on, and a click sets them all; the button of the loop says Mixed when they differ, and a click then sets them all to Forward; Volume shows the loudest and moves them all keeping their differences in dB (double-click: all to the default); Reset and Random act on each one; a drag in the points' window moves the same point (or all of them) the same way in each, or pulls a new one out in each, and the Region is the same part of each buffer. The points and the region show one of the selected shapes; with none selected they are disabled (Region says "Select a shape").
- Mute. Isolate: only the selected shapes are heard; select another and you hear that one. A click on the background changes nothing: the last ones go on alone. Protect: sampling does not record over its sound.
- Forward / Reverse / Mirror: how the loop plays, a click goes to the next; Mirror goes there and back, so a repetition is twice as long.
- Free / Beat / Bar: when each repetition begins, a click goes to the next. Free: as soon as the one before ends, so shapes of different pitches drift apart. Beat or Bar: on the next beat, or the next bar of 4 beats, with silence until then.
- Volume: also its size on the field (double-click: the default). Detune: at random, up to +/-100 cents, another at every start and every repetition (so the loop leaves the beat).
- Fill: the colour inside the shape and its opacity (click the swatch; right-click or No fill: none; Random Colour: any, each shape its own). Its lightness is a tone (dark = low-pass, light = high-pass, mid grey = neutral), its saturation a drive (soft clipping); the more opaque, the stronger. Its hue chooses the frequencies that stand out: red = low (180 Hz), then yellow, green and blue, to violet = high (4500 Hz); the magentas come back down to red. The hue also spreads the voices of the points: red = all in the middle, cyan = points 1 and 3 to one side, 2 and 4 to the other, the colours between them, less. Grey or no fill: neither.

POINT VOICES (in the SHAPE card; without points, nothing here changes the sound)
- What each point is: its pitch against the shape's, and when it comes in: +7 st, 1/2 beat.
- Chance: how often the points sound, at random: each time, each one sounds or not, on its own (100 %: always; 33 %: one time in three or so; double-click: 100 %). The shape's own loop always sounds.
- Rotation: turns the points round the middle of their window, 0 to 360 degrees: each one sounds as where it gets to, as if it had been dragged there; the starting point stays (double-click: 0; also Ctrl / Cmd + mouse wheel).
- Reset removes the points. Random: one to four points at random.

MOVEMENT (in the SHAPE card)
- Edit Paths (E): the recorded movements of the selected shapes, drawn on the field with points to drag.
- Clear movement: clears the recorded movements, on the field and of the points; everything stays where it is now. Off when nothing moves. To stop every movement at once, select none (Esc) and click it.
- Speed: how fast they replay, x0 (still) to x2 (double-click: x1, as recorded). The sound keeps its own speed.

THE SOUND OF A SHAPE (at the bottom of the card)
- Region (Start / End): the part of the buffer that loops. Drag the handles or the band; double-click or Full: the whole buffer. A new recording keeps the region.
- Import sound: a file into the buffers of the shapes the card acts on (all eight when none is selected). Files keep their own length. The next round of sampling records over them; Protect keeps them.
- Clear sound: empties the buffers of the shapes the card acts on; the shape, its points and its movements stay (all eight when none is selected: click twice).

)"
R"(SESSIONS
- The cards of the panel move: drag one by the small bar at its top. SHAPE, SESSIONS and SETTINGS fold: click their title line, or double-click the bar (the last two start closed). reset to default puts them back. Closed, SESSIONS shows the session's name and SETTINGS the grid or scale. They stay as you leave them. SAMPLING is always open.
- Presets: 1 Calm, 2 Rhythm, 3 Melody and 4 Extreme are in the Session menu from the start. They set the shapes, the sequence and the settings, but keep your sounds and your background image; with nothing loaded, load or record a sound to hear them. x takes one off the list (to bring it back, import its file from the presets folder of github.com/enrike/WireSampler); Save after changing one writes a new file.
- Session: Save writes a .json file with the settings, the shapes (place, points, fill, detune, rotation, movements, speed, region), the sequence and the eight buffers: buffers that only exist in WireSampler are written as WAV next to it (<session>-buffer1-<date>.wav..., a new file for each recording), imported ones are found by their path. save with sounds writes everything in one file, <name>.ixisession: the session, the recordings, the imported sounds and the background image, to keep it or take it to another computer; the sounds go as FLAC where nothing is lost, and the message says how big it is. Import (or drop the files on the window) brings both kinds in; the sounds of an .ixisession are written in Music/WireSampler/sessions. Saved and imported sessions go to the menu; pick one to load it; x takes it off the list, its file stays. new session (click twice): empty buffers, shapes at random places and the default settings.
- The plugin state saved by your DAW keeps everything, the buffers included (as WAV files in Music/WireSampler/state).
- Old recordings do not pile up. When WireSampler runs on its own, the ones that it no longer uses go to the trash of the system as it opens, and so do those that a session saved over itself has replaced, if no other session of its folder uses them. As a plugin it throws nothing away.
- A sound that is not found leaves its shape empty, and a red message says which: with the file back in its place, open the session or the project again. If the disk is full, a red message says that it is not saved, and the session that was there stays as it was.

SETTINGS
- Pitch Range: the pitch at the bottom and top edges (-36 to +36 st; drag between the two to move the whole range; double-click: +/-12). Grid: what a dragged shape sticks to (Off, Cents, Scale, Harmonic); Scale and Harmonic also keep every shape's pitch on the grid: a shape that stands still goes to the height of the nearest note, and back to where you left it with the Grid Off (one with a recorded movement goes on as it is). There are 16 scales: Chromatic, Major, Minor, Dorian, Lydian, Pentatonic, Minor pentatonic, Hirajoshi, Whole tone, Phrygian, Spanish, Harmonic minor, Pelog (its notes lie between the semitones, as in a gamelan), Iwato, Bhairav and Diminished; the root is the sound's own pitch.
- Background image: a picture of yours behind the field, to play over a score, a graphic score, a map or a photo. Image: Load Image (PNG or JPG; or drop one on the window), x removes it. Amount mixes it with the background colour so the shapes and the guides read well (double-click: 35 %). Fit: Stretch (each shape stays on the same point of the image when the window changes size) or Crop (keeps its proportions). It is only seen: it never changes the sound. Sessions keep a link to the file, not a copy, as with imported sounds: keep the picture next to the session file, or where it was. If it is not found, the field shows its plain colour, a red message says which file is missing and the session keeps the link. reset to default and new session remove it.
- Background, Hide Guides (G). Pitch off: every buffer at its own pitch. Sync to host (plugin): the host's tempo and transport. Smooth loops: the end of a loop is fitted to its beginning, so a held tone goes on without a knock (its pitch moves a few cents); off, it is cut where it ends. Limiter: the output never goes over 0 dBFS; what is under it sounds the same. An amber label says how much it turns the volume down: with a lower Vol it goes away. On or off, the output is 3 ms late. reset to default (click twice, the last row): the default settings, keeping the buffers and the shapes.

TOP BAR
- Play / Stop; the tempo, or REC n/8 while sampling; L/R meters in dBFS with peaks (click to reset); master Vol (double-click: 0 dB); Rec WAV records the master output (24-bit) to Music/WireSampler; Help; the panel button (hides or shows the panel); the full screen button (V or F11): only the field, for playing live or projecting (in a plugin, it fills the plugin's window); Esc, V, F11 or Exit Full Screen (top right, with the pointer near the top) come back without stopping anything.

SHORTCUTS
Space ................. Play / stop
R ..................... Sampling on / off
1 ... 8 ............... Select shape 1 ... 8
Arrows (+Shift) ....... Move the selected shapes
Ctrl / Cmd + A ........ Select all shapes
Shift + drag .......... Move only across or only up / down
Ctrl / Cmd + drag ..... Record the movement (shape or point)
Double-click .......... Remove the points
Right click ........... Shape menu / slot on-off / point menu
Right-drag ............ Copy a shape's sound onto another shape (or the selection); + Shift: copy all
Mouse wheel ........... Volume (size) of the shape under it
Ctrl / Cmd + wheel .... Rotation of the shape under it
G ..................... Show / hide guides
Q ..................... Show / hide the points' window
S ..................... Show / hide the sequence bar
V / F11 ............... Full screen (only the field) / back
Esc ................... One step back: cancel a drag / close this help / leave a text box / leave full screen / select none
H / ? ................. This help
In a narrow window the top bar leaves out the peaks, the value of Vol and the tempo, in that order.
Esc never stops the sound, a recording or a movement: Space stops the sound.

WireSampler was first made by ixi software in 2003, with the name Shell (Macromedia Director and Pure Data); this is its JUCE version, by www.ixi-audio.net.
WireSampler is free software under the GNU GPL v3 or later.)";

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
    const int titleW = (int) std::ceil (GlyphArrangement::getStringWidth (g.getCurrentFont(), "WireSampler")) + 7;
    g.drawText ("WireSampler", panelArea.getX() + 16, panelArea.getY() + 10, titleW, 22, Justification::centredLeft);
    g.setColour (muted); g.setFont (sans (11.0f));
    g.drawText ("quick help", panelArea.getX() + 16 + titleW, panelArea.getY() + 10, 100, 22, Justification::centredLeft);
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
