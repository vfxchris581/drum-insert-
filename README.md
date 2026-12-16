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
| 4 | MIDI drum editor (piano roll, drum grid, velocity…) | ⏳ Next |
| 5 | Metal drum generator | ⏳ |
| 6 | Humanisation, live MIDI modification controls (knob panel) | ⏳ |
| 7 | Presets, MIDI export/drag-and-drop, drum maps, multi-out mapping | ⏳ (project save/restore of the rack is already done) |
| 8 | Performance work + DAW compatibility matrix | ⏳ |
| 9 | Windows installer, macOS DMG, signing/notarisation | ⏳ |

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
- **MIDI loop**: load a `.mid` file and it plays in sync with the DAW through the chosen slot.
  This is a stop-gap until the Phase 4 editor and Phase 5 generator arrive.
- **Audio return**: per-slot level/pan, main stereo mix and 8 optional stereo outputs,
  plugin latency reported to the DAW, and slots time-aligned (latency compensation).
- **Project save/restore**: hosted instruments, their full internal state, routing and the
  pattern. An instrument that is missing when a project is reopened keeps its saved data and
  writes it back unchanged, so opening the project on a machine without it doesn't destroy anything.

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
at strictness 5, and uploads the zipped VST3 as a build artifact.

## Tests

`DrumInsertTests` runs 880+ checks, including:

- the MIDI scheduler at 44.1 / 48 / 88.2 / 96 / 192 kHz and 32 to 1000-sample blocks, tempo
  changes, loops, locates, and a randomised stress run that checks no note is ever stuck or doubled;
- **hosting a real VST3 instrument** (`DI Test Instrument`, built with the tests) in 4 slots
  at every sample rate and block size listed above. The test instrument turns the MIDI it
  receives into audio, so the tests check sample by sample that each slot got the right
  notes, velocities and channels and that the audio came back on the right output;
- volume/pan, bypass mid-note, live pattern edits while playing, DAW MIDI routing and channel
  filters, latency compensation, preset access, and save/reopen at a different sample rate;
- loading and unloading instruments while the audio thread runs (also run under
  AddressSanitizer + UBSan during development).

## Licence

Drum Insert is built on JUCE, which is licensed under **AGPLv3 or a commercial JUCE licence**.
A licence for this repository has not been chosen yet. Before any binaries are distributed,
either release the source under AGPLv3 or buy a JUCE licence. See
[`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) and [`docs/RESEARCH.md`](docs/RESEARCH.md).

Third-party instruments are not included and are the property of their makers.
