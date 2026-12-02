#include "EffectInstance.h"

EffectInstance::~EffectInstance()
{
    bool can_unload = true;
    if(api_ != nullptr && booted_)
        can_unload = api_->shutdown() != 0;
    if(!can_unload)
        lib_.release(); // The firmware thread still runs code in the library: keep it loaded
    else
        lib_.reset();
    temp_copy_.deleteFile();
}

juce::String EffectInstance::load(const juce::File& library, const ControlState& controls)
{
    if(!library.existsAsFile())
        return "Effect library not found: " + library.getFullPathName();
    name_ = library.getFileNameWithoutExtension();

    // Every instance gets its own copy: own globals, and the build can overwrite the original
    temp_copy_ = juce::File::getSpecialLocation(juce::File::tempDirectory)
                     .getChildFile("FunBoxEmulator")
                     .getNonexistentChildFile(name_, library.getFileExtension(), false);
    temp_copy_.getParentDirectory().createDirectory();
    if(!library.copyFileTo(temp_copy_))
        return "Cannot copy " + library.getFullPathName();

    lib_ = std::make_unique<juce::DynamicLibrary>();
    if(!lib_->open(temp_copy_.getFullPathName()))
        return "Cannot load " + library.getFileName();
    auto get_api = (FbGetEffectApiFn)lib_->getFunction("fb_effect_api");
    if(get_api == nullptr)
        return library.getFileName() + " is not a FunBox effect library";
    api_ = get_api();
    if(api_->version != FB_EFFECT_API_VERSION)
        return library.getFileName() + ": wrong API version (rebuild the effects)";

    setControls(controls);
    int result = api_->boot();
    booted_    = true;
    if(result == FB_BOOT_NO_AUDIO)
        return name_ + ": main() did not start the audio";
    if(result == FB_BOOT_MAIN_RETURNED)
        return name_ + ": main() returned before StartAudio()";

    effect_rate_ = api_->sample_rate();
    block_       = juce::jmax(1, api_->block_size());
    return {};
}

int EffectInstance::latencySamples(double host_rate) const
{
    return (int)std::ceil(block_ * host_rate / effect_rate_) + (same_rate_ ? 0 : 32);
}

void EffectInstance::prepare(double host_rate, int max_block)
{
    host_rate_ = host_rate;
    same_rate_ = std::abs(host_rate - effect_rate_) < 0.5;
    for(auto* v : {&blk_in_l_, &blk_in_r_, &blk_out_l_, &blk_out_r_})
        v->assign(block_, 0.f);
    for(auto* v : {&in_q_l_, &in_q_r_, &eff_in_l_, &eff_in_r_, &eff_out_l_, &eff_out_r_})
    {
        v->clear();
        v->reserve(65536);
    }
    tmp_l_.assign(max_block * 8 + 1024, 0.f);
    tmp_r_.assign(max_block * 8 + 1024, 0.f);
    up_l_.reset();
    up_r_.reset();
    down_l_.reset();
    down_r_.reset();

    // Latency: one effect block of output is ready before the first read
    int prefill = block_ + (same_rate_ ? 0 : 64);
    eff_out_l_.assign(prefill, 0.f);
    eff_out_r_.assign(prefill, 0.f);
}

void EffectInstance::setControls(const ControlState& c)
{
    if(api_ == nullptr)
        return;
    for(int k = 0; k < 6; k++)
        api_->set_knob(k, c.knobs[k]);
    api_->set_expression(c.expression);
    for(int s = 0; s < FB_NUM_SWITCHES; s++)
        api_->set_switch(s, c.switches[s] ? 1 : 0);
}

void EffectInstance::addMidi(const uint8_t* bytes, int len)
{
    midi_.insert(midi_.end(), bytes, bytes + len);
}

void EffectInstance::setClock(bool running, double bpm, bool start, double ppq)
{
    if(running && (!clock_running_ || start))
    {
        // Align the tick phase to the host position, and send MIDI Start
        uint8_t start_msg = 0xFA;
        midi_.push_back(start_msg);
        clock_phase_ = ppq >= 0.0 ? ppq * 24.0 : 0.0;
        // A tick exactly at the start position must be sent in the first block:
        // move the phase just before it. Between two ticks, the next tick comes
        // at the next whole tick position.
        clock_phase_ -= 1e-9;
    }
    clock_running_           = running;
    clock_ticks_per_sample_ = bpm / 60.0 * 24.0 / effect_rate_;
}

