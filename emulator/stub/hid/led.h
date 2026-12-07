// FunBox emulator: host version of libDaisy hid/led.h.
// Set() uses the same gamma (cube) as libDaisy; the GUI reads the brightness.
#pragma once
#ifndef DSY_LED_H
#define DSY_LED_H

#include "daisy_core.h"

namespace daisy
{
class Led
{
  public:
    Led() {}
    ~Led();

    void Init(Pin pin, bool invert, float samplerate = 1000.0f);
    void Set(float val)
    {
        if(val < 0.f)
            val = 0.f;
        if(val > 1.f)
            val = 1.f;
        bright_ = val * val * val;
    }
    void  Update() {}
    void  SetSampleRate(float sample_rate) {}
    float Brightness() const { return bright_; }
    Pin   GetPin() const { return pin_; }

  private:
    Pin            pin_;
    volatile float bright_ = 0.f;
};
} // namespace daisy

#endif
