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

## OP-XY-MNMD Machinedrum DSP (`third_party/opxy_mnmd`)
- Machinedrum-style drum voices (TRX/EFM/P-I/GND families) from the
  **OP-XY-MNMD** project (https://github.com/mmockett/OP-XY-MNMD),
  Copyright (c) 2026 OP-XY MNMD contributors — **MIT** (see
  `third_party/opxy_mnmd/LICENSE`).
- Vendored: `lib/{amp_curve.h,md_dsp.hpp,md_efm.hpp,md_kit.hpp,md_modal.hpp,
  md_rig.hpp,md_tables.hpp}` and 24 voice headers under `voices/` (the THUMP (5
  bass drums) and ALLOY (22) sets used by `src/modules/md/`). `md_view.hpp` and
  `opxy::draw` are
  intentionally NOT vendored.
- Local portability modifications (all under `third_party/opxy_mnmd/`):
  - Added a minimal pure-C++17 SDK shim `opxy_shim/opxy/{types,q31,audio}.hpp`
    (`opxy::i32/u32/...`, `q31::multiply/add/half/maximum`, `Output`, `Pitch`,
    `block_frames=64`). `q31::multiply` = `(i64)a*b >> 31`.
  - `__attribute__((noinline))` → `MD_NOINLINE` (`__declspec(noinline)` on MSVC).
  - `md_modal.hpp`: removed the `__may_alias__` `half_word` /
    `reinterpret_cast` over `sine_table`; the top 16 bits are now read as
    `sine_table[i] >> 16` (portable, endian-independent, no aliasing UB).
  - Removed reliance on `-fwrapv`: added `md::wrap_add/wrap_sub/twice`
    (unsigned-cast two's-complement) and `gain()` shifts through unsigned, so
    signed overflow is never UB (MSVC / UBSan clean). Bit-identical to the
    reference (verified sample-for-sample at 44.1 kHz).
  - Added explicit standard headers (`<cstdint>` via the shim).
- The upstream code targets a freestanding C++11 Blackfin SDK at a fixed
  44100 Hz; the host wrapper `src/modules/md/MdVoiceRunner` runs it at 44.1 kHz
  and resamples to the host rate.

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
## OP-XY-MNMD Monomachine voices (additional)
- Vendored `voices/{sid_6581,swave,fmp,vo_6}.hpp` from `/tmp/OP-XY-MNMD` (MIT).
- Portability: `__attribute__((noinline))` replaced with `MD_NOINLINE`; lowercase
  `unix` variable renamed to `unix_` to avoid the predefined `unix` macro.

## AKWF-FREE (curated wavetables)
- `AKWF_cello`, `AKWF_epiano`, `AKWF_hvoice`, `AKWF_c604` sourced from **AKWF-FREE** by Kristoffer Karl Axel Ekstrand — **CC0-1.0** (public domain). Curated and resampled into `src/modules/strata/StrataBuiltinTables.h`.

## wavedit-online / WaveEdit community archive (curated wavetables)
- `RESO_PD_.WAV`, `SAW_BEND.WAV`, `JUNOX_HO.WAV`, `SYNLP35.WAV` sourced from **wavedit-online** (smpldsnds / WaveEdit Community Archive) — **CC0-1.0** (public domain). Curated and resampled into `src/modules/strata/StrataBuiltinTables.h`.
- `third_party/mutable_rings/rings/dsp/limiter.h`: added NaN/Inf guard, peak clamp (6.0), and faster recovery slope (0.0005/0.0002) to prevent long lockup after loud transients.
- `src/modules/rings/RingsModule.cpp`: reset reverb buffer, Part, and biquad on model change.
