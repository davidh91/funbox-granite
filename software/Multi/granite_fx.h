#pragma once
#include "daisysp.h"
#include "effect.h"

//
// Granite: a granular delay. Port of software/Granite/granite.cpp as a Multi effect.
// The input is recorded continuously into a circular buffer. Short grains are read
// back from the buffer behind the record position, with pitch and position randomness
// ("spray"). Grain output feeds back into the buffer.
// Difference with the standalone Granite: the direction is fixed to forward
// (Switch 2 selects the effect in Multi).
//

namespace multi
{

using namespace daisysp;

class GraniteFx : public Effect
{
  public:
    static constexpr size_t kBufferSize = 48000 * 4; // 4 seconds at 48 kHz

    // buffer: kBufferSize floats in SDRAM
    void Init(float sample_rate, float* buffer)
    {
        samplerate_ = sample_rate;
        buffer_     = buffer;

        // Clear the record buffer (SDRAM is not cleared at startup)
        for(size_t i = 0; i < kBufferSize; i++)
            buffer_[i] = 0.f;

        for(int i = 0; i <= kWindowSize; i++)
            window_table_[i] = 0.5f - 0.5f * cosf(TWOPI_F * i / kWindowSize);

        ClearGrains();
        fb_dcblock_.Init(samplerate_);
        dark_coeff_ = 1.f - expf(-TWOPI_F * 2500.f / samplerate_); // 2.5 kHz one-pole low-pass
    }

    void SetControls(const Controls& c) override
    {
        // Switch 1: left=free pitch, center=semitones, right=octaves + shimmer
        pitch_mode_ = c.sw1 == kLeft ? PITCH_FREE : (c.sw1 == kRight ? PITCH_OCTAVE : PITCH_SEMI);

        // Switch 3: left=spray off, center=small, right=large
        if(c.sw3 == kLeft)
        {
            spray_time_   = 0.f;
            spray_jitter_ = 0.f;
        }
        else if(c.sw3 == kRight)
        {
            spray_time_   = 0.5f;
            spray_jitter_ = 0.75f;
        }
        else
        {
            spray_time_   = 0.05f;
            spray_jitter_ = 0.25f;
        }

        stereo_ = c.dip[0];
        trails_ = c.dip[1];
        dark_   = c.dip[3];

        mix_target_      = c.knob[0];                                    // 0..1
        delay_samples_   = 0.02f * powf(100.f, c.knob[1]) * samplerate_;  // 20 ms .. 2 s
        size_samples_    = 0.01f * powf(50.f, c.knob[2]) * samplerate_;   // 10 ms .. 500 ms
        density_         = powf(40.f, c.knob[3]);                        // 1 .. 40 grains per second
        semitones_       = c.knob[4] * 24.f - 12.f;                      // -12 .. +12
        if(fabsf(semitones_) < 0.5f)                                     // Small dead zone at noon
            semitones_ = 0.f;
        feedback_target_ = c.knob[5] * 0.95f;                            // 0 .. 95%

        // Keep the wet level about constant when many grains overlap
        float overlap    = density_ * size_samples_ / samplerate_;
        wet_gain_target_ = 1.f / sqrtf(fmaxf(overlap, 1.f));
        interval_        = samplerate_ / density_;

        led2_flash_ *= 0.999f; // Flash decays over about 80 ms at block size 4
    }

    void Process(float input, float dry, bool bypass, float& out_l, float& out_r) override
    {
        if(bypass && !trails_)
        {
            out_l = dry;
            out_r = dry;
            // Keep recording, so the buffer has audio when the effect turns on
            Listen(input);
            return;
        }

        fonepole(mix_smooth_, mix_target_, 0.0005f);
        fonepole(feedback_smooth_, feedback_target_, 0.0005f);
        fonepole(wet_gain_smooth_, wet_gain_target_, 0.0005f);

        // Record the input plus feedback. In bypass with trails, only the feedback is recorded.
        if(!freeze_)
        {
            float rec_in        = bypass ? 0.f : input;
            float fb            = fb_dcblock_.Process(last_wet_) * feedback_smooth_;
            buffer_[write_pos_] = SoftClip(rec_in + fb);
            write_pos_          = (write_pos_ + 1) % kBufferSize;
        }

        // Start new grains
        sched_counter_ -= 1.f;
        if(sched_counter_ <= 0.f)
        {
            StartGrain();
            float jitter = (rng_.Next() * 2.f - 1.f) * spray_jitter_;
            sched_counter_ += interval_ * (1.f + jitter);
            if(sched_counter_ < 1.f)
                sched_counter_ = 1.f;
        }

        // Play the grains
        float wet_l = 0.f, wet_r = 0.f;
        for(int g = 0; g < kMaxGrains; g++)
        {
            Grain& gr = grains_[g];
            if(!gr.active)
                continue;

            float s = ReadBuffer(gr.pos) * ReadWindow(gr.phase);
            wet_l += s * gr.gain_l;
            wet_r += s * gr.gain_r;

            gr.pos += gr.inc;
            if(gr.pos >= kBufferSize)
                gr.pos -= kBufferSize;

            gr.phase += gr.phase_inc;
            if(gr.phase >= 1.f)
                gr.active = false;
        }
        wet_l *= wet_gain_smooth_;
        wet_r *= wet_gain_smooth_;

        last_wet_ = (wet_l + wet_r) * 0.5f;

        // Makeup gain: the grain windows make the wet signal quieter than the dry signal
        wet_l = SoftClip(wet_l * kWetMakeup);
        wet_r = SoftClip(wet_r * kWetMakeup);

        // Dark wet signal (DIP 4)
        if(dark_)
        {
            dark_l_ += dark_coeff_ * (wet_l - dark_l_);
            dark_r_ += dark_coeff_ * (wet_r - dark_r_);
            wet_l = dark_l_;
            wet_r = dark_r_;
        }

        // Final mix: full dry level up to the center, full wet level from the center
        float dry_level = bypass ? 1.f : fminf(1.f, 2.f * (1.f - mix_smooth_));
        float wet_level = fminf(1.f, 2.f * mix_smooth_);

        out_l = dry * dry_level + wet_l * wet_level;
        out_r = dry * dry_level + wet_r * wet_level;
    }

