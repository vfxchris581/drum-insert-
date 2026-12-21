# Drum Insert

A VST3 instrument plugin for Windows and macOS that **hosts up to 8 third-party instrument
plugins** (Superior Drummer 3, SSD, RS Drums, Kontakt, EZdrummer…) inside one DAW track and
drives them with its own real-time drum MIDI engine. The sound always comes from the hosted
instruments themselves, and it returns through Drum Insert to the DAW. Drum Insert has no internal sampler.

```
 DAW track ──► Drum Insert (VST3)
                ├─ MIDI engine (editor / generator / MIDI loops / DAW MIDI)
                ├─ Slot 1: SSD5 ───────┐
                ├─ Slot 2: RS Drums ───┤──► main stereo out ──► DAW
                ├─ Slot 3: Kontakt ────┤──► optional per-slot outputs
                └─ Slot 4…8: any VSTi ─┘
```

## Status

Development follows the phases in the project specification. Status is kept honest:
a phase is only "done" when it has working code **and** automated tests.

| Phase | Scope | Status |
|---|---|---|
| 1 | Research, framework selection | ✅ Done. See [`docs/RESEARCH.md`](docs/RESEARCH.md) |
| 2 | Multi-instrument hosting engine | ✅ Done and tested with a real VST3 instrument (see below) |
| 3 | Real-time MIDI routing + audio return | ✅ Done and tested |
| 4 | MIDI drum editor (drum grid / step sequencer, piano roll, velocity, drum maps) + automatic instrument note maps | ✅ Done and tested |
| 5 | Metal drum generator (14 styles, knob panel, live regeneration) | ✅ Done and tested |
| 6 | Humanization, dedicated double bass / snare / cymbal sections, live modification | ✅ Done and tested |
| 7 | Library (grooves, presets, drum maps), MIDI export / import / drag-and-drop, multi-output routing | ✅ Done and tested |
| 8 | Performance, real-time safety, diagnostics, DAW compatibility matrix | ✅ Done and tested (real-DAW checks are manual, see [`docs/COMPATIBILITY.md`](docs/COMPATIBILITY.md)) |
| 9 | Windows installer, macOS DMG, signing/notarisation | ✅ Done. Installers are built, installed and validated in CI; see [`docs/RELEASING.md`](docs/RELEASING.md) |

### What works today

- **8 instrument slots**: scan, load, unload, enable/bypass, volume, pan (all three are
  DAW-automatable), MIDI channel, MIDI input mode (generator / DAW / both), DAW input channel
  filter, audio output (main / own output / both), access to the instrument's presets, and its own editor window.
- **Plugin scanning** of VST3 (and Audio Units on macOS) runs in a separate helper process
  (`DrumInsertScanner`, shipped inside the bundle), so a crashing plugin cannot take the
  DAW down. Results are cached and shared by every instance.
- **Real-time MIDI engine**: sample-accurate scheduling against the DAW play head, tempo
  changes, looping, and live pattern swaps while playing. Every note-on gets its note-off
  (on stop, locate, loop wrap, bypass, pattern change or instrument swap), so notes can't get stuck.
- **DAW MIDI pass-through**: play SSD from a MIDI clip on the DAW track through Drum Insert.
- **Drum editor** (Drum Editor tab): a drum grid that works as a step sequencer (click a cell
  to add a hit), and a piano roll per slot. Move, copy (Alt-drag), resize, delete, box-select,
  copy/paste/duplicate, nudge with arrows, and a velocity lane you can draw across. Also
  quantize with strength and swing, 1/4 to 1/64 grids including triplets, loop length,
  time signatures (4/4, 7/8, 15/16…), doubling the loop, mute/solo per lane, and full
  undo/redo. Every edit is heard on the next note while the DAW keeps playing.
- **Drum map**: each lane is a named kit piece sent to a slot and MIDI note you choose.
  Lanes can be renamed, re-noted, moved to another slot, reordered, added and deleted.
  Maps can be exported and imported.
