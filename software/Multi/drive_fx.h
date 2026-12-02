#pragma once
#include "daisysp.h"
#include "effect.h"

//
// Drive: overdrive / distortion / fuzz, experimental distortions, and a compressor.
//
// Signal flow (drive modes):
//   input -> high-pass (tight or fat) -> compressor (Sustain) -> drive gain
//         -> nonlinearity (2x oversampled) -> DC block -> post low-pass -> tone (tilt)
//         -> dark (DIP 4) -> noise gate (DIP 1) -> level -> mix with dry
// Compressor mode: input -> compressor -> warmth -> tone -> dark -> gate -> level -> mix
//

namespace multi
{

using namespace daisysp;

class DriveFx : public Effect
{
  public:
    enum Mode
    {
        // Switch 3 left: Classic
        MODE_OVERDRIVE,
        MODE_DISTORTION,
        MODE_FUZZ,
        // Switch 3 right: Experimental
        MODE_PHASE,
        MODE_FOLD,
        MODE_OCTAVE,
        // Switch 3 center
        MODE_COMPRESSOR,
    };

    void Init(float sample_rate)
    {
        samplerate_ = sample_rate;
        dc_block_.Init(samplerate_);
        pd_delay_.Init();
        tone_coeff_ = OnePoleCoeff(800.f, samplerate_);   // Tilt EQ pivot
        dark_coeff_ = OnePoleCoeff(2500.f, samplerate_);  // Same as Granite DIP 4
        // 2x oversampling: 4-pole Butterworth low-pass at 18 kHz (at 96 kHz) after the nonlinearity
        os_lp1_.LowPass(18000.f, 2.f * samplerate_, 0.5412f);
        os_lp2_.LowPass(18000.f, 2.f * samplerate_, 1.3066f);
        gate_att_ = OnePoleCoeff(1.f / (TWOPI_F * 0.001f), samplerate_);
        gate_rel_ = OnePoleCoeff(1.f / (TWOPI_F * 0.1f), samplerate_);
        gain_rel_ = OnePoleCoeff(1.f / (TWOPI_F * 0.05f), samplerate_);
        Reset();
    }

    void SetControls(const Controls& c) override
    {
        if(c.sw3 == kCenter)
            mode_ = MODE_COMPRESSOR;
        else
            mode_ = (Mode)((c.sw3 == kRight ? MODE_PHASE : MODE_OVERDRIVE) + c.sw1);

        mix_target_ = c.knob[0];
        float drive = c.knob[1];
        float tone  = c.knob[2] * 2.f - 1.f; // -1 (dark) .. +1 (bright)
        tilt_high_  = powf(2.f, 1.5f * tone); // +-9 dB
        tilt_low_   = powf(2.f, -1.5f * tone);
        shape_      = c.knob[3];
        float sustain = c.knob[4];
        level_      = 4.f * c.knob[5] * c.knob[5]; // 0 .. 4 (+12 dB), noon = 1 (0 dB)

        gate_on_ = c.dip[0];
        fat_     = c.dip[1];
        dark_    = c.dip[3];

        // Extra sustain (FS 2): more compression and a longer release
        if(extra_sustain_)
            sustain = fminf(1.f, sustain + 0.35f);

        // Compressor settings
        float attack, release;
        if(mode_ == MODE_COMPRESSOR)
        {
            // Switch 1: attack. Slow attack lets the pick attack through.
            attack  = c.sw1 == kLeft ? 0.001f : (c.sw1 == kCenter ? 0.01f : 0.03f);
            release = c.sw1 == kLeft ? 0.1f : (c.sw1 == kCenter ? 0.2f : 0.4f);
            ratio_  = 2.f + 18.f * shape_;          // Shape: ratio 2:1 .. 20:1
            warmth_ = drive;                        // Drive: soft saturation
        }
        else
        {
            attack  = 0.005f;
            release = 0.15f;
            ratio_  = 1.f + 11.f * sustain;         // 1:1 (off) .. 12:1
        }
        if(extra_sustain_)
            release *= 2.f;
        comp_att_    = OnePoleCoeff(1.f / (TWOPI_F * attack), samplerate_);
        comp_rel_    = OnePoleCoeff(1.f / (TWOPI_F * release), samplerate_);
        thresh_db_   = -6.f - 36.f * sustain;       // -6 .. -42 dB
        makeup_db_   = -thresh_db_ * (1.f - 1.f / ratio_) * 0.4f;
        comp_active_ = sustain > 0.01f;

        // Drive gain and filters per mode
        static const float kMaxGainDb[] = {30.f, 40.f, 50.f, 24.f, 18.f, 40.f, 0.f};
        static const float kPostLp[]    = {5000.f, 6000.f, 7000.f, 9000.f, 9000.f, 9000.f, 18000.f};
        drive_gain_ = powf(10.f, drive * kMaxGainDb[mode_] / 20.f);
        float hp    = fat_ ? 30.f : (mode_ == MODE_OVERDRIVE ? 400.f : 120.f);
        hp_coeff_   = OnePoleCoeff(hp, samplerate_);
        if(kPostLp[mode_] != post_lp_freq_)
        {
            post_lp_freq_ = kPostLp[mode_];
            post_lp_.LowPass(post_lp_freq_, samplerate_, 0.7071f);
        }
    }

