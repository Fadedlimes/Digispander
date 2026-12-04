# Module plugins (runtime-loadable)

The expander is open to further modules without recompiling the app. Drop a
shared library into the user module directory and it appears in the module
dropdown on next launch.

## Where to put plugins

```
~/.config/expander/modules/
```

Files recognised: `lib*.so`, `*.so`, `*.dylib` (Linux/macOS), `*.dll` (Windows).

## ABI

A plugin is a shared library that exports:

```cpp
extern "C" expander::Module* createExpanderModule();
extern "C" const char*      expanderModuleId();   // optional
```

`createExpanderModule` returns a heap-allocated `Module` (the registry wraps it
in a `unique_ptr`). `expanderModuleId` returns the id shown in the dropdown; if
omitted, the file stem is used.

## Minimal plugin

```cpp
#include "Module.h"
#include "Biquad.h"   // optional helper

class MyModule : public expander::Module {
public:
    const char* id() const override { return "mymodule"; }
    int numParams() const override { return 16; }
    const ParamSpec* params() const override { return specs_.data(); }
    void prepare(double sr, int maxBlock) override { sr_ = sr; }
    void setParam(int i, double n) override { if (i>=0&&i<16) norm_[i]=n; }
    void process(const expander::MidiEvent* e, int n,
                 const float* inL, const float* inR,
                 float* L, float* R, int frames) override {
        // render; inL/inR carry the paired Digitakt track audio (may be null)
        for (int i=0;i<frames;++i){ L[i]=R[i]=0.0f; }
    }
    bool wantsAudioInput() const override { return false; }
    void reset() override {}
private:
    std::array<expander::ParamSpec,16> specs_{{ /* 16 entries, cc 16..31 */ }};
    std::array<double,16> norm_{};
    double sr_=48000.0;
};

extern "C" expander::Module* createExpanderModule() { return new MyModule(); }
extern "C" const char* expanderModuleId() { return "mymodule"; }
```

Build it against the same headers (`src/core`, `src/fx`) and the reuse include
dirs, as a shared library, and drop it in the modules folder.

## Rules

- Keep the **2 pages x 8 = 16 params** contract, CC 16-31.
- `process` must be real-time safe (no allocation/locks).
- Use `wantsAudioInput()` + the `inL/inR` pointers for modules that consume the
  Digitakt track audio (granular-style).
- The engine, editor dropdown, session persistence and CC map all pick the
  module up automatically — no changes to `AudioEngine` or the UI.