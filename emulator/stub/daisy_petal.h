// FunBox emulator: host version of the FunBox daisy_petal.h (mod/daisy_petal.h):
// 6 knobs, expression, 12 switches (2 footswitches, 3 on-off-on toggles, 4 DIPs),
// UART MIDI in. The emulator runtime provides the knob, switch and audio state.
#pragma once
#ifndef DSY_PETAL_H
#define DSY_PETAL_H

#include "daisy_seed.h"

namespace daisy
{
class DaisyPetal
{
  public:
    enum Sw
    {
        SW_1,  // Footswitch 1
        SW_2,  // Footswitch 2
        SW_3,  // Switch 1 left
        SW_4,  // Switch 1 right
        SW_5,  // Switch 2 left
        SW_6,  // Switch 2 right
        SW_7,  // Switch 3 left
        SW_8,  // Switch 3 right
        SW_9,  // Dip Switch 1
        SW_10, // Dip Switch 2
        SW_11, // Dip Switch 3
        SW_12, // Dip Switch 4
        SW_LAST,
    };

    enum Knob
    {
        KNOB_1,
        KNOB_2,
        KNOB_3,
        KNOB_4,
        KNOB_5,
        KNOB_6,
        KNOB_LAST,
    };

    enum RingLed
    {
        RING_LED_1,
        RING_LED_2,
        RING_LED_3,
        RING_LED_4,
        RING_LED_5,
        RING_LED_6,
        RING_LED_7,
        RING_LED_8,
        RING_LED_LAST
    };

    enum FootswitchLed
    {
        FOOTSWITCH_LED_1,
        FOOTSWITCH_LED_2,
        FOOTSWITCH_LED_3,
        FOOTSWITCH_LED_4,
        FOOTSWITCH_LED_LAST
    };

    DaisyPetal() {}
    ~DaisyPetal() {}

    void Init(bool boost = false);
    void DelayMs(size_t del);

    void StartAudio(AudioHandle::InterleavingAudioCallback cb);
    void StartAudio(AudioHandle::AudioCallback cb);
    void ChangeAudioCallback(AudioHandle::InterleavingAudioCallback cb);
    void ChangeAudioCallback(AudioHandle::AudioCallback cb);
    void StopAudio();

    void   SetAudioSampleRate(SaiHandle::Config::SampleRate samplerate);
    float  AudioSampleRate();
    void   SetAudioBlockSize(size_t size);
    size_t AudioBlockSize();
    float  AudioCallbackRate();

    void StartAdc() {}
    void StopAdc() {}

    void ProcessAnalogControls();
    inline void ProcessAllControls()
    {
        ProcessAnalogControls();
        ProcessDigitalControls();
    }
    void ProcessDigitalControls();

    float GetKnobValue(Knob k);
    float GetExpression();

    void InitMidi();

    void ClearLeds() {}
    void UpdateLeds() {}
    void SetRingLed(RingLed idx, float r, float g, float b) {}
    void SetFootswitchLed(FootswitchLed idx, float bright) {}

    DaisySeed     seed;
    AnalogControl knob[KNOB_LAST];
    AnalogControl expression;
    Switch        switches[SW_LAST];
    MidiUartHandler midi;

  private:
    void SetHidUpdateRates();
};
} // namespace daisy

#endif
