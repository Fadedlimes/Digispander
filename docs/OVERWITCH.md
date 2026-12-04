# Overwitch setup

Overwitch is a Linux JACK/PipeWire client that speaks the Overbridge 2 USB
protocol. It is what makes the Digitakt II's 42-channel multitrack stream
available on Linux.

## 1. Put the Digitakt II in Overbridge mode

On the Digitakt II: `SETTINGS > SYSTEM > USB CONFIG > OVERBRIDGE`.

MIDI stays class-compliant on separate USB interfaces, so the app still receives
MIDI normally.

## 2. Start Overwitch

Either the hotplug service:

```bash
overwitch-service
```

or the single-device CLI:

```bash
overwitch-cli
```

Confirm the client appears in JACK/PipeWire (e.g. with `pw-cli list Nodes` or
`qjackctl`). The client name is `overwitch` by default; override it in
`JackConfig::overwitchClient` if you renamed it.

## 3. Channel map

Overwitch exposes the Digitakt II as:

| Overwitch output | Content            |
|------------------|--------------------|
| 1-2              | Main L/R           |
| 3-34             | Tracks 1-16 L/R    |
| 35-40            | Delay/Reverb/Chorus L/R |
| 41-42            | External inputs L/R |

The expander connects its `in_0..in_31` ports to Overwitch outputs **3-34**
(track 1 L/R .. track 16 L/R). It connects `usb_L/usb_R` to the Overwitch
**inputs** (Digitakt USB IN).

## 4. Latency

Overwitch resamples, so there is added latency versus a native interface. The
app reports the JACK sample rate and block size at startup; use JACK/PipeWire
period settings to trade latency for stability.

## 5. Not connected

If Overwitch is not running, the app still starts and the local outputs are fed
by the synth channels only (track inputs are silent). This is handy for editing
patches without the hardware.