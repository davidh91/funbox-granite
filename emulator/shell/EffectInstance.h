// One loaded effect library (.fbfx): loading, boot, audio processing at the effect's
// own rate and block size, MIDI and clock delivery, LED read-back.
#pragma once

#include <JuceHeader.h>
#include <atomic>
#include <memory>
#include <vector>

#include "fb_effect_api.h"

struct ControlState
{
    float knobs[6]   = {0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f};
    float expression = 0.f;
    bool  switches[FB_NUM_SWITCHES] = {};
};

class EffectInstance
{
  public:
    ~EffectInstance();

    // Copy the library to a temp file, load it, apply the controls, boot it.
    // Returns an empty string on success, else an error message.
    juce::String load(const juce::File& library, const ControlState& controls);

    const juce::String& name() const { return name_; }
    float effectRate() const { return effect_rate_; }
    int   blockSize() const { return block_; }
    int   latencySamples(double host_rate) const;

    // Audio thread
    void prepare(double host_rate, int max_block);
    void setControls(const ControlState& c);
    void addMidi(const uint8_t* bytes, int len);
    void setClock(bool running, double bpm, bool start, double ppq);
    void process(const float* in_l, const float* in_r, float* out_l, float* out_r, int n);

    float led(int i) const { return leds_[i].load(); }
    bool  resetRequested() const { return reset_.load(); }

    // Any thread: console text of the effect
    juce::String readLog();

  private:
    void runBlock();

    std::unique_ptr<juce::DynamicLibrary> lib_;
    const FbEffectApi*                    api_ = nullptr;
    juce::File                            temp_copy_;
    juce::String                          name_;
    float                                 effect_rate_ = 48000.f;
    int                                   block_       = 48;
    double                                host_rate_   = 48000.0;
    bool                                  same_rate_   = true;

    // Effect-rate block buffers
    std::vector<float> blk_in_l_, blk_in_r_, blk_out_l_, blk_out_r_;

    // Host -> effect rate (input), effect -> host rate (output)
    juce::WindowedSincInterpolator up_l_, up_r_, down_l_, down_r_;
    std::vector<float> in_q_l_, in_q_r_;   // input at host rate, waiting for resampling
    std::vector<float> eff_in_l_, eff_in_r_; // input at effect rate, waiting for a block
    std::vector<float> eff_out_l_, eff_out_r_; // output at effect rate
    std::vector<float> tmp_l_, tmp_r_;

    // MIDI waiting for the next block, clock state
    std::vector<uint8_t> midi_;
    bool                 clock_running_ = false;
    double               clock_phase_   = 0.0; // MIDI clock ticks (24 per quarter)
    double               clock_ticks_per_sample_ = 0.0;

    std::atomic<float> leds_[2]{{0.f}, {0.f}};
    std::atomic<bool>  reset_{false};
    bool               booted_ = false;
};