- **Instrument recognition**: when you load an instrument, Drum Insert identifies it and points
  that slot's lanes at the notes *that instrument* expects:
  1. a map you saved for that instrument (slot **Map** button → "Save current lanes…")
     is applied automatically every time it's loaded again;
  2. otherwise, for instruments with a **built-in layout**, that layout. So far:
     **Steven Slate Drums 5** ("SSD5 Original" map, all 72 articulations, copied from SSD5's
     Map page). Plus **147 more drum libraries' default layouts**, grouped by maker: Toontrack
     (Superior Drummer 3, EZdrummer), GetGood Drums, MixWave, RS Drums (Monarch, Fairview,
     Simen Sandnes), Room Sound, Bogren Digital, Native Instruments, BFD, Addictive Drums,
     Ugritone, e-kits and more, with every articulation, from the same note data as
     Metalidim's factory maps. Any built-in layout can also be picked by hand for any slot under
     **Map → Use a built-in layout**, which is useful for libraries inside Kontakt;
  3. otherwise it reads the per-note sound names the instrument reports to hosts
     (VST3 pitch names, the same mechanism Cubase uses for "Create Drum Map from Instrument");
  4. otherwise it falls back to General MIDI and the slot shows a warning so you can check and save.
  Lanes whose kit piece the instrument doesn't have keep their note and are listed in the Map menu.
- **MIDI loop import**: load a `.mid` file into the editor, synced to the DAW.
- **Metal groove generator** (Generator tab): Thrash, Death, Technical Death, Progressive,
  Metalcore, Deathcore, Black, Power, Groove, Traditional Heavy, Djent, Melodic Death, Doom,
  Industrial. It is built from real drumming vocabulary: backbeats, continuous double bass
  (16ths or 16th triplets) and bursts, gallops, thrash skank beats, traditional, hammer, bomb
  and gravity blasts, half-time grooves and breakdowns, djent odd-length kick figures across
  the bar line, doom crawls and industrial grooves. Bars are arranged in phrases that change
  section part-way, vary from bar to bar, crash on one and end in fills (tom runs, snare
  builds, 32nd rolls, kick/snare/tom triplets). Odd meters are grouped musically (7/8 = 3+2+2…).
- **The 3×3 knob panel** (Intensity, Double Bass, Blasts, Fills, Complexity, Ghost Notes,
  Cymbals, Accents, Variation) plus Style, Feel, Main cymbal and Phrase. All of them are DAW
  parameters, so they can be automated. With **Live** on, moving a knob regenerates the
  groove while the DAW keeps playing, and the whole knob move is one undo step.
- Generate into the whole loop or chosen bars, or make a new variation of only the kick,
  snare, cymbals or toms/fills. Everything lands in the Drum Editor, so it is all editable,
  and it plays through each instrument's own note map.
- **Library page**: save and load **grooves** (optionally keeping your own drum map, so
  your instrument mappings survive), **presets** (every generator, section and humanize
  control) and **drum maps**. Items are stored as files in your user folder; deleting moves
  them to the trash.
- **MIDI**: export the loop as a MIDI file (one track per slot on the slot's channel, with
  tempo and time signature, on the grid or as heard with humanization, 1-16 loops), import
  MIDI, **drag MIDI straight into a DAW track**, and drop .mid / groove / preset / drum map
  files anywhere on the plugin.
- **Performance page, with dedicated sections**:
  - *Double bass / kick*: mode (continuous, bursts, gallops), subdivision (8ths, 16ths,
    16th triplets, 32nd bursts), burst length, density, velocity, accents, foot balance.
  - *Snare*: density, ghost notes, rolls/drags, flams, velocity, accents.
  - *Cymbals*: main cymbal, ride pattern (quarters, 8ths, 16ths, bell on the off-beats,
    bell + bow), crash placement (phrase starts, every bar, every 2 bars, section changes,
    off), china, splash, open hats, crash on section changes.
  Each section has its own "new variation" button that keeps the other parts.
- **Humanization is applied live at playback.** The notes in the editor stay on the grid,
  and turning a knob changes what you hear immediately. Kick, snare, toms and cymbals each
  have their own timing, velocity variation and push/lay-back settings. There are also
  foot and hand balance (lead limb stronger in runs), slow timing drift (rushing/dragging
  instead of random jitter), phrase dynamics and natural on-beat cymbal accents. Musical
  limits always hold: no hit moves past its neighbour (at most 35% of the gap, at most
  25 ms), ghost notes stay ghost notes, accents stay accents, and the loop downbeat is never
  pulled early. "Bake humanize into notes" makes it permanent (undoable).
