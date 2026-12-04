# Building

## Prerequisites (Fedora)

```bash
sudo dnf install gcc-c++ cmake alsa-lib-devel \
    pipewire-jack-audio-connection-kit-devel \
    mesa-libGL-devel libX11-devel libXrandr-devel libXinerama-devel \
    libXcursor-devel freetype-devel libXcomposite-devel \
    libjack-devel
```

## Configure + build

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j 4
```

The build reuses the local JUCE checkout at `../Simple303/_deps/juce-src` when
present (no download). Override the reuse paths if your projects live elsewhere:

```bash
cmake -S . -B build \
  -DEXPANDER_SIMPLE303_DIR=/path/to/Simple303 \
  -DEXPANDER_SIMPLE606_DIR=/path/to/Simple606
```

## Test

```bash
ctest --test-dir build --output-on-failure
# or run the binary directly:
./build/expander_tests
```

Tests are hardware-free: they exercise the DSP, the CC/param map and a synthetic
loopback through `AudioEngine`.

## Run

```bash
./build/Expander_artefacts/Release/Digispander
```

If no JACK server is running the app still starts (it logs a warning and runs
without audio I/O), which is useful for UI work.