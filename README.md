# Tank Pro MIDI 2.0.1

Use this CLAP MIDI effect on a dedicated REAPER control track. REAPER routes outgoing commands. The plug-in reads USB feedback separately. The desktop editor can stay closed.

## Install

[Download the latest release](https://github.com/KristjanKruusPriv/tank-pro-midi/releases/latest). Extract the ZIP and install **one** copy of TankProMIDI.clap. It uses the same plug-in ID as previous Windows builds.

| Platform | Install location |
| --- | --- |
| Windows x64 | `%LOCALAPPDATA%\Programs\Common\CLAP\` |
| Ubuntu 22.04 or newer, x86-64 | `~/.clap/` |
| macOS 11 or newer, Apple silicon and Intel | `~/Library/Audio/Plug-Ins/CLAP/` |

On macOS copy the whole .clap bundle. It is ad-hoc signed and has no Apple notarization. On Ubuntu use an X11 or XWayland host with ALSA MIDI, Cairo and Zenity. Install missing runtime packages with `sudo apt install zenity libcairo2 libx11-6 libasound2` (use libasound2t64 on newer Ubuntu releases). The Windows version has been tested with a physical Tank Pro on firmware 40. Please treat macOS and Linux hardware support as experimental.

## Set up REAPER

1. Restart REAPER or rescan CLAP plug-ins.
2. In Preferences, enable MidiPort under MIDI hardware outputs. Connect the adapter output to the Tank Pro MIDI input.
3. Create a track and add **CLAP: Tank Pro MIDI** as its only FX. Remove any earlier JSFX note mapper from this track.
4. Open the track routing window. Set **MIDI Hardware Output** to **MidiPort** and send to original channels. Leave the plug-in output on channel 1 for the tested setup.
5. Save any unsaved pedal edits before switching presets. Drag **Tank Pro Notes.mid** onto the track and play from before the first note.

| MIDI note | Default action | MIDI output |
| --- | --- | --- |
| 62 | 05B | PC 17 |
| 60 | 05A | PC 16 |
| 64 | Delay on | CC 9 value 127 |
| 65 | Delay off | CC 9 value 0 |

The clip ends on 05A with delay off. It does not recall your previous sound automatically. Octave labels vary across hosts. Match the note numbers.

## Edit and perform

In **Note Map**, select an assigned row or choose any input note from the menu. **Learn next note** selects the next note without triggering its mapping. For a live controller, select the track MIDI input, arm it and enable monitoring.

Choose Preset, Effect, Drums or Custom CC, then set the action. **Send now** auditions it. **Remove** clears the selected step. Save the REAPER project to keep the map and output channel. The map lives in the plug-in instance. It does not reprogram the pedal.

**Live** reads the active slot and ten effect switches directly from the Tank Pro over USB-Midi several times a second while visible. Connect the pedal via USB for feedback even if you send commands through MidiPort. The blue preset is active. Green On and light gray Off show confirmed switch states. The drum buttons are commands only.

The active slot and name remain in the header when browsing another bank. Changing presets on the pedal follows the new bank automatically. If USB feedback is unavailable, the highlights clear and the header shows **No data**. Check the USB connection and close other editors if the port is busy.

The host must be processing the track to send commands. Activity reports messages accepted by the host. The live indicators reflect pedal readback independently.

All input channels trigger the same map. Unmapped notes and releases are consumed. Other MIDI messages such as existing PC, CC and SysEx pass through unchanged. Use a dedicated track to avoid unintended messages.

## Build a scene

1. Select an input note in **Note Map** and choose the first action. For example, choose **Preset → 05A Agony**.
2. Choose **+ Step**, then **Effect → FX2 → Set value**. With the pedal on 05A and Pitch shifter loaded, choose **Semi** and set the target. **Read pedal** copies the current hardware value into this step.
3. **Wait** sets the delay before the selected step, from 0 to 5000 ms. A step after a preset starts with a 350 ms wait. Increase it if the new sound takes longer to load. Check the destination model carefully when editing a scene for another preset.
4. **Name scene** sets the label. **Run scene** or the input note triggers all steps in order. **Send now** auditions the selected step immediately. **Remove** removes one step. The step menu lets you revisit earlier actions.

Each scene supports 16 steps. Delays use audio processing time. Stopping playback, changing songs and sending an emergency preset cancel scheduled steps. The track must keep processing to finish delayed actions.

**Mappings** includes undo, redo, copy, paste, duplicate to another note, clear scene and JSON import/export. Replacing an assigned note requires confirmation. Export contains all songs, mappings, favorites and the emergency slot. Import replaces that setlist after validation and confirmation. A setlist contains no pedal sounds, models or preset backups.

## Play a set

Use **Perform → Setlist** to add, duplicate, rename, reorder or remove songs. Each song has its own note map. Switching songs changes the map without recalling a sound. The current and next scenes follow assigned note order. The emergency slot is optional and applies to the whole setlist. Recalling it may discard unsaved edits on the pedal.

Select a large pad or press 1–8 with the editor focused. Use arrow keys for songs, **Full screen** to expand, and **Lock** to prevent editing while performing. Unlock or press Escape to return. REAPER may intercept keyboard shortcuts, so the on-screen controls remain available.

## Read the pedal and label notes

**Pedals** follows the hardware chain. Select a module to inspect its controls. Use the separate switch below the artwork to toggle it. Drag a knob vertically, hold Shift for finer changes or double-click to send the catalog default. Route the track to USB-Midi for knob edits. Screen readback requires direct USB even if the commands travel through a different port.

**Activity** shows the direct output route, recent commands and USB feedback. A host event means REAPER accepted a message. The USB reading shows the actual pedal state. Close other editors if USB is unavailable.

In a REAPER track FX, choose **Activity → Sync piano-roll labels** to write names for mapped notes. While enabled with the editor open, the plug-in updates its labels after mapping, song and name changes. It preserves conflicting labels. Turn sync off to stop updates. REAPER saves the labels with the track. Sync is opt-in per instance and session.

## Find automation and capture a performance

**Automation** covers 642 effect controls, ten switches and preset selection. Search for a module, model or knob, then choose **Show envelope**. **Loaded** follows the current hardware models. **All** works offline. Stars save favorites with the setlist. **Recent** lists envelopes opened this session. Clear the search text to reset it.

1. Open a normal REAPER track FX with USB feedback available. Start with an empty control track or disable outgoing automation during capture.
2. Choose **Capture pedal** and play the project. Keep the editor visible. Change a switch, preset or knob on the pedal. A preset change captures its slot without copying every new knob position.
3. Stop capture and transport, check the change count, then **Insert points** and confirm, or **Discard**. The plug-in adds square points and keeps existing points. REAPER Undo reverts the insertion. Uninserted changes live only in memory.

Capture samples USB several times per second. It can miss quick movements and ignores changes for about 450 ms after plug-in output to reduce feedback. Other MIDI sources can still appear in the recording. Use one pass without looping to avoid overlapping points. Capture stops on loss of connection, hiding the editor or reaching 50,000 points.

## Effect values on firmware 40

Connect the Tank Pro directly by USB. Enable **USB-Midi** in REAPER's hardware outputs and choose **USB-Midi** in the control track's routing. MidiPort works for program changes and effect switches. Parameter edits use USB SysEx. Close other editors if the USB port is busy.

1. Choose an input note and select **Effect**. Choose a module and **On**, **Off** or **Set value**.
2. For **Set value**, select the model already loaded on the pedal, then choose the parameter. DS, NAM and CAB use a shared control layout for their respective slots.
3. Drag the value bar or use the minus and plus buttons for exact steps. The limits and initial value come from the desktop editor's model catalog. Values are raw pedal units.
4. Use **Send now** or play your note. For example, choose **DLY → Set value → Clean → Mix → 35** to edit the mix without changing the delay switch. To hear the delay, turn it on separately.

**Match the model on the pedal before sending.** While USB feedback is available and the editor is visible, the plug-in skips commands for a different detected model. With no feedback it sends the chosen layout unchecked. Selecting a model only chooses the parameter layout. A mismatched model can receive an unintended edit. Set value changes the current edit buffer without saving the preset. Note release and transport stop leave the value in place. Map a second note to restore a value if needed.

## Show pedal names in Preset Select

Connect the Tank Pro directly by USB. The plug-in reads saved preset names in the background when it loads and when USB-Midi becomes available. The **Preset Select** envelope updates in the open project. No helper application is required. The track may still send commands through MidiPort.

The reader checks for USB-Midi every two seconds and refreshes the names about once a minute while connected. Windows expects one input and one output named USB-Midi. On macOS and Ubuntu the plug-in looks for a unique matching input and output and verifies the pedal identity. If the port is busy or missing, it keeps the last successful names and retries. Close other pedal editors if names stay stale.

On Windows the plug-in keeps a local copy in `%LOCALAPPDATA%\TankProMIDI\preset-names.bin`. The lane shows the slot and name, such as **05A Agony**. Empty slots or a missing cache display the slot number alone. Automation follows the slot even when its name changes. On macOS and Ubuntu names refresh from the connected device and are cached in memory.

## Preset and switch envelopes in REAPER

Open the track's **Trim/Read** envelope window. Filter by **Preset Select** or **On/Off** under Tank Pro MIDI. Route the track to MidiPort or USB-Midi and leave hardware output on original channels. These commands use the plug-in output channel.

- **Preset Select** offers 01A through 30D. The underlying values are zero-based MIDI programs. For example, 16 selects 05A and 17 selects 05B. Switching presets can discard unsaved edits on the pedal.
- **WAH, FX1, FX2, DS, NAM, CAB, EQ, MOD, DLY and REV** each have an **On/Off** envelope. Set 0 for Off or 1 for On.
- Both types start at **Idle** (−1), which sends nothing. Use square points. A ramp can send every intermediate preset. To repeat a command, insert Idle before the next point. Stopping does not undo a change.
- For example, start both lanes at Idle, select 05B at bar 5, then set **DLY - On/Off** to On at bar 6 and Off at bar 9. Place switch events after the preset has loaded.

## Automating effects in REAPER

All 642 model-specific controls are available as track envelopes. Use the USB-Midi routing described above. An envelope works independently of the note map.

1. Open the track's **Trim/Read** envelope window. Find Tank Pro MIDI and filter by module and model, for example **DLY Clean** or **REV Room**.
2. Show the envelope for the control you want, such as **DLY Clean - Mix**. Use Read mode for playback.
3. Start at **Off** (one step below the control's minimum), then add a square point at the desired value. For example, on a preset with Clean delay, set Mix to 35 at the chorus and back to 50 at the end. Use ramps for gradual changes. Values move in whole steps.
4. Send an explicit value to restore the previous sound. Returning to **Off** only silences that lane. Stopping playback does not restore the pedal.

The plug-in sends changes only. Leave unused lanes at Off. Use only one model per module at a time, since multiple models share the same hardware parameter addresses. When changing presets, check the new model and leave time for it to load before sending values. Envelopes do not enable a bypassed effect.

## FX2 pitch and automation

Earlier project mappings load automatically. The former FX2 Pitch action now appears under **Effect → FX2 → Set value → Pitch shifter → Semi**. Make sure FX2 has Pitch Shifter loaded and enabled.

- Choose −12 through +12 semitones. For example, assign 61 to −2 and 63 to 0 to return to unison.
- For automation, open the track's envelopes and enable **FX2 Pitch Shifter - Semitones (USB-Midi)**. Use square points for instant changes. Start at Off (the lowest position), then step to the desired interval. The plug-in sends changes only. Off sends nothing. Use **0 st** to return to unison before stopping.
- Note release and transport stop do not reset pitch. The plug-in does not save to the pedal. The project stores your assignments and automation.
- **05A-FX2-Pitch-USB.mid** is a separate raw SysEx example. It plays −2, +3, then 0 on the current FX2 model. It does not select 05A. Use it only with FX2 Pitch Shifter loaded. The original **Tank Pro Notes.mid** clip above is for preset and delay testing.

## Build from source

With Python 3, Git and Visual Studio C++ desktop build tools installed, run `powershell -File plugin/build.ps1` from the repository root. Add `-Test` to compile and run the test suite. The script fetches pinned CLAP and nlohmann JSON headers, embeds the desktop artwork and writes dist/TankProMIDI.clap. 

On macOS install Xcode command line tools. On Ubuntu install build-essential, pkg-config, libasound2-dev, libx11-dev and libcairo2-dev. Run `bash plugin/build.sh` with Python 3 and Git available. The script builds and tests the plug-in in dist. The ZIP includes the CLAP and JSON library licenses and, where used, the RtMidi license.
