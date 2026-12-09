# Default MIDI CC map

Every module exposes 16 parameters as 2 pages of 8. Two CC banks are supported,
switchable in the top bar (`CC16` / `CC70`) and persisted in `session.json`:

- **Bank 0 — CC 16-31** (the original layout).
- **Bank 1 — CC 70-85** (Digitakt II's stock MIDI track CC range; **default**).

The `CCxx` slot labels in the 2x4 grid update dynamically (`CC70..CC77` on Page A,
`CC78..CC85` on Page B in bank 1). Notes, velocity, pitch-bend and aftertouch
arrive on the same MIDI channel.

Any channel 1-16 can host any module; the map below is per module, not per
channel.

**Standardized Page B:** on every pitched synth (`tb303`, `vapoly`, `superwave`,
`fm`, `pd`, `granular`) Page B slots 0–3 are always **ATK → DEC → SUS → REL**
(CC 78–81 in bank 1 / CC 24–27 in bank 0), with `VOL` in slot 7 (CC 85 / CC 31).
Module-specific controls fill slots 4–6. This lets you shape the amp envelope
blindly on the Digitakt's `AMP` page.

## Module list

`tb303` (mono acid), `vapoly` (VA poly), `fm` (3/4-op FM), `pd` (phase
distortion), `granular` (consumes Digitakt track audio), `thump` (10 kick/tom
Machinedrum voices) and `alloy` (22 snare/hat/cymbal/perc Machinedrum voices),
`superwave` (polyphonic super-wave VA: Saw/Square/Tri).

## TB-303 (`tb303`)

| Page | Knob | CC | Range | Def |
|------|------|----|-------|-----|
| A | Waveform | 16 | 0..1 (saw..square) | 0 |
| A | Tuning | 17 | 400..480 Hz | 440 |
| A | Cutoff | 18 | 100..12000 Hz | 800 |
| A | Resonance | 19 | 0..100 % | 20 |
| A | EnvMod | 20 | 0..100 % | 50 |
| A | Decay | 21 | 30..3000 ms | 300 |
| A | Accent | 22 | 0..100 % | 0 |
| A | SlideTime | 23 | 10..400 ms | 60 |
| B | NormalAttack (ATK) | 24 | 0.3..30 ms | 3 |
| B | AmpDecay (DEC) | 25 | 16..3000 ms | 500 |
| B | AmpSustain (SUS) | 26 | -60..0 dB | 0 |
| B | AmpRelease (REL) | 27 | 10..2000 ms | 100 |
| B | AccentDecay | 28 | 30..3000 ms | 200 |
| B | AccentAttack | 29 | 0.3..30 ms | 3 |
| B | PreFilterHP | 30 | 20..2000 Hz | 20 |
| B | Volume | 31 | -60..0 dB | 0 |

## VA Poly (`vapoly`)

Page A = wave/osc/filter; Page B = ADSR/mod/width/vol (no duplicated filter).

| Page | Knob | CC | Range | Def |
|------|------|----|-------|-----|
| A | WAVE | 16 | 0..1 (SAW↔SQR↔TRI) | 0 |
| A | DETUNE | 17 | 0..50 cents | 10 |
| A | MIX | 18 | 0..1 | 0.5 |
| A | CUTOFF | 19 | 20..18000 Hz log | 3000 |
| A | RESO | 20 | 0..20 Q | 3 |
| A | ENVMOD | 21 | 0..100 % | 40 |
| A | DRIVE | 22 | 0..1 | 0.2 |
| A | WIDTH | 23 | 0..1 | 0.5 |
| B | ATK | 24 | 0.5..500 ms | 5 |
| B | DEC | 25 | 5..2000 ms | 300 |
| B | SUS | 26 | 0..100 % | 70 |
| B | REL | 27 | 5..3000 ms | 300 |
| B | GLIDE | 28 | 0..200 ms | 20 |
| B | PAN | 29 | -1..1 | 0 |
| B | SPREAD | 30 | 0..50 cents | 10 |
| B | VOL | 31 | -60..0 dB | 0 |

## FM (`fm`)

Ratios are quantized to musical harmonics (`x0.5, x1, x1.5, x2, x3..x8`). `ALGO`
shows a live 1-bit operator diagram.

| Page | Knob | CC | Range | Def |
|------|------|----|-------|-----|
| A | ALGO | 16 | 0..7 (3OP/4OP) | 3:SER |
| A | OP2 RATIO | 17 | quantized x0.5..x8 | x2 |
| A | OP3 RATIO | 18 | quantized x0.5..x8 | x2 |
| A | OP4 RATIO | 19 | quantized x0.5..x8 | x2 |
| A | MOD DEPTH | 20 | 0..1 | 0.35 |
| A | MOD DECAY | 21 | 5..2000 ms | 400 |
| A | FEEDBACK | 22 | 0..1 | 0 |
| A | TONE | 23 | 0..1 | 0.5 |
| B | ATK | 24 | 0.5..500 ms | 5 |
| B | DEC | 25 | 5..2000 ms | 300 |
| B | SUS | 26 | 0..100 % | 70 |
| B | REL | 27 | 5..3000 ms | 400 |
| B | CUTOFF | 28 | 20..18000 Hz log | 8000 |
| B | RESO | 29 | 0..20 Q | 1.5 |
| B | ENVMOD | 30 | 0..100 % | 30 |
| B | VOL | 31 | -60..0 dB | 0 |

## Phase Distortion (`pd`)

| Page | Knob | CC | Range | Def |
|------|------|----|-------|-----|
| A | AMOUNT | 16 | 0..1 | 0.5 |
| A | CURVE | 17 | 0..5 (SAW/SQR/PULSE/DBL/HALF/RES) | 0 |
| A | DETUNE | 18 | 0..1 | 0.2 |
| A | RATIO | 19 | 0.25..8 | 1 |
| A | CUTOFF | 20 | 20..18000 Hz log | 6000 |
| A | RESO | 21 | 0..20 Q | 2 |
| A | ENVMOD | 22 | 0..100 % | 30 |
| A | OCTAVE | 23 | -2..2 | 0 |
| B | ATK | 24 | 0.5..500 ms | 5 |
| B | DEC | 25 | 5..2000 ms | 300 |
| B | SUS | 26 | 0..100 % | 70 |
| B | REL | 27 | 5..3000 ms | 400 |
| B | DRIVE | 28 | 0..1 | 0.3 |
| B | FOLD | 29 | 0..1 | 0 |
| B | WIDTH | 30 | 0..1 | 0.5 |
| B | VOL | 31 | -60..0 dB | 0 |

## Granular (`granular`)

`SRC` selects the audio source independently of the track's own audio:
`INT` (built-in rich harmonic buffer — playable from MIDI alone), `TRK 1`..`TRK 16`
(or `1..8` in DT1), `EXT`. `FREEZE` captures a frozen grain buffer for pitched
textures. Hann-windowed grains (no boundary clicks).

| Page | Knob | CC | Range | Def |
|------|------|----|-------|-----|
| A | SRC | 16 | INT / TRK1..16 / EXT | INT |
| A | FREEZE | 17 | LIVE / FRZ | LIVE |
| A | GRAIN SZ | 18 | 5..200 ms | 50 |
| A | DENSITY | 19 | 1..16 | 6 |
| A | POSITION | 20 | 0..1 | 0.5 |
| A | SPRAY | 21 | 0..1 | 0.2 |
| A | CUTOFF | 22 | 20..18000 Hz log | 8000 |
| A | RESO | 23 | 0..20 Q | 2 |
| B | ATK | 24 | 0.5..500 ms | 8 |
| B | DEC | 25 | 5..2000 ms | 500 |
| B | SUS | 26 | 0..100 % | 80 |
| B | REL | 27 | 5..3000 ms | 300 |
| B | PITCH | 28 | -12..12 semitones | 0 |
| B | SPREAD | 29 | 0..1 | 0.5 |
| B | FEEDBACK | 30 | 0..0.9 | 0.2 |
| B | VOL | 31 | -60..0 dB | 0 |

## Machinedrum voices (`thump` / `alloy`)

`thump` (10 kick/tom machines) and `alloy` (22 snare/hat/cymbal/perc machines)
wrap the OP-XY-MNMD DSP. Page A (CC 16..23) are the 8 machine slots with dynamic
labels (empty machines show blank boxes); Page B (CC 24..31) is the shared Page B.
MACHINE (CC 24) selects the machine; TUNE 25, HPF 26, LPF 27, SRR 28, VEL SENS 29,
PAN 30, VOL 31.

| Page | Knob | CC | Range | Def |
|------|------|----|-------|-----|
| A | MACHINE | 16 | 0..9 (thump) / 0..21 (alloy) | 0 |
| A | DRIVE | 17 | 0..1 | 0 |
| A | HPF | 18 | 20..2000 (thump) / 20..12000 (alloy) | 20 |
| A | LPF | 19 | 400..20000 | 20000 |
| A | SRR | 20 | 0..1 | 0 |
| A | VEL SENS | 21 | 0..1 | 0.5 |
| A | PAN | 22 | -1..1 | 0 |
| A | VOL | 23 | -60..0 dB | -2 |
| B | P1..P8 (MD slots) | 24..31 | 0..127 | machine 0 defaults |

## SuperWave (`superwave`)

Polyphonic super-wave VA. WAVE blends SAW↔SQR↔TRI continuously. VOICES 1..7
continuous crossfade. Mode/Voice use the shared `choiceQuantize` (UI labels and
DSP never disagree).

| Page | Knob | CC | Range | Def | Widget |
|------|------|----|-------|-----|--------|
| A | WAVE | 16 | 0..2 (SAW↔SQR↔TRI) | 0 | Waveform |
| A | VOICES | 17 | 0..1 (1..7) | 0.333 | Dial |
| A | DETUNE | 18 | 0..1 | 0.4 | Dial |
| A | STEREO | 19 | 0..1 | 0.5 | Dial |
| A | CUTOFF | 20 | 20..18000 log | 4000 | Filter |
| A | RESO | 21 | 0..20 | 2 | Filter |
| A | ENVMOD | 22 | 0..100 % | 40 | Envelope |
| A | DRIFT | 23 | 0..1 | 0.2 | Dial |
| B | ATK | 24 | 0.5..500 ms | 10 | Envelope |
| B | DEC | 25 | 5..2000 ms | 300 | Envelope |
| B | SUS | 26 | 0..100 % | 70 | Envelope |
| B | REL | 27 | 5..3000 ms | 400 | Envelope |
| B | MIX | 28 | 0..1 | 0.5 | Dial |
| B | WIDTH | 29 | 0..1 | 0.5 | Dial |
| B | DRIVE | 30 | 0..1 | 0.2 | Drive |
| B | VOL | 31 | -60..0 dB | 0 | Level |

## Stratim (`stratim`)

Minitaur/Sirin-inspired monophonic analog bass & lead synth. Dual PolyBLEP
VCOs with hard sync and linear beat-frequency detune, pre-filter overdrive into
a 2x-oversampled TPT/ZDF 4-pole ladder filter, dual ADSR envelopes, and an 8-slot
non-CC `CFG` page (Page C) for glide curves, note priority, trigger mode, key
tracking, and velocity sensitivity.

| Page | Knob | CC | Range | Def | Widget |
|------|------|----|-------|-----|--------|
| A | OSC CFG | 16 | 0..7 (SAW/SQR × SYNC) | 0 | Choice |
| A | VCO2 TUNE | 17 | -24..24 st | 0 | Bipolar |
| A | BEAT HZ | 18 | -5..5 Hz | 0.3 | Bipolar |
| A | VCO1 LVL | 19 | 0..1 | 0.75 | Level |
| A | VCO2 LVL | 20 | 0..1 | 0.7 | Level |
| A | CUTOFF | 21 | 20..18000 Hz log | 1400 | Filter |
| A | RESO | 22 | 0..1 | 0.2 | Filter |
| A | ENVMOD | 23 | -1..1 | 0.45 | Bipolar |
| B | ATK | 24 | 0.5..3000 ms log | 2 ms | Envelope |
| B | DEC | 25 | 5..4000 ms log | 450 ms | Envelope |
| B | SUS | 26 | 0..100 % | 85 % | Envelope |
| B | REL | 27 | 5..4000 ms log | 180 ms | Envelope |
| B | F.ATK | 28 | 0.5..3000 ms log | 1 ms | Envelope |
| B | F.DEC | 29 | 5..4000 ms log | 350 ms | Envelope |
| B | F.SUS | 30 | 0..100 % | 15 % | Envelope |
| B | VOL | 31 | -60..0 dB | -3 dB | Level |
| CFG | F.REL | — | 5..4000 ms log | 250 ms | Envelope |
| CFG | GLIDE | — | 0..1 (0..1.5 s quad) | 0 | Dial |
| CFG | GLIDE TYP | — | 0..5 (EXP/LIN/LEG) | 0 | Choice |
| CFG | PRIORITY | — | 0..2 (LAST/LOW/HIGH) | 0 | Choice |
| CFG | TRIG MODE | — | 0..3 (RTRG+0/RETRIG/LEG+0/LEGATO) | 0 | Choice |
| CFG | KEY TRK | — | 0..100 % | 50 % | Dial |
| CFG | FLT VEL | — | 0..100 % | 35 % | Dial |
| CFG | AMP VEL | — | 0..100 % | 50 % | Dial |

## Changing the range

The CC numbers live in each module's `ParamSpec` table (see
`src/modules/*/*.cpp`). Keep them unique within a module and in 16-31 to match
the Digitakt's 16 assignable slots.