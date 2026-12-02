#pragma once
#include <cstdint>
#include <cmath>

//
// Shared interface of the Multi effects. Switch 2 selects the active effect.
// The other controls change meaning per effect.
//

namespace multi
{

// Switch positions
constexpr int kLeft   = 0;
constexpr int kCenter = 1;
constexpr int kRight  = 2;

struct Controls
{
    float knob[6]; // 0..1
    int   sw1;     // kLeft, kCenter, kRight
    int   sw3;
    bool  dip[4];
};

class Effect
{
  public:
    virtual ~Effect() {}

    // Called once per audio block, before Process
    virtual void SetControls(const Controls& c) = 0;

    // in = input after the notch filters (DIP 3), dry = unprocessed input for the dry signal
    virtual void Process(float in, float dry, bool bypass, float& out_l, float& out_r) = 0;

    // Called for each input sample while the effect is not active
    virtual void Listen(float in) {}

    virtual void Activate() {}
    virtual void Deactivate() {}
    virtual void OnBypass(bool bypass) {}
    virtual void OnFootswitch2() {}
    virtual float Led2() const { return 0.f; }
};

// Fast random number generator
class Random
{
  public:
    explicit Random(uint32_t seed) : state_(seed) {}
    inline float Next() // 0..1
    {
        state_ ^= state_ << 13;
        state_ ^= state_ >> 17;
        state_ ^= state_ << 5;
        return (state_ >> 8) * (1.0f / 16777216.0f);
    }

  private:
    uint32_t state_;
};

// Biquad filter (transposed direct form II), RBJ cookbook coefficients
struct Biquad
{
    float b0 = 1.f, b1 = 0.f, b2 = 0.f, a1 = 0.f, a2 = 0.f;
    float z1 = 0.f, z2 = 0.f;

    void LowPass(float freq, float sample_rate, float q)
    {
        float w0    = 2.f * 3.14159265f * freq / sample_rate;
        float alpha = sinf(w0) / (2.f * q);
        float cosw  = cosf(w0);
        float a0    = 1.f + alpha;
        b0          = (1.f - cosw) * 0.5f / a0;
        b1          = (1.f - cosw) / a0;
        b2          = b0;
        a1          = -2.f * cosw / a0;
        a2          = (1.f - alpha) / a0;
    }

    void Reset() { z1 = z2 = 0.f; }

    inline float Process(float x)
    {
        float y = b0 * x + z1;
        z1      = b1 * x - a1 * y + z2;
        z2      = b2 * x - a2 * y;
        return y;
    }
};

} // namespace multi