- **Audio return**: per-slot level/pan, a main stereo mix and 16 optional stereo outputs.
  Plugin latency is reported to the DAW and slots stay time-aligned (latency compensation).
- **Multi-output instruments**: each of an instrument's own outputs (for example SD3 or
  SSD set to separate kick / snare / toms / overheads outputs) can go to Main, any of the
  16 Drum Insert outputs, or Off, using the slot's **Outs** menu. By default every output
  follows the slot, so nothing is ever lost. Routing is saved with the project.
- **Note value per bar**: on the Generator page every bar can be built on its own note value:
  whole, half, quarter, 8th, 16th or 32nd notes, half/quarter/8th/16th triplets, quintuplets,
  septuplets, dotted quarters or dotted 8ths. Every generated hit in that bar sits on that grid.
  **Played by** picks which drums play all of it (kick, cymbals, snare, kick + cymbals, or
  Auto). Saved with projects and presets.
- **Fills page**: a generator that writes only drum fills, with a live preview before anything
  is written. Options: 10 fill types (tom run, snare build-up, snare roll, sextuplets, linear,
  blast fill, tom/kick, flammed toms, syncopated accents, cymbal stabs, or automatic), length
  (1 beat to 2 bars), note value, toms used and direction, density, intensity, flams,
  dynamics, kick underneath, ending (crash or china + kick on 1), where (last bar or every
  2/4/8 bars), what to replace (all, or keep the groove's kick and cymbals), and slot. Each
  GENERATE is one undo step. **New Variation** gives different fills with the same options.
- **Hear as you edit**: clicking or drawing a hit in the drum grid or piano roll plays that
  drum immediately through its instrument, even with the transport stopped. Dragging a note
  onto another drum plays the new drum. Turn it off with **Hear** in the editor toolbar.
- **MIDI Out**: the rack's **MIDI Out** row sends the drum part to the DAW as MIDI, re-mapped
  for an instrument outside Drum Insert, e.g. SSD5 on another track playing the same part as
  Superior Drummer in slot 1. Choose the source (one slot's part or all), the receiving
  instrument's layout (SSD5, General MIDI, or the same notes) and the channel. In REAPER, add a
  send from the Drum Insert track to the SSD5 track with audio off and MIDI on, or put SSD5
  after Drum Insert in the same FX chain.
- **Real-time safe and measured**: the audio callback makes zero memory allocations (proven
  by a test that counts them), takes no locks and does no file I/O. Drum Insert's own cost
  with 8 instruments is under 1% of one core at normal settings. A 30-minute session stays
  sample-exact. See [`docs/PERFORMANCE.md`](docs/PERFORMANCE.md).
- **Diagnostics**: a load meter in the footer and a diagnostics window (host, audio setup,
  load, overloads, each slot's instrument and map, session log) with **Copy report** for bug
  reports. Invalid audio (NaN/Inf) from a broken instrument is muted, never passed to the DAW.
- **Project save/restore**: hosted instruments, their full internal state, routing and the
  pattern. An instrument that is missing when a project is reopened keeps its saved data and
  writes it back unchanged, so opening the project on a machine without it doesn't destroy anything.

## Installing

Download the installer for your system from the
[Releases page](https://github.com/vfxchris581/drum-insert-/releases):

- **Windows 10/11 (64-bit):** `DrumInsert-<version>-Windows-x64-Setup.exe`. It installs to
  `C:\Program Files\Common Files\VST3`. An uninstaller is under Settings › Apps.
- **macOS 11+ (Apple Silicon and Intel):** `DrumInsert-<version>-macOS.dmg`. Open it and run
  `Install Drum Insert.pkg`. It installs to `/Library/Audio/Plug-Ins/VST3`.

Until the builds are signed with paid certificates, Windows SmartScreen and macOS Gatekeeper
warn before the first install. Windows: *More info › Run anyway*. macOS: *System Settings ›
Privacy & Security › Open Anyway*. How to add signing is in [`docs/RELEASING.md`](docs/RELEASING.md).

## Building

Requirements: CMake ≥ 3.22, a C++20 compiler (Visual Studio 2022, Xcode 15+, or GCC 13 / Clang 16).
JUCE 9.0.7 is downloaded automatically at configure time.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

The plugin is at `build/DrumInsert_artefacts/Release/VST3/Drum Insert.vst3`. Copy the whole
bundle (it contains the scanner helper) to:

- Windows: `C:\Program Files\Common Files\VST3\`
- macOS: `~/Library/Audio/Plug-Ins/VST3/` (or `/Library/Audio/Plug-Ins/VST3/`)

Every push builds and tests on Windows, macOS (universal Apple Silicon + Intel) and Linux in
GitHub Actions, validates the plugin with [pluginval](https://github.com/Tracktion/pluginval)
at strictness 10 (the highest), runs the benchmark, and uploads the zipped VST3 as a build artifact.

## Tests

`DrumInsertTests` runs 3,250+ checks, including:

- **real-time safety**: zero allocations in the audio callback (with hosted instruments, and
  while other threads edit, regenerate and swap instruments), a 30-minute live-editing session
  that stays sample-exact, tempo ramps, and the NaN guard;

- the MIDI scheduler at 44.1 / 48 / 88.2 / 96 / 192 kHz and 32 to 1000-sample blocks, tempo
  changes, loops, locates, and a randomised stress run that checks no note is ever stuck or doubled;
- **hosting a real VST3 instrument** (`DI Test Instrument`, built with the tests) in 4 slots
  at every sample rate and block size listed above. The test instrument turns the MIDI it
  receives into audio, so the tests check sample by sample that each slot got the right
  notes, velocities and channels and that the audio came back on the right output;
- volume/pan, bypass mid-note, live pattern edits while playing, DAW MIDI routing and channel
  filters, latency compensation, preset access, and save/reopen at a different sample rate;
- loading and unloading instruments while the audio thread runs (also run under
  AddressSanitizer + UBSan during development);
- the editor: every edit operation, undo/redo, gestures, and the real grid driven by
  simulated mouse and keyboard events;
- instrument recognition through the real VST3 path: the test instrument reports a
  non-General-MIDI note layout, and the tests check that lanes are re-mapped to it, that notes
  drawn in the editor play the right sound, and that a saved user map wins.

- the generator: every style × 10 meters × feels × extreme knob settings produces valid
  grooves; blast and double-bass densities; knobs at 0 really remove blasts / double bass;
  half-time snare placement; skank-beat structure; phrase fills and crashes; bars that vary;
  part-only and bar-range regeneration leaving everything else untouched; live knob gestures
  as single undo steps; project restore never regenerating over saved notes.

- humanization limits (timing bounds, lane order, ghost/accent preservation, downbeat),
  foot balance, drift smoothness, push/lay-back accuracy to 0.01 ms through the plugin,
  baking = exactly what was heard; every section control's effect on the generated part;
  projects reloading bit-for-bit.

- multi-output routing through a real two-output VST3 (default sum, per-output
  destinations, off, saved with the project); library save/load/rename/delete; groove
  loading with and without your drum map; presets; MIDI export structure, export then
  re-import giving back the identical loop, and humanized export.

**Which instruments report their note names is up to each instrument's maker.** It is not
known yet whether Superior Drummer 3, SSD5, EZdrummer 3, RS Drums or Kontakt do. That is
part of the real-machine checks in [`docs/COMPATIBILITY.md`](docs/COMPATIBILITY.md). For
instruments that don't, save your map once per instrument and it is applied automatically after that.

## Licence

Drum Insert is free and open-source software, released under the
**GNU Affero General Public License v3** ([`LICENSE.md`](LICENSE.md)). Copyright © 2026 vfxchris581.

What that means in practice:
- Anyone may use, study, modify and share Drum Insert, including in commercial music production.
  **Music you make with it is yours.** The licence covers the plugin's code, not your songs.
- Anyone who distributes Drum Insert, or a modified version of it, must provide the full
  source code of that version under the same licence.
- It is built on JUCE, used under JUCE's AGPLv3 option, and the Steinberg VST3 SDK (MIT).
  See [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).

Third-party instruments are not included and are the property of their makers.
