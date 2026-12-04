# Third-Party Notices

This project vendors the following third-party pure-C++ DSP sources under
`third_party/` so a fresh `git clone` builds standalone on any OS. Original
copyright and license attribution are retained in the source headers.

## Open303 / rosic (`third_party/Simple303_DSPCode`)
- The `rosic_*` DSP classes and Open303 acid synth come from the **Open303**
  project (s116-ui) by the original authors.
- The rosic library is **GPL-2.0** (or later). If you distribute a binary that
  links this code, you must comply with the GPL (provide source / offer of
  source). See the upstream project for the full license text.
- Used here for the `tb303` module's acid DSP.

## Simple606 (`third_party/Simple606_Source`)
- Pure-C++ drum voices (BassDrum, Snare, HiHats, Toms, Clap).
- Copyright (c) 2026 Matthew Fecher (AnalogMatthew). Retained in headers.

## SimpleX0X (`third_party/SimpleX0X_DSP`)
- 808/909 analog-modeled drum engines (bridged-T, VCO, noise).
- Retained in headers; upstream project SimpleX0X.

## JUCE
- Fetched via CMake FetchContent (https://github.com/juce-framework/JUCE).
- JUCE is GPLv3 / commercial (dual-licensed). See JUCE licensing for details.

## Overwitch
- Optional Linux multitrack bridge (https://github.com/dagargo/overwitch),
  used at runtime, not vendored.

## UI assets (baked into `src/ui/assets/`)
- **DINOBYTE** 6×8 bitmap font by `mby` — **CC-BY 4.0**
  (https://mby.itch.io/dinobyte). Sliced from the CP437 PNG sheet into
  `DinobyteFont.h`. Attribution required; a copy of the license is at
  https://creativecommons.org/licenses/by/4.0/.
- **Kenney 1-Bit Pack** and **Kenney Input Prompts Pixel 1-Bit** by Kenney
  (https://kenney.nl) — **CC0 1.0** (public domain). Subsets baked into
  `KenneyIcons.h` and `Keycaps.h`.