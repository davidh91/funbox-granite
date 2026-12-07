// fbrender: run a FunBox effect library offline: WAV (or test signal) in, WAV out.
//
//   fbrender <Effect.fbfx> --out out.wav [options]
//
// Input
//   --in FILE.wav            input file (mono or stereo, PCM 16/24/32 or float)
//   --gen saw|noise|pluck|silence   test signal instead of a file (default: pluck)
//   --no-noise-floor         no -90 dBFS noise in the test signal (default: with noise,
//                            like a real input)
//   --seconds S              length (default: input length, or 4 s)
// Controls (the pedal starts with all knobs at 0 and all switches off)
//   --knob N=V               Ctrl N (1..6) = V (0..1)
//   --expression V
//   --switch N=left|center|right   3-way switch N (1..3)
//   --dip N=on|off           DIP N (1..4)
//   --tap fs1|fs2@T[:D]      press footswitch at T seconds for D seconds (default 0.05)
// MIDI
//   --bpm B                  send MIDI Start + clock (24 per quarter note) from t=0
//   --cc N=V@T               control change N value V at T seconds (channel 1)
//   --note N@T[:D]           note N at T seconds for D seconds (default 0.5, channel 1)
// Output
//   --led-log FILE.csv       LED 1 / LED 2 per block
//   --check                  exit 1 if boot fails, output has NaN/Inf, or is silent
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dlfcn.h>
#endif

#include "fb_effect_api.h"

namespace
{
struct Audio
{
    float                         rate = 48000.f;
    std::vector<std::vector<float>> ch; // 2 channels
};

uint32_t Rd32(const uint8_t* p)
{
    return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24);
}
uint16_t Rd16(const uint8_t* p)
{
    return p[0] | (p[1] << 8);
}

bool ReadWav(const std::string& path, Audio& a)
{
    FILE* f = std::fopen(path.c_str(), "rb");
    if(!f)
        return false;
    std::vector<uint8_t> d;
    uint8_t              buf[65536];
    size_t               n;
    while((n = std::fread(buf, 1, sizeof(buf), f)) > 0)
        d.insert(d.end(), buf, buf + n);
    std::fclose(f);
    if(d.size() < 12 || std::memcmp(d.data(), "RIFF", 4) || std::memcmp(d.data() + 8, "WAVE", 4))
        return false;
    int      fmt = 0, chans = 0, bits = 0;
    uint32_t rate = 0;
    size_t   pos  = 12;
    while(pos + 8 <= d.size())
    {
        uint32_t size = Rd32(&d[pos + 4]);
        const uint8_t* body = &d[pos + 8];
        if(!std::memcmp(&d[pos], "fmt ", 4))
        {
            fmt   = Rd16(body);
            chans = Rd16(body + 2);
            rate  = Rd32(body + 4);
            bits  = Rd16(body + 14);
            if(fmt == 0xFFFE && size >= 26)
                fmt = Rd16(body + 24); // WAVE_FORMAT_EXTENSIBLE sub format
        }
        else if(!std::memcmp(&d[pos], "data", 4))
        {
            if(chans <= 0)
                return false;
            size = std::min<size_t>(size, d.size() - pos - 8);
            int    bps    = bits / 8;
            size_t frames = size / (bps * chans);
            a.rate        = (float)rate;
            a.ch.assign(2, std::vector<float>(frames));
            for(size_t i = 0; i < frames; i++)
                for(int c = 0; c < 2; c++)
                {
                    const uint8_t* s = body + (i * chans + (c < chans ? c : 0)) * bps;
                    float          v = 0.f;
                    if(fmt == 3 && bits == 32)
                        std::memcpy(&v, s, 4);
                    else if(bits == 16)
                        v = (int16_t)Rd16(s) / 32768.f;
                    else if(bits == 24)
                        v = ((int32_t)((s[0] << 8) | (s[1] << 16) | ((uint32_t)s[2] << 24)) >> 8)
                            / 8388608.f;
                    else if(bits == 32)
                        v = (int32_t)Rd32(s) / 2147483648.f;
                    a.ch[c][i] = v;
                }
            return true;
        }
        pos += 8 + size + (size & 1);
    }
    return false;
}

