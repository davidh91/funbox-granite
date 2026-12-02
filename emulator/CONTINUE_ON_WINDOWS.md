# Continue on the Windows laptop

This file tells you how to continue the work on the Windows laptop. It also gives a new Claude Code session the context of the work so far. Written on 2026-12-02 on the Mac.

## 1. Status

### Branches

| Branch | Where | Content |
| --- | --- | --- |
| `emulator` | GitHub (`mine`) | The FunBox emulator (JUCE plugin + standalone + `fbrender`), CI workflow, libDaisy recorded at v9.0.0, `software/Granite/emulator.json`. |
| `granite-midi` | **Only on the Mac** (not pushed) | Granite MIDI clock sync + MIDI CC, README MIDI section, `granite-card.pdf`. |
| `multi` | **Only on the Mac** (not pushed) | Multi: Granite + Drive + Octave in one firmware. |
| `main` | GitHub | Up to "Add Devinera polyphonic synth". |

To work on Granite MIDI or Multi on the laptop, first push these branches from the Mac (`git push -u mine granite-midi multi`).

The `emulator` branch has the **old** Granite (from `main`, without MIDI) and no Multi. To use the newest Granite and Multi in the emulator, merge them into the emulator branch: `git merge granite-midi multi`.

### What works

- **18 effects** build from their unchanged sources and pass the smoke test on the Mac: Granite, Multi, Devinera, Syrius, Balnea, Cassini, Pluto, Saturn, Venus, Uranus, and the Experiments (ChorusVerb, DenoiseFFT, FmSynth, Granular, NoiseFilterFFT, SamplerTest, SimpleDelay, SpectralReverb). Multi and SimpleDelay are not committed on this branch, so CI does not build them.
- **Granite with MIDI clock** (granite-midi version): at 120 BPM, Spray off, and Density 1/16, the grains start exactly every 6000 samples, on the beat.
- **Plugin shell** (tested on the Mac with `fbshelltest`): it loads effects, uses the internal clock, resamples (Saturn at 32 kHz on a 44.1 kHz host), reloads, and rebuilds after a source change.
- **Windows build** in CI: everything compiles with Visual Studio 2026 + clang-cl (Clang 22), including the plugin. See [section 6](#6-ci-history-windows-problems-that-are-fixed) for the problems that are fixed.

### Not tested yet (test this on the laptop)

- The VST3 in **Ableton** (tempo → clock, automation, MIDI from a MIDI track).
- The **standalone app** with a real audio interface and a guitar.
- **Hot reload on Windows** (rebuild on save while Ableton plays).
- **PersistentStorage** (the flash file) and the **build-error path** (after a failed build, the old effect continues to play).

## 2. Install the tools

1. **Visual Studio 2022 or newer, Community.** In the installer:
   - Workload **Desktop development with C++**.
   - Under **Individual components**: **C++ Clang tools for Windows**. This is necessary: the effects use GCC syntax (`asm volatile`, `__attribute__`), which only clang-cl compiles on Windows.
2. **CMake** 3.25 or newer (select "Add CMake to the PATH").
3. **Git for Windows** (it includes Git Bash, which you need for the smoke test).
4. Optional: **Claude Code** for Windows, to continue with Claude.

## 3. Get the code

In Git Bash or PowerShell:

```
git clone --recursive https://github.com/davidh91/funbox-granite.git
cd funbox-granite
git checkout emulator
git submodule update --init --recursive
```

The last command is necessary: the emulator branch records libDaisy v9.0.0, and `main` records v7.

## 4. Build

```
cmake -S emulator -B emulator/build -A x64 -T ClangCL
cmake --build emulator/build --config Release
```

The first build downloads JUCE (about 5–10 minutes). The results:

| File | Use |
| --- | --- |
| `emulator\build\FunBoxEmulator_artefacts\Release\VST3\FunBox Emulator.vst3` | Plugin for Ableton |
| `emulator\build\FunBoxEmulator_artefacts\Release\Standalone\FunBox Emulator.exe` | App |
| `emulator\build\effects\*.fbfx` | One library per effect |
| `emulator\build\fbrender.exe` | Command-line test tool |

## 5. Test checklist on the laptop

Do these in order. Write down the results (or give them to Claude).

1. **Smoke test** (Git Bash, in the repo folder):
   ```
   bash emulator/tools/smoke_test.sh emulator/build
   ```
   Expected: `16 effects, 0 failed, 1 known failures` (without Multi and SimpleDelay). The known failure is Saturn (see section 7).
2. **Standalone app:** start `FunBox Emulator.exe`. Select your audio interface under **Options → Audio/MIDI Settings**. Select Granite. Play the guitar, turn the knobs, click FS 1 (bypass). LED 1 must go on.
3. **File input:** drop a WAV file on the window. It must play in a loop through the effect.
4. **Ableton:**
   - Set the sample rate to 48 kHz.
   - Settings → Plug-Ins → **Use VST3 Plug-In Custom Folder** → select `emulator\build\FunBoxEmulator_artefacts\Release\VST3` → **Rescan**.
   - Put **FunBox Emulator** on an audio track. Set MIDI clock to **Host transport** and press Play. The window must show "Sending clock: … BPM".
   - With the granite-midi version (after the merge): Time just past 1 o'clock (1/4), Density just past 1 o'clock (1/16), Spray off. The grains must follow the Live metronome, and LED 1 must blink on the beat.
   - Automate a knob in Ableton. The knob in the window must follow.
5. **Hot reload:** keep Ableton playing. Change something small in `software/Granite/granite.cpp` (for example the makeup gain `kWetMakeup`) and save. The console must show the build and "build OK", and the sound must change without a restart.
6. **Build error:** add an error on purpose and save. The console must show the compiler error, and the old version must continue to play. Undo the error.

## 6. CI history: Windows problems that are fixed

| Problem | Fix |
| --- | --- |
| `windows-latest` has no Visual Studio 2022 | Do not name the generator; CMake uses the newest Visual Studio (`-A x64 -T ClangCL`). |
| `unknown type name 'dsy_gpio'` | The repo recorded libDaisy v7; the firmware is built with v9. The emulator branch now records v9.0.0. |
| q library (Uranus): invalid operators on `__m128` | With clang-cl, a patched copy of `q/detail/fast_math.hpp` is used (generated in the build folder). |
| 8 effects did not stop, 4 FFT effects crashed on stop | Undefined behaviour: the renamed `main()` fell off its end. `fb_main_loop_tick()` now throws on a stop. |
| Mac: `unknown type name 'size_t'` in DaisySP-LGPL `allpass.h` | The build includes `stddef.h` for DaisySP-LGPL. |
| Saturn crashes on Windows | A bug in Saturn (see section 7). Listed as a known failure in the smoke test. |

The result of the newest CI run is under **GitHub → Actions → FunBox emulator**. The Windows artifact (VST3, standalone, effects) can be downloaded there.

## 7. Open points and next steps

1. **Merge** `granite-midi` and `multi` into `emulator` (or into `main`), so CI builds the newest Granite and Multi.
2. **Granite sync knobs:** at noon, Time selects 1/8. (dotted) and Density 1/16T (triplet). This sounds like swing. Proposal: put 1/4 at noon for Time (1/16, 1/8, 1/4T, 1/8., **1/4**, 1/4., 1/2, 1/2., 1/1) and 1/16 at noon for Density. Optional: show the selected note value in the debug output.
3. **Granite Size** up to 1 s (now 500 ms), like Mutable Instruments Clouds. Needs a CPU test on the pedal.
4. **Port Granite MIDI to Multi** (`software/Multi/granite_fx.h` + MIDI in `multi.cpp`).
5. **Emulator tier 2 effects:** Earth (q, gcem, infra), Mercury (RTNeural + Eigen), Mars (RTNeural, PersistentStorage), Jupiter and Neptune (CloudSeed), MidiKeys (`-I software/Mars`).
6. **Saturn bug (crashes on Windows):** in mono mode, `software/Saturn/saturn.cpp:729` uses `i < delay_array_size / 2 - 1`. For bin 174 it reads `delay_array_real2[-1]`, outside the array (found with AddressSanitizer). On the Daisy and the Mac this only corrupts the sound a little; on Windows it crashes. The fix is `i < delay_array_size / 2`. It is GuitarML code, so it is not changed yet. The smoke test lists it in `emulator/tools/known_failures.txt`. Remove that line after the fix.
7. **NoiseFilterFFT** gives NaN on exactly silent input (0/0 in `sqrt(energy_subtracted/energy)`). This is a bug in the effect, not in the emulator.
8. Granite MIDI is not yet tested on the pedal (see the test steps in `software/Granite/README.md`).

## 8. Context for a new Claude Code session

Claude Code on the laptop does not know this session. Start it in the repo folder and give it this text:

> Read `emulator/CONTINUE_ON_WINDOWS.md`, `emulator/README.md` and `software/Granite/README.md`. We continue the FunBox emulator work on Windows. First run the test checklist in section 5 with me, then continue with the open points in section 7.

Facts from earlier work on the Mac (not in the repo):

- **Hardware:** FunBox v3 (MIDI in as 3.5 mm TRS **Type A**, 4 DIP switches) with a **Daisy Seed3**. Flash with the Electrosmith Web Programmer in Chrome (Boot + Reset; Multi also has FS 1 + FS 2 held for 3 s). libDaisy v9.0.0 with the FunBox files `mod/daisy_petal.*` copied into `libDaisy/src`.
- **Hum:** the Seed3 in the FunBox picks up noise at the audio callback rate (sample rate / block size). Block size 4 moves it to 12 kHz, where it is least audible. Granite and Multi use block size 4 and a notch on DIP 3. This is a hardware problem (power and grounding), not a software bug.
- **CPU:** the DaisySP `LadderFilter` costs about 14% CPU per voice. An overload gives distortion and lost control. Use `tptladder.h` and the 480 MHz boost (`hw.Init(true)`).
- **Response style:** the user wants answers in ASD-STE100 (Simplified Technical English): short sentences, active voice, one word for one meaning.
