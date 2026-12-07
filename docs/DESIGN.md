# Digispander — Design Philosophy

A standalone 42-channel (Overwitch) / 12-channel (MK1) audio expansion for the
Elektron Digitakt II (and Digitakt I / future Digi-Synt boxes), built as a
**native JACK client** (Linux) or **JUCE audio backend** (macOS/Windows) with a
pure-C++ DSP core and an original 1-bit pixel UI. This document records the
principles that constrain every change.

## 1. Elektron CC parity, no redundant controls

- Each module exposes exactly **16 parameters**, mapped 1:1 to the Digitakt's
  **CC 70–85** (default) or **CC 16–31** (bank 2). Page A = slots 0–7, Page B =
  slots 8–15. What you see on the Digitakt is exactly what the module has.
- **No redundant controls.** A parameter appears once. If two knobs would do the
  same job they are merged (e.g. `vapoly` DETUNE + MIX → one DETUNE; the freed
  slot becomes SUB).
- **No dead-zone 2-state knobs.** A continuous knob must do something across its
  whole travel; a control that is "off" for half its range and "on" for the rest
  is a bug, not a feature.

## 2. Standardized Page B envelope block

Page B slots **0–3 are always `ATK → DEC → SUS → REL`** (CC 78–81) on every
pitched synth (`tb303`, `vapoly`, `superwave`, `fm`, `pd`, `granular`), with
`VOL` in slot 7 (CC 85) where applicable. A user can tweak the amp envelope
blindly on the Digitakt's `AMP` page without switching screens. Module-specific
extras fill slots 4–6.

## 3. Single-voice-per-track discipline; cross-track granular; pre-fader SCS

- `thump` and `alloy` are **one voice per track** (no polyphony) — drum machines,
  not synths.
- `granular` is the one module that **taps another track's audio** (`SRC`) and is
  therefore cross-track; the engine mutes the tapped track's dry mix to avoid
  double-triggering.
- The master compressor's **sidechain source (`SCS`)** can be `MAIN`, any
  `TRK1..16` (Digitakt track, pre-fader) or `CH1..16` (Expander synth channel).

## 4. Dedicated ARP tab, TRACKS grid, CC:SCRN / FLW-, A ↔ B auto-page-flip

- **`TRACKS`** is a grid of live channel tiles; **`SYNTH`** is the 2-page
  (A/B) module editor; **`ARP`** is a dedicated arpeggiator tab (8 params,
  `N/A` for non-pitched modules); **`TRK FX`** and **`MASTER`** complete the set.
- **`CC:SCRN`** routes incoming CCs to the on-screen tab; **`FLW-`** follows the
  last-touched channel; on `SYNTH`, a Page-A CC (70–77) flips to A and a Page-B
  CC (78–85) flips to B automatically.

## 5. Original 1-bit pixel UI, real-time-safe boundaries

- The UI is a hand-rolled **1-bit framebuffer** (320×240) rendered with a 5×7
  bitmap font. `WidgetHint` auto-renders built-ins **and** `.so` plugins
  identically (Level, Filter, Envelope, Choice, Waveform, StackWave, AlgoDiagram,
  Comp, Drive, Bipolar, Curve).
- The **audio thread never allocates, locks or blocks**: all buffers are
  pre-allocated, MIDI is lock-free (ring buffer + atomics), and modules are
  swapped via `std::shared_ptr` (atomic load/store) so a message-thread swap can
  never free a module mid-render. The arpeggiator is fixed-capacity and
  sample-accurate, synced to Digitakt MIDI Clock (0xF8, 24 PPQN) with an internal
  BPM fallback.

## 6. Module SDK

Modules are pure C++ (`src/core/Module.h`) with a stable C ABI
(`src/core/ModulePlugin.h`) for `.so` plugins. The engine owns the process
context (track inputs, main bus, external inputs); a module declares
`wantsAudioInput()` / `audioSourceTrack()` / `supportsArp()` and otherwise stays
self-contained. No external DSP framework leaks into the core.