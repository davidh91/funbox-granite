#pragma once
#include "daisysp.h"
#include "effect.h"

//
// Octave: an octaver that turns a guitar into a bass (1 and 2 octaves down).
// Three methods (Switch 1):
//   Analog     - like the Boss OC-2: flip-flops divide the frequency by 2 and 4, and switch the
//                polarity of the low-passed input. Warm, follows the playing, single notes only.
//   Square sub - like the MXR Blue Box / EHX Octron: square waves at 1/2 and 1/4 of the frequency,
//                with the level of the input. Synth-like, single notes only.
//   Poly       - like the EHX POG: delay line pitch shifters. Works with chords, a little latency.
//                Range (Switch 3) limits the octave to the low notes, like the Boss OC-3 / OC-5
//                Poly mode: a crossover sends only the low part of the signal to the shifters.
//

namespace multi
{

using namespace daisysp;

// Pitch shifter with two crossfaded delay taps. ratio < 1 = down, > 1 = up.
class TapShifter
{
  public:
    static constexpr int kBufferSize = 4096; // Power of 2
    static constexpr int kMask       = kBufferSize - 1;

    // The window must be longer than the period of the lowest note: 60 ms covers 20 Hz
    void Init(float ratio, float window)
    {
        window_    = window;
        phase_inc_ = (1.f - ratio) / window;
        phase_     = 0.f;
    }

    void Reset() { phase_ = 0.f; }

    inline float Process(const float* buffer, int write_pos)
    {
        phase_ += phase_inc_;
        if(phase_ >= 1.f)
            phase_ -= 1.f;
        else if(phase_ < 0.f)
            phase_ += 1.f;
        float phase_b = phase_ + 0.5f;
        if(phase_b >= 1.f)
            phase_b -= 1.f;
        // sin^2 crossfade: the two gains add up to 1. A tap is silent when it jumps.
        float ga = sinf(PI_F * phase_);
        float gb = sinf(PI_F * phase_b);
        return Read(buffer, write_pos, kMinDelay + phase_ * window_) * ga * ga
               + Read(buffer, write_pos, kMinDelay + phase_b * window_) * gb * gb;
    }

  private:
    static constexpr float kMinDelay = 4.f;

    static inline float Read(const float* buffer, int write_pos, float delay)
    {
        float pos  = (float)write_pos - delay;
        int   i0   = (int)floorf(pos);
        float frac = pos - i0;
        float a    = buffer[i0 & kMask];
        float b    = buffer[(i0 + 1) & kMask];
        return a + frac * (b - a);
    }

    float window_    = 2880.f;
    float phase_     = 0.f;
    float phase_inc_ = 0.f;
};


class OctaveFx : public Effect
{
  public:
    enum Method { METHOD_ANALOG, METHOD_SQUARE, METHOD_POLY };

    void Init(float sample_rate)
    {
        samplerate_ = sample_rate;
        hp_coeff_   = OnePoleCoeff(40.f, samplerate_);
        env_att_    = OnePoleCoeff(1.f / (TWOPI_F * 0.002f), samplerate_);
        env_rel_    = OnePoleCoeff(1.f / (TWOPI_F * 0.05f), samplerate_);
        gate_att_   = OnePoleCoeff(1.f / (TWOPI_F * 0.005f), samplerate_);
        gate_rel_   = OnePoleCoeff(1.f / (TWOPI_F * 0.06f), samplerate_);
        dark_coeff_ = OnePoleCoeff(2500.f, samplerate_); // Same as the other effects (DIP 4)
        float window = 0.06f * samplerate_;              // 60 ms
        shift_down1_.Init(0.5f, window);
        // -2 octaves: a second -1 octave shifter on the output of the first. One shifter at
        // ratio 0.25 moves its taps too fast and gives an unclear pitch on low notes.
        shift_down2_.Init(0.5f, 0.08f * samplerate_);
        shift_up_.Init(2.f, 0.03f * samplerate_);
        up_dcblock_.Init(samplerate_);
        Reset();
    }

