# Audit before v0.1.0 (2027-01-01)

By a session that did not write the code, asked by the owner, on main at e9fa523. Nothing in the repo was changed, committed or pushed. The owner has the same list in Spanish and decides what gets fixed.

Everything marked [R] was reproduced with a program of mine on a copy; [C] is from the code only. Line numbers are of e9fa523. Short repro code is at the end.

**Fixed in the branch `keep-recordings` (2027-01-01): 1, 2, 3, 4, 5, 6, 7 and 11**, each with a test that failed before (`plugin/tests/recording_tests.h`; 7 in the engine tests). The others wait for the owner.

## A. Sounds that are lost or changed (worst first)

1. [R] CRITICAL. A recording made over one of the eight built-in sounds is lost on reopening: the built-in sound comes back.
 - Where: Model.cpp:1740 (toSessionJson) sets in.file / bufferId / version after writing the WAV but leaves in.builtIn. From then on bufferIsBuiltIn (1180) is true for the recording, and 1717 writes "builtin:newset0_N".
 - When: from the SECOND state written after the recording. PluginProcessor.cpp:37 writes one every second, so in practice always. The same with a session saved twice.
 - Who: a first use of Shell, and every new plugin instance. The owner does not see it in the standalone because their state predates the built-in sounds.
 - Result: recorded 440 Hz, 3 s later, reopened: "newset0_0". Session saved twice: 1st path mine-buffer1.wav, 2nd "builtin:newset0_0".
 - The existing test asks for the state only once after recording, so it passes.

2. [R] CRITICAL. bufferN.wav is written over while something else still refers to it. One cause (fixed file names, 1731; info.file is trusted by id + version + exists, 1224), four ways in:
 a. Shape 1 recorded and already written, copied to shape 2 (copyBuffer 1287 passes the same file), then shape 1 recorded again: reopened, both have the new sound.
 b. Project saved, more sampled, closed WITHOUT saving: the saved project opens with the later sounds (the 1 s timer writes them over). Was 440, opens 880.
 c. Duplicated track: the copy refers to the first instance's folder; when the first records again, the copy reopens with the first one's sound.
 d. Session saved as A, then as B (B refers to A-buffer1.wav), recorded, A saved again: B now has the new sound.

3. [R] HIGH. Disk full or folder not writable: it says it is saved, and it is not.
 - saveSessionTo (1960) on a full disk: toast Saved "live.json", not red, and an existing good live.json is left at 0 bytes (replaceWithText returned true, 1970).
 - Only the WAV fails (1739 sets f = File()): toast "Saved", the path in the session is "".
 - Plugin state: writeWav's result is ignored in the writer job (1737), while 1740 has already recorded the file as good. With an older bufferN.wav there, it is taken for the new one and never retried: recorded 880, reopened 440, no message. With no folder: reopened empty, no message. A .part is left behind and takes the last space.
 - Rec WAV: recordedSamples (PluginProcessor.cpp:148) counts what goes into the FIFO, not to disk. "Recording saved", 768000 frames; the file has 3 MB but reads as 0 samples.

4. [R] HIGH. A project whose sounds are not there (disk not mounted) opens with empty shapes and no message, and the next state loses the links for good (Model.cpp:1862-1866 publishes an empty buffer; fromValueTree only tells about the image). With the disk back, nothing returns. The background image keeps its link; sounds do not.

5. [R] MEDIUM-HIGH. R with no audio input gives the red toast but goes on sampling (setSampling 933): silence replaces the loops one after another. 0 inputs, 1-beat slots, 6 s: output peak 0.286 -> 0.

6. [R] MEDIUM. Loading a preset takes Protect off (shapeFromJson 1463; the presets have "lock": false), so the next round records over protected sounds. Scenes do keep it.

## B. Time

7. [R] MEDIUM. A tempo change while sampling leaves every later recording off the beat until sampling stops: the next slot starts when the last one ends (ShellEngine.cpp:1146), never on the beat again. 120 -> 97 in the middle of a slot: slots then start at beats 7.775, 9.776, 11.775... Host ramp 120 -> 140 over 16 s: ends 0.33 beat off and stays. A host loop that is not a whole number of beats does the same.
8. [R] LOW-MEDIUM. Host moved FORWARD while playing: ShellEngine.cpp:1047 sees a beat edge wherever it lands. 1.6 -> 17.60: a Beat loop sounds at 17.606 and sampling starts at 17.608. Going back is handled (1021).
9. [R] LOW-MEDIUM. Mirror runs ahead: span = s1 - 1 - s0 (ShellEngine.cpp:818), so a pass there and back is 2 samples short. At 48 kHz: 5 ms a minute for a one-beat sound, 2.5 ms for two beats. Forward is exact.
10. [R] LOW-MEDIUM. Undo in Free: the sound of before restarts at the moment of the press, not where it was against the beat (mark at .089 before, .697 after). Maybe a decision for the owner rather than a fault.

## C. Interface and CPU

11. [R] MEDIUM, HIGH with long movements. The state is rebuilt every second on the message thread, in the standalone too, and includes the data of every session in the list. Release build, idle machine: 0.2 ms as it opens; 15 ms with eight 20 s movements; 140 ms with those in eight scenes too; 670 ms with four such sessions in the list (state of 11.7 MB). Drawing stops for that long each second.
12. [R] LOW. State or project saved while a scene is on its way keeps the half-way place, volume and mute, with the movements stopped; the goal is not in it.
13. [R] LOW. Two scenes with the same recorded movement of a point but another point volume: loading does not change the volume (loadScene 1540: g.point = ! samePath).
14. [R] LOW. The top bar's hint in wide windows still says "M+drag Record path" (TopBar.cpp:235); M does nothing now. [C] Help and tooltips still say "square" / "effect" (HelpOverlay "Session: Save", "Clear sound"; InspectorComponent.cpp:287).