bool WriteWav(const std::string& path, const Audio& a)
{
    FILE* f = std::fopen(path.c_str(), "wb");
    if(!f)
        return false;
    uint32_t frames = (uint32_t)a.ch[0].size();
    uint32_t data   = frames * 2 * 4;
    auto     w32    = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto     w16    = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f);
    w32(36 + data);
    std::fwrite("WAVEfmt ", 1, 8, f);
    w32(16);
    w16(3); // float
    w16(2);
    w32((uint32_t)a.rate);
    w32((uint32_t)a.rate * 8);
    w16(8);
    w16(32);
    std::fwrite("data", 1, 4, f);
    w32(data);
    for(uint32_t i = 0; i < frames; i++)
        for(int c = 0; c < 2; c++)
            std::fwrite(&a.ch[c][i], 4, 1, f);
    std::fclose(f);
    return true;
}

// Linear resampling (only used when the input file rate differs from the effect rate)
std::vector<float> Resample(const std::vector<float>& in, float from, float to)
{
    if(from == to || in.empty())
        return in;
    size_t             n = (size_t)(in.size() * (double)to / from);
    std::vector<float> out(n);
    for(size_t i = 0; i < n; i++)
    {
        double p  = i * (double)from / to;
        size_t i0 = (size_t)p;
        size_t i1 = std::min(i0 + 1, in.size() - 1);
        float  fr = (float)(p - i0);
        out[i]    = in[i0] + fr * (in[i1] - in[i0]);
    }
    return out;
}

// Test signals. noise_floor adds -90 dBFS noise, like the noise of a real input
// (some effects divide by the signal energy and give NaN on exact digital silence).
void Generate(const std::string& kind, float rate, size_t frames, bool noise_floor, Audio& a)
{
    a.rate = rate;
    a.ch.assign(2, std::vector<float>(frames, 0.f));
    uint32_t rng = 12345, rng2 = 67890;
    for(size_t i = 0; i < frames; i++)
    {
        float t = i / rate, v = 0.f;
        if(noise_floor)
        {
            rng2 ^= rng2 << 13;
            rng2 ^= rng2 >> 17;
            rng2 ^= rng2 << 5;
            v = 3.16e-5f * ((rng2 >> 8) / 8388608.f - 1.f);
        }
        if(kind == "saw")
            v += 0.3f * (2.f * std::fmod(t * 110.f, 1.f) - 1.f);
        else if(kind == "noise")
        {
            rng ^= rng << 13;
            rng ^= rng >> 17;
            rng ^= rng << 5;
            v += 0.2f * ((rng >> 8) / 8388608.f - 1.f);
        }
        else if(kind == "pluck") // A2 note every 0.5 s with a decay, like a guitar
        {
            float tn = std::fmod(t, 0.5f);
            float f0 = 110.f * (1 + (int)(t / 0.5f) % 3);
            v       += 0.5f * std::exp(-tn * 6.f)
                * (std::sin(6.2831853f * f0 * tn) + 0.3f * std::sin(6.2831853f * 2 * f0 * tn));
        }
        a.ch[0][i] = a.ch[1][i] = v;
    }
}

struct Tap
{
    int   sw;
    float at, len;
};
struct Cc
{
    int   num, val;
    float at;
};
struct Note
{
    int   num;
    float at, len;
    int   state = 0; // 0 waiting, 1 on, 2 done
};

bool StartsWith(const std::string& s, const char* p)
{
    return s.rfind(p, 0) == 0;
}

int Fail(const char* msg)
{
    std::fprintf(stderr, "fbrender: %s\n", msg);
    return 2;
}
} // namespace

