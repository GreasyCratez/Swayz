# Swayz design notes

Swayz 1.1.0 is Sway 1.0.0 renamed and reworked: same uid (`G4NC`), same parameter ids and order, same MPC Sample
Knob FX mapping, with a footswitch, a BENT page, a pedal-style skin and the crash hardening every GreasyCratez plugin
got on 2026-12-05. Projects saved with Sway 1.0.0 load into Swayz and sound the same.

## Face (1.2.0, 2026-12-13)

The user, about the 1.1.0 pedal face: the reference is Klevgrand's Svep, not a green stereo pedal ("the creation you
worked off was off the wrong product. ours is off SVEP"). The reference pictures were product screenshots on KVR,
Plugin Boutique and a 2015 news post, looked at in the browser, not downloaded. No manual was found, so how its
circles work is read from the pictures and store listings (drag the blob: vertical = depth, horizontal = rate; a link
toggle; dry / wet; sine, triangle, square and a drawn custom wave).

| Part | Reference | Ours |
|---|---|---|
| Ground | flat sage green, an inner panel a shade darker | **blue** (user, 2026-12-13: "change it to a blue so its not like the original enough"): the reference's greens, sampled from a screenshot, turned to hue 210 with 1.75x saturation, same light / dark steps (BG 139,179,219; PANEL 130,169,208; BLOB 104,137,170) |
| Wordmark | thin tall condensed caps in a box, PHASER / FLANGER / CHORUS stacked beside it | **bubbly, trippy "Swayz"** (user, 2026-12-13, sent two bubbly / 60s-melt examples): Archivo Black blurred and re-thresholded into round plump letters, swayed by a slow wave, dark outline, a pale echo ring and a soft drop (`bubbly_wordmark`); the three words are the Mode buttons (the lit word is the mode) |
| Circles | LEFT and RIGHT: a thin pale ring, a dark arc near the top, a pale thick arc near the bottom, a dark blob with a pale outline, a small centre circle with + | the same; top arc = Rate, blob + bottom arc = Depth (three touch cells per circle that do not overlap), values printed inside the ring |
| Blob centres | a + | **our spin:** a record label on a spindle with grooves in the blob: two decks, LEFT and RIGHT |
| Link | a chain icon in a small pill between the circles, thin lines to both rings | the same, drawn; unlinked = the chain cut |
| Dry / wet | a thin slider, DRY ... WET, bottom right | the same style for FEEDBACK (bottom left), OUT (centre) and DRY / WET (bottom right), each with its value |
| Maker's mark | the maker's wordmark top right in a box | the Greasy.wtf mark in a box; Engage (on / off) beside it |
| Shape | in a menu / wave editor (not seen) | SHAPE: three wave buttons, top centre |

Still differs, on purpose: no drawn custom wave; values are printed (the MPC has no hover); the arcs stop at 46 degrees
so each stays inside its own touch band; Engage and Output exist only here. Film strips: blob 264 px x 48 frames, arcs
210 x 76 x 61 frames, sliders x 101 frames (under 16384 px tall each).

Q-Links: three columns, top to bottom: Mode, Rate L, Depth L, Feedback | Shape, Link, Output | Engage, Rate R, Depth R,
Mix. Mode and Engage are at the top of their columns because they sit at the top of the screen (the top knob turns the
top control); BENT stays in rows.

## Files

