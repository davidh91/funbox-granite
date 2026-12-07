// FunBox emulator: host version of libDaisy daisy_seed.h.
//
// Real libDaisy headers that build on a host are used unchanged:
//   daisy_core.h, hid/ctrl.h, hid/parameter.h, hid/switch.h, hid/MidiEvent.h,
//   hid/midi_parser.h, util/CpuLoadMeter.h, util/PersistentStorage.h
// The hardware parts (GPIO, LED, MIDI UART, QSPI, System, audio) are host
// versions in emulator/stub/, connected to the emulator runtime.
#pragma once
#ifndef DSY_SEED_H
#define DSY_SEED_H

// Standard headers that libDaisy's daisy.h brings in on the Daisy, and that some
// effects use without including them.
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <type_traits>
#include <utility>

#include "daisy_core.h"
#include "sys/system.h"
#include "per/gpio.h"
#include "per/qspi.h"
#include "hid/audio.h"
#include "hid/ctrl.h"
#include "hid/parameter.h"
#include "hid/switch.h"
#include "hid/led.h"
#include "hid/midi.h"
#include "util/CpuLoadMeter.h"
#include "util/PersistentStorage.h"

// Memory sections do not exist on a host: SDRAM/QSPI buffers are normal memory.
#ifndef DSY_SDRAM_BSS
#define DSY_SDRAM_BSS
#endif
#ifndef DSY_SDRAM_DATA
#define DSY_SDRAM_DATA
#endif
#ifndef DSY_QSPI_BSS
#define DSY_QSPI_BSS
#endif
#ifndef DSY_QSPI_TEXT
#define DSY_QSPI_TEXT
#endif
#ifndef DSY_QSPI_DATA
#define DSY_QSPI_DATA
#endif

// Logging macros, as libDaisy hid/logger.h
#ifndef __DSY_LOGGER_H__
#define __DSY_LOGGER_H__
#define PPCAT_NX(A, B) A##B
#define PPCAT(A, B) PPCAT_NX(A, B)
#define STRINGIZE_NX(A) #A
#define STRINGIZE(A) STRINGIZE_NX(A)
// clang-format off
#define FLT_FMT(_n) STRINGIZE(PPCAT(PPCAT(%c%d.%0, _n), d))
// clang-format on
#define FLT_VAR(_n, _x)                   \
    (_x < 0 ? '-' : ' '), (int)(abs(_x)), \
        (int)(((abs(_x)) - (int)(abs(_x))) * pow(10, (_n)))
#define FLT_FMT3 FLT_FMT(3)
#define FLT_VAR3(_x) FLT_VAR(3, _x)
#endif

namespace fbrt
{
void LogText(const char* text);
}

// The emulator build replaces the first while(1) in main() by
// while(fb_main_loop_tick()), so the runtime can stop the firmware thread.
bool fb_main_loop_tick();

namespace daisy
{
// Pin constants, copied from libDaisy daisy_seed.h
namespace seed
{
    constexpr Pin D0  = Pin(PORTB, 12);
    constexpr Pin D1  = Pin(PORTC, 11);
    constexpr Pin D2  = Pin(PORTC, 10);
    constexpr Pin D3  = Pin(PORTC, 9);
    constexpr Pin D4  = Pin(PORTC, 8);
    constexpr Pin D5  = Pin(PORTD, 2);
    constexpr Pin D6  = Pin(PORTC, 12);
    constexpr Pin D7  = Pin(PORTG, 10);
    constexpr Pin D8  = Pin(PORTG, 11);
    constexpr Pin D9  = Pin(PORTB, 4);
    constexpr Pin D10 = Pin(PORTB, 5);
    constexpr Pin D11 = Pin(PORTB, 8);
    constexpr Pin D12 = Pin(PORTB, 9);
    constexpr Pin D13 = Pin(PORTB, 6);
    constexpr Pin D14 = Pin(PORTB, 7);
    constexpr Pin D15 = Pin(PORTC, 0);
    constexpr Pin D16 = Pin(PORTA, 3);
    constexpr Pin D17 = Pin(PORTB, 1);
    constexpr Pin D18 = Pin(PORTA, 7);
    constexpr Pin D19 = Pin(PORTA, 6);
    constexpr Pin D20 = Pin(PORTC, 1);
    constexpr Pin D21 = Pin(PORTC, 4);
    constexpr Pin D22 = Pin(PORTA, 5);
    constexpr Pin D23 = Pin(PORTA, 4);
    constexpr Pin D24 = Pin(PORTA, 1);
    constexpr Pin D25 = Pin(PORTA, 0);
    constexpr Pin D26 = Pin(PORTD, 11);
    constexpr Pin D27 = Pin(PORTG, 9);
    constexpr Pin D28 = Pin(PORTA, 2);
    constexpr Pin D29 = Pin(PORTB, 14);
    constexpr Pin D30 = Pin(PORTB, 15);
    constexpr Pin A0  = D15;
    constexpr Pin A1  = D16;
    constexpr Pin A2  = D17;
    constexpr Pin A3  = D18;
    constexpr Pin A4  = D19;
    constexpr Pin A5  = D20;
    constexpr Pin A6  = D21;
    constexpr Pin A7  = D22;
    constexpr Pin A8  = D23;
    constexpr Pin A9  = D24;
    constexpr Pin A10 = D25;
    constexpr Pin A11 = D28;
    constexpr Pin D31 = Pin(PORTC, 2);
    constexpr Pin D32 = Pin(PORTC, 3);
    constexpr Pin A12 = D31;
    constexpr Pin A13 = D32;
} // namespace seed

class DaisySeed
{
  public:
    void Configure() {}
    void Init(bool boost = false) {}

    static Pin GetPin(uint8_t pin_idx);

    void SetLed(bool state) {}
    void SetTestPoint(bool state) {}

    template <typename... VA>
    static void Print(const char* format, VA... va)
    {
        char buf[512];
        FormatInto(buf, sizeof(buf), format, va...);
        fbrt::LogText(buf);
    }

    template <typename... VA>
    static void PrintLine(const char* format, VA... va)
    {
        char buf[512];
        FormatInto(buf, sizeof(buf) - 1, format, va...);
        std::strcat(buf, "\n");
        fbrt::LogText(buf);
    }

    static void StartLog(bool wait_for_pc = false) {}

    QSPIHandle qspi;

  private:
    template <typename... VA>
    static void FormatInto(char* buf, size_t size, const char* format, VA... va)
    {
        if constexpr(sizeof...(VA) == 0)
            std::snprintf(buf, size, "%s", format);
        else
            std::snprintf(buf, size, format, va...);
    }
};
} // namespace daisy

#endif