    void SetControls(const Controls& c) override
    {
        method_ = c.sw1 == kLeft ? METHOD_ANALOG : (c.sw1 == kCenter ? METHOD_SQUARE : METHOD_POLY);

        // Switch 3, Analog and Square: tracking range = low-pass before the zero crossing detection
        float range = c.sw3 == kLeft ? 120.f : (c.sw3 == kCenter ? 250.f : 500.f);
        if(range != range_)
        {
            range_ = range;
            track_lp1_.LowPass(range_, samplerate_, 0.7071f);
            track_lp2_.LowPass(range_, samplerate_, 0.7071f);
        }

        // Switch 3, Poly: only the notes below the split get the octave. Right = all notes.
        float split = c.sw3 == kLeft ? 150.f : (c.sw3 == kCenter ? 250.f : 0.f);
        if(split != split_)
        {
            split_ = split;
            if(split_ > 0.f)
            {
                // Linkwitz-Riley 4th order: two Butterworth stages, -24 dB one octave above the split
                split_lp1_.LowPass(split_, samplerate_, 0.7071f);
                split_lp2_.LowPass(split_, samplerate_, 0.7071f);
            }
        }

        dry_target_  = c.knob[0];
        oct1_level_  = c.knob[1] * 1.5f;
        oct2_level_  = c.knob[2] * 1.5f;
        float tone   = 100.f * powf(2.f, c.knob[3] * 5.f); // 100 Hz .. 3.2 kHz
        if(fabsf(tone - tone_freq_) > 1.f)
        {
            tone_freq_ = tone;
            tone_lp_.LowPass(tone_freq_, samplerate_, 0.7071f);
        }
        drive_gain_   = 1.f + 30.f * c.knob[4] * c.knob[4];
        // Makeup: keeps the drive at about the level of the dry guitar (host test with a plucked string)
        drive_makeup_ = 0.05f / FastTanh(0.05f * drive_gain_);
        drive_on_     = c.knob[4] > 0.01f;
        level_        = 4.f * c.knob[5] * c.knob[5]; // 0 .. 4 (+12 dB), noon = 1 (0 dB)

        drive_all_ = c.dip[0];
        up_on_     = c.dip[1];
        dark_      = c.dip[3];
    }

    void Process(float in, float dry, bool bypass, float& out_l, float& out_r) override
    {
        if(bypass)
        {
            out_l = dry;
            out_r = dry;
            return;
        }

        // Bass only (FS 2): the dry guitar fades out
        fonepole(dry_smooth_, bass_only_ ? 0.f : dry_target_, 0.002f);

        // Input without DC and rumble
        hp_lp_ += hp_coeff_ * (in - hp_lp_);
        float x = in - hp_lp_;

        // Input level, for the gate and the square level
        float rect = fabsf(x);
        env_ += (rect > env_ ? env_att_ : env_rel_) * (rect - env_);

        float oct1, oct2, up;
        if(method_ == METHOD_POLY)
        {
            buffer_[write_pos_] = split_ > 0.f ? split_lp2_.Process(split_lp1_.Process(x)) : x;
            oct1 = shift_down1_.Process(buffer_, write_pos_);
            buffer2_[write_pos_] = oct1;
            oct2 = shift_down2_.Process(buffer2_, write_pos_);
            // Octave up gets all notes (a 12-string sound needs the high notes)
            buffer_up_[write_pos_] = x;
            up = up_on_ ? shift_up_.Process(buffer_up_, write_pos_) * 2.f : 0.f;
            write_pos_ = (write_pos_ + 1) & TapShifter::kMask;
        }
        else
        {
            // Tracking: low-pass to keep the fundamental, then zero crossings with hysteresis
            float t = track_lp2_.Process(track_lp1_.Process(x));
            // Hysteresis: 30% of the peak level of the tracking signal. Smaller wiggles
            // (the rest of the 2nd harmonic) do not count as zero crossings.
            float t_rect = fabsf(t);
            track_env_ += (t_rect > track_env_ ? env_att_ : env_rel_) * (t_rect - track_env_);
            float hys = 0.3f * track_env_;
            if(!positive_ && t > hys)
            {
                positive_ = true;
                ff1_      = -ff1_;          // Divide by 2
                if(ff1_ > 0.f)
                    ff2_ = -ff2_;           // Divide by 4
            }
            else if(positive_ && t < -hys)
            {
                positive_ = false;
            }

            if(method_ == METHOD_ANALOG)
            {
                // The flip-flop switches the polarity of every second cycle: the fundamental halves.
                // The tracking low-pass also lowers the level of the note: +15.5 dB makeup.
                oct1 = t * ff1_ * kAnalogGain;
                oct2 = t * ff2_ * kAnalogGain;
            }
            else
            {
                oct1 = ff1_ * env_ * 0.5f;
                oct2 = ff2_ * env_ * 0.5f;
            }

            // Octave up: the rectified signal has the double frequency
            up = up_on_ ? up_dcblock_.Process(fabsf(x)) * 3.f : 0.f;

            // Gate: the octaves fade out at the end of a note, before the tracking glitches
            float target = env_ > kGateOpen ? 1.f : (env_ < kGateClose ? 0.f : gate_target_);
            gate_target_ = target;
            gate_ += (target > gate_ ? gate_att_ : gate_rel_) * (target - gate_);
            oct1 *= gate_;
            oct2 *= gate_;
        }

        // Octaves: levels, tone, dark
        float octaves = tone_lp_.Process(oct1 * oct1_level_ + oct2 * oct2_level_) + up * 0.5f;
        if(dark_)
        {
            dark_lp_ += dark_coeff_ * (octaves - dark_lp_);
            octaves = dark_lp_;
        }

        float out;
        if(drive_all_)
            out = Drive(octaves + dry * dry_smooth_);
        else
            out = Drive(octaves) + dry * dry_smooth_;

        out   = SoftClip(out * level_);
        out_l = out;
        out_r = out;
    }

