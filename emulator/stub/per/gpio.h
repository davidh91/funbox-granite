// FunBox emulator: host version of libDaisy per/gpio.h.
// Read() returns the state of the emulated switches (pull-up: released = high).
#pragma once
#ifndef DSY_GPIO_H
#define DSY_GPIO_H

#include "daisy_core.h"

namespace daisy
{
class GPIO
{
  public:
    enum class Mode
    {
        INPUT,
        OUTPUT,
        OPEN_DRAIN,
        ANALOG,
    };

    enum class Pull
    {
        NOPULL,
        PULLUP,
        PULLDOWN,
    };

    enum class Speed
    {
        LOW,
        MEDIUM,
        HIGH,
        VERY_HIGH,
    };

    struct Config
    {
        Pin   pin;
        Mode  mode  = Mode::INPUT;
        Pull  pull  = Pull::NOPULL;
        Speed speed = Speed::LOW;
    };

    GPIO() {}

    void Init() {}
    void Init(const Config &cfg) { pin_ = cfg.pin; }
    void Init(Pin p, const Config &cfg) { pin_ = p; }
    void Init(Pin   p,
              Mode  m  = Mode::INPUT,
              Pull  pu = Pull::NOPULL,
              Speed sp = Speed::LOW)
    {
        pin_ = p;
    }
    void DeInit() {}

    bool Read();
    void Write(bool state) { state_ = state; }
    void Toggle() { state_ = !state_; }

  private:
    Pin  pin_;
    bool state_ = false;
};
} // namespace daisy

#endif