    void Process(float in, float dry, bool bypass, float& out_l, float& out_r) override
    {
        if(bypass)
        {
            out_l = dry;
            out_r = dry;
            return;
        }

        fonepole(mix_smooth_, mix_target_, 0.0005f);

        // Input level for the noise gate
        float rect = fabsf(in);
        gate_env_ += (rect > gate_env_ ? gate_att_ : gate_rel_) * (rect - gate_env_);

        float x;
        if(mode_ == MODE_COMPRESSOR)
        {
            x = Compress(in);
            // Warmth: soft saturation, level stays about the same
            x = x + warmth_ * (FastTanh(2.f * x) * 0.5f - x);
        }
        else
        {
            // High-pass: tight (less bass into the clipping) or fat (DIP 2)
            hp_lp_ += hp_coeff_ * (in - hp_lp_);
            x = Compress(in - hp_lp_) * drive_gain_;

            // 2x oversampling: linear interpolation up, low-pass, keep every second sample
            float mid = 0.5f * (prev_x_ + x);
            prev_x_   = x;
            os_lp2_.Process(os_lp1_.Process(Shape(mid)));
            x = os_lp2_.Process(os_lp1_.Process(Shape(x)));

            x = dc_block_.Process(x);
            x = post_lp_.Process(x) * kWetLevel;
        }

        // Tone: tilt EQ around 800 Hz, +-9 dB
        tone_lp_ += tone_coeff_ * (x - tone_lp_);
        float high = x - tone_lp_;
        x = tone_lp_ * tilt_low_ + high * tilt_high_;

        // Dark (DIP 4)
        if(dark_)
        {
            dark_lp_ += dark_coeff_ * (x - dark_lp_);
            x = dark_lp_;
        }

        // Noise gate (DIP 1)
        float gate_target = 1.f;
        if(gate_on_)
        {
            if(gate_open_ && gate_env_ < kGateClose)
                gate_open_ = false;
            else if(!gate_open_ && gate_env_ > kGateOpen)
                gate_open_ = true;
            gate_target = gate_open_ ? 1.f : 0.f;
        }
        gate_gain_ += (gate_target > gate_gain_ ? gate_att_ : gain_rel_) * (gate_target - gate_gain_);
        x *= gate_gain_ * level_;

        // Mix: equal power crossfade between dry and wet
        float wet = SoftClip(x);
        float m   = mix_smooth_ * HALFPI_F;
        float out = dry * cosf(m) + wet * sinf(m);
        out_l     = out;
        out_r     = out;
    }

    void Activate() override { Reset(); }

    void OnFootswitch2() override { extra_sustain_ = !extra_sustain_; }

    float Led2() const override { return extra_sustain_ ? 1.f : 0.f; }

  private:
    static constexpr float kWetLevel  = 0.25f;   // Clipped signals are much louder than the dry guitar
    static constexpr float kGateOpen  = 0.003f;  // -50 dBFS
    static constexpr float kGateClose = 0.0015f; // -56 dBFS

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

    // Hard clip with a small smooth knee: x - 4/27 x^3, flat from |x| = 1.5
    static inline float HardClip(float x)
    {
        x = fclamp(x, -1.5f, 1.5f);
        return x - 0.148148f * x * x * x;
    }