    // Always listening: the buffer keeps recording while another effect is active
    void Listen(float in) override
    {
        if(freeze_)
            return;
        buffer_[write_pos_] = in;
        write_pos_          = (write_pos_ + 1) % kBufferSize;
    }

    void Deactivate() override
    {
        ClearGrains();
        freeze_   = false;
        last_wet_ = 0.f;
    }

    void OnBypass(bool bypass) override
    {
        if(bypass && !trails_) // No trails: stop the grains
            ClearGrains();
    }

    void OnFootswitch2() override { freeze_ = !freeze_; } // Freeze: stop the recording

    float Led2() const override { return freeze_ ? 1.f : led2_flash_; }

  private:
    static constexpr int   kMaxGrains = 24;
    static constexpr int   kWindowSize = 1024;
    static constexpr float kWetMakeup = 1.585f; // +4 dB

    struct Grain
    {
        bool   active;
        double pos;       // read position in the buffer (samples)
        float  inc;       // read increment per sample (pitch ratio)
        float  phase;     // window phase 0..1
        float  phase_inc; // window phase increment per sample
        float  gain_l;
        float  gain_r;
    };

    enum PitchMode { PITCH_FREE, PITCH_SEMI, PITCH_OCTAVE };

    inline float ReadBuffer(double pos) const
    {
        int32_t i0   = (int32_t)pos;
        float   frac = (float)(pos - i0);
        int32_t i1   = i0 + 1;
        if(i1 >= (int32_t)kBufferSize)
            i1 -= kBufferSize;
        return buffer_[i0] + frac * (buffer_[i1] - buffer_[i0]);
    }

    inline float ReadWindow(float phase) const
    {
        float idx  = phase * kWindowSize;
        int   i0   = (int)idx;
        float frac = idx - i0;
        return window_table_[i0] + frac * (window_table_[i0 + 1] - window_table_[i0]);
    }

    void StartGrain()
    {
        Grain* g = nullptr;
        for(int i = 0; i < kMaxGrains; i++)
        {
            if(!grains_[i].active)
            {
                g = &grains_[i];
                break;
            }
        }
        if(g == nullptr)
            return; // All grains are busy, skip this one

        // Pitch
        float semis = semitones_;
        if(pitch_mode_ == PITCH_SEMI)
        {
            semis = roundf(semis);
        }
        else if(pitch_mode_ == PITCH_OCTAVE)
        {
            semis = semis < -6.f ? -12.f : (semis > 6.f ? 12.f : 0.f);
            if(rng_.Next() < 0.3f) // Shimmer: random octave up on some grains
                semis += 12.f;
        }
        float ratio = powf(2.f, semis / 12.f);

        // Position behind the record position
        float delay = delay_samples_ + rng_.Next() * spray_time_ * samplerate_;
        // A grain with pitch up reads faster than the record position moves,
        // so it must start far enough back to not cross the record position.
        if(ratio > 1.f)
            delay = fmaxf(delay, (ratio - 1.f) * size_samples_ + 64.f);
        delay = fminf(fmaxf(delay, 64.f), kBufferSize - 64.f);

        double pos = (double)write_pos_ - delay;
        if(pos < 0.0)
            pos += kBufferSize;

        g->pos       = pos;
        g->inc       = ratio;
        g->phase     = 0.f;
        g->phase_inc = 1.f / size_samples_;

        // Stereo spread (DIP 1)
        if(stereo_)
        {
            float pan = rng_.Next() * HALFPI_F;
            g->gain_l = cosf(pan) * 1.41421356f;
            g->gain_r = sinf(pan) * 1.41421356f;
        }
        else
        {
            g->gain_l = 1.f;
            g->gain_r = 1.f;
        }

        g->active   = true;
        led2_flash_ = 1.f;
    }

    void ClearGrains()
    {
        for(int i = 0; i < kMaxGrains; i++)
            grains_[i].active = false;
    }

    float  samplerate_ = 48000.f;
    float* buffer_     = nullptr;
    size_t write_pos_  = 0;

    Grain grains_[kMaxGrains];
    float window_table_[kWindowSize + 1];

    float     sched_counter_ = 0.f;
    float     interval_      = 48000.f;
    PitchMode pitch_mode_    = PITCH_SEMI;
    float     spray_time_    = 0.f;
    float     spray_jitter_  = 0.f;

    bool stereo_ = false;
    bool trails_ = false;
    bool dark_   = false;
    bool freeze_ = false;

    // Values from the knobs
    float mix_target_      = 0.5f;
    float delay_samples_   = 0.f;
    float size_samples_    = 480.f;
    float density_         = 1.f;
    float semitones_       = 0.f;
    float feedback_target_ = 0.f;
    float wet_gain_target_ = 1.f;

    // Smoothed values
    float mix_smooth_      = 0.5f;
    float feedback_smooth_ = 0.f;
    float wet_gain_smooth_ = 1.f;

    // Feedback and tone
    float   last_wet_ = 0.f;
    DcBlock fb_dcblock_;
    float   dark_l_ = 0.f, dark_r_ = 0.f;
    float   dark_coeff_ = 0.f;

    float  led2_flash_ = 0.f;
    Random rng_{22222};
};

} // namespace multi