* `src/swayz_engine.h` the DSP (no framework): LFOs, the three swept stages, feedback, mix, Engage, the bends.
* `src/Swayz.cpp` parameters, programs, value text, the deferred prepare / reset.
* `tools/make_skin.py` the SWAY page and every sprite from code (Pillow), plus the TUI.json / Q-Links.json and the
  offline renders in `docs/skin-preview/`. `tools/bent_board.py` (an unmodified copy of MoodRing's) draws the BENT
  page from `tools/bent_spec.py`.
* `tests/dsp_test.cpp` the engine against `tests/sway_ref.h`, a verbatim copy of the 1.0.0 DSP.
* `tests/plugin_e2e.cpp` the real library, loaded like a host; `tools/check_sanitizers.sh` runs it under the sanitizers.
* `tests/measure.cpp` notch positions, stereo, clicks, levels, CPU; renders `docs/demo-audio/`.
* `ui.json` is only the SDK's fallback layout. `build_all.py` always builds `skins/` first, and the SDK copies that
  folder as it is.

## Engine

Per channel (the 1.0.0 engine, unchanged):

```
in ──(+)──┬─────────────────────────────────────────── dry ──┐
      ▲   │                                                  ├─ Mix ─► Output ─► Engage ─► out
      │   └──► [ swept stage, chosen by Mode ] ─[bends]─┬ wet ┘
      │                                                 │
      └── soft clip ◄── Feedback (± Neg FB) ◄── low cut ┘
```

| Mode | Swept stage | What the LFO moves |
|---|---|---|
| Phaser | 6 first-order allpasses in series (BENT: 4 / 12) | break frequency, 150 Hz - 5 kHz |
| Flanger | a very short delay (4-point Hermite read) | 0.25 - 8 ms |
| Chorus | a longer delay | 14 ms ± up to 6 ms (narrower at fast rates) |

* Two sine LFOs, one per side, a quarter cycle apart after a reset. Link glides the right side onto the left's rate,
  depth and phase over about 60 ms.
* The fed-back signal also joins the dry side of the mix, which keeps the notches fully deep at any Feedback. Mix is
  an equal-power crossfade; the output is turned down a little as Feedback rises (about level with the dry signal).
* The feedback loop has a low cut (80 Hz, 160 Hz for the Phaser) and a soft clip: it cannot run away.
* Mode, Stages and Bend changes fade the wet signal out and in over 5 ms: no click.
* **Engage** (new in 1.1.0) is the footswitch: a 10 ms crossfade between the effect and the untouched input. Off is
  the input bit for bit (a DSP test checks it). The engine keeps running while it is off, so the sweep is still in
  motion when you stomp back in. Default On, so old projects (which have no Engage value) load engaged.
* LFO maths (sin, exp2, tan) and all the bend control maths run every 16 samples and are ramped in between.

## BENT

The bends model what goes wrong inside an old stereo modulation pedal (LFO chip, bucket-brigade delay lines, a
battery on its last legs). Every bend is inert while Bend is down: the stock code path runs exactly as in 1.0.0,
and with Bend up but every bend at 0 the output is still bit-identical (24/24 runs each in the DSP test, block sizes
1-512, knob jumps, mode and link changes, resets).

| Bend | What it does |
|---|---|
| Starve | A dying battery: the LFO sags under load (louder input = slower sweep), stalls and sputters. |
| Drunk | The sine LFO blends into a smooth random walk. |
| Jet Lock | The LFO sticks at a random point, holds, then snaps back with a swoosh. |
| Clk Bleed | Bucket-brigade clock bleed: the wet signal is sampled and held at a clock that follows the sweep (aliasing that sweeps), plus a faint clock whine. |
| Neg FB | The feedback fades through zero into inverted polarity: hollow, honky notches. |
| Leak | Leaky buckets: the wet path darkens with the sweep, soft-clips and hisses, also inside the loop. |
| Stages | 4 / 6 / 12 allpass stages in Phaser mode; in Flanger and Chorus, the number of buckets (fewer = a lower clock: more Clk Bleed, darker Leak). |
| Bend | The master. Down = the stock pedal. |

The randomness (Starve, Drunk, Jet Lock, the hiss) comes from the bends' own xorshift generator; the stock sound
never draws from it.

## Skin

* **PEDAL** is one tab: the pedal face on the left (green enclosure, four big knobs, a three-way mini toggle for
  the mode with PHASE / FLANGE / CHORUS legends you can tap, the wordmark, the LED and the stomp switch), the hidden
  options on the right (Rate R, Depth R, Level, Link, a sketch of the two LFOs, what each mode sweeps). One tab with
  two Q-Link banks, so the face's knobs and the hidden panel's knobs each get their own rectangle (bank 1 = the four
  knobs you touch most: Rate L, Depth L, Feedback, Mix; bank 2 = Rate R, Depth R, Level, Link).
* Mode and Engage are touch controls outside the Q-Link rectangles (the lever and its legends, the stomp switch);
  they are still parameters, and Mode is on the MPC Sample's SHIFT knob 2.
* No MenuOverlay anywhere (it draws blank on the MPC). Knobs open the SDK's KnobOverlay on double tap.
* The value pills are printed into the background and the MPC draws the value text over them (an Image widget
  under a value label was not drawn on the MPC in MoodRing's testing).
* The LED is an image film strip bound to Engage; the stomp switch is a one-button toggle bound to Engage.
* "Level" on the panel is the Output parameter (name and id unchanged).
* Art fonts: Barlow Semi Condensed and Sedgwick Ave (SIL OFL, `tools/fonts/`). The MPC draws live text in its own
  Titillium Web; the previews approximate it.
* BENT uses MoodRing's board renderer unmodified, with a lime solder mask (REV GC-30) and a jellyfish mascot registered from
  `bent_spec.py` at import time (both could later move into the master `bent_board.py`).

## CPU

This Mac (Apple Silicon), 44.1 kHz: stock pedal, slowest mode 0.136 % of a core; Bend on with every bend at 50 %
and 12 stages about 0.2 % (DSP test). host_sim, 128-frame blocks: average 0.06-0.07 % per block, worst block under 0.6 %. The MPC
Key 61's Cortex-A17 is roughly 10-40 times slower, so expect about 1-5 % of one core per instance for the stock pedal
and up to about 8 % with every bend working in 12-stage Phaser mode. Unmeasured on the device.

## Crash hardening (1.1.0)

Context (2026-12-05): two other GreasyCratez plugins "keep crashing" on the user's MPC Key 61 (MPC OS 3.10.1.12);
no device log exists. Sway itself has no crash reports. Per the SDK's `docs/host-contract.md`, the MPC calls
`prepare()`, `reset()` (on resume), state load and project-load parameter writes on the UI thread while `process()`
runs on the audio thread, and the framework also runs a lazy `prepare()` on the audio thread after a sample-rate or
block-size change.

What Sway 1.0.0 did:

1. `prepare()` called `std::vector::assign` on both delay lines from whichever thread called it. At an unchanged
   size `assign` keeps the memory and only zeroes it (a click at worst). A sample-rate change that needs a bigger
   buffer reallocates, and an audio block running at that moment would read and write freed memory.
2. `reset()` rewrote LFO phases, smoothers, the mode and the delay memory from the UI thread while `process()` used
   them (a data race; with floats and ints it is memory-safe but can glitch).
3. Its tail (88200 samples) was already real and finite.

What 1.1.0 changes:

1. `prepare()` and `reset()` only store a request (atomics); `process()` applies it at the start of the next block,
   on the audio thread. Nothing else touches DSP state from outside `process()`. State load stays deferred by the
   framework.
2. All memory is allocated once, in the constructor, sized for 192 kHz (8192-sample delay lines). `prepare()` only
   changes coefficients and lengths inside that, and clamps the rate to 8 k - 192 kHz (NaN included).
3. `tailSamples` stays 88200 (2 s); the DSP test measures the worst ring-out to -90 dBFS at 1.37 s.
4. No threads, no host calls, no I/O, no logging in `process()`. Delay reads are masked, the delay length is clamped,
   and non-finite engine state resets that channel's state in place (it cannot arise from finite input; belt and
   braces).

**Proven (on this Mac):**

* `tests/plugin_e2e.cpp` against the real library: identity, 14 programs, zero `audioMasterAutomate` / MIDI / other
  host calls, no new threads, bit-exact bypass, every mode × stages with every bend at 100 % finite, sample rates
  22.05 k-192 k × block sizes 1-512, chunk round trip, Sway 1.0.0 chunks load with Engage on and Bend off, a truncated
  chunk leaves the output finite and a garbage chunk is refused. Bit-identical to a Sway 1.0.0 library built from the old source (236647 stereo
  samples, 0 differ; programs 0-7, knob writes, suspend/resume, block sizes 1-512).
* The stress test: one thread processes audio (1-32 frames per call) while another suspends/resumes, switches
  44.1 / 48 / 96 kHz and block sizes 32-512, saves and loads state (including 1.0.0 chunks), switches programs,
  reads value text and writes random parameters for 4 s. Output stays finite. Clean under ASan + UBSan.
  Under TSan: no report in Swayz's code.
* TSan does report races inside the SDK framework's own bookkeeping (`framework/mpc_plugin.h`), shared by every SDK
  plugin and left alone as the brief asks: `sampleRate_` (internalSetSampleRate vs internalProcess), `blockSize_`
  (internalSetBlockSize vs internalProcess), `prepared_` (internalResume / dispatcher vs internalProcess) and
  `numMidiIn_` (internalResume vs internalProcess). Swayz is safe against them: whichever thread calls `prepare()`,
  it only stores a rate, and the engine clamps that rate.

**Hypothesis (not proven):** the 1.0.0 `assign` race above could crash an MPC that changes the sample rate while
audio runs. Nobody has seen it happen; it was fixed because the fix is cheap and the pattern matches the crashes in
the other plugins.

**Unverified:** none of this has run on an MPC. The skin, the Q-Link banks, the stomp switch and LED, the CPU on the
Key 61 and the crash behaviour on hardware are all untested.