    // Feed-forward compressor with a peak detector
    float Compress(float x)
    {
        if(!comp_active_)
            return x;
        float rect = fabsf(x);
        comp_env_ += (rect > comp_env_ ? comp_att_ : comp_rel_) * (rect - comp_env_);
        float env_db  = 20.f * log10f(comp_env_ + 1e-9f);
        float over    = env_db - thresh_db_;
        float gain_db = makeup_db_ - (over > 0.f ? over * (1.f - 1.f / ratio_) : 0.f);
        return x * powf(10.f, gain_db * 0.05f);
    }

    // The nonlinearity of the drive modes (runs at 2x the sample rate)
    float Shape(float u)
    {
        switch(mode_)
        {
            case MODE_OVERDRIVE:
            {
                // Soft clipping. Shape: asymmetry (even harmonics)
                float bias = shape_ * 0.6f;
                return FastTanh(u + bias) - FastTanh(bias);
            }
            case MODE_DISTORTION:
            {
                // Hard clipping. Shape: asymmetry
                float bias = shape_ * 0.8f;
                return HardClip(u + bias) - HardClip(bias);
            }
            case MODE_FUZZ:
            {
                // Two stages. Shape: bias of the second stage, from smooth (0) to gated and sputtering (1)
                float s    = FastTanh(u);
                float bias = shape_ * 0.9f;
                return FastTanh(4.f * (s + bias)) - FastTanh(4.f * bias);
            }
            case MODE_PHASE:
            {
                // Phase distortion: the signal moves its own delay time. Shape: modulation depth
                float s = FastTanh(u);
                pd_delay_.Write(s);
                float d = kPdBase + shape_ * kPdDepth * s;
                return pd_delay_.Read(d);
            }
            case MODE_FOLD:
            {
                // Sine wavefolder. Shape: offset (asymmetric folds). Above 0.5 the fold gets too weak.
                float off = shape_ * 0.5f;
                return sinf(HALFPI_F * (u + off)) - sinf(HALFPI_F * off);
            }
            case MODE_OCTAVE:
            {
                // Octave fuzz: the rectified signal has the octave up. Shape: blend to the octave
                float s = FastTanh(u);
                float o = 2.f * fabsf(s) - 0.64f; // Rectified, about DC free
                return FastTanh(1.5f * (s + shape_ * (o - s)));
            }
            default: return u;
        }
    }

    void Reset()
    {
        hp_lp_ = tone_lp_ = dark_lp_ = 0.f;
        prev_x_ = 0.f;
        comp_env_ = gate_env_ = 0.f;
        gate_gain_ = 1.f;
        gate_open_ = true;
        os_lp1_.Reset();
        os_lp2_.Reset();
        post_lp_.Reset();
        pd_delay_.Reset();
    }

    // Phase distortion delay at 2x the sample rate: 0.5 ms base, +-0.45 ms modulation
    static constexpr float kPdBase  = 48.f;
    static constexpr float kPdDepth = 43.f;

    float samplerate_ = 48000.f;
    Mode  mode_       = MODE_OVERDRIVE;

    // Knobs and switches
    float mix_target_ = 1.f, mix_smooth_ = 1.f;
    float shape_      = 0.f;
    float level_      = 1.f;
    float drive_gain_ = 1.f;
    float warmth_     = 0.f;
    bool  gate_on_    = false;
    bool  fat_        = false;
    bool  dark_       = false;
    bool  extra_sustain_ = false;

    // Filters
    float   hp_coeff_ = 0.f, hp_lp_ = 0.f;
    float   prev_x_   = 0.f;
    Biquad  os_lp1_, os_lp2_, post_lp_;
    float   post_lp_freq_ = 0.f;
    DcBlock dc_block_;
    float   tone_coeff_ = 0.f, tone_lp_ = 0.f;
    float   tilt_low_ = 1.f, tilt_high_ = 1.f;
    float   dark_coeff_ = 0.f, dark_lp_ = 0.f;
    DelayLine<float, 256> pd_delay_;

    // Compressor
    bool  comp_active_ = false;
    float comp_env_    = 0.f;
    float comp_att_    = 0.f, comp_rel_ = 0.f;
    float thresh_db_   = 0.f, ratio_ = 1.f, makeup_db_ = 0.f;

    // Noise gate
    float gate_env_  = 0.f;
    float gate_gain_ = 1.f;
    bool  gate_open_ = true;
    float gate_att_  = 0.f, gate_rel_ = 0.f, gain_rel_ = 0.f;
};

} // namespace multi
