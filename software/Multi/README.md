# Multi

Multi has several effects in one firmware. **Switch 2 selects the effect.** Only the active effect runs. When you change the effect, a 20 ms crossfade prevents a click.

| Switch 2 | Effect |
| --- | --- |
| Left | Granite: granular delay |
| Center | Drive: overdrive, distortion, fuzz, experimental distortions, compressor |
| Right | Octave: octaver, 1 and 2 octaves down (guitar → bass) |

The other controls change meaning per effect. These controls are the same in all effects:

| Control | Function |
| --- | --- |
| FS 1 | Bypass |
| FS 1 + FS 2, hold 3 s | Upload mode (see below) |
| LED 1 | Effect on |
| Dip Switch 3 | Notch filters: removes the audio callback noise from the input (12 kHz, see Hum below) |
| Audio In 1 | Mono |
| Audio Out 1 | Stereo |

## Granite (Switch 2 left)

Granular delay. The same as the standalone [Granite](../Granite), but the direction is fixed to forward.

| Control | Function |
| --- | --- |
| Ctrl 1 | Mix. The dry signal stays at full level up to noon, the wet signal is at full level from noon. |
| Ctrl 2 | Time (20 ms – 2 s): how far back the grains read |
| Ctrl 3 | Size (10 – 500 ms): grain length |
| Ctrl 4 | Density (1 – 40 grains/s) |
| Ctrl 5 | Pitch (−12 to +12 semitones), noon = no pitch shift |
| Ctrl 6 | Feedback (0 – 95%) |
| 3-Way Switch 1 | Pitch mode: left=Free, center=Semitones, right=Octaves + shimmer |
| 3-Way Switch 3 | Spray: left=Off, center=Small, right=Large |
| Dip Switch 1 | Stereo spread |
| Dip Switch 2 | Trails |
| Dip Switch 4 | Dark (2.5 kHz low-pass on the wet signal) |
| FS 2 | Freeze |
| LED 2 | On in freeze. Otherwise flashes for each new grain. |

Granite keeps recording while another effect is active, so its buffer has audio when you switch back.

## Drive (Switch 2 center)

Switch 3 selects the bank, Switch 1 selects the mode:

| Switch 1 ↓ / Switch 3 → | **Left: Classic** | **Center: Compressor** | **Right: Experimental** |
| --- | --- | --- | --- |
| **Left** | **Overdrive**: soft clipping, tight bass (Tube Screamer / Klon style) | Fast attack (1 ms) | **Phase distortion**: the signal moves its own delay time, giving metallic, vocal harmonics (Casio CZ idea) |
| **Center** | **Distortion**: hard clipping (RAT style) | Medium attack (10 ms) | **Wavefolder**: the waveform folds back, glassy synth-like harmonics |
| **Right** | **Fuzz**: very high gain (Big Muff / Fuzz Face style) | Slow attack (30 ms): the pick attack comes through | **Octave fuzz**: rectifier, octave up (Octavia style) |

| Control | Drive modes | Compressor mode |
| --- | --- | --- |
| Ctrl 1 | Mix (equal power dry/wet). Fully clockwise = only the effect. Blend in dry for parallel drive. | Mix (parallel compression) |
| Ctrl 2 | Drive: input gain into the clipping | Warmth: soft saturation |
| Ctrl 3 | Tone: tilt EQ around 800 Hz, dark ↔ bright (±9 dB) | Tone |
| Ctrl 4 | Shape: see below | Ratio (2:1 – 20:1) |
| Ctrl 5 | Sustain: compressor before the drive. 0 = off. | Amount: compression threshold |
| Ctrl 6 | Level (noon = 0 dB, max = +12 dB) | Level |
| Dip Switch 1 | Noise gate | Noise gate |
| Dip Switch 2 | Fat: more bass into the drive (off = tight) | – |
| Dip Switch 4 | Dark (2.5 kHz low-pass) | Dark |
| FS 2 | Extra sustain: more compression and a 2× longer release | Extra sustain |
| LED 2 | Extra sustain on | Extra sustain on |

**Shape (Ctrl 4) per mode:**

