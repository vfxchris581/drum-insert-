# Drum Insert — Technical Research (Phase 1)

Last reviewed: 2026-12-16. This document records the dependencies, why each was chosen,
their licences, and the known risks of the product's defining feature: a VST3 plugin
that hosts other instrument plugins inside a DAW.

## 1. Selected dependencies

| Dependency | Version | Licence | Why it was chosen |
|---|---|---|---|
| JUCE | 9.0.7 (tag, pinned in `cmake/Dependencies.cmake`) | AGPLv3, or JUCE commercial licence (Starter / Indie / Pro) | The only maintained C++ framework that is both a plugin *client* (builds our VST3/AU) and a mature plugin *host* (VST3 + AU hosting, editor embedding, out-of-process scanning, state I/O) on Windows, macOS and Linux. Used by the large majority of commercial plugins; active (JUCE 9 shipped July 2026, 9.0.7 is the newest tag). |
| Steinberg VST3 SDK | 3.8.x, as bundled inside JUCE | MIT (since VST 3.8, Oct 2025) | Required for VST3 client and hosting. JUCE vendors the SDK headers it needs, so no separate download is required. The MIT licence removes the old proprietary/GPLv3 dual licence. |
| CMake | ≥ 3.22 (JUCE minimum) | BSD-3 | JUCE's supported build system; native Visual Studio, Xcode and Ninja generators. |
| GitHub Actions runners | `windows-latest`, `macos-latest`, `ubuntu-24.04` | — | Native builds and automated tests on all three OSes. |

Not used, deliberately:

- **Raw VST3 SDK hosting (`public.sdk/source/vst/hosting`)** — would need a separate AU host
  on macOS, a hand-written editor-embedding layer per OS and our own module cache. JUCE's
  `VST3PluginFormat` is built on the same SDK and is maintained against current DAWs.
- **iPlug2 / DPF** — good client frameworks, but their hosting support is far behind JUCE's.
- **Any internal sampler** — out of scope by specification. Sound comes only from hosted plugins.

### Licence decision: open source under AGPLv3

JUCE is AGPLv3 unless a JUCE commercial licence is held. **Decided (Dec 2026): Drum Insert is
released as open source under AGPLv3** (`LICENSE.md`), using JUCE's AGPLv3 option. Every
release must link to its exact source (the GitHub tag). Changing to closed-source or paid
binaries later would require a JUCE commercial licence, and the permission of every
contributor whose code is included. The VST3 SDK (MIT) needs only its copyright notice retained —
see `THIRD_PARTY_NOTICES.md`.

## 2. Architecture decisions and the reasons for them

### 2.1 Plugin hosting inside a plugin

- Formats hosted: **VST3** on Windows/macOS/Linux, **Audio Unit** on macOS
  (`JUCE_PLUGINHOST_VST3=1`, `JUCE_PLUGINHOST_AU=1`). VST2 is not hosted (SDK no longer
  licensable).
- Instances are created with `AudioPluginFormatManager::createPluginInstanceAsync` on the
  message thread. VST3 and AU both require instantiation on the message thread, and AU may
  require the message thread to stay unblocked during creation.
- A newly loaded instance is fully prepared (`prepareToPlay`, bus layout, play head) **before**
  it becomes visible to the audio thread. It is then published with one atomic pointer store.
- The replaced instance is never deleted on the audio thread. It is retired to a list and
  freed on the message thread only after the audio thread has provably finished any block
  that could still be using it (epoch counter + in-process flag, see `src/core/Retirement.h`).

### 2.2 Plugin scanning

- Scanning a third-party plugin can crash or hang. Inside a DAW, a crash takes the whole
  DAW down. We therefore scan **out of process**: a small helper executable
  (`DrumInsertScanner`) is shipped inside the VST3 bundle (`Contents/Resources`), and the
  plugin talks to it with JUCE's `ChildProcessCoordinator`/`ChildProcessWorker`. This is the
  same pattern JUCE's own AudioPluginHost uses. If the helper crashes or times out, that
  file is blacklisted and the scan continues.
- If the helper cannot be found, we fall back to in-process scanning with JUCE's
  "dead man's pedal" file, which blacklists a plugin that crashed during the previous scan.
- The plugin list is cached per user (`<user app data>/DrumInsert/KnownPlugins.xml`) and
  shared by every instance of the plugin in the DAW (`SharedResourcePointer`).
