# FunBox emulator

The emulator runs the FunBox effects in `software/` on a computer, without the pedal. It compiles the **unchanged** effect source code against a computer version of libDaisy. You get a pedal on the screen (knobs, switches, DIPs, footswitches, LEDs). You can use it as a **VST3 plugin in Ableton** (Windows and Mac), as an **AU** (Mac), or as a **standalone app**.

- Drop an audio file on the window: it plays in a loop through the effect.
- The MIDI clock follows the tempo of the DAW (or an internal BPM).
- Save a source file of the effect: the emulator builds it again and reloads it while the audio continues.

## Contents

- [Setup on Windows](#setup-on-windows)
- [Setup on Mac](#setup-on-mac)
- [Use in Ableton](#use-in-ableton)
- [The window](#the-window)
- [Labels for an effect](#labels-for-an-effect)
- [fbrender: offline test from the command line](#fbrender-offline-test-from-the-command-line)
- [Add an effect](#add-an-effect)
- [How it works](#how-it-works)
- [Limits](#limits)

## Setup on Windows

1. Install these programs:
   - **Visual Studio 2022 or newer (Community).** In the installer, select the workload **Desktop development with C++**. Under **Individual components**, also select **C++ Clang tools for Windows** (clang-cl). The effects use GCC syntax (for example `asm volatile`), which only clang-cl can compile on Windows.
   - **CMake** 3.25 or later (https://cmake.org/download, select "Add CMake to the PATH").
   - **Git** (https://git-scm.com).
2. Get the code with the submodules:
   ```
   git clone --recursive https://github.com/davidh91/funbox-granite.git
   cd funbox-granite
   ```
   If you already have a clone: `git submodule update --init --recursive`.
3. Configure and build (the first build downloads JUCE and takes some minutes):
   ```
   cmake -S emulator -B emulator/build -A x64 -T ClangCL
   cmake --build emulator/build --config Release
   ```
   CMake uses the newest installed Visual Studio. `-T ClangCL` selects clang-cl.
4. The results:
   - `emulator\build\FunBoxEmulator_artefacts\Release\VST3\FunBox Emulator.vst3` (plugin)
   - `emulator\build\FunBoxEmulator_artefacts\Release\Standalone\FunBox Emulator.exe` (app)
   - `emulator\build\effects\*.fbfx` (one library per effect)
   - `emulator\build\fbrender.exe` (command-line tool)

GitHub Actions also builds the Windows version on every push. You can download the result under **Actions → FunBox emulator → Artifacts**. The plugin needs the `effects` folder next to the build, so building it yourself is the normal way.

## Setup on Mac

1. Install the Xcode command line tools (`xcode-select --install`) and CMake (`brew install cmake`).
2. Build:
   ```
   cmake -S emulator -B emulator/build -DCMAKE_BUILD_TYPE=Release
   cmake --build emulator/build -j8
   ```
3. The results are in the same folders as on Windows. On the Mac you also get an AU (`Release/AU`).

## Use in Ableton

1. Set the sample rate of Ableton to **48 kHz** (Settings → Audio). Most effects run at 48 kHz on the Daisy. At another rate, the emulator resamples, which adds a little latency.
2. Tell Ableton where the plugin is: Settings → Plug-Ins → turn on **Use VST3 Plug-In Custom Folder** and select `emulator\build\FunBoxEmulator_artefacts\Release\VST3`. Click **Rescan**.
   (You can also copy `FunBox Emulator.vst3` to `C:\Program Files\Common Files\VST3`, but then you must copy it again after each change of the shell.)
3. Put **FunBox Emulator** on an audio track. The input of the track (clip or guitar) goes through the effect.
4. For the MIDI clock, keep **MIDI clock = Host transport** and press Play in Ableton. The tempo of the Live set is sent as MIDI clock (24 ticks per quarter note) and MIDI Start.
5. To send MIDI notes or CCs (for example for Devinera or the Granite CCs), create a MIDI track and set **MIDI To** to the track with the FunBox Emulator.

All controls are plugin parameters, so you can automate them in Ableton.

## The window

| Part | Use |
| --- | --- |
| Effect list (top left) | Select an effect. It starts like a pedal at power-on, with the current knob and switch positions. |
| Reload | Start the effect again (like power off and on). |
| Rebuild on save | When you save a source file of the effect, the emulator runs the build. After a good build, it reloads the effect. After a build error, the old version continues to play, and the error is in the console. |
| Build folder | The folder with `effects/` (normally `emulator/build`). |
| Knobs | Drag up/down. Double-click: noon. |
| 3-way switches | Click the left, center or right part. |
| DIP switches | Click to change. |
| Footswitches | Click = press (momentary, like your foot). Shift-click = keep it pressed until the next click (for "hold" functions). |
| LEDs | The brightness that the effect sets. |
| Input | Drop an audio file on the window (WAV, AIFF, FLAC, MP3), or use **Open audio file**. It plays in a loop instead of the input. **Play file** stops and starts it. |
| MIDI clock | Off, Host transport (DAW tempo), or Internal BPM (for the standalone app). |
| Expression pedal | The value of the expression input. |
| Console | Output of `hw.seed.PrintLine()`, build output, and messages of the emulator. |

## Labels for an effect

Without labels, the knobs are called Ctrl 1–6. Put an `emulator.json` file in the folder of the effect to show the real names (example: `software/Granite/emulator.json`):

```json
{
  "knobs": ["Mix", "Time", "Size", "Density", "Pitch", "Feedback"],
  "switches": [
    ["Pitch mode", "Free", "Semi", "Oct"],
    ["Direction", "Fwd", "Rand", "Rev"],
    ["Spray", "Off", "Small", "Large"]
  ],
  "dips": ["Stereo spread", "Trails", "Notch", "Dark"],
  "footswitches": ["Bypass", "Freeze"]
}
```

Each switch is: the name, then the labels for left, center and right.

Optional: `knob_values` shows a value under a knob, for knobs that select a step (for example a note value). The key is the knob number (1–6). The knob range is divided into equal zones, one zone for each name. The window shows the name of the zone, under the knob and in the popup when you turn the knob. Example (`software/Bluestone/emulator.json`):

```json
"knob_values": {
  "2": ["1/32", "1/16", "1/8", "1/4", "1/4.", "1/2", "1 bar"]
}
```

The DAW gets the same labels: the parameters are called by their names (for example "Splice" instead of "Ctrl 2"), and the values show the zone names and switch positions (for example "1/32" instead of "0.44"). When you load another effect, the plugin asks the DAW to read the names again. Some DAWs only show new names after you reopen the device or reload the plugin. The values update at once.

After you change `emulator.json`, press **Reload** to see the new labels.

## fbrender: offline test from the command line

`fbrender` runs an effect without a GUI: WAV in, WAV out. It is fast (6 seconds of Granite take less than one second) and gives the same result every time.

```
fbrender build/effects/Granite.fbfx --in guitar.wav --out out.wav ^
    --knob 1=0.5 --knob 2=0.61 --switch 3=left --tap fs1@0.1 --bpm 120
```

| Option | Function |
| --- | --- |
| `--in FILE.wav` / `--gen pluck\|saw\|noise\|silence` | Input file, or a test signal (default: pluck) |
| `--seconds S` | Length |
| `--knob N=V` | Ctrl N (1–6) at V (0–1). Without this option a knob is at 0. |
| `--switch N=left\|center\|right`, `--dip N=on\|off`, `--expression V` | Switch positions |
| `--tap fs1@T[:D]` | Press a footswitch at T seconds for D seconds (default 0.05) |
| `--bpm B` | MIDI Start and clock from the start |
| `--cc N=V@T`, `--note N@T[:D]` | MIDI control change, MIDI note |
| `--led-log FILE.csv` | LED 1 and LED 2 per block |
| `--check` | Exit code 1 when the boot fails, or the output has NaN/Inf or is silent |

The test signals have a −90 dBFS noise floor, like a real input (`--no-noise-floor` to turn it off).

Tests:
- `tools/smoke_test.sh build` runs every effect through `fbrender --check` (also in GitHub Actions).
- `build/fbshelltest build out.png` tests the plugin shell without an audio device (effect loading, clock, resampling, reload, rebuild) and saves an image of the window.

## Add an effect

Add one line to `effects.cmake`, with the settings of the effect's Makefile:

```cmake
fb_add_effect(MyEffect MAIN MyEffect/myeffect.cpp
              SOURCES MyEffect/extra.cpp      # other .cpp files (relative to software/)
              INCLUDES q/q_lib/include        # include folders (relative to the repo)
              CXX_STD 20                      # when the Makefile uses -std=gnu++20
              LGPL)                           # when the Makefile has USE_DAISYSP_LGPL = 1
```

Then run the CMake build again. The new effect appears in the effect list.

## How it works

- **Effect library.** Each effect is built as its own library (`.fbfx`) from the unchanged sources, the real DaisySP, and `stub/` (a computer version of libDaisy). The portable parts of libDaisy are the real code: knob filtering (`hid/ctrl.cpp`), parameter curves (`hid/parameter.cpp`), switch debouncing (`hid/switch.cpp`), and the MIDI parser. The emulator replaces only the hardware: GPIO, LEDs, UART MIDI, QSPI flash, `System`, and audio.
- **main() runs as on the Daisy.** The build copies the main source file and changes two things on the same lines: `int main(void)` becomes `fb_effect_main()`, and the first `while(1)` in it becomes `while(fb_main_loop_tick())`. The original file does not change. `fb_effect_main()` runs on its own thread (the "main loop"), and the audio callback runs on the audio thread, as on the Daisy.
- **Time.** `System::GetNow()` follows the processed audio samples. Timing in the audio callback (switch debounce, hold times) is the same as on the pedal, also when `fbrender` runs faster than real time.
- **MIDI.** MIDI bytes go through the real libDaisy MIDI parser. Before the audio block that a MIDI message belongs to, the emulator waits until the main loop of the effect has read it. So clock ticks land on the correct block, also when the DAW processes a large buffer at once.
- **Instances.** Each plugin instance loads its own copy of the effect library, so two instances do not share global variables, and the build can replace the file while it is in use.
- **Flash.** `PersistentStorage` saves to a file per effect: `%APPDATA%\FunBoxEmulator\<Effect>.flash` (Windows) or `~/Library/Application Support/FunBoxEmulator/<Effect>.flash` (Mac). Delete the file for factory settings.

## Limits

- **No CPU load.** The computer is much faster than the Daisy. An effect that runs in the emulator can still overload the pedal. Always do a final test on the pedal (for example with the `LOAD_DEBUG` build of the effect).
- **No hardware noise:** no 12 kHz hum, no knob noise, no SDRAM speed effects.
- **A bug in an effect can crash the host.** For example, a buffer overrun crashes Ableton. Test risky changes in the standalone app first.
- The `*_LOAD_DEBUG` code of the effects is not built in the emulator.
- **Not in this version** (tier 2, they need extra libraries): Earth, Mercury, Mars, Jupiter, Neptune, MidiKeys.
- The main loop of the effect must be a `while(1)`, `while(true)` or `for(;;)` loop in `main()`. All current effects have one.
- Effects that are not committed to git (for example Multi) are not in the GitHub Actions build.
