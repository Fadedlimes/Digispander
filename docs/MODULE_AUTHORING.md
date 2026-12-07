# Authoring a module

A module is a small, JUCE-independent C++ class that renders one stereo voice
from MIDI events and exposes 16 parameters.

## The contract

```cpp
class MyModule : public expander::Module {
public:
    const char* id() const override { return "mymodule"; }
    int numParams() const override { return 16; }
    const ParamSpec* params() const override { return specs_.data(); }
    void prepare(double sampleRate, int maxBlock) override;
    void setParam(int index, double norm) override;   // norm in 0..1
    void process(const MidiEvent* evts, int n, float* L, float* R, int frames) override;
    void reset() override;
};
```

- `ParamSpec { name, cc, min, max, def, bipolar }` describes one knob. Keep
  `cc` unique and in **16-31** so it lines up with the Digitakt's 16 assignable
  CC slots.
- `setParam` receives a normalised `0..1` value; convert with
  `expander::normToValue(spec, norm)`.
- `process` applies all `evts` first, then renders `frames` samples into `L`/`R`
  (mono is fine: write the same value to both).
- `prepare` is called with the real sample rate before the first block.
- `reset` should silence voices and clear state.

## Steps

1. Create `src/modules/<name>/<Name>Module.{h,cpp}`.
2. Implement the 16 `ParamSpec` entries and the DSP.
3. Register it in `src/modules/RegisterModules.cpp`:

```cpp
#include "mymodule/MyModule.h"
...
registerModule("mymodule", [] { return std::unique_ptr<Module>(new MyModule()); });
```

4. Add the source to `expander_core` in `CMakeLists.txt`.
5. Add a unit test under `tests/` (see `test_loopback.cpp` for a synth smoke
   test).
6. Document the CC map in `docs/CC_MAP.md`.

## Notes

- Modules must be real-time safe: no allocation, locks or blocking in
  `process`.
- A module can be mono or poly; the channel applies gain/pan and sends after
  `process`.
- Reuse existing engines where possible (Open303 for the 303, OP-XY-MNMD
  Machinedrum voices for drums) rather than re-deriving DSP.