// FunBox emulator: host version of libDaisy sys/system.h.
// Time is "virtual": it follows the processed audio samples, so timing in the
// audio callback matches the audio, also when the host renders faster than real time.
#pragma once
#ifndef DSY_SYSTEM_H
#define DSY_SYSTEM_H

#include <cstdint>

namespace daisy
{
class System
{
  public:
    /** Milliseconds since StartAudio(), from the processed samples */
    static uint32_t GetNow();
    /** Microseconds since StartAudio(), from the processed samples */
    static uint32_t GetUs();
    /** Real host time in ticks (for CpuLoadMeter) */
    static uint32_t GetTick();
    static uint32_t GetTickFreq();

    static void Delay(uint32_t delay_ms);
    static void DelayUs(uint32_t delay_us);
    static void DelayTicks(uint32_t delay_ticks);

    enum BootloaderMode
    {
        STM = 0,
        DAISY,
        DAISY_SKIP_TIMEOUT,
        DAISY_INFINITE_TIMEOUT
    };

    /** In the emulator: a console message and an effect reboot */
    static void ResetToBootloader(BootloaderMode mode = BootloaderMode::STM);

    static uint32_t GetSysClkFreq() { return 480000000; }
    static uint32_t GetHClkFreq() { return 240000000; }
    static uint32_t GetPClk1Freq() { return 120000000; }
    static uint32_t GetPClk2Freq() { return 120000000; }
};
} // namespace daisy

#endif