| Mode | Shape |
| --- | --- |
| Overdrive | Asymmetry: more even harmonics, warmer |
| Distortion | Asymmetry |
| Fuzz | Bias: from smooth (0) to gated and sputtering, like a dying battery (max) |
| Phase distortion | Modulation depth: from clean drive (0) to metallic (max) |
| Wavefolder | Fold offset: asymmetric folds |
| Octave fuzz | Blend from fuzz (0) to octave up (max) |

**Sustain** is a compressor before the drive. It makes loud parts quieter and quiet parts louder, so notes ring longer and the drive sounds smoother. Drive low + Sustain high = clean compressor sound. At high Sustain and high Drive, turn on the noise gate (DIP 1), because the compressor also lifts the noise.

**Tips:**
- The drive amplifies the 12 kHz callback noise. Keep **DIP 3 (Notch) on** with high gain.
- Mix below max blends the clean guitar back in. This keeps the attack and the bass with fuzz.

## Octave (Switch 2 right)

An octaver that turns a guitar into a bass, based on the Boss OC-2 / OC-5, MXR Blue Box, EHX Micro POG / Octron, EBS OctaBass and Aguilar Octamizer.

| Control | Function |
| --- | --- |
| Ctrl 1 | Dry: level of the guitar |
| Ctrl 2 | −1 octave: level |
| Ctrl 3 | −2 octaves: level |
| Ctrl 4 | Tone: low-pass on the octaves (100 Hz – 3.2 kHz), from deep and round to growly |
| Ctrl 5 | Drive: overdrive on the octaves, from clean (0) to gritty (max) |
| Ctrl 6 | Level (noon = 0 dB, max = +12 dB) |
| 3-Way Switch 1 | Method: left=Analog, center=Square sub, right=Poly (see below) |
| 3-Way Switch 3 | Range: left=Low, center=Mid, right=High. Analog and Square: the tracking range. Poly: which notes get the octave (see below). |
| Dip Switch 1 | Drive on all: the drive also on the dry guitar (off = only on the octaves) |
| Dip Switch 2 | Octave up: adds +1 octave |
| Dip Switch 4 | Dark (2.5 kHz low-pass on the octaves) |
| FS 2 | Bass only: the dry guitar off/on (fades in 10 ms) |
| LED 2 | Bass only on |

**Methods (Switch 1):**

| Method | How | Sound | Chords |
| --- | --- | --- | --- |
| Analog | Like the Boss OC-2: flip-flops divide the frequency by 2 and 4 and switch the polarity of the low-passed input | Warm, bass-like, follows your playing | No, single notes |
| Square sub | Like the MXR Blue Box / EHX Octron: square waves at 1/2 and 1/4 of the frequency, at the level of your playing | Synth-like, fat | No, single notes |
| Poly | Like the EHX POG: pitch shifters with two crossfaded delay taps (60 ms window). −2 octaves = a second −1 octave shifter after the first. | Clean, a little latency and warble | Yes |

**Range (Switch 3)** is the low-pass filter before the note tracking of Analog and Square (120 / 250 / 500 Hz). The filter must remove the 2nd harmonic of the note, so it must be below 2× the note frequency. Measured on a computer with a plucked string:

| Range | Tracks correctly |
| --- | --- |
| Low (120 Hz) | Low E (82 Hz) up to about E4 (330 Hz): the bass range of a guitar |
| Mid (250 Hz) | From about 130 Hz up to about 660 Hz |
| High (500 Hz) | From about 260 Hz up |

If the octave jumps or sounds one octave too high, select a lower range.

**Range in Poly mode** works like the Range knob of the Boss OC-3 / OC-5 Poly mode: only the low notes get the octave. Play a bass line on the low strings with the octave, and chords or a melody on the high strings without it. A crossover (Linkwitz-Riley, 24 dB/octave) sends only the low part of the signal to the octave shifters. The dry guitar and Octave up (DIP 2) get all notes.

| Range | Gets the octave | Measured (A2 110 Hz + E4 332 Hz together) |
| --- | --- | --- |
| Low (150 Hz) | Low E and A strings, up to about D3 | E4 octave −28 dB, A2 octave −3 dB |
| Mid (250 Hz) | Up to about B3 | E4 octave −12 dB, A2 octave −1.5 dB |
| High | All notes | – |

This is a frequency split, not note detection: notes near the split get a weaker octave, the change is gradual.