## D. Small

15. [R] Ticks: first fill on a sounding shape, or dark <-> light (the tone filter starts from an empty or old state while toneMix goes up in steps, ShellEngine.cpp:479, 933): a step of 0.036 in a tone of peak 0.2 whose own steps are 0.0027. A shape silenced by Chance switched from Free to Beat comes in at full level at once (625: chanceG = 1).
16. [R] An import still loading lands in a "new session"; and if a session is opened meanwhile, that shape keeps the import instead of the session's sound (1923).
17. [R] Session names with a dot and no .json: "live 1.2" and "live 1.3" both become "live 1.json" (withFileExtension, 1962), the second over the first.
18. [R] A folder dropped: its first file is taken even if it is a .txt (ShellEditor::filesDropped), then "Could not import".
19. [R] Rec WAV started, editor closed and reopened, stopped: "Recording saved to " with no name (TopBar::lastRecFile).
20. [R] A session opened while it plays: now and then some of its loops start one audio block after the others (9 of 40 with 64-sample blocks), and in Free they stay so.
21. [C] Nothing deletes Music/Shell/state/<instance>; each run that records leaves another folder.

## Clean
- Existing tests: engine 264 at 44.1 and 48 kHz, plugin 395, host 38, all pass. The 96 kHz engine run was started but I did not see its result.
- My stress (audio thread, message thread, host thread with get / set state, prepareToPlay, parameters; two instances; an editor drawing): ASan + UBSan 2 x 30 s, TSan 2 x 35 s, no reports, no NaN. Engine random walk (sounds of 0 to 90000 samples, blocks of 0, 1 to 899, five sample rates, host jumps): 6 walks with ASan, 8 with UBSan, clean.
- Damaged sessions and odd WAVs (1 to 3 samples, 1 Hz, 4 GHz, NaN and 1e30 inside, empty, cut): no crash.
- CPU, extreme case (eight shapes at +36 st, four points an octave over, fills): mean 65 % of real time, worst block 1315 of 1333 us, with a compiler running beside it, so take it as a rough figure.

"The editor's window has the keyboard": not reproduced in 14 runs (8 at once during a compile, without openbox, openbox late, two on one display). Cause not found.

Not checked: macOS, Windows, a real DAW, real audio hardware, pluginval, listening by ear, the standalone's CPU while it plays. I did not run scripts/asan-build.sh itself: I built my own programs with its flags, so the existing tests did not run under the sanitizers.


The owner has been told of 1 to 8 (here 1, 2, 3, 4, 5, 6, 7 and 11) as what to fix first, and that the rest can wait.
Note: what 15 says of Chance has changed since (it is only for the points now, `chance-points`).

## Repro, inside a JUCE app like plugin_tests (48 kHz, blocks of 512; record (n, hz) = protect the others, sample one slot of a sine into shape n, stop, lookAtRecordings(); tone (n) = zero crossings of its buffer; pump = run the dispatch loop)

1:  P a; a.record (0, 440); auto s1 = a.state(); auto s2 = a.state(); P b; b.set (s2);  // b.tone (0) is not 440, info[0].name == "newset0_0"; with s1 it is right
    session: m.saveSessionTo (f) twice, then JSON::parse (f)["shapes"][0]["buffer"]["path"]
2a: clearAllBuffers; record (0, 440); state(); pump (1500); m.copySound (0, 1); record (0, 880); s = state(); pump (300); b.set (s);  // b.tone (1) == 880
2b: record (0, 440); saved = state(); pump (200); record (0, 880); pump (2500); destroy; b.set (saved);  // 880
2c: a.record (0, 440); s = a.state(); pump (200); b.set (s); a.record (0, 880); a.state(); sb = b.state(); pump (300); c.set (sb);  // 880
2d: record (0, 440); saveSessionTo (A); saveSessionTo (B); record (0, 880); saveSessionTo (A); open B  // 880
3:  mount -t tmpfs -o size=3m; save a session there; fill the disk with a file; save again; look at its size. WAV only: make a non-empty folder called live-buffer1.wav
4:  import a WAV from folder X; s = state(); rename X; b.set (s); s2 = b.state(); rename X back; c.set (s2);  // c.bufferSeconds (0) == 0
5:  setBusesLayout with the input disabled; setPlaying; setSampling (true); 600 blocks; measure the peak
6:  m.setLock (2, true); select "2 Rhythm"; shapes[2].lock
7:  engine alone: 2-beat slots, own clock, blocks of 32, change p.bpm at 3.4 s; print status.beat each time status.recSlot changes
8:  hostPpq running, at 1.6 set it to 17.60; loopStart[0] = 1 with a click at the start of the sound
9:  a 20-sample mark at 6000 of a 24000-sample sound, mirror[0] = 1, smoothLoops off, 2 minutes: compare the time between marks with 48000 a pass
11: time getStateInformation after setMovePath (1200 points) on the eight, then saveScene x 8, then saveSessionTo x 4
13: setVertexPath (0, 0, p); setPointVolume (0, 0, 1); saveScene (0); setPointVolume (0, 0, 0.2); saveScene (1); loadScene (0)  // stays 0.2