    void Activate() override { Reset(); }

    void OnFootswitch2() override { bass_only_ = !bass_only_; }

    float Led2() const override { return bass_only_ ? 1.f : 0.f; }

  private:
    static constexpr float kAnalogGain = 6.f;
    static constexpr float kGateOpen  = 0.004f; // -48 dBFS
    static constexpr float kGateClose = 0.002f; // -54 dBFS

    static float OnePoleCoeff(float freq, float sample_rate)
    {
        return 1.f - expf(-TWOPI_F * freq / sample_rate);
    }

    static inline float FastTanh(float x)
    {
        if(x > 3.f)
            return 1.f;
        if(x < -3.f)
            return -1.f;
        float x2 = x * x;
        return x * (27.f + x2) / (27.f + 9.f * x2);
    }

    inline float Drive(float x) const
    {
        if(!drive_on_)
            return x;
        return FastTanh(x * drive_gain_) * drive_makeup_;
    }

    void Reset()
    {
        hp_lp_ = env_ = track_env_ = gate_ = gate_target_ = dark_lp_ = 0.f;
        positive_ = false;
        ff1_ = ff2_ = 1.f;
        track_lp1_.Reset();
        track_lp2_.Reset();
        tone_lp_.Reset();
        for(int i = 0; i < TapShifter::kBufferSize; i++)
            buffer_[i] = buffer2_[i] = buffer_up_[i] = 0.f;
        split_lp1_.Reset();
        split_lp2_.Reset();
        write_pos_ = 0;
        shift_down1_.Reset();
        shift_down2_.Reset();
        shift_up_.Reset();
    }

    float  samplerate_ = 48000.f;
    Method method_     = METHOD_ANALOG;

    // Knobs and switches
    float dry_target_ = 1.f, dry_smooth_ = 1.f;
    float oct1_level_ = 0.f, oct2_level_ = 0.f;
    float drive_gain_ = 1.f, drive_makeup_ = 1.f;
    bool  drive_on_   = false;
    float level_      = 1.f;
    bool  drive_all_  = false;
    bool  up_on_      = false;
    bool  dark_       = false;
    bool  bass_only_  = false;

    // Input
    float hp_coeff_ = 0.f, hp_lp_ = 0.f;
    float env_ = 0.f, env_att_ = 0.f, env_rel_ = 0.f;

    // Tracking (Analog and Square)
    Biquad track_lp1_, track_lp2_;
    float  range_    = 0.f;
    float  track_env_ = 0.f;
    bool   positive_ = false;
    float  ff1_ = 1.f, ff2_ = 1.f;
    float  gate_ = 0.f, gate_target_ = 0.f, gate_att_ = 0.f, gate_rel_ = 0.f;
    DcBlock up_dcblock_;

    // Poly
    float      buffer_[TapShifter::kBufferSize];
    float      buffer2_[TapShifter::kBufferSize];   // Input of the -2 octave shifter
    float      buffer_up_[TapShifter::kBufferSize]; // Input of the octave up shifter (all notes)
    Biquad     split_lp1_, split_lp2_;
    float      split_ = -1.f;
    int        write_pos_ = 0;
    TapShifter shift_down1_, shift_down2_, shift_up_;

    // Output filters
    Biquad tone_lp_;
    float  tone_freq_  = 0.f;
    float  dark_coeff_ = 0.f, dark_lp_ = 0.f;
};

} // namespace multi
