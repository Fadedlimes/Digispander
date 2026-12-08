# Digispander
<img width="962" height="913" alt="image" src="https://github.com/user-attachments/assets/1de19ded-40c3-4ca1-8ee5-0468dad475ac" />
A standalone desktop application (Linux / macOS / Windows) that acts as a
software expander for the Elektron Digitakt II, Digitakt I, and future
Digi/Synt boxes.

> **Status: cross-platform beta.** The UI is a minimal 1-bit monochrome pixel
> prototype. DSP and the runtime plugin ABI are stable; the UI is intentionally
> lean. All DSP is vendored under `third_party/` so a fresh clone builds with no
> sibling directories required.

It does two things:

1. **Hosts a suite of MIDI-controlled synth modules** on 16 channels (8 on MK1).
   Any Digitakt track set to MIDI channel N drives app channel N, and any channel
   can be assigned any module (TB-303, VA poly, FM, phase distortion, granular,
   single-voice drum, ...). Every module exposes the same 2 pages x 8 parameters
   = 16 params, mapped 1:1 to the Digitakt MIDI track's 16 freely-assignable CC
   slots (CC 16-31 / CC 70-85). Notes, velocity, pitch-bend and aftertouch drive
   the engine. The granular module consumes the paired Digitakt track audio.
2. **Takes the Digitakt II's multitrack USB audio** (Overwitch on Linux,
   Overbridge/CoreAudio/ASIO/WDM on macOS/Windows), applies per-track insert FX
   (3-band EQ + drive), shared send FX (tempo delay + reverb) and a master stereo
   compressor with sidechain, then outputs to local monitors and the Digitakt.

## Audio backends

- **Linux:** `JackAudioIO` (libjack / PipeWire) with Overwitch 42ch DT2 / 12ch
  DT1 auto-connect.
- **macOS / Windows:** `JuceAudioIO` (`juce::AudioDeviceManager`) using
  Overbridge (CoreAudio / ASIO / WDM). Also works with any standard 2-ch
  interface, so you can test all synths/ARP/FX without a Digitakt.
- **Linux fallback:** `--juce-audio` forces the JUCE backend; `--audio-device=NAME`
  picks a specific output device.

## Running pre-built downloads

Every push uploads per-platform builds to GitHub Actions
([Actions](../../actions)), and pushing a `v*` tag (e.g. `v0.1.0-beta`)
attaches zipped packages to a [Release](../../releases):

- **Linux** (`Digispander-linux-x64.zip`): unzip, `chmod +x Digispander`,
  then run `./Digispander` (needs JACK/PipeWire + Overwitch for Digitakt I/O).
- **macOS** (`Digispander-macos.zip`): unzip and open `Digispander.app`. The
  app is unsigned, so either Right-Click → **Open**, or run
  `xattr -cr Digispander.app` in Terminal to clear the quarantine flag.
- **Windows** (`Digispander-windows-x64.zip`): unzip and run `Digispander.exe`.
  If SmartScreen appears, choose **More info → Run anyway**.

No compiler or CMake needed for these.

## Build (all platforms)

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
```

- **Linux** needs `libjack` (`pkg-config jack`) and a C++17 compiler.
- **macOS** (Xcode CLT) and **Windows** (Visual Studio 2022 + CMake) need no
  extra audio libs; JUCE is fetched automatically.

## Run

- **Linux (Overwitch):** start `overwitch-service`, then
  `./build/Expander_artefacts/Release/Digispander` (or `.../Digispander` on
  single-config generators).
- **macOS / Windows:** put the Digitakt in Overbridge mode, then launch
  `Digispander` from the build artefacts (or your IDE). No Digitakt? The
  JUCE backend runs on the default sound card so you can play any synth/ARP/FX
  from a MIDI keyboard.

### Probe / diagnostics (Linux)

```bash
./build/expander_probe_artefacts/Release/expander_probe
```

## Layout

```
src/core/      Module SDK, Channel, Arpeggiator, MIDI ring, param/CC map, Session, plugins
src/fx/        EQ, drive, delay, reverb, compressor, biquad
src/modules/   tb303, vapoly, fm, pd, granular, thump, alloy, superwave
src/app/       AudioEngine, AudioBackend (JackAudioIO + JuceAudioIO), MIDI, app shell, probe
src/ui/        1-bit pixel renderer (WidgetHint auto-rendering, preset browser)
third_party/   vendored Open303/rosic, OP-XY-MNMD Machinedrum DSP (+ notices)
tests/         hardware-free unit + loopback tests
```

## Reuse

All DSP is vendored under `third_party/` (see `third_party/THIRD_PARTY_NOTICES.md`).
Override with `-DEXPANDER_SIMPLE303_DIR=...`, `-DEXPANDER_SIMPLE606_DIR=...`,
`-DEXPANDER_SIMPLEX0X_DIR=...` to point at local checkouts.

## Docs

- [docs/OVERWITCH.md](docs/OVERWITCH.md) - setup and channel map
- [docs/CC_MAP.md](docs/CC_MAP.md) - default 16-CC parameter map
- [docs/MODULE_AUTHORING.md](docs/MODULE_AUTHORING.md) - writing a new module
- [docs/PLUGINS.md](docs/PLUGINS.md) - runtime-loadable module plugins
- [docs/DIGIKIT_BRIDGE.md](docs/DIGIKIT_BRIDGE.md) - proposed Digikit Enhanced Mode

## Licensing & Open Source Parity

- **Digispander Source Code & Core DSP (`expander_core`):** Released under the **MIT License**. You are free to reuse, modify, port to embedded microcontrollers (Daisy/Teensy), or adapt the sound engines into your own projects.
- **Third-Party DSP:** Vendored DSP from Mutable Instruments (`rings`, `plaits`), OP-XY-MNMD (`thump`, `alloy`, `monobox`), and Open303 (`tb303`) are licensed under their respective MIT licenses (see `THIRD_PARTY_NOTICES.md`).
- **Compiled Application Binary:** The standalone desktop application links against the JUCE framework under the **GNU General Public License v3 (GPLv3)**.
- **Trademarks:** Digitakt, Syntakt, Digitone, Machinedrum, and Monomachine are registered trademarks of Elektron Music Machines MAV AB. Digispander is an independent open-source project and is not affiliated with or endorsed by Elektron.
