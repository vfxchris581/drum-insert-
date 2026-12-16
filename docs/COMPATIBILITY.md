# DAW × instrument compatibility matrix

Nothing is marked as compatible until it has been tested on a real machine with that DAW
and that licensed instrument. CI cannot do this: the CI runners have no DAWs and no
commercial instruments.

Legend: ✅ passed the full workflow below · ⚠️ works with a documented limitation ·
❌ fails · — not tested yet

| DAW (version, OS) | Superior Drummer 3 | SSD5 | RS Drums | Kontakt 7/8 | EZdrummer 3 | Notes |
|---|---|---|---|---|---|---|
| Studio One 7 (Win) | — | — | — | — | — | |
| Studio One 7 (macOS) | — | — | — | — | — | |
| Cubase / Nuendo 14 (Win) | — | — | — | — | — | |
| Cubase / Nuendo 14 (macOS) | — | — | — | — | — | |
| Reaper 7 (Win) | — | — | — | — | — | |
| Reaper 7 (macOS) | — | — | — | — | — | |
| Ableton Live 12 (Win) | — | — | — | — | — | |
| Ableton Live 12 (macOS) | — | — | — | — | — | |
| FL Studio 2025 (Win) | — | — | — | — | — | |
| Bitwig 5 (Win/macOS) | — | — | — | — | — | |
| LUNA (macOS) | — | — | — | — | — | |
| Logic Pro | n/a | | | | | Logic only loads Audio Units; needs an AU build of Drum Insert (planned, Phase 9) |
| Pro Tools | n/a | | | | | AAX only; out of scope |

## Test procedure (one row/column cell)

1. Install `Drum Insert.vst3` (whole bundle) and rescan in the DAW.
2. Create an instrument track with Drum Insert. Open its window and press **Scan Plugins**.
3. Load the instrument into **Slot 1**. Press **Edit** and check that its window opens and works.
4. Load three more instruments (any) into Slots 2–4.
5. **Load MIDI Loop…** with a drum MIDI file, targeting Slot 1. Start playback.
   The instrument must play in time with the DAW metronome.
6. While playing, change the loop, bypass and re-enable Slot 1, and move its volume and pan.
   There must be no dropouts or stuck notes.
7. Put a MIDI clip on the DAW track and set Slot 2 to "DAW MIDI". Slot 2 must play the clip.
8. Set Slot 3 to "Own Out 3", enable the plugin's extra outputs in the DAW, and check the audio
   arrives on that output.
9. Stop. No notes may keep ringing (apart from natural cymbal decay).
10. Save the project, quit the DAW, reopen. All instruments, their kits/presets, routing and
    the loop must come back.
11. Render/bounce the project offline and compare it with the real-time playback.

12. After loading each instrument, open the slot's **Map** menu and note the "Map source".
    "note names reported by the instrument" means automatic mapping works for it. For
    "General MIDI", check the lanes against the instrument's own MIDI map, fix them, and use
    "Save current lanes as the map for this instrument".

Record the DAW version, OS, buffer size, sample rate and any problem in the Notes column.