int main(int argc, char** argv)
{
    if(argc < 2)
    {
        std::fprintf(stderr, "usage: fbrender <Effect.fbfx> --out out.wav [options]\n");
        return 2;
    }
    std::string lib_path = argv[1], in_path, out_path, gen = "pluck", led_log;
    float       seconds = -1.f, bpm = 0.f, expression = -1.f;
    bool        check = false;
    float       knobs[6] = {0, 0, 0, 0, 0, 0};
    bool        knob_set[6] = {};
    int         sw3[3]      = {1, 1, 1}; // 0 left, 1 center, 2 right
    bool        dip[4]      = {};
    std::vector<Tap> taps;
    std::vector<Cc>  ccs;
    std::vector<Note> notes;
    bool             noise_floor = true;

    for(int i = 2; i < argc; i++)
    {
        std::string a = argv[i];
        auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
        if(a == "--in")
            in_path = next();
        else if(a == "--out")
            out_path = next();
        else if(a == "--gen")
            gen = next();
        else if(a == "--seconds")
            seconds = std::stof(next());
        else if(a == "--bpm")
            bpm = std::stof(next());
        else if(a == "--expression")
            expression = std::stof(next());
        else if(a == "--no-noise-floor")
            noise_floor = false;
        else if(a == "--note")
        {
            std::string v = next(); // 45@0.2:1.0
            Note        nt;
            size_t      at = v.find('@'), colon = v.find(':');
            nt.num         = std::stoi(v.substr(0, at));
            nt.at          = std::stof(v.substr(at + 1, colon == std::string::npos ? std::string::npos : colon - at - 1));
            nt.len         = colon == std::string::npos ? 0.5f : std::stof(v.substr(colon + 1));
            notes.push_back(nt);
        }
        else if(a == "--check")
            check = true;
        else if(a == "--led-log")
            led_log = next();
        else if(a == "--knob")
        {
            std::string v = next();
            int         n = std::stoi(v.substr(0, v.find('='))) - 1;
            if(n < 0 || n > 5)
                return Fail("--knob N must be 1..6");
            knobs[n]    = std::stof(v.substr(v.find('=') + 1));
            knob_set[n] = true;
        }
        else if(a == "--switch")
        {
            std::string v   = next();
            int         n   = std::stoi(v.substr(0, v.find('='))) - 1;
            std::string pos = v.substr(v.find('=') + 1);
            if(n < 0 || n > 2)
                return Fail("--switch N must be 1..3");
            sw3[n] = pos == "left" ? 0 : (pos == "right" ? 2 : 1);
        }
        else if(a == "--dip")
        {
            std::string v = next();
            int         n = std::stoi(v.substr(0, v.find('='))) - 1;
            if(n < 0 || n > 3)
                return Fail("--dip N must be 1..4");
            dip[n] = v.substr(v.find('=') + 1) == "on";
        }
        else if(a == "--tap")
        {
            std::string v  = next(); // fs1@0.1:0.05
            Tap         t  = {StartsWith(v, "fs2") ? 1 : 0, 0.f, 0.05f};
            size_t      at = v.find('@'), colon = v.find(':');
            t.at           = std::stof(v.substr(at + 1, colon == std::string::npos ? std::string::npos : colon - at - 1));
            if(colon != std::string::npos)
                t.len = std::stof(v.substr(colon + 1));
            taps.push_back(t);
        }
        else if(a == "--cc")
        {
            std::string v = next(); // 20=127@1.5
            Cc          c;
            c.num = std::stoi(v.substr(0, v.find('=')));
            c.val = std::stoi(v.substr(v.find('=') + 1, v.find('@') - v.find('=') - 1));
            c.at  = std::stof(v.substr(v.find('@') + 1));
            ccs.push_back(c);
        }
        else
            return Fail(("unknown option " + a).c_str());
    }
    if(out_path.empty())
        return Fail("--out is required");

    // Load the effect library
#if defined(_WIN32)
    HMODULE lib = LoadLibraryA(lib_path.c_str());
    if(!lib)
        return Fail("cannot load the effect library");
    auto get_api = (FbGetEffectApiFn)GetProcAddress(lib, "fb_effect_api");
#else
    void* lib = dlopen(lib_path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if(!lib)
        return Fail(dlerror());
    auto get_api = (FbGetEffectApiFn)dlsym(lib, "fb_effect_api");
#endif
    if(!get_api)
        return Fail("no fb_effect_api in the library");
    const FbEffectApi* fx = get_api();
    if(fx->version != FB_EFFECT_API_VERSION)
        return Fail("wrong effect API version");

    auto drain_log = [&]() {
        char buf[4096];
        int  n;
        while((n = fx->read_log(buf, sizeof(buf))) > 0)
            std::fwrite(buf, 1, n, stderr);
    };

    // Power-on state of the controls
    for(int k = 0; k < 6; k++)
        fx->set_knob(k, knobs[k]);
    if(expression >= 0.f)
        fx->set_expression(expression);
    for(int s = 0; s < 3; s++)
    {
        fx->set_switch(FB_SWITCH_1_LEFT + 2 * s, sw3[s] == 0);
        fx->set_switch(FB_SWITCH_1_RIGHT + 2 * s, sw3[s] == 2);
    }
    for(int d = 0; d < 4; d++)
        fx->set_switch(FB_DIP_1 + d, dip[d]);

    int boot = fx->boot();
    drain_log();
    if(boot != FB_BOOT_OK)
    {
        std::fprintf(stderr, "fbrender: boot failed (%d)\n", boot);
        return check ? 1 : 2;
    }
    float rate  = fx->sample_rate();
    int   block = fx->block_size();
    std::fprintf(stderr, "fbrender: %s  %.0f Hz  block %d\n", lib_path.c_str(), rate, block);

    // Input
    Audio in;
    if(!in_path.empty())
    {
        if(!ReadWav(in_path, in))
            return Fail("cannot read the input WAV");
        for(auto& c : in.ch)
            c = Resample(c, in.rate, rate);
        in.rate = rate;
        if(seconds > 0)
            for(auto& c : in.ch)
                c.resize((size_t)(seconds * rate), 0.f);
    }
    else
        Generate(gen, rate, (size_t)((seconds > 0 ? seconds : 4.f) * rate), noise_floor, in);

    size_t frames = in.ch[0].size() / block * block;
    Audio  out;
    out.rate = rate;
    out.ch.assign(2, std::vector<float>(frames, 0.f));

    FILE* leds = led_log.empty() ? nullptr : std::fopen(led_log.c_str(), "w");
    if(leds)
        std::fprintf(leds, "sample,led1,led2\n");

    double tick_interval = bpm > 0 ? rate * 60.0 / bpm / 24.0 : 0.0;
    double next_tick     = 0.0;
    bool   started       = false;
    size_t cc_done       = 0;
    std::vector<bool> tap_down(taps.size(), false), tap_done(taps.size(), false);

    for(size_t pos = 0; pos < frames; pos += block)
    {
        double t = pos / (double)rate;
        // Footswitch taps
        for(size_t i = 0; i < taps.size(); i++)
        {
            if(!tap_down[i] && !tap_done[i] && t >= taps[i].at)
            {
                fx->set_switch(FB_FOOTSWITCH_1 + taps[i].sw, 1);
                tap_down[i] = true;
            }
            else if(tap_down[i] && t >= taps[i].at + taps[i].len)
            {
                fx->set_switch(FB_FOOTSWITCH_1 + taps[i].sw, 0);
                tap_down[i] = false;
                tap_done[i] = true;
            }
        }
        // MIDI for this block
        std::vector<uint8_t> midi;
        if(bpm > 0)
        {
            if(!started)
            {
                midi.push_back(0xFA);
                started = true;
            }
            while(next_tick < pos + block)
            {
                midi.push_back(0xF8);
                next_tick += tick_interval;
            }
        }
        for(auto& c : ccs)
            if(c.at >= 0 && t >= c.at)
            {
                midi.push_back(0xB0);
                midi.push_back((uint8_t)c.num);
                midi.push_back((uint8_t)c.val);
                c.at = -1.f;
                cc_done++;
            }
        for(auto& nt : notes)
        {
            if(nt.state == 0 && t >= nt.at)
            {
                uint8_t on[3] = {0x90, (uint8_t)nt.num, 100};
                midi.insert(midi.end(), on, on + 3);
                nt.state = 1;
            }
            else if(nt.state == 1 && t >= nt.at + nt.len)
            {
                uint8_t off[3] = {0x80, (uint8_t)nt.num, 0};
                midi.insert(midi.end(), off, off + 3);
                nt.state = 2;
            }
        }
        if(!midi.empty())
            fx->push_midi(midi.data(), (int)midi.size());

        fx->process_block(&in.ch[0][pos], &in.ch[1][pos], &out.ch[0][pos], &out.ch[1][pos]);
        if(leds)
            std::fprintf(leds, "%zu,%.4f,%.4f\n", pos, fx->get_led(0), fx->get_led(1));
        if(fx->reset_requested())
        {
            std::fprintf(stderr, "fbrender: the effect asked for a reset at %.2f s\n", t);
            break;
        }
        if((pos / block) % 256 == 0)
            drain_log();
    }
    if(leds)
        std::fclose(leds);

    int stopped = fx->shutdown();
    drain_log();
    if(!WriteWav(out_path, out))
        return Fail("cannot write the output WAV");

    // Statistics
    double sum = 0, peak = 0;
    size_t bad = 0;
    for(auto& c : out.ch)
        for(float v : c)
        {
            if(!std::isfinite(v))
            {
                bad++;
                continue;
            }
            sum += (double)v * v;
            peak = std::fmax(peak, std::fabs(v));
        }
    double rms = std::sqrt(sum / std::max<size_t>(1, 2 * frames));
    std::fprintf(stderr,
                 "fbrender: %.2f s  peak %.4f  rms %.5f  non-finite %zu  stopped %d\n",
                 frames / (double)rate,
                 peak,
                 rms,
                 bad,
                 stopped);

#if !defined(_WIN32)
    if(stopped)
        dlclose(lib);
#endif
    if(check && (bad > 0 || rms < 1e-6))
    {
        std::fprintf(stderr, "fbrender: CHECK FAILED\n");
        return 1;
    }
    return 0;
}