void EffectInstance::runBlock()
{
    // Clock ticks that fall in this block
    if(clock_running_)
    {
        double next = clock_phase_ + clock_ticks_per_sample_ * block_;
        auto   n    = (int64_t)std::floor(next) - (int64_t)std::floor(clock_phase_);
        for(int64_t i = 0; i < n; i++)
            midi_.push_back(0xF8);
        clock_phase_ = next;
    }
    if(!midi_.empty())
    {
        api_->push_midi(midi_.data(), (int)midi_.size());
        midi_.clear();
    }

    api_->process_block(blk_in_l_.data(), blk_in_r_.data(), blk_out_l_.data(), blk_out_r_.data());
    if(api_->reset_requested())
        reset_ = true;
    leds_[0] = api_->get_led(0);
    leds_[1] = api_->get_led(1);
}

static void popFront(std::vector<float>& v, size_t n)
{
    n = std::min(n, v.size());
    v.erase(v.begin(), v.begin() + (long)n);
}

void EffectInstance::process(const float* in_l,
                             const float* in_r,
                             float*       out_l,
                             float*       out_r,
                             int          n)
{
    if(api_ == nullptr)
    {
        std::copy(in_l, in_l + n, out_l);
        std::copy(in_r, in_r + n, out_r);
        return;
    }

    // 1. Input to the effect rate
    if(same_rate_)
    {
        eff_in_l_.insert(eff_in_l_.end(), in_l, in_l + n);
        eff_in_r_.insert(eff_in_r_.end(), in_r, in_r + n);
    }
    else
    {
        in_q_l_.insert(in_q_l_.end(), in_l, in_l + n);
        in_q_r_.insert(in_q_r_.end(), in_r, in_r + n);
        double ratio = host_rate_ / effect_rate_; // input samples per output sample
        int    avail = (int)in_q_l_.size();
        int    out_n = (int)std::floor((avail - 8) / ratio);
        if(out_n > 0)
        {
            out_n    = std::min(out_n, (int)tmp_l_.size());
            int used = up_l_.process(ratio, in_q_l_.data(), tmp_l_.data(), out_n);
            up_r_.process(ratio, in_q_r_.data(), tmp_r_.data(), out_n);
            eff_in_l_.insert(eff_in_l_.end(), tmp_l_.begin(), tmp_l_.begin() + out_n);
            eff_in_r_.insert(eff_in_r_.end(), tmp_r_.begin(), tmp_r_.begin() + out_n);
            popFront(in_q_l_, used);
            popFront(in_q_r_, used);
        }
    }

    // 2. Whole effect blocks
    while((int)eff_in_l_.size() >= block_)
    {
        std::copy(eff_in_l_.begin(), eff_in_l_.begin() + block_, blk_in_l_.begin());
        std::copy(eff_in_r_.begin(), eff_in_r_.begin() + block_, blk_in_r_.begin());
        popFront(eff_in_l_, block_);
        popFront(eff_in_r_, block_);
        runBlock();
        eff_out_l_.insert(eff_out_l_.end(), blk_out_l_.begin(), blk_out_l_.end());
        eff_out_r_.insert(eff_out_r_.end(), blk_out_r_.begin(), blk_out_r_.end());
    }

    // 3. Output to the host rate
    if(same_rate_)
    {
        int have = std::min(n, (int)eff_out_l_.size());
        std::copy(eff_out_l_.begin(), eff_out_l_.begin() + have, out_l);
        std::copy(eff_out_r_.begin(), eff_out_r_.begin() + have, out_r);
        std::fill(out_l + have, out_l + n, 0.f);
        std::fill(out_r + have, out_r + n, 0.f);
        popFront(eff_out_l_, have);
        popFront(eff_out_r_, have);
    }
    else
    {
        double ratio = effect_rate_ / host_rate_;
        int    need  = (int)std::ceil(n * ratio) + 8;
        if((int)eff_out_l_.size() >= need)
        {
            int used = down_l_.process(ratio, eff_out_l_.data(), out_l, n);
            down_r_.process(ratio, eff_out_r_.data(), out_r, n);
            popFront(eff_out_l_, used);
            popFront(eff_out_r_, used);
        }
        else
        {
            std::fill(out_l, out_l + n, 0.f);
            std::fill(out_r, out_r + n, 0.f);
        }
    }
}

juce::String EffectInstance::readLog()
{
    if(api_ == nullptr)
        return {};
    juce::String text;
    char         buf[2048];
    int          got;
    while((got = api_->read_log(buf, sizeof(buf))) > 0)
        text += juce::String::fromUTF8(buf, got);
    return text;
}
