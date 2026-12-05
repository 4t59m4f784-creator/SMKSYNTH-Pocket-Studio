# Pocket Studio manual

## Screen and navigation

**PLAY** opens with the project and shows the pattern, transport and parts. The upper screen shows the panoramic oscilloscope. The 3D slider changes the depth of its trace. **SELECT** swaps screens, and the stylus works on the lower screen. **L/R** step through the tabs. **ZL/ZR** select a track. Use the D-pad to navigate and the analog control to adjust values on applicable pages.

## Parts, patches and mixer

Use **SOUND** to edit a part's patch. Tap the track name to browse **FACTORY** and **PERSONAL** presets. In **SAVE PRESET**, choose **SAVE AS NEW** or **OVERWRITE** for personal presets. In **MIX**, adjust volume, pan, mute, solo and sends. **KEYS → XY PAD** controls cutoff and resonance live. Use **HOLD XY** to hold the position and **RESET** to restore the patch's filter settings.

## Patterns, recording and songs

- **PLAY → P01** opens the pattern launcher. Each pattern has four tracks and supports 16 to 128 steps. Use **LENGTH → EXTEND** to add empty steps or **REPEAT** to copy existing material. Stop playback before changing the length. Use **STEP** for notes and **DRUM** for drums.
- Arm **REC** and start playback to capture notes live. The sequencer places the notes in the pattern and records their lengths. Recording an arpeggiator captures the notes it generates.
- During playback, selecting a different pattern queues it for the current pattern's end. **STOP** clears the queue. Use **COLOR** to mark patterns.
- In **SONG → ARRANGE**, add patterns with **ADD**, set the order and repeat counts, then use **PLAY SONG** to play the arrangement. **PREV/NEXT** move through sections. The **PATTERNS** transport runs the launcher and loops the current pattern.
- In **CHORD → BUILD CHORDS**, use the stylus to create chords, save them to pads, and save the project. Play the pads on an Analog part or use **PANIC** to release held notes.

## Projects on the SD card

Use **SYS → PROJECT MANAGER** to open, create and save songs. **SAVE** updates a project and **SAVE AS** creates a copy. The `.smksong` files live in `/3ds/smksynth/songs/`. Back up `/3ds/smksynth/` before upgrading. Personal presets and projects are stored separately.

## MIDI from SMKSYNTH on the SMK-37 Pro

Follow the [direct Wi-Fi quick start](quick-start.en.md#play-from-the-smk-37-pro). WM4 was used in hardware validation. **SYS → MIDI WI-FI IP** also accepts a manually entered destination.

| SYS mode | Destination |
|---|---|
| **A1 B2 C3 D4** | MIDI channels 1, 2, 3 and 4 play parts A, B, C and D. |
| **CURRENT PART** | Incoming notes play the selected part. |

Start Pocket Studio's transport to record. Incoming notes and the sequencer transport are independent. Direct Wi-Fi can remain active while the keyboard's Bluetooth MIDI controls another compatible device.

If the 3DS cannot join the keyboard's network, confirm the network name and password on the SMK and restart the 3DS before recreating its connection. If it has joined, check **SYS → DIRECT WIFI** and look for **MIDI CONNECTED** on the keyboard. The 3DS system's internet test may fail on the keyboard's local network.
