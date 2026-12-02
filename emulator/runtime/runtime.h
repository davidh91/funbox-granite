// FunBox emulator runtime: internal interface between the stub libDaisy classes
// and the runtime (firmware thread, virtual clock, controls, MIDI, flash).
#pragma once

#include <cstddef>
#include <cstdint>
#include "daisy_seed.h"

namespace fbrt
{
// Console
void LogText(const char* text);
void Logf(const char* format, ...);

// Controls
bool      ReadPin(daisy::Pin pin);
uint16_t* AdcPtr(int channel); // 0..5 knobs (ADC order), 6 expression
void      RegisterLed(daisy::Led* led);
void      UnregisterLed(daisy::Led* led);

// Audio
void     SetSampleRate(float sample_rate);
float    SampleRate();
void     SetBlockSize(size_t size);
size_t   BlockSize();
void     StartAudio(daisy::AudioHandle::AudioCallback cb);
void     StopAudio();
uint64_t Samples();

// Firmware thread
void Delay(uint32_t ms);
void DelayUs(uint32_t us);
[[noreturn]] void ResetToBootloader();

// MIDI (UART)
void             MidiStart();
bool             MidiHasEvents();
daisy::MidiEvent MidiPop();

// QSPI flash (file backed)
uint8_t* FlashData(uint32_t offset);
void     FlashErase(uint32_t start, uint32_t end);
void     FlashWrite(uint32_t address, uint32_t size, const uint8_t* data);
} // namespace fbrt

// The main-loop hook: the build replaces the first while(1) in main() by
// while(fb_main_loop_tick()). It always returns true; on a stop it throws, so
// the renamed main() never falls off its end.
bool fb_main_loop_tick();

// The effect's main(), renamed by the build
int fb_effect_main();
