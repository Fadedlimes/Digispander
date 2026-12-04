# Digikit Enhanced Mode — bridge plan (proposal only)

This is a design proposal. Nothing here is implemented yet; it exists so we can
add a "Digikit Enhanced Mode" later without disturbing stock DT2/MK1 support.

## What we observed (live probe, 2026-12-03)

- Digitakt II connected over USB (`1935:0b2b`), Overwitch running as PipeWire
  JACK client `Digitakt II` with **42 output / 8 input** ports.
- Digitakt II MIDI is class-compliant (`Elektron Digitakt II MIDI 1`, ALSA
  `hw:4,0,0`).
- `digikit` is present as a source repo at `~/digikit` with `mise`-based tools
  (`mise run dk:log`, `dk:screen`, `dk:store`, `dk:run`). It is **not built**
  locally (`target/` absent), and no `digikit`/`dk` binary is on PATH.
- Overwitch owns the USB interface while active. digikit's USB tools
  (`dk:*`) talk to the device over a separate USB endpoint; they are used
  one-at-a-time with Overbridge/Overwitch in stock use, so a bridge must not
  assume both can hold the interface simultaneously.

## Proposed interface (no implementation yet)

```cpp
// src/core/DigikitBridge.h  (proposed, not built)
namespace expander {

struct DigikitTelemetry {
    double tempoBpm = 0.0;
    int playState = 0;       // 0 stop, 1 play, 2 record
    int selectedTrack = 0;
    std::vector<int> trackMuted;   // per-track mute flags
    // ... device health, memory, module list
};

class DigikitBridge {
public:
    // Returns true if a digikit runtime is reachable without disturbing
    // Overwitch (e.g. read-only log tail, or a dedicated telemetry socket).
    virtual bool available() const = 0;
    virtual bool readTelemetry(DigikitTelemetry& out) = 0;
    virtual ~DigikitBridge() = default;
};

}  // namespace expander
```

## Transport options (to decide later, in order of least intrusive)

1. **Read-only log tail** — run `mise run dk:log -- --port Digitakt follow`
   off-thread and parse the event log for tempo/state. No USB claim conflict
   beyond what `dk:log` already needs; must be optional and fail-safe.
2. **Telemetry file/socket** — if digikit can be made to emit tempo/state to a
   file or local socket, the bridge reads that with zero USB contention. Cleanest
   for "Enhanced Mode"; requires a small digikit-side change.
3. **Remote-control USB** — `dk:*` remote press/encoder. Most powerful, highest
   conflict risk with Overwitch; only when Overbridge is not streaming.

## Rules

- The bridge is **optional**. Stock DT2/MK1 operation must never depend on it.
- It must not claim the Overwitch USB interface. If a transport would, it is
  disabled while `overwitch-service` is active.
- All calls are off the audio thread; results feed the UI/telemetry atomics.
- Tempo/state sync (if added) is read-only by default; write-back is a separate,
  explicit "control" capability.