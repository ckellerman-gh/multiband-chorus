# Multiband Chorus — Architecture & Self-Debugging Guide

This document is written for an **audio/DSP engineer who is new to C++ and macOS Audio Unit (AU) plugin development**. It explains how the files fit together, how audio and parameter data flow through the plugin, how we enforce real-time audio thread safety, and how to debug the plugin yourself when something breaks.

---

## 1. Codebase Map

| File | Role |
| :--- | :--- |
| [CMakeLists.txt](CMakeLists.txt) | Build blueprint. Sets `arm64` / macOS `13.0` deployment target, fetches JUCE `9.0.6` via `FetchContent`, declares AU (`Crsk` / `MbCh`, `kAudioUnitType_Effect`) + Standalone targets, links `juce_audio_utils` & `juce_dsp`, copies the `.component` to `~/Library/Audio/Plug-Ins/Components/`, strips FileProvider extended attributes (`xattr -cr`), and ad-hoc signs the bundle. |
| [Source/PluginProcessor.h](Source/PluginProcessor.h) | **Processor declaration.** Defines parameter ID constants (`ParamIDs`), the `MultibandChorusAudioProcessor` class interface, cached atomic parameter pointers, LR4 filter instances, chorus DSP instances, `SmoothedValue` smoothers, and pre-allocated scratch buffers. |
| [Source/PluginProcessor.cpp](Source/PluginProcessor.cpp) | **Processor implementation.** Defines all 25 APVTS parameters, `prepareToPlay()` initialization, real-time `processBlock()` DSP, bus layout rules, and XML state save/restore. |
| [Source/PluginEditor.h](Source/PluginEditor.h) | **UI declaration.** Declares `MultibandChorusAudioProcessorEditor` along with its nested `StudioLookAndFeel`, logarithmic `CrossoverVisualizer`, and `BandControls` structs. |
| [Source/PluginEditor.cpp](Source/PluginEditor.cpp) | **UI implementation.** Implements vector `Graphics` rendering, mouse-draggable crossover handles (`ParameterAttachment` gestures), rotary knobs, layout geometry (`resized()`), and APVTS attachments. |
| [.gitignore](.gitignore) | Keeps `build/`, `_deps/`, IDE metadata, and `.DS_Store` out of Git history. |

### How `.h` (Header) and `.cpp` (Source) Files Relate in C++

Unlike Python or MATLAB where you import a module once, C++ compiles each `.cpp` file **independently** into an object file (`.o`), then the linker stitches all `.o` files together:

1. **`.h` files are contracts (declarations):** They tell the compiler *"this class exists, these are its member variables and method signatures"*. `#pragma once` at the top (`PluginProcessor.h:1`, `PluginEditor.h:1`) ensures a header is never pasted twice into the same `.cpp` file.
2. **`.cpp` files are implementations (definitions):** `PluginProcessor.cpp` and `PluginEditor.cpp` both `#include "PluginProcessor.h"` and `"PluginEditor.h"`, then provide the actual function bodies (`MultibandChorusAudioProcessor::processBlock(...)`).
3. **Why both files exist:** Because `PluginEditor.cpp` needs to know what `MultibandChorusAudioProcessor` looks like (`getAPVTS()`), it includes `PluginProcessor.h`—without recompiling `PluginProcessor.cpp`'s DSP code every time you tweak a UI color.
4. **Destruction order matters in headers:** In C++, class member variables are destroyed in the **reverse order** they are declared in the `.h` file. In `PluginEditor.h:64-99`, all `juce::Slider` and `juce::ToggleButton` controls are declared *before* their `SliderAttachment` / `ButtonAttachment` `std::unique_ptr`s so that attachments detach from sliders *before* the sliders themselves are destroyed when you close the plugin window.

---

## 2. End-to-End Signal & Data Flow

### A. Audio Signal Flow (`processBlock` in `Source/PluginProcessor.cpp`)

Every audio buffer entering `processBlock()` (`PluginProcessor.cpp:261-416`) is processed in chunks capped at `preparedBlockSize` (`PluginProcessor.cpp:310-315`) through the following DSP graph:

```text
Input Buffer (Mono or Stereo)
   │
   ├──► Copy to dryBuffer ───────────────────────────────────────────────────────────────┐
   │                                                                                     │
   ▼                                                                                     │
[Split 1: LR4 @ fc1] (PluginProcessor.cpp:338)                                           │
   ├── LP ──► [All-Pass @ fc2] (line 341) ──► Low Band                                   │
   │                                            │                                        │
   └── HP ──► [Split 2: LR4 @ fc2] (line 339)   │                                        │
                 ├── LP ──► Mid Band ───────────┼──► Per-Band Stage (lines 352-397):     │
                 │                              │      1. Copy band dry -> bandDryBuffer │
                 └── HP ──► High Band ──────────┤      2. juce::dsp::Chorus<float>       │
                                                │      3. Mid/Side Stereo Width (0-200%) │
                                                │      4. Click-free Bypass Crossfade    │
                                                ▼                                        │
                                         Sum (Low + Mid + High)                          │
                                                │                                        │
                                                ▼                                        ▼
                                         [Global Dry/Wet Blend] ◄────────────────────────┘
                                                │
                                                ▼
                                         [Output Gain (dB -> linear)] (lines 402-414)
                                                │
                                                ▼
                                         Output Buffer
```

#### Why the All-Pass Filter on the Low Band Is Required
Each `juce::dsp::LinkwitzRileyFilter` (`build/_deps/juce-src/modules/juce_dsp/processors/juce_LinkwitzRileyFilter.cpp:120-141`) computes a 4th-order (-24 dB/oct) low-pass output (`LP4`) and complementary high-pass output (`HP4`) whose sum equals a 2nd-order Butterworth all-pass (`AP2`):

$$\text{lowRaw} + \text{midHigh} = \text{AP2}_{f_{c1}}(x)$$

Because `midHigh` passes through a *second* split at $f_{c2}$ (`Mid + High = AP2_{fc2}(midHigh)`), `mid` and `high` acquire the phase shift of $\text{AP2}_{f_{c2}}$ while `lowRaw` does not. Passing `lowRaw` through `lowAllpassFilter` configured as `Type::allpass` at $f_{c2}$ (`PluginProcessor.cpp:110, 182, 341`) matches that phase shift:

$$\text{Low} + \text{Mid} + \text{High} = \text{AP2}_{f_{c2}}(\text{lowRaw} + \text{midHigh}) = \text{AP2}_{f_{c2}}\!\big(\text{AP2}_{f_{c1}}(x)\big)$$

When every band's `Mix` is `0%`, `Width` is `100%`, and `Global Mix` is `100%`, the magnitude response of the summed bands is **flat (0 dB)** across the entire spectrum.

#### Why Crossover Smoothing Loops Samples Outside Channels
Inside `PluginProcessor.cpp:323-345`, the outer loop iterates over sample index `i` and the inner loop iterates over channel `ch`. Advancing `lowMidFreqSmooth.getNextValue()` and `midHighFreqSmooth.getNextValue()` once per sample in the outer loop guarantees Left and Right channels receive the **exact same filter coefficients** on every sample without drifting out of phase during fast automation sweeps.

### B. Parameter & UI Data Flow (Lock-Free Bridge)

```text
  [UI Thread / DAW Automation]                    [Audio Thread]
  ────────────────────────────                    ──────────────
  Slider / CrossoverVisualizer drag
        │
        ▼ (beginGesture / setValueAsPartOfGesture)
  APVTS Parameter (NormalisableRange)
        │
        ▼ writes atomically
  std::atomic<float>  ◄──────── relaxed load ──── processBlock() (lines 277-297)
                                                        │
                                                        ▼
                                                  SmoothedValue (20 ms ramp)
                                                        │
                                                        ▼
                                                  LR4 / Chorus / M-S Width / Gain
```

- **UI to APVTS:** Knobs and bypass buttons use `APVTS::SliderAttachment` / `ButtonAttachment` (`PluginEditor.cpp:383-422`). The custom `CrossoverVisualizer` uses `juce::ParameterAttachment` (`PluginEditor.cpp:119-156`) and calls `beginGesture()` / `setValueAsPartOfGesture()` / `endGesture()` (`PluginEditor.cpp:320-363`) so Logic Pro records clean automation curves and undo steps—and automatically repaints the visualizer when Logic Pro plays back automation.
- **APVTS to DSP:** The processor caches raw `std::atomic<float>*` pointers once in its constructor (`PluginProcessor.cpp:92-106`) so `processBlock()` never performs string lookups.

---

## 3. The Two-Thread Rule (Audio Thread vs. Message Thread)

An Audio Unit runs on at least two threads with fundamentally different rules:

1. **The Message Thread (UI / Main Thread):** Handles mouse events, `paint()`, `resized()`, parameter attachment callbacks, preset XML serialization (`getStateInformation`), and `prepareToPlay()`. Blocking briefly here causes a tiny visual stutter, not an audio dropout.
2. **The Real-Time Audio Thread (`processBlock()`):** Runs at high real-time OS priority on a strict hardware deadline. At `48 kHz` with a `128`-sample buffer, `processBlock()` has **2.67 milliseconds** to finish *all* plugins on the track.

### What Is Strictly Prohibited Inside `processBlock()`
- **Heap allocation (`new`, `malloc`, `std::vector::push_back`, `juce::String` construction, `AudioBuffer::setSize`):** The memory allocator uses global locks and system calls (`mmap`/VM) that can stall for milliseconds.
- **Mutexes / Locks (`std::mutex`, `MessageManagerLock`):** If the low-priority UI thread holds a lock the audio thread waits for, **priority inversion** occurs and CoreAudio drops the buffer (audible clicks/pops or Logic's "System Overload" alert).
- **I/O or UI calls (`std::cout`, `DBG()`, `repaint()`, disk/network access):** All can block arbitrarily long.

### Exact Lines Enforcing Real-Time Safety in This Codebase

| Mechanism | Where in Code | Why It Protects the Audio Thread |
| :--- | :--- | :--- |
| **Pre-allocated scratch buffers** | `PluginProcessor.h:106-108`, `PluginProcessor.cpp:211-214` | `dryBuffer`, `bandDryBuffer`, and `bandBuffers[3]` are allocated once in `prepareToPlay()` (off the audio thread). |
| **Bounded chunk processing** | `PluginProcessor.cpp:310-312` | If a host unexpectedly sends more than `preparedBlockSize` samples in one callback, the chunk loop processes `preparedBlockSize` slices so scratch buffers **never resize** inside `processBlock()`. |
| **Cached `std::atomic<float>*` loads** | `PluginProcessor.h:80-84`, `PluginProcessor.cpp:92-106, 277-297` | Lock-free `load(std::memory_order_relaxed)` reads parameter values in nanoseconds with zero string hashing or mutexes. |
| **Per-sample `SmoothedValue` ramps** | `PluginProcessor.h:98-103`, `PluginProcessor.cpp:216-244, 325-330, 371-406` | Prevents zipper noise and clicks when crossover frequencies, stereo width, bypass, global mix, or output gain change suddenly. |
| **Denormal protection** | `PluginProcessor.cpp:263, 347-349` | `juce::ScopedNoDenormals` disables subnormal float slowdowns on CPU registers, and `.snapToZero()` clears near-zero filter feedback states after each chunk. |
| **Async UI updates** | `PluginEditor.cpp:119-156` | `ParameterAttachment` dispatches parameter notifications asynchronously on the Message Thread; `processBlock()` never touches UI objects. |

---

## 4. Self-Debugging Playbook

### A. Build, Install, and Verify the AU Component

```bash
# Configure (reusing already-fetched JUCE if present, or omit -DFETCHCONTENT_SOURCE_DIR_JUCE on a clean checkout)
cmake -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo

# Build Standalone + AU (copies to ~/Library/Audio/Plug-Ins/Components/, strips xattrs, ad-hoc signs)
cmake --build build --target MultibandChorus_Standalone MultibandChorus_AU -j8
```

Verify the installed bundle is native `arm64` and cleanly signed:

```bash
file "$HOME/Library/Audio/Plug-Ins/Components/Multiband Chorus.component/Contents/MacOS/Multiband Chorus"
codesign --verify --deep --strict "$HOME/Library/Audio/Plug-Ins/Components/Multiband Chorus.component"
```

> **macOS Desktop / iCloud Detritus Pitfall:** Because `~/Desktop` is synced by macOS FileProvider/iCloud, bundles built there inherit extended attributes (`com.apple.FinderInfo`, `com.apple.fileprovider.fpfs#P`) that make `codesign` fail with *"resource fork, Finder information, or similar detritus not allowed"*. Our `CMakeLists.txt:70-76` automatically runs `xattr -cr` and re-signs the installed `.component` after copying it out of `~/Desktop`.

### B. Refresh macOS AU Registry & Run `auval`

Logic Pro and `auval` read from a cached system daemon (`AudioComponentRegistrar`). Always restart it after installing a new build:

```bash
killall -9 AudioComponentRegistrar
auval -a | grep -i MbCh
auval -v aufx MbCh Crsk
```

Look for **`AU VALIDATION SUCCEEDED`** at the bottom.

#### Common `auval` Failure Codes & Fixes
| Symptom / Error | Likely Cause | Fix |
| :--- | :--- | :--- |
| `FATAL ERROR: OpenAComponent: result: -50` or component not listed | `AudioComponentRegistrar` cache is stale, wrong architecture (`x86_64` vs `arm64`), or broken signature. | Re-run `killall -9 AudioComponentRegistrar`, check `file` output is `arm64`, run `xattr -cr` + `codesign --force --deep --sign -`. |
| `ERROR: -10863` (Cannot do in current context) or parameter error | Missing `juce::ParameterID{ id, 1 }` version hint (version 0 breaks AU parameter trees in JUCE 8/9) or invalid parameter range/default. | Ensure every `AudioParameter*` passes `ParameterID{ ..., 1 }`. |
| `auval` crashes in `render` / `reset` / sample-rate sweep | Assertion hit (e.g., `Chorus::setCentreDelay` outside `[1, 100]` ms, `LinkwitzRileyFilter` cutoff $\ge 0.5 \cdot f_s$, or `buffer.getNumSamples() > preparedBlockSize`). | Check `std::clamp` bounds in `PluginProcessor.cpp:176-178, 291-296` and chunk size guard at line `310`. |
| `auval` fails `State` / `Preset` test | `setStateInformation()` does not restore identical parameter values or crashes on empty/malformed XML. | Inspect `getStateInformation` / `setStateInformation` (`PluginProcessor.cpp:425-439`). |

### C. Fast UI & DSP Iteration with the Standalone App

Launching Logic Pro for every UI tweak is slow. Run the Standalone binary directly from Terminal so `DBG(...)` output prints straight to your terminal:

```bash
"./build/MultibandChorus_artefacts/RelWithDebInfo/Standalone/Multiband Chorus.app/Contents/MacOS/Multiband Chorus"
```

- **Safe `DBG()` rule:** Use `DBG("lowMidHz = " << lowMidHz);` freely in `PluginEditor.cpp` or `prepareToPlay()` (Message Thread). **Never** put `DBG()` inside `processBlock()`, because stdout logging acquires locks and will cause audio dropouts.
- To test audio quickly in Standalone, open **Options → Audio/MIDI Settings** in the app menu bar and route your mic/interface or a virtual loopback device (e.g., BlackHole) through it.

### D. Attaching LLDB to Logic Pro (`AUHostingServiceXPC_arrow`)

On Apple Silicon Macs, Logic Pro hosts Audio Units **out-of-process** inside `AUHostingServiceXPC_arrow` (not inside the `Logic Pro` process itself):

1. Open Logic Pro, create an audio track, and insert **Audio Units → CarsonK → Multiband Chorus**.
2. Find the AU host PID in Terminal:
   ```bash
   pgrep -fl AUHostingService
   ```
3. Attach `lldb` (because we built with `RelWithDebInfo`, full line-number debug symbols are included):
   ```bash
   lldb -p <PID>
   ```
4. Set breakpoints and continue:
   ```lldb
   (lldb) b MultibandChorusAudioProcessor::prepareToPlay
   (lldb) b CrossoverVisualizer::mouseDrag
   (lldb) continue
   ```
5. **Important audio-thread warning:** If you set a breakpoint inside `processBlock()`, pausing the audio thread will starve CoreAudio and trigger Logic Pro's *"System Overload"* dialog once you `continue`. Inspect parameter values quickly or use LLDB conditional/watchpoint logging, and avoid leaving the process paused while transport is playing.