**Tips:**
- −2 octaves of the low strings is 20 – 40 Hz, at the limit of what amps and speakers can play. For −2 on the low strings, use Analog or Square: Poly −2 is clear from about G3 (196 Hz) up.
- Analog and Square have a gate: the octaves fade out at the end of a note, before the tracking glitches.
- Bass only + Tone low + −1 octave = a bass guitar sound.

## Notes

- All effects process one sample at a time, so block size 4 does not change the sound.
- The drive nonlinearities run at 2× the sample rate (oversampling) to reduce aliasing.
- The CPU runs at 480 MHz (boost).
- Granite's 4 second buffer is in SDRAM.

## Hum (block size)

The Funbox v3 with a Daisy Seed picks up digital noise at the audio callback rate (sample rate / block size). Multi uses block size 4, which moves the noise to 12 kHz, where it is least audible. DIP 3 adds a notch filter at that frequency.

## Files

| File | Content |
| --- | --- |
| `multi.cpp` | Hardware, controls, effect select, crossfade, notch filters |
| `effect.h` | The shared effect interface, a random generator and a biquad filter |
| `granite_fx.h` | Granite (copy of the standalone Granite engine) |
| `drive_fx.h` | Drive |
| `octave_fx.h` | Octave |

To add an effect: write a class that derives from `Effect` (see `effect.h`), and put it in the `effects[]` list in `multi.cpp`.

## Upload mode without the buttons

Hold **both footswitches for 3 seconds**. After 1 second both LEDs blink slowly (the countdown runs). After 3 seconds the audio stops, the LEDs flash fast and alternately, and the Daisy restarts in upload mode (the STM32 DFU bootloader, the same as Boot + Reset). Then flash the new firmware with the Electrosmith Web Programmer as usual. If you release a footswitch before 3 seconds, nothing happens.

This works only while a firmware with this function runs. If the firmware does not respond, use the Boot and Reset buttons.

## Build

Multi runs in Flash memory on the Daisy Seed (87% used). Build with ```make``` after installing the Daisy Toolchain (```make clean && make``` forces a full rebuild). Flash ```build/multi.bin``` with the Electrosmith Web Programmer.

Build with ```make clean && make LOAD_DEBUG=1``` to print the active effect and the CPU load once per second over USB serial (96% of Flash used). Read it with ```screen /dev/tty.usbmodem* 115200``` (exit: Ctrl+A, K, Y).

## Development log

| Step | Before | After | Reason |
| --- | --- | --- | --- |
| 1. Plan | Separate Granite pedal | One firmware, Switch 2 selects the effect, a new folder with the Granite engine copied in as a class | The working standalone Granite stays unchanged |
| 2. Granite direction | Switch 2: forward / random / reverse | Fixed to forward | Switch 2 is the effect select |
| 3. Drive modes | 9 modes (Classic, Experimental, Lo-fi) | 6 modes + a compressor mode on Switch 3 center | User choice: keep it simple |
| 4. FS 2 in Drive | Boost (plan) | Extra sustain | User choice |
| 5. Host test | Wavefolder at max Shape almost silent (RMS 0.005), compressor peaks up to 0.96 | Fold offset 0 – 0.5, compressor makeup gain factor 0.4 | Levels of all modes now within a normal range |
| 6. Octave effect | Empty | Octaver with Analog / Square / Poly methods | User choice: effect 3 = octaver for bass |
| 7. Octave tracking | Range 250 / 500 / 1000 Hz, hysteresis 5% of the input level: "−1 octave" came out at the note pitch | Range 120 / 250 / 500 Hz, hysteresis 30% of the tracking signal level | The 2nd harmonic passed the filter and gave 2 zero crossings per cycle |
| 8. Poly −2 octaves | One shifter at ratio 0.25: unclear pitch | Two −1 octave shifters in series | Correct pitch from 196 Hz up (YIN measurement) |
| 9. Octave levels | Analog octaves −16 dB, drive at max +16 dB | Analog +15.5 dB, drive makeup at a 0.05 reference | All octave levels within ±3 dB of the dry guitar |
| 10. Upload mode | Boot + Reset buttons on the Daisy | Also: hold FS 1 + FS 2 for 3 s | Flash a new version without opening the pedal |
| 11. Poly range | Poly gave every note an octave, Switch 3 had no effect in Poly | Switch 3 = crossover at 150 / 250 Hz / all | Like the Boss OC-3 / OC-5 Poly mode: bass line with octave, chords without |
