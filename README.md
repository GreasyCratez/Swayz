# Swayz for MPC

A stereo modulation filter for Akai MPC standalone hardware, by GreasyCratez: **phaser, flanger and chorus on one
flat blue screen**. Two circles, LEFT and RIGHT, each with its own sweep (rate and depth), so the two sides drift
against each other and a mono sound turns wide; the link between them locks them together. The sweep can be a sine,
a triangle or a square. An on / off switch fades without a click, and the **BENT** page opens the box up: a starving
battery, a drunk LFO that sticks, bucket-brigade clock bleed and leaks, inverted feedback and 4 / 6 / 12 phaser stages.

Swayz was called **Sway** up to 1.0.0. It is the same plugin (same ID, same parameters, same sound with Bend down and
Shape on Sine). 1.2.0 puts it back on the look it was made after: the two-circle stereo modulator (see the credits).

![SWAY](docs/screenshots/swayz.png)

1.2.0 was tested on a computer and installed on an MPC Key 61 on 2026-12-13; it has not been seen or heard there yet (see [What is verified](#what-is-verified)).

## Install

Needs **MPC OS 3.10.1 or later**. On the MPC: **Menu > Preferences > Enhancements (Beta)**, switch on **Enable
Enhancements** and **External Plugin Support**, then restart the MPC.

1. Unzip `swayz-1.2.0-mpc.zip` (made by `tools/build_all.py` in `dist/`).
2. Copy the folder `GreasyCratez - VST - Swayz` into a folder named `VST2 Plugins` at the top level of a USB drive, an
   SD card or the MPC's internal drive. One folder works on every model, 32-bit and 64-bit.
3. **Upgrading from Sway: delete the old `GreasyCratez - VST - Sway` folder** from every `VST2 Plugins` folder on the
   MPC. Swayz uses the same plugin ID, so the MPC must find only one of the two.
4. Restart the MPC. On an audio, drum or plugin track add an insert effect: **External VST Plugins > GreasyCratez >
   Swayz**.

Projects saved with Sway 1.0.0 should open with Swayz and sound the same: the ID, parameter ids and parameter order
are unchanged, the new footswitch loads On and Bend loads Off. (Checked on the computer with a 1.0.0-format state
chunk; not yet confirmed on an MPC.)

**MPC Sample** (Knob FX): firmware v1.4.0 or later. On the MPC Sample turn on **MIDI Config > Dev Enhancements (Beta)
> Custom Plug-In Support**, put the MPC Sample in **SD Card Access** mode, copy the `GreasyCratez - VST - Swayz`
folder into `VST2 Plugins` on its microSD card (remove an old `GreasyCratez - VST - Sway` folder there too), eject,
and pick Swayz as a Knob FX. The SDK's `docs/knob-fx.md` has the steps. The knobs are below.

## The screen

| Tab | What | Q-Links |
|---|---|---|
| SWAY | The two circles (LEFT, RIGHT), Mode, Shape, Link, on / off and the three sliders | Columns, top to bottom. Left (Q-Links 13, 9, 5, 1): Mode, Rate L, Depth L, Feedback. Centre (14, 10, 6): Shape, Link, Output. Right (15, 11, 7, 3): Engage, Rate R, Depth R, Mix |
| BENT | The circuit board with the bends wired in | Rows: 13-16 Starve, Drunk, Jet Lock, Clk Bleed; 9-12 Neg FB, Leak, Stages, Bend |

Reading a circle: the **dark arc at the top of the ring is Rate** (it grows from 12 o'clock), the **blob and the pale
arc at the bottom are Depth**. The values are printed under LEFT / RIGHT (rate) and above DEPTH.

Touch: drag the top of a ring up or down for Rate, the blob or the bottom of the ring for Depth, the sliders sideways;
double-tap any of them for the big editor. **Mode**: tap PHASER, FLANGER or CHORUS beside the wordmark (the lit word is
the mode). **Shape**: tap the sine, triangle or square. **Link**: tap the chain between the circles. **On / off**: tap
the power button. Stages and Bend on the BENT page work as before. In Program Mode the Q-Links carry the three SWAY
columns plus a fourth: Starve, Drunk, Jet Lock, Bend.

## Controls

| # | Control | Range | What it does |
|---|---|---|---|
| 0 | **Output** (shown as OUT) | -12 to +12 dB | Output trim. |
| 1 | **Mode** | Phaser / Flanger / Chorus | What is being swept (below). Changing it fades over 5 ms, no click. |
| 2 | **Rate L** | 0.02 - 10 Hz | Speed of the left sweep (both sides while Link is on). |
| 3 | **Depth L** | 0 - 100 % | How far the left sweep travels. 0 % parks it in the middle. |
| 4 | **Rate R** | 0.02 - 10 Hz | The right side's speed. Ignored while Link is on. |
| 5 | **Depth R** | 0 - 100 % | The right side's depth. Ignored while Link is on. |
| 6 | **Link** | Off / On | On: the right side follows the left exactly (the classic mono-compatible sweep). Off: two free sweeps, wide stereo. |
| 7 | **Feedback** | 0 - 100 % | Resonance: from gentle to jet engine. It cannot run away, and the level is held about steady as you turn it up. |
| 8 | **Mix** | 0 - 100 % | Dry / wet, equal power. 50 % gives the deepest notches; 100 % in Chorus is a vibrato. |
| 9 | **Engage** | Off / On, default On | The on / off switch (was the footswitch). A 10 ms crossfade to the untouched input: no click, and Off is the dry signal bit for bit. |
| 10 | **Starve** | 0 - 100 %, default 0 | BENT: a dying battery. The sweep sags when you play loud, stalls and sputters. |
| 11 | **Drunk** | 0 - 100 %, default 0 | BENT: the sine LFO turns into a smooth random walk. |
| 12 | **Jet Lock** | 0 - 100 %, default 0 | BENT: the LFO sticks at a random point, holds, then snaps back with a swoosh. |
| 13 | **Clk Bleed** | 0 - 100 %, default 0 | BENT: the delay chips' clock bleeds through: aliasing that sweeps, plus a faint whine. |
| 14 | **Neg FB** | 0 - 100 %, default 0 | BENT: the feedback fades through zero into inverted polarity: hollow, honky notches. |
| 15 | **Leak** | 0 - 100 %, default 0 | BENT: leaky buckets. The wet sound darkens with the sweep, gets gritty and hisses. |
| 16 | **Stages** | 4 / 6 / 12, default 6 | BENT: phaser stages (2, 3 or 6 notches); in Flanger and Chorus, fewer buckets mean more Clk Bleed and a darker Leak. |
| 17 | **Bend** | Off / On, default Off | BENT master. Off = the stock sound, exactly as Sway 1.0.0. |
| 18 | **Shape** (new) | Sine / Triangle / Square, default Sine | The sweep's shape. Triangle sweeps evenly, Square jumps between two settings with rounded edges (a warble). Changing it glides over about 60 ms, no click. Sine = the 1.1.0 sound bit for bit. |

| Mode | Swept stage | Sweep range |
|---|---|---|
| Phaser | 6 allpass filters (3 notches) | 150 Hz - 5 kHz |
| Flanger | short delay | 0.25 - 8 ms |
| Chorus | longer delay | 14 ms ± up to 6 ms (narrower at fast rates, so fast settings give a usable vibrato) |

The LFOs are free-running (no tempo sync). There is no drawn custom wave: three shapes only.

## Programs

The eight from Sway, in the same order: **Swayz** (the default flanger), **Wide Chorus**, **Ensemble**, **Slow Jet**,
**Liquid**, **Old Phaser**, **Deep Swirl**, **Vibrato**. Then two Shape programs (1.2.0): **Triangle Sweep** (a slow,
even phaser) and **Square Warble** (a chorus that hops between two pitches). Then six BENT programs:

* **Bent: Dying Battery** a flanger on a flat battery: the sweep sags on the hits and sputters.
* **Bent: Drunk Chorus** a chorus that wanders off course.
* **Bent: Jet Lock** a linked jet sweep that sticks and snaps back.
* **Bent: Clock Whine** a flanger with the clock bleeding through on 4 buckets.
* **Bent: Hollow Twelve** 12-stage phaser with fully inverted feedback.
* **Bent: Leaky Buckets** a dark, gritty, hissy chorus with a little of every bend.

Every program is level-matched to the dry signal: the house level check (plucks and a pad, K-weighted, 2026-12-13)
puts all sixteen between -2.0 and +1.4 dB of bypass. Renders of every program are in [docs/demo-audio/](docs/demo-audio/).

## MPC Sample knobs

| | Knob 1 | Knob 2 | Knob 3 |
|---|---|---|---|
| normal | Rate L | Depth L | Mix |
| SHIFT | Feedback | Mode | Link |

The same mapping as Sway. With Link off, the right side stays at the program's own rate and depth (0.27 Hz, 70 %)
and the knobs move the left side only; turn Link on (SHIFT + knob 3) to have Rate and Depth drive both sides. The
on / off switch, Shape and the BENT page are not on the MPC Sample's knobs, so there Swayz stays engaged, on Sine,
with Bend off (their defaults).

## Build and test

The project lives in the Akai MPC Plugin SDK's `plugins/` folder (or set `MPC_SDK` to the SDK's path). With a Python
that has Pillow:

```
python tools/build_all.py        # DSP tests, skin + previews, native + arm32 + arm64, validation, host_sim, dist/ zip
python tools/build_all.py test   # DSP tests only
```

On macOS or Linux, two more checks:

```
tools/check_sanitizers.sh        # the real library under a 4 s threaded stress test: plain, ASan + UBSan, TSan
c++ -std=c++17 -O2 -I../../framework tests/measure.cpp -o build/measure
build/measure build/native/swayz.dylib docs/demo-audio     # .so on Linux
```

`tests/measure.cpp` checks each mode's notch positions, feedback, linked vs free stereo, the chorus wobble, clicks
when controls jump, the worst-case level and CPU, and renders every program to `docs/demo-audio/`. The skin is drawn
in code by `tools/make_skin.py` (renders in `docs/skin-preview/`). Design notes and the crash hardening:
[docs/DESIGN.md](docs/DESIGN.md).

## What is verified

1.2.0 on a Windows 11 PC, 2026-12-13: DSP tests 102 checks pass (Sine still bit-identical to Sway 1.0.0, 24 / 24
runs with Bend down and with Bend up at 0; Triangle and Square change the sound in every mode; switching Shape mid-play
is no steeper than the sweep itself). Validator 0 errors, 0 warnings; host simulator 20 passed, 0 warnings, 0 failures;
the preset-report check passes; the desktop editor builds and draws both tabs. Not run on this PC: the sanitizer
stress test and `tests/measure.cpp` (macOS / Linux).

1.1.0 on a computer (Apple Silicon Mac), 2026-12-05:

* DSP tests: 84 checks pass. With Bend down, and with Bend up and every bend at 0, the output is bit-identical to
  Sway 1.0.0 (24 / 24 runs each). The footswitch is click-free and Off is the input bit for bit.
* The real library against a Sway 1.0.0 library: bit-identical (236647 stereo samples, 0 differ).
* The SDK's validator (0 errors, 0 warnings) and host simulator (20 passed, 0 warnings, 0 failures).
* A threaded stress test (audio on one thread; suspend/resume, sample-rate and block-size changes, state load,
  program changes and parameter writes on another) under AddressSanitizer + UndefinedBehaviorSanitizer and
  ThreadSanitizer: no reports in Swayz's code.

**Not verified on an MPC:** how the SWAY page draws on the device (the MPC draws values in its own font), the Q-Link
columns, the touch buttons, whether the top and bottom of a ring take the touch cleanly beside the blob, CPU on the device, loading Sway projects, and whether the crash
hardening matters on hardware.

**CPU:** about 0.07 % of one core per instance in the host simulator on the Mac (0.14 % for the slowest mode, 0.2 %
with every bend working). The MPC is roughly 10-40 times slower, so expect about 1-5 % of a core per instance, a
little more with the bends. No tempo sync, no drawn custom LFO shape.

## Changes

* **1.2.0** (2026-12-13) A new SWAY page in the look the original Sway followed: two circles, LEFT and RIGHT (rate arc,
  depth blob and arc), the link between them, PHASER / FLANGER / CHORUS beside the wordmark, sliders for feedback,
  output and dry / wet; Q-Links in three columns. The pedal face is gone. New parameter 18 **Shape** (sine / triangle /
  square) and two programs, Triangle Sweep and Square Warble (inserted after the eight stock ones). The Greasy.wtf
  mark replaces the crate icon on both pages. Presets now report their values to the knobs on a pick.
* **1.1.0** Renamed Sway to Swayz (same ID and parameters: delete the old folder). Pedal-style screen with the hidden
  options beside the face. Engage footswitch (parameter 9). BENT page (parameters 10-17) and six BENT programs.
  Crash hardening: prepare and reset are applied on the audio thread only, all memory is allocated when the plugin
  loads (sized for up to 192 kHz), and the plugin never calls the host.
* **1.0.0** First release as Sway.

## Release

`python tools/release.py` checks `catalog/swayz.json` and makes the OpenMPC release zips, SHA-256 sums and the catalog pull-request text in `release/swayz/`; `tools/check_linux.sh` (Linux or WSL) adds the arm32 libc-import check and the sanitizer runs. The steps from version bump to catalog pull request are in [docs/RELEASING.md](docs/RELEASING.md). Swayz is not in the OpenMPC catalog yet.

## Contact

Found a bug? Open an issue here with the plugin version, your MPC model and MPC OS version.
Anything else: [support@greasy.wtf](mailto:support@greasy.wtf). New releases and announcements:
[Discord](https://greasy.wtf/discord). Made something with it? We love being tagged:
[X @GreasyCratez](https://x.com/GreasyCratez) · [Instagram @greasy.wtf](https://instagram.com/greasy.wtf),
or post it in #show-and-tell on [Discord](https://greasy.wtf/discord).
All GreasyCratez plugins: [greasy.wtf/cratez](https://greasy.wtf/cratez).

## Licence and credits

MIT ([LICENSE](LICENSE)). All DSP is original (textbook structures: Hermite-interpolated delay, first-order allpass
chain, one-pole filters, xorshift noise); no third-party code. Built with Akai's MPC Plugin SDK framework. Skin fonts:
Barlow Semi Condensed, Archivo Black (the bubbly wordmark is grown from it in code) and Sedgwick Ave (SIL Open Font License, [tools/fonts/OFL.txt](tools/fonts/OFL.txt),
[tools/fonts/OFL-ArchivoBlack.txt](tools/fonts/OFL-ArchivoBlack.txt), [tools/fonts/OFL-SedgwickAve.txt](tools/fonts/OFL-SedgwickAve.txt)). The BENT board is drawn by the same renderer as
MoodRing's.

The idea and the look were inspired by Klevgrand's Svep, a one-screen stereo modulation plugin: two circles, flat
sage green; ours is blue, on purpose, so it does not wear the original's colour. Everything here is drawn from code; the wordmark, the record-label blob centres and the mark are ours. Svep and Klevgrand are trademarks of their owner. Swayz shares no code, artwork or name
with any other product and is not affiliated with or endorsed by Klevgrand, Akai Professional or inMusic.
