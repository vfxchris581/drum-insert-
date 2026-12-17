# Performance and real-time safety

This page says what has been measured, how, and what has not been measured yet.

## Real-time rules, and how they are checked

The audio callback (`DrumInsertProcessor::processBlock`) follows these rules:

| Rule | How it is checked |
|---|---|
| No memory allocation | `tests/AllocationTracker.cpp` replaces every global `operator new`/`delete` in the test program and counts allocations made **on the audio thread** (a scoped flag set around `processBlock`). A control test confirms the counter catches real allocations. The tests require **zero**: with an empty rack; with 4 hosted VST3 instruments plus multi-output routing and latency compensation at 96 kHz / 64 samples; with DAW MIDI input, play/stop, locates, tempo changes every 50 blocks and humanize on; and while another thread keeps generating new variations, undoing and redoing, changing humanize, and loading and unloading instruments. |
| No locks | Patterns, instruments and maps are swapped with one atomic pointer store. Old objects are freed on the message thread after the audio thread has provably left every block that could use them (`src/core/Retirement.h`). Tested by loading, unloading and editing on other threads while audio runs, under AddressSanitizer + UBSan. |
| No disk or network I/O | The session log, the library and the scanner cache are only touched on the message thread. The log is written from a 40 ms UI-side timer that reads counters the audio thread updates atomically. |
| No stuck notes | Every note-on has a scheduled note-off. A 30-minute simulated session (below) ends with silence on stop. |
| No NaN/Inf to the DAW | If any hosted instrument outputs NaN or Inf, the whole block is muted and counted ("Invalid-audio blocks muted" in the diagnostics). Tested with an instrument that outputs NaN on note 127. |

Note: the allocation test covers **Drum Insert's own code**. Third-party instruments run
inside the same callback, and some of them may allocate. That is outside Drum Insert's
control. The diagnostics window shows when the total audio load gets too high.

## Long sessions and tempo automation

- **30-minute session** (48 kHz, 256 samples, a real hosted VST3): more than 400 live changes
  (new variations, generator knob moves, undo, volume automation, humanize). After 30 minutes,
  a kick on the loop downbeat still lands on **exactly** the expected sample, and stopping
  leaves silence.
- **Tempo ramp** from 90 to 240 bpm, with the tempo changing every 64-sample block like DAW
  automation: each of 32 quarter-note hits lands within 1 sample of where the ramped play head
  crosses its beat.

## Benchmark

`DrumInsertTests --benchmark` runs **8 hosted VST3 instruments** playing a dense Technical Death
groove (blasts, double bass, rolls, flams), with 16 aux outputs enabled. Each configuration
runs 20 seconds of audio. Load = time spent in `processBlock` ÷ the real-time length of the block.

The test instrument does almost no DSP, so these numbers are **Drum Insert's own cost**:
scheduling, MIDI routing, hosting overhead, mixing and routing. Real instruments like
Superior Drummer 3 cost much more than this, and their cost is their own.

Measured on the development machine (shared cloud VM, Intel Xeon 2.3 GHz, 2 cores, Linux,
Release build, non-real-time thread priority):

| Sample rate | Buffer | Average load | 99.9th percentile block | Worst block | Allocations |
|---|---|---|---|---|---|
| 44.1 kHz | 32 | 1.25% | 4.5% | 10.7% | 0 |
| 44.1 kHz | 64 | 0.68% | 2.3% | 5.0% | 0 |
| 44.1 kHz | 128 | 0.41% | 1.3% | 1.7% | 0 |
| 44.1 kHz | 256 | 0.27% | 0.7% | 0.8% | 0 |
| 44.1 kHz | 512 | 0.21% | 0.9% | 1.3% | 0 |
| 48.0 kHz | 32 | 1.38% | 5.2% | 51.1% | 0 |
| 48.0 kHz | 64 | 0.85% | 4.1% | 11.2% | 0 |
| 48.0 kHz | 128 | 0.45% | 2.9% | 5.7% | 0 |
| 48.0 kHz | 256 | 0.30% | 0.8% | 0.9% | 0 |
| 48.0 kHz | 512 | 0.23% | 0.5% | 0.7% | 0 |
| 96.0 kHz | 32 | 3.28% | 19.5% | 407.7% | 0 |
| 96.0 kHz | 64 | 1.50% | 5.7% | 23.5% | 0 |
| 96.0 kHz | 128 | 0.89% | 3.5% | 10.1% | 0 |
| 96.0 kHz | 256 | 0.62% | 2.2% | 8.6% | 0 |
| 96.0 kHz | 512 | 0.46% | 1.6% | 2.0% | 0 |
| 192.0 kHz | 32 | 5.79% | 27.0% | 874.8% | 0 |
| 192.0 kHz | 64 | 3.04% | 15.3% | 372.3% | 0 |
| 192.0 kHz | 128 | 1.83% | 8.4% | 136.7% | 0 |
| 192.0 kHz | 256 | 1.20% | 3.7% | 107.1% | 0 |
| 192.0 kHz | 512 | 0.97% | 6.6% | 39.4% | 0 |

How to read it:
- **Average load** is under 6% even at 192 kHz with 32-sample buffers, and under 1% at normal settings.
- The **99.9th percentile** is the slowest 1 block in 1,000.
- **Worst block** values above 100% are single blocks where the shared VM took the CPU away
  from the test, which ran without real-time priority. They come from the machine, not the
  code path. The 99.9th percentile shows that at most one or two blocks in each run are affected.
  DAWs run plugins on real-time-priority threads, so this should not happen there.
- **Allocations** are counted inside every measured block, and they are 0 in every configuration.

CI runs the same benchmark on GitHub's Windows, macOS and Linux runners on every push. The
tables appear in each run's summary page.

## Why slots run one after another, not in parallel

The 8 slots are processed one after another on the DAW's audio thread. Drum Insert does not
spread them over extra threads because:

1. **The DAW already does multi-core.** It runs different tracks on different cores. A
   plugin that starts its own workers competes with the DAW's scheduler and can make overall
   performance worse.
2. **Hosted instruments are often multi-threaded already.** Superior Drummer 3 and Kontakt
   have their own multi-processing options, so adding a thread per slot would oversubscribe the CPU.
3. **Waking worker threads costs time and is unpredictable.** It is risky at the small
   buffers drummers use for live playing. Drum Insert's own cost is under 1% (see above), so
   there is little to gain.
4. **Many plugins expect their process call on one consistent thread.**

If one instrument is too heavy, put it on its own DAW track. That gives the DAW a real
parallel unit to schedule.

## Diagnostics in the plugin

The footer shows **Load NN%**. It turns orange above 70% or after any overload or
invalid-audio block, with "!N" giving the count. Click it for the diagnostics window:

- host name and path, plugin format, OS, CPU;
- sample rate, block size, reported latency, offline render flag, transport;
- average and peak audio load, blocks over 70% and over 100%;
- every slot's instrument, format, latency and note-map source, and unmatched lanes;
- the last 40 lines of the session log.

**Copy report** puts all of that on the clipboard to paste into a bug report. **Show log
file** opens the log in Finder or Explorer. The log is `DrumInsert.log` in the Drum Insert
settings folder. It records instrument loads and failures, audio setup changes, overloads and
invalid audio. It keeps itself under 512 KB.

## Not measured yet

These need real machines and real software, so they are part of the manual matrix in
[`COMPATIBILITY.md`](COMPATIBILITY.md):

- the load with real Superior Drummer 3 / SSD5 / Kontakt / RS Drums instances;
- behaviour in each DAW at its smallest buffer size;
- Apple Silicon and Windows numbers on real music computers. The CI runners are VMs too.
