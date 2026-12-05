# Multiband Chorus

A 3-band stereo chorus Audio Unit (`aufx` / `MbCh` / `Crsk`) and Standalone effect plugin for macOS / Logic Pro, built in C++20 with **JUCE 9.0.6** and `juce_dsp`.

![Multiband Chorus UI](docs/plugin-ui.png)

## How It Works

1. **Phase-Coherent 3-Band Crossover (LR4 + All-Pass Alignment):**
   The input signal is split sequentially using 4th-order (`-24 dB/oct`) `juce::dsp::LinkwitzRileyFilter` stages at **Low/Mid** (`40–1000 Hz`, default `250 Hz`) and **Mid/High** (`500 Hz–12 kHz`, default `2.5 kHz`). Because the Mid and High bands pass through the second crossover split while the Low band does not, the Low band passes through a matching `LinkwitzRileyFilter` all-pass stage tuned to `Mid/High` so `Low + Mid + High` sums flat (`0 dB` magnitude) when chorus mix is `0%`.
2. **Per-Band Chorus & Mid/Side Stereo Width:**
   Each band (`LOW`, `MID`, `HIGH`) runs its own `juce::dsp::Chorus<float>` processor (`Rate`, `Depth`, `Centre Delay`, `Feedback`, `Mix`), followed by a smoothed **Mid/Side Stereo Width** matrix (`0–200%`) so bass frequencies can stay mono-focused while highs spread wide.
3. **Click-Free Bypass & Global Output:**
   Each band's `Bypass` toggle crossfades smoothly between the band's LR4-filtered dry signal and its wet chorus output (preserving flat crossover summation), before summing all three bands into the **Global Dry/Wet Mix** and **Output Gain** (`-24` to `+12 dB`) stage.
4. **Real-Time Audio Safety:**
   All scratch buffers are pre-allocated in `prepareToPlay()`, parameters are read lock-free via cached `std::atomic<float>*` pointers, and parameter transitions use `juce::SmoothedValue` with zero heap allocations or locks inside `processBlock()`.

## Build & Install (macOS)

```bash
# Configure (fetches JUCE 9.0.6 automatically via CMake FetchContent)
cmake -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo

# Build Standalone + AU (installs to ~/Library/Audio/Plug-Ins/Components/)
cmake --build build --target MultibandChorus_Standalone MultibandChorus_AU -j8
```

### Validate with Apple `auval`

```bash
killall -9 AudioComponentRegistrar
auval -v aufx MbCh Crsk
```

## Documentation

For a deep dive into the C++ file structure, signal/data flow diagrams, real-time thread safety, and LLDB/`auval` debugging workflows, see [ARCHITECTURE.md](ARCHITECTURE.md).
