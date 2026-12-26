# Digispander

<img width="962" height="913" alt="Digispander Screenshot" src="https://github.com/user-attachments/assets/1de19ded-40c3-4ca1-8ee5-0468dad475ac" />

Digispander is a standalone, open-source 16-track groovebox — complete with 16 internal synth/drum engines, a polyphonic per-track piano roll sequencer, a standalone master BPM clock, project management, a 4x4 clip-launching performance mode, full FX/master bus, and 24-bit WAV recording — with no external MIDI controller or clock required. It also pairs 1:1 over multitrack USB audio and USB MIDI as a hardware expander for the Elektron Digitakt II, Digitakt I, Syntakt, Digitone, and compatible grooveboxes across Linux, macOS, and Windows.

---

## Architecture Overview
Digispander operates on two synchronized pipelines:

1. **16-Track Standalone Groovebox, Sequencer & Sound Engine:** Internal Master BPM + per-track Piano Roll (`SEQ`) + `TRACKS` Mute/Solo + 16 multitimbral engines + `PRJ` projects + `PERF` clip launcher.
2. **Multitrack USB Audio Processor:** Overwitch / Overbridge / CoreAudio / ASIO multitrack capture + external 24-PPQN MIDI Clock sync when connected.

### The 8x2 Parameter Rule
To match Elektron hardware workflow, every sound engine conforms to a strict **2 pages x 8 parameters (16 parameters total)** specification. These parameters map directly to the 16 user-assignable CC slots on Digitakt MIDI tracks (CC 16–31 on Bank 1, or CC 70–85 on Bank 2):
- **Page A (Slots 0–7):** Engine-specific synthesis parameters (oscillators, wavetable position, machine types, FM ratios, etc.).
- **Page B (Slots 8–15):** Standardized melodic envelope and filter controls (Attack, Decay, Sustain, Release, Cutoff, Resonance, Stereo Width / Env Mod, Volume).

### The >2-Page Workstation Rule
Tabs with more than 2 pages use **numbered indicators** (`1`, `2`, `3`, ...) instead of `A`/`B`. This is an immediate visual cue that those tabs are multi-page mouse/keyboard workstations:
- **`LFO` tab:** `[1][2][3]` indicators for LFO 1, 2, and 3.
- **`FX` tab:** `1:STRIP | 2:INSERT | 3:SEND | 4:COMP`.

---

## Sound Engine Lineup (16 Engines)

### Wavetable Synthesis
- **strata:** 8-voice polyphonic wavetable synthesizer.
  - Features 16 built-in 64-frame banks (8 procedural harmonic/analog banks + 8 curated CC0-1.0 acoustic and morphing banks from AKWF-FREE and WaveEdit-Online).
  - Supports loading custom 256/512/1024/2048-sample single-cycle `.wav` tables from disk.
  - **1-bit User Wavetable Browser:** folder-by-folder `.wav` navigation with a `[..]` parent entry, 8-slice waveform preview, `[AUDITION]` / `[LOAD]` buttons, and persisted selection across restarts.
  - Bilinear inter-frame and intra-frame morphing with per-sample position smoothing.
  - Per-sample Cytomic Zero-Delay Feedback (ZDF) 2-pole state-variable filter with resonance gain compensation.
  - Stereo detuned unison and an audio-reactive 1-bit 3D isometric waterfall visualizer.

### Machinedrum Percussion & Synthesizers (via OP-XY-MNMD)
- **thump:** Authentic Elektron Machinedrum bass drum engine. Hosts 5 distinct kick models (TR-909 style, TR-808 style, acoustic, and distorted) with pitch sweep, sample-accurate slicing, and polyphonic chord root-note trigger arbitration.
- **alloy:** Comprehensive Machinedrum metal and percussion engine. Houses 22 selectable drum models covering snares, claps, rimshots, hi-hats, cymbals, toms, and percussion.
- **monobox:** Elektron Monomachine pure-synthesis module. Provides 8 classic digital synthesis models, including SID-6581 emulation, Superwave SAW, and VO-6 vocal synthesis.

### Physical Modeling & Macro Oscillators (via Mutable Instruments)
- **rings:** Polyphonic modal and sympathetic string resonator based on Mutable Instruments Rings. Features 6 resonator models (modal strings, sympathetic strings, modulated/inharmonic strings, 2-op FM, western chords) with up to 4-voice polyphony. Includes `StereoWidener` for true stereo widening.
- **plaits:** Multi-model macro oscillator based on Mutable Instruments Plaits. Provides 24 distinct synthesis engines covering virtual analog, waveshaping, additive, FM, grain, speech, chords, and physical modeling.
- **flute:** Steampipe-inspired physical-modeling waveguide flute engine.

### Classic & Subtractive Synthesizers
- **tb303:** Acid bassline synthesizer using open303/rosic DSP. Features authentic 18 dB diode ladder emulation, accent dynamics, slide articulation, and square/saw oscillators. Includes per-sample smoothed Cutoff & Resonance (zipper-free sweeps), a non-finite guard, and authentic per-note Accent & Slide integration with the `SEQ` piano roll.
- **vapoly:** Virtual analog subtractive polyphonic synthesizer. Features multi-waveform primary oscillators, sub-oscillator, detune width, and low-pass filtering with resonance compensation. Includes `StereoWidener` (Niemitalo 90° quadrature allpass > 220 Hz, mono sub-bass, mono-sum safe) for true stereo widening.
- **superwave:** JP-8000-style 7-voice detuned Saw/Square/Triangle unison synthesizer with Szabó center/side `MIX`, continuous analog `DRIFT`, and independent L/R filtering.
- **fm:** 4-operator algorithmic frequency modulation synthesizer with configurable operator ratios, modulation indices, and feedback loops.
- **pd:** Dual-waveform phase distortion synthesizer inspired by Casio CZ-series architecture.
- **complex:** West-Coast Complex Oscillator + Buchla Wavefolder + Vactrol Low-Pass Gate (`LIN FM` / `TZFM` / `RM` / `SYNC`, `SYM` asymmetry + DC blocker, `BOTH` / `LPF` / `VCA` / `PLUCK` LPG). Includes `StereoWidener` for true stereo widening.
- **sublab:** Mono-legato split-band phase-locked sub-bass engine (`85 Hz` HPF upper, Buchla wavefolder, `250 Hz` LR4 crossover + 90° Hilbert width keeping `< 250 Hz` 100% mono). Sub-bass remains mono; internal 250 Hz LR4 + 90° Hilbert widener applies stereo width only above 250 Hz.
- **stratim:** Dual-VCO analog/subtractive monophonic synth with `polyBLEP` Saw/Square combinations + Hard Sync via `OSC CFG`, `VCO2 TUNE` (`±24 st`), `BEAT HZ` linear detune, asymmetric saturation, 2× oversampled TPT/ZDF 4-pole self-oscillating ladder filter, dedicated Filter envelope (`F.ATK`/`F.D/R`/`F.SUS`), and a `CFG` page for 6 glide curves, note priority, legato/retrigger modes, key tracking, and velocity sensitivity.
### Live Audio Granular
- **granular:** Real-time granular processor. Buffers the incoming audio of the paired Digitakt USB channel in real time, allowing live audio to be granulated into movable, pitch-shifted, and randomized cloud textures. `SRC` supports `INT` (internal buffer), `TRK 1–16` (other Digitakt tracks), and `EXT` (summed external USB/Overwitch bus).

---

## Groovebox Workflow

### Standalone Master Clock (`[BPM:...]`)
Always-accessible bottom status bar tempo control (click-to-type, drag, mouse-wheel, double-click reset to 120) driving Sequencer, Arpeggiator, LFOs, Delay, and Performance Mode standalone, automatically displaying/locking to `CLK:...` when external 24-PPQN MIDI clock is flowing.

### Per-Track Piano Roll Sequencer (`SEQ` / `F6`)
- Up to 64 steps (1–4 bars of 16th notes) and 128 polyphonic notes per track, real-time 30 Hz playhead, lock-free auditioning, and clean stop/edit note-off handling.
- Per-note **Accent (`ACC`)** & **Slide (`SLD`)** with `A`/`S` badges and active button highlights (authentic Open303 accent/slide + legato on poly/mono synths).
- Click-to-select (re-click to delete) with span-overlap protection, keyboard grid cursor (`Arrows`, `Enter`, `Del`, `Space`, `[`/`]`), per-track octave memory & auto-framing, `[PAT-OCT]` / `[PAT+OCT]` whole-pattern octave shifting, `LEN`, `VEL`, `DUPL`, and `CLEAR`.

### Track Mute `[M]` & Solo `[S]` (`TRACKS` tab)
Clickless ramped per-track Mute/Solo keeping sequencers, arps, and LFOs phase-locked in the background; persisted per project.

### Project Save/Load (`[PRJ]`) & Module Presets (`[PRS]`)
Full project files (`~/.config/expander/projects/*.json`) cleanly isolating musical state (all 16 channels, sequences, Mute/Solo, FX, master, Strata user WAV) from global rig preferences (devices, profile, palette, dirs, visualizer queue, CC bank/focus/pickup). Hardened, atomic per-module presets (`~/.config/expander/presets/`).

### Performance Mode Clip-Launcher (`[PERF]` / `F7`)
4x4 16-pad grid, preloaded RAM cache (zero-glitch live switching), **Multi-Pad Cue Queue (`Q1`, `Q2`, ...)** with transition-length handoff, quantized launching (`INSTANT / 1BT / 1BAR / 2BAR / 4BAR`), `HOLD / NEXT / LOOP` follow-action chaining (`1B–32B` grid popup), `[CAPTURE LIVE]`, `[ASSIGN PROJ]`, optional `[MIDI PC]` Digitakt pattern sync, Performance Set manager (`~/.config/expander/sets/`), and `[ ? GUIDE ]` modal.

---

## Modulation, Arpeggiator & Master Bus

### Triple Mod LFOs (3 Per Channel)
Every channel includes three independent modulation LFOs (`LFO 1–3`):
- **7 Waveforms:** Triangle, Sine, Square, Saw Down, Ramp Up, Exponential, and Sample & Hold (Random).
- **4 Trigger Modes:** Free (continuous), Trig (restarts phase on note), Hold (latches one sample per note), and One (single-cycle shot).
- **Tempo Sync:** Multipliers from x0.25 to x16 synced to MIDI clock, as well as un-synced free frequency (0.05 to 20 Hz).
- **Fade Envelope:** Integrated bipolar fade-in / fade-out envelope.
- **Routing:** Can modulate any of the 16 synth parameters or 8 track FX parameters without altering saved base values.
- **Live Phase-Shifted Waveform Display:** Each LFO's waveform is rendered in the UI with real-time horizontal phase shift as the `PHASE` parameter changes.
- **Modulation Badges:** `L1` / `L2` / `L3` badges appear on target parameters indicating which LFO(s) are modulating them.
- **Live Bipolar Modulation Bars:** Live 30 Hz bipolar modulation bars on targeted `SYNTH` parameters (never flashing during manual drags) and full unclipped `0..1` sweep scaling from midpoint at `100%` depth.

### Arpeggiator (Per Channel)
- **Modes:** Off, On, Hold (latches played notes).
- **Directions:** Up, Down, Order (note played order), Up/Down, Down/Up, and Random.
- **Clock Sync:** 8 musical divisions (1/1 to 1/32, including triplet subdivisions) with swing (50% to 75%) and octave expansion (1 to 4 octaves).
- **Cycle Retrigger:** Retriggers slow LFO cycles at sequence step 0 during Hold-Arp playback.
- Automatic sync to standalone **Master BPM** when external MIDI clock is inactive.

### Consolidated `FX` Tab & Drop-In Insert FX
Digispander has **6 top-level tabs** (`TRACKS | SYNTH | ARP | LFO | FX | SEQ`), each with its own page system. The `FX` tab contains **4 numbered sub-pages** (`1:STRIP | 2:INSERT | 3:SEND | 4:COMP`):

**`1:STRIP`** — Per-track channel strip: `LVL`, `LOW`, `MID`, `HI`, `INS` (per-track insert wet/mix amount, synced with `2:INSERT` `MIX`; `[INS:<TYPE>]` opens the 7-FX dropdown), `DLY`, `REV`, `PAN`.

**`2:INSERT`** — Per-track **8-parameter Drop-In FX workstation** supporting 7 pre-allocated real-time-safe FX types: `SAT`, `CRSH`, `FOLD`, `CHORUS`, `PHASER`, `FLANGE`, `FILTER`. Features unified `[ACTIVE]` / `BYPASSED` bypass state and a `[TRK:Tn]` direct track selector popup for jumping between tracks.

**`3:SEND`** — Master Delay (`CLN` / `TAPE` / `BBD`) + Master Reverb (`HALL` / `SPRG` / `PLAT`).

**`4:COMP`** — Master Sidechain Compressor with `SCS` sidechain source (`MAIN` / `TRK1–16` / `CH1–16`).

### Track Insert FX (Tracks 1–16)
- **3-Band EQ:** Parametric mid band plus low-shelf and high-shelf filters.
- **Routing:** Independent pan, channel level, delay send, and reverb send per track.

### Shared Master FX & Bus Chain
- **Master Delay:**
  - Snapped to 12 musical beat divisions (1/32 to 1/2, including dotted and triplet subdivisions).
  - Synchronized dynamically to incoming MIDI clock BPM.
  - Fractional delay buffer interpolation with one-pole smoothing eliminates clock-jitter crackle.
  - Switchable true alternating Left/Right Ping-Pong (`DLY:PP`) and dual stereo mode (`DLY:ST`).
- **Master Reverb:** Algorithmic stereo space processor with adjustable room size, decay time, high-frequency damping, and mix.
- **Stereo Master Compressor & SCS:**
  - Full dynamics control: Threshold, Ratio, Attack, Release, Makeup Gain, and High-Pass Sidechain Filter.
  - **Streamlined 33-Source Sidechain (SCS):** Select from `MAIN`, `TRK1–16`, or `CH1–16`. Selecting any individual track or synth channel automatically routes it to the sidechain detector while bypassing it from the compressor gain reduction stage, eliminating kick ducking without complex routing.
- **Safety Limiter:** Global soft ceiling and NaN/Inf isolation preventing bus overload.
- **Session Recorder:** Integrated 24-bit WAV session recorder capturing post-master output directly to disk.

---

## User Interface & Aesthetic
- **1-Bit Pixel Aesthetic:** Custom rendering engine running at a native 480x456 resolution (scaled integer 2x to 960x912) using the DINOBYTE pixel font.
- **Context-Sensitive CC Focus:**
  - **SCR Mode (Default):** Incoming MIDI CCs (CC 70–85 / CC 16–31) follow the currently selected UI screen (Synth, Arpeggiator, LFO, FX (Strip, Insert, Send, or Comp)).
  - **SYN Mode:** MIDI CCs remain strictly pinned to channel synth parameters regardless of what tab is on screen.
  - Toggle instantly between modes using the **`C`** key or top-bar control.
- **Modular 1-Bit Visualizers:** Integrated 30 Hz real-time audio-reactive visualizers, including Conway's Game of Life, Voronoi tessellation, topographic contours, oscilloscopes, Strata's 3D isometric hidden-line waterfall, and a 1024-pt Radix-2 FFT spectrum/centroid/dominant-frequency visualizer pipeline.
- **Interactive Choice Dropdown Popups:** Context-sensitive choice popups across `SYNTH`, `ARP`, `LFO`, `FX`, and `CFG` for all discrete parameter selectors.
- **Palette Editor (`[PAL]`):** Built-in two-tone color customization with live hex editing, slider controls, and an automatic contrast protection guard to prevent unreadable interfaces.
- **Device Mode dropdown menu:** `DT2 [16]`, `ST [12]`, `DT1 [8]`, `DN1 [4]`, `GEN [16]`.
- **Sealed modal click handling:** `F1–F6` tabs, `F7` Performance Mode.

---

## Audio Backends & Routing
| OS | Audio Driver | Recommended Routing | Fallback Mode |
| :--- | :--- | :--- | :--- |
| **Linux** | JACK / PipeWire | [Overwitch](https://github.com/dagargo/overwitch) (42-ch DT2 / 12-ch DT1 auto-connect) | `--juce-audio` (ALSA/PulseAudio) |
| **macOS** | JUCE / CoreAudio | Elektron Overbridge Aggregate Device | Standard 2-ch CoreAudio interface |
| **Windows** | JUCE / ASIO | Elektron Overbridge ASIO Driver | Standard ASIO or WASAPI device |

*Running without Elektron hardware:* Digispander defaults to standard two-channel stereo output when no multitrack device is detected. All sound engines, arpeggiators, and effects can be played directly from standard MIDI keyboards or USB controllers. When no Elektron hardware is detected, Digispander preserves your saved device profile (defaulting to 16-track `DT2 [16]` / `GEN [16]`, never downgrading to `DT1 [8]`) and runs completely standalone with or without a MIDI controller.

---

## Installation & Pre-built Binaries
Pre-compiled binary packages are generated on every release:
- **Linux** (`Digispander-linux-x64.zip`): Unzip, make executable (`chmod +x Digispander`), and launch `./Digispander`. Requires JACK or PipeWire-JACK.
- **macOS** (`Digispander-macos.zip`): Unzip and launch `Digispander.app`. If macOS Gatekeeper flags the application as unsigned, right-click and choose **Open**, or run:
  ```bash
  xattr -cr Digispander.app
  ```
- **Windows** (`Digispander-windows-x64.zip`): Unzip and run `Digispander.exe`. If Windows SmartScreen appears, click **More info -> Run anyway**.

---

## Building from Source
### Prerequisites
- C++17 compliant compiler (GCC 9+, Clang 10+, or MSVC 2019+).
- CMake 3.20 or newer.
- Linux only: `libjack-dev` or `pipewire-jack` (`pkg-config jack`).
- macOS/Windows: No external audio dependencies required; JUCE is configured automatically via CMake.

### Build Instructions
```bash
git clone https://github.com/Fadedlimes/Digispander.git
cd Digispander
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j$(nproc)
ctest --test-dir build --output-on-failure
```

### Launch
- **Linux (Overwitch):**
  ```bash
  ./build/Expander_artefacts/Release/Digispander
  ```
- **Hardware Diagnostics Probe:**
  ```bash
  ./build/expander_probe_artefacts/Release/expander_probe
  ```

---

## Repository Structure
```
src/
├── app/       # Application lifecycle, JACK/JUCE audio drivers, MIDI routing, session JSON, ProjectStore, PerformanceSet, SessionSync
├── core/      # RT-safe engine core, channels, voice runners, ModLfo, Arpeggiator, parameter maps, TrackSequence, PatternSequencer
├── fx/        # Biquad filters, 3-band EQ, 7-type Drop-In TrackInsert (SAT/CRSH/FOLD/CHORUS/PHASER/FLANGE/FILTER), ping-pong delay, reverb, master compressor, StereoWidener
├── modules/   # 16 internal sound engines (strata, thump, alloy, monobox, rings, plaits, tb303, vapoly, superwave, fm, pd, complex, flute, sublab, stratim, granular); md/ and mnm/ are shared DSP helper libraries
└── ui/        # 1-bit pixel graphics engine, visualizers, popups, and Digispander editor (ExpanderEditor Core/Draw/Modals/Input/Seq/Perf)
third_party/   # Vendored DSP sources (Open303, OP-XY-MNMD, Mutable Instruments)
tests/         # Automated headless unit, DSP, and MIDI loopback test suites
tools/         # Wavetable packaging and offline development scripts
```

---

## Licensing & Trademarks
- **Digispander Core Engine & Sound Engines (`expander_core`):** Released under the **MIT License**. Core DSP, voice runners, and utilities contain zero JUCE dependencies and are designed for reuse in standalone code, microcontroller firmware, or audio plugins.
- **Third-Party DSP Components:**
  - OP-XY-MNMD (`thump`, `alloy`, `monobox`): MIT License.
  - Mutable Instruments Eurorack (`rings`, `plaits`): MIT License.
  - Open303 / rosic (`tb303`): MIT License / GPL compliant.
  - Adventure Kid Waveforms (`AKWF-FREE`): CC0-1.0 Public Domain Dedication.
  - WaveEdit Community Archive (`wavedit-online`): CC0-1.0 Public Domain Dedication.
  *(See `third_party/THIRD_PARTY_NOTICES.md` for full copyright texts).*
- **Compiled Desktop Binary:** The final desktop application binary links against JUCE under the **GNU General Public License v3 (GPLv3)**.
- **Trademarks:** Digitakt, Syntakt, Digitone, Machinedrum, Monomachine, and Overbridge are registered trademarks of Elektron Music Machines MAV AB. Digispander is an independent open-source project and is not affiliated with, sponsored by, or endorsed by Elektron.