- Our own plugin is excluded from the list to prevent recursive self-hosting.

### 2.3 Real-time MIDI

- The pattern (what the editor/generator produce) is an immutable snapshot published to the
  audio thread with the same retire-safe pointer swap. Editing never locks the audio thread.
- Scheduling is done in PPQ (quarter notes) against the DAW play head each block, then
  converted to a sample offset inside the block → sample-accurate placement at a constant
  tempo within a block (the norm for VST3 hosts, which deliver tempo per block).
- Every note-on that is sent is recorded in a fixed-size note-off table. Note-offs are
  delivered even if the pattern is replaced, the slot is bypassed, playback stops, or the
  play head jumps (loop wrap / locate). This is what prevents stuck notes during live edits.
- DAW MIDI input can also be routed to any slot (per-slot input mode and channel filter),
  and each slot re-channels events to the MIDI channel its instrument expects.

### 2.4 Audio return

- Each slot renders into its own pre-allocated buffer, then gain/pan (smoothed) is applied
  and the result is summed to the main stereo output and/or copied to the slot's own
  auxiliary stereo output bus.
- Latency: the parent reports the maximum latency of all loaded instruments to the DAW
  (`setLatencySamples`) and delays the faster slots so every slot stays sample-aligned.
- Sample-rate conversion is not needed: hosted instruments are always prepared at the
  DAW's own rate and block size. All the target instruments support every standard
  rate (44.1–192 kHz).

### 2.5 Thread rules (enforced in code review and in tests)

On the audio thread: no allocation, no locks, no disk, no plugin creation/deletion,
no scanning, no GUI. All buffers (`AudioBuffer`, `MidiBuffer`, compensation delay lines,
note-off table) are allocated in `prepareToPlay` or when an instance is created on the
message thread.

## 3. Nested-hosting compatibility risks (to be verified in the compatibility matrix)

These are known from how DAWs treat plugins. None are assumed solved until tested.

| Risk | Detail | Plan |
|---|---|---|
| **Logic Pro** does not load VST3 | Logic only loads Audio Units. | The same code can also be built as an AU of the parent plugin (JUCE `FORMATS VST3 AU`). Recommend adding AU in Phase 9 and validating with `auval` in CI. |
| **Pro Tools** does not load VST3 | AAX only. AAX needs Avid's SDK and signing. | Out of scope unless requested. |
| Floating editor windows | Hosted editors open as separate top-level windows owned by our plugin. Some DAWs handle focus/keyboard for third-party top-level windows differently. | Test per DAW; windows are closed before their instance is destroyed. |
| Multi-output instruments | Superior Drummer 3 / SSD5 / Kontakt can expose many outputs; DAWs differ in how many plugin outputs they accept. | v1 routes each instrument's main stereo bus; per-slot aux outputs are optional buses. Multi-out mapping from the hosted instrument is Phase 7/8 work. |
| Instrument load time | SD3 / Kontakt libraries can take seconds to load; DAW project reopen must not block. | Restore is asynchronous; state of an instrument that is still loading (or missing) is preserved verbatim and written back on save. |
| Copy protection / iLok | Some instruments check licences on instantiation. | Must be tested on a licensed machine. |
| Apple Silicon | Hosted plugins must match the DAW process architecture (a Rosetta DAW can only host x86_64 plugins). | Build universal binaries; document. |

## 4. References

- JUCE repository and releases — https://github.com/juce-framework/JUCE
- JUCE 9 announcement — https://forum.juce.com/t/juce-9-is-available-now/69175
- JUCE AudioPluginHost (reference implementation of out-of-process scanning) —
  `extras/AudioPluginHost/Source/HostStartup.cpp`, `UI/MainHostWindow.cpp` in the JUCE repo
- VST 3 licensing (MIT since 3.8) — https://steinbergmedia.github.io/vst3_dev_portal/pages/VST+3+Licensing/VST3+License
- VST 3 developer portal — https://steinbergmedia.github.io/vst3_dev_portal/
- VST3 SDK — https://github.com/steinbergmedia/vst3sdk
- Apple Audio Unit docs — https://developer.apple.com/documentation/audiotoolbox
- CMake docs — https://cmake.org/cmake/help/latest/
- GitHub Actions docs — https://docs.github.com/actions
- Ross Bencina, "Real-time audio programming 101: time waits for nothing" — the standard
  reference for audio-thread rules (no locks, no allocation, no I/O).
