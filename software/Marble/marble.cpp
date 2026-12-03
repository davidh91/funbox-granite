#include "daisy_petal.h"
#include "daisysp.h"
#include "funbox.h"
#include <cmath>

//
// Marble: a Moogerfooger-style saturator into an artificial reverb that runs
// at its own sample rate. Saturator (drive, bipolar envelope, reactive noise)
// -> reverb (Hall / Metal / Grain) at the Clock rate -> random AM / FM ->
// digital texture -> tone. FunBox v3 / Daisy Seed.
//

using namespace daisy;
using namespace daisysp;
using namespace funbox;

DaisyPetal hw;
Parameter  param1, param2, param3, param4, param5, param6, expr;

#ifdef MARBLE_LOAD_DEBUG
CpuLoadMeter cpu_load;
#endif

bool bypass = true;
bool freeze = false;

bool pswitch1[2], pswitch2[2], pswitch3[2], pdip[4];
int  switch1[2], switch2[2], switch3[2], dip[4];
Led  led1, led2;

constexpr size_t kBlockSize = 4;
float            samplerate = 48000.f;
uint32_t         sample_clock = 0;

// ================================================================ levels

constexpr float kNoiseLevel = 0.2f;
constexpr float kWetGain    = 1.0f;

// ================================================================ helpers

uint32_t rng_state = 0x2545F491u;
inline float RandU()
{
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 17;
    rng_state ^= rng_state << 5;
    return (rng_state >> 8) * (1.0f / 16777216.0f);
}
inline float RandB() { return 2.f * RandU() - 1.f; }

struct OnePoleLP
{
    float z = 0.f, a = 1.f;
    void  Set(float fc, float sr) { a = 1.f - expf(-TWOPI_F * fc / sr); }
    inline float Process(float x) { return z += a * (x - z); }
};

struct OnePoleHP
{
    float z = 0.f, x1 = 0.f, c = 1.f;
    void  Set(float fc, float sr) { c = 1.f / (1.f + TWOPI_F * fc / sr); }
    inline float Process(float x)
    {
        z  = c * (z + x - x1);
        x1 = x;
        return z;
    }
};

struct BiquadLP
{
    float b0 = 1.f, b1 = 0.f, b2 = 0.f, a1 = 0.f, a2 = 0.f, z1 = 0.f, z2 = 0.f;
    float fc_set = -1.f;

    void Set(float fc, float sr)
    {
        if(fabsf(fc - fc_set) < 0.01f * fc_set)
            return;
        fc_set   = fc;
        float w  = TWOPI_F * fc / sr;
        float cw = cosf(w), al = sinf(w) / (2.f * 0.7071f);
        float a0 = 1.f + al;
        b0       = (1.f - cw) * 0.5f / a0;
        b1       = (1.f - cw) / a0;
        b2       = b0;
        a1       = -2.f * cw / a0;
        a2       = (1.f - al) / a0;
    }
    inline float Process(float x)
    {
        float y = b0 * x + z1;
        z1      = b1 * x - a1 * y + z2;
        z2      = b2 * x - a2 * y;
        return y;
    }
};

// Smooth random value in 0..1: a new random target at random intervals.
struct RandomLfo
{
    float cur = 0.f, tgt = 0.f, ctr = 0.f;
    inline float Process(float interval, float coef)
    {
        if(--ctr <= 0.f)
        {
            tgt = RandU();
            ctr = interval * (0.5f + RandU());
        }
        return cur += coef * (tgt - cur);
    }
};

// ================================================================ saturator

struct Saturator
{
    float     env = 0.f, atk, rel;
    OnePoleHP dc_in, dc_out, presence;
    OnePoleLP post1, post2, noise_lp;
    OnePoleHP noise_hp;
    float     pk0 = 0.f, pk1 = 0.f, pk2 = 0.f;  // pink noise state
    float     gain = 1.f, gain_to = 1.f, comp = 1.f, comp_to = 1.f;

    static constexpr float kBias = 0.2f;

    void Init(float sr)
    {
        atk = 1.f - expf(-1.f / (0.004f * sr));
        rel = 1.f - expf(-1.f / (0.15f * sr));
        dc_in.Set(25.f, sr);
        dc_out.Set(20.f, sr);
        presence.Set(800.f, sr);
        post1.Set(7000.f, sr);
        post2.Set(9000.f, sr);
        noise_lp.Set(1800.f, sr);
        noise_hp.Set(2500.f, sr);
    }

    // Once per block. drive 0..1, env_amt -1..1.
    void SetBlock(float drive, float env_amt)
    {
        float e_db = 20.f * log10f(env + 1e-6f);
        float e    = fminf(fmaxf((e_db + 60.f) / 40.f, 0.f), 1.f);
        float base = drive * 36.f;
        float edb  = env_amt * 18.f * e;
        float gdb  = fminf(fmaxf(base + edb, -12.f), 48.f);
        gain_to    = powf(10.f, gdb / 20.f);
        // the envelope part is compensated less: it keeps some expansion/compression
        comp_to = powf(10.f, (-0.85f * base - 0.6f * edb) / 20.f);
    }

    // noise_mode: 0 off, 1 dark, 2 bright. frac: position in the block for gain smoothing.
    inline float Process(float x, int noise_mode, float frac)
    {
        float a = fabsf(x);
        env += (a > env ? atk : rel) * (a - env);

        x = dc_in.Process(x);
        if(noise_mode != 0)
        {
            float w = RandB();
            float n;
            if(noise_mode == 1)
            {
                pk0 = 0.99765f * pk0 + w * 0.0990460f;
                pk1 = 0.96300f * pk1 + w * 0.2965164f;
                pk2 = 0.57000f * pk2 + w * 1.0526913f;
                n   = noise_lp.Process(pk0 + pk1 + pk2 + w * 0.1848f) * 0.6f;
            }
            else
                n = noise_hp.Process(w);
            x += n * kNoiseLevel * env;
        }
        x += 0.6f * presence.Process(x);

        float g = gain + frac * (gain_to - gain);
        float c = comp + frac * (comp_to - comp);
        float y = SoftClip(x * g + kBias) - SoftClip(kBias);
        y       = post2.Process(post1.Process(y));
        return dc_out.Process(y) * c;
    }

    void EndBlock()
    {
        gain = gain_to;
        comp = comp_to;
    }
};

Saturator sat;

// ================================================================ reverb memory

constexpr float  kNominalRate = 32000.f;  // delay lengths are in samples at this rate
constexpr size_t kPool        = 120000;
float DSY_SDRAM_BSS pool[kPool];
size_t              pool_used = 0;

float* Alloc(int n)
{
    float* p = pool + pool_used;
    pool_used += n;
    return p;
}

struct Line
{
    float* buf  = nullptr;
    int    size = 0;
    int    w    = 0;

    void Init(int n)
    {
        buf  = Alloc(n);
        size = n;
        w    = 0;
    }
    inline void Write(float x)
    {
        buf[w] = x;
        if(++w >= size)
            w = 0;
    }
    // d samples ago, 1..size
    inline float Tap(int d) const
    {
        int i = w - d;
        if(i < 0)
            i += size;
        return buf[i];
    }
    inline float TapF(float d) const
    {
        int   i  = (int)d;
        float fr = d - i;
        float a  = Tap(i);
        return a + fr * (Tap(i + 1) - a);
    }
};

inline float Allpass(Line& l, float x, float g)
{
    float d = l.Tap(l.size);
    float v = x + g * d;
    l.Write(v);
    return d - g * v;
}

inline float LoopSat(float v) { return v / (1.f + 0.08f * v * v); }

// ---------------------------------------------------------------- Hall: 8-line FDN

struct Hall
{
    static constexpr int kN               = 8;
    static constexpr int kLen[kN]         = {1327, 1559, 1801, 2039, 2281, 2531, 2789, 3037};
    static constexpr int kDiff[4]         = {153, 115, 407, 298};
    static constexpr float kExc           = 16.f;
    static constexpr float kDamp          = 0.35f;

    Line  diff[4], lines[kN];
    float g[kN], damp[kN];
    float ls = 0.f, lc = 1.f, lcw, lsw;

    void Init()
    {
        for(int i = 0; i < 4; i++)
            diff[i].Init(kDiff[i]);
        for(int i = 0; i < kN; i++)
            lines[i].Init(kLen[i] + (int)(2.f * kExc) + 2);
        lcw = cosf(TWOPI_F * 0.5f / kNominalRate);
        lsw = sinf(TWOPI_F * 0.5f / kNominalRate);
        Reset();
    }
    void Reset()
    {
        for(int i = 0; i < kN; i++)
            damp[i] = 0.f;
    }
    void SetDecay(float rt)
    {
        for(int i = 0; i < kN; i++)
            g[i] = powf(10.f, -3.f * kLen[i] / (rt * kNominalRate));
    }

    inline void Process(float x, float& l, float& r)
    {
        x = Allpass(diff[0], x, 0.75f);
        x = Allpass(diff[1], x, 0.75f);
        x = Allpass(diff[2], x, 0.625f);
        x = Allpass(diff[3], x, 0.625f);

        float ns  = ls * lcw + lc * lsw;
        float nc  = lc * lcw - ls * lsw;
        float fix = 1.5f - 0.5f * (ns * ns + nc * nc);
        ls        = ns * fix;
        lc        = nc * fix;

        float o[kN], v[kN], sum = 0.f;
        for(int i = 0; i < kN; i++)
        {
            if(i == 1)
                o[i] = lines[i].TapF(kLen[i] + kExc * (1.f + ls));
            else if(i == 5)
                o[i] = lines[i].TapF(kLen[i] + kExc * (1.f + lc));
            else
                o[i] = lines[i].Tap(kLen[i]);
            damp[i] += (1.f - kDamp) * (o[i] - damp[i]);
            v[i] = damp[i] * g[i];
            sum += v[i];
        }
        sum *= 0.25f;  // Householder: v - 2/N * sum
        for(int i = 0; i < kN; i++)
            lines[i].Write(LoopSat(v[i] - sum + ((i & 1) ? -0.35f : 0.35f) * x));

        l = 0.5f * (o[0] - o[2] + o[4] - o[6]);
        r = 0.5f * (o[1] - o[3] + o[5] - o[7]);
    }
};

// ---------------------------------------------------------------- Metal: bright combs

struct Metal
{
    static constexpr int kN       = 6;
    static constexpr int kLen[kN] = {233, 311, 397, 467, 563, 641};
    Line  comb[kN], ap_l, ap_r;
    float g = 0.5f;

    void Init()
    {
        for(int i = 0; i < kN; i++)
            comb[i].Init(kLen[i]);
        ap_l.Init(113);
        ap_r.Init(137);
    }
    // edge > 0 pushes the loop gain just over 1: the saturation keeps it bounded.
    void SetDecay(float rt, float edge)
    {
        g = powf(10.f, -3.f * 437.f / (rt * kNominalRate));
        if(edge > 0.f)
            g = 1.f + 0.004f * edge;
    }
    inline void Process(float x, float& l, float& r)
    {
        float in = 0.25f * x;
        float o[kN];
        for(int i = 0; i < kN; i++)
        {
            o[i] = comb[i].Tap(kLen[i]);
            comb[i].Write(in + LoopSat(o[i] * g));
        }
        l = 0.4f * Allpass(ap_l, o[0] + o[2] + o[4], 0.6f);
        r = 0.4f * Allpass(ap_r, o[1] + o[3] + o[5], 0.6f);
    }
};

// ---------------------------------------------------------------- Grain: 4 random grains

struct Grainer
{
    static constexpr int kBuf     = 65536;
    static constexpr int kMaxLag  = 60000;
    struct Gr
    {
        bool  on = false;
        float lag, t, len;
        int   ch;
    } gr[4];

    Line  buf, ap[3];
    float countdown = 0.f, fb = 0.5f;
    int   next_ch = 0;

    void Init()
    {
        buf.Init(kBuf);
        ap[0].Init(347);
        ap[1].Init(513);
        ap[2].Init(761);
    }
    void Reset()
    {
        for(auto& g : gr)
            g.on = false;
        countdown = 0.f;
    }
    void SetDecay(float rt)
    {
        // one regeneration pass is about 30000 samples on average
        float loop = powf(10.f, -3.f * 30000.f / (rt * kNominalRate));
        fb         = fminf(loop, 0.995f);
    }
    void Spawn()
    {
        int   slot = 0;
        float best = -1.f;
        for(int i = 0; i < 4; i++)
        {
            if(!gr[i].on)
            {
                slot = i;
                break;
            }
            float p = gr[i].t / gr[i].len;
            if(p > best)
            {
                best = p;
                slot = i;
            }
        }
        Gr& g    = gr[slot];
        g.on     = true;
        g.t      = 0.f;
        g.len    = 1600.f + 4800.f * RandU();
        g.lag    = 200.f + RandU() * (kMaxLag - 200.f);
        g.ch     = next_ch;
        next_ch ^= 1;
        countdown = g.len * 0.25f * (0.6f + 0.8f * RandU());
    }
    inline void Process(float x, float& l, float& r)
    {
        if(--countdown <= 0.f)
            Spawn();
        float sl = 0.f, sr = 0.f;
        for(auto& g : gr)
        {
            if(!g.on)
                continue;
            float u = g.t / g.len;
            float v = 4.f * u * (1.f - u) * buf.TapF(g.lag);
            if(g.ch)
                sr += v;
            else
                sl += v;
            g.t += 1.f;
            if(g.t >= g.len)
                g.on = false;
        }
        float m = 0.375f * (sl + sr);
        float s = Allpass(ap[0], m, 0.55f);
        s       = Allpass(ap[1], s, 0.55f);
        s       = Allpass(ap[2], s, 0.55f);
        buf.Write(LoopSat(x + fb * s));
        l = 0.6f * sl;
        r = 0.6f * sr;
    }
};

// ---------------------------------------------------------------- post: AM / FM / texture

struct Post
{
    Line      fm_l, fm_r;
    RandomLfo am, fm;

    void Init()
    {
        fm_l.Init(1024);
        fm_r.Init(1024);
    }
    inline void Process(float& l, float& r, float am_depth, float fm_depth, bool texture)
    {
        if(fm_depth > 0.001f)
        {
            float d = 20.f + 240.f * fm_depth * fm.Process(0.8f * kNominalRate, 1.f / 8000.f);
            fm_l.Write(l);
            fm_r.Write(r);
            l = fm_l.TapF(d);
            r = fm_r.TapF(d);
        }
        if(am_depth > 0.001f)
        {
            float g = 1.f - am_depth * am.Process(kNominalRate / 6.f, 1.f / 500.f);
            l *= g;
            r *= g;
        }
        if(texture)
        {
            l = Digital(l);
            r = Digital(r);
        }
    }
    static inline float Digital(float x)
    {
        float y = 3.f * x;
        y       = y / (1.f + fabsf(y));
        return 0.5f * roundf(y * 256.f) / 256.f;
    }
};

// ---------------------------------------------------------------- engine

enum RevType { REV_METAL, REV_HALL, REV_GRAIN };

Hall    hall;
Metal   metal;
Grainer grainer;
Post    post;

RevType rev_type = REV_HALL, rev_next = REV_HALL;
size_t  clear_pos  = kPool;  // < kPool while the memory is being cleared
float   wet_fade   = 1.f;
float   rt_set     = -1.f;
float   edge_set   = -1.f;
int     type_set   = -1;

float am_depth = 0.f, fm_depth = 0.f;
bool  texture  = false;

// makeup per type: 100 % wet is about as loud as dry
constexpr float kHallGain = 1.5f, kMetalGain = 2.4f, kGrainGain = 2.0f;

inline void ProcessDomain(float x, float& l, float& r)
{
    float g;
    switch(rev_type)
    {
        case REV_HALL:
            hall.Process(x, l, r);
            g = kHallGain;
            break;
        case REV_METAL:
            metal.Process(x, l, r);
            g = kMetalGain;
            break;
        default:
            grainer.Process(x, l, r);
            g = kGrainGain;
            break;
    }
    l *= g;
    r *= g;
    post.Process(l, r, am_depth, fm_depth, texture);
}

// Clock domain: resample in, run the reverb at fc, resample out.
float    clock_hz = 32000.f, clock_target = 32000.f;
float    phase    = 0.f;
float    x_prev   = 0.f;
float    yl_prev = 0.f, yl_cur = 0.f, yr_prev = 0.f, yr_cur = 0.f;
BiquadLP aa_in, tone_l, tone_r;

// ================================================================ hum notch

struct Notch
{
    double b0, b1, b2, a1, a2, x1, x2, y1, y2;

    void Init(float freq, float sr, float q, float db)
    {
        double a  = pow(10.0, db / 40.0);
        double w  = 2.0 * M_PI * freq / sr;
        double al = sin(w) / (2.0 * q);
        double a0 = 1.0 + al / a;
        b0        = (1.0 + al * a) / a0;
        b1        = (-2.0 * cos(w)) / a0;
        b2        = (1.0 - al * a) / a0;
        a1        = b1;
        a2        = (1.0 - al / a) / a0;
        x1 = x2 = y1 = y2 = 0.0;
    }
    float Process(float in)
    {
        double y = b0 * in + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x2       = x1;
        x1       = in;
        y2       = y1;
        y1       = y;
        return (float)y;
    }
};

Notch hum_notch;
bool  use_notch = false;

// ================================================================ MIDI

constexpr uint8_t kCcKnobFirst = 20;
constexpr uint8_t kCcFreeze    = 102;
constexpr uint8_t kCcBypass    = 103;
constexpr int     kNumKnobs    = 6;
constexpr float   kKnobTake    = 0.02f;

struct MidiMsg
{
    uint8_t cc;
    uint8_t value;
};

constexpr uint32_t kMidiQSz = 128;
MidiMsg            midi_q[kMidiQSz];
volatile uint32_t  midi_head = 0;
volatile uint32_t  midi_tail = 0;

void PushMidiEvent(MidiEvent& e)
{
    if(e.type != ControlChange)
        return;
    ControlChangeEvent p = e.AsControlChange();
    if(midi_head - midi_tail >= kMidiQSz)
        return;
    midi_q[midi_head % kMidiQSz] = {p.control_number, p.value};
    asm volatile("" ::: "memory");
    midi_head = midi_head + 1;
}

bool  cc_active[kNumKnobs];
float cc_value[kNumKnobs];
float cc_knob_ref[kNumKnobs];
float knob_now[kNumKnobs];

float KnobOrCc(int i)
{
    if(cc_active[i] && fabsf(knob_now[i] - cc_knob_ref[i]) > kKnobTake)
        cc_active[i] = false;
    return cc_active[i] ? cc_value[i] : knob_now[i];
}

void HandleMidi(const MidiMsg& m)
{
    if(m.cc >= kCcKnobFirst && m.cc < kCcKnobFirst + kNumKnobs)
    {
        int i          = m.cc - kCcKnobFirst;
        cc_active[i]   = true;
        cc_value[i]    = m.value / 127.f;
        cc_knob_ref[i] = knob_now[i];
    }
    else if(m.cc == kCcFreeze)
        freeze = m.value >= 64;
    else if(m.cc == kCcBypass)
        bypass = m.value < 64;
}

// ================================================================ controls

int noise_mode = 0;
int mod_mode   = 1;  // 0 AM, 1 AM+FM, 2 FM

// Tap: toggle. Hold longer than 500 ms: momentary (toggle back on release).
struct TapHold
{
    uint32_t t_press = 0;
    void     Update(Switch& s, bool& state)
    {
        if(s.RisingEdge())
        {
            state   = !state;
            t_press = sample_clock;
        }
        if(s.FallingEdge() && sample_clock - t_press > (uint32_t)(0.5f * samplerate))
            state = !state;
    }
};

TapHold fs1_th, fs2_th;

void updateSwitch1()
{
    if(pswitch1[0])
        rev_next = REV_METAL;
    else if(pswitch1[1])
        rev_next = REV_GRAIN;
    else
        rev_next = REV_HALL;
}

void updateSwitch2()
{
    mod_mode = pswitch2[0] ? 0 : (pswitch2[1] ? 2 : 1);
}

void updateSwitch3()
{
    noise_mode = pswitch3[0] ? 1 : (pswitch3[1] ? 2 : 0);
}

void UpdateButtons()
{
    fs1_th.Update(hw.switches[Funbox::FOOTSWITCH_1], bypass);
    fs2_th.Update(hw.switches[Funbox::FOOTSWITCH_2], freeze);

    led1.Set(bypass ? 0.0f : 1.0f);
    led2.Set(freeze ? 1.0f : 0.0f);
    led1.Update();
    led2.Update();
}

void UpdateSwitches()
{
    bool c = false;
    for(int i = 0; i < 2; i++)
        if(hw.switches[switch1[i]].Pressed() != pswitch1[i])
        {
            pswitch1[i] = hw.switches[switch1[i]].Pressed();
            c           = true;
        }
    if(c) updateSwitch1();

    c = false;
    for(int i = 0; i < 2; i++)
        if(hw.switches[switch2[i]].Pressed() != pswitch2[i])
        {
            pswitch2[i] = hw.switches[switch2[i]].Pressed();
            c           = true;
        }
    if(c) updateSwitch2();

    c = false;
    for(int i = 0; i < 2; i++)
        if(hw.switches[switch3[i]].Pressed() != pswitch3[i])
        {
            pswitch3[i] = hw.switches[switch3[i]].Pressed();
            c           = true;
        }
    if(c) updateSwitch3();

    for(int i = 0; i < 4; i++)
        pdip[i] = hw.switches[dip[i]].Pressed();
}

// ================================================================ audio

float mix_target = 0.5f, mix_smooth = 0.5f;

static void AudioCallback(AudioHandle::InputBuffer  in,
                          AudioHandle::OutputBuffer out,
                          size_t                    size)
{
#ifdef MARBLE_LOAD_DEBUG
    cpu_load.OnBlockStart();
#endif

    hw.ProcessAnalogControls();
    hw.ProcessDigitalControls();

    knob_now[0] = param1.Process();
    knob_now[1] = param2.Process();
    knob_now[2] = param3.Process();
    knob_now[3] = param4.Process();
    knob_now[4] = param5.Process();
    knob_now[5] = param6.Process();
    float vexp  = expr.Process();

    while(midi_tail != midi_head)
    {
        HandleMidi(midi_q[midi_tail % kMidiQSz]);
        asm volatile("" ::: "memory");
        midi_tail = midi_tail + 1;
    }

    UpdateButtons();
    UpdateSwitches();

    mix_target    = KnobOrCc(0);
    float decay_k = KnobOrCc(1);
    float clock_k = pdip[3] ? vexp : KnobOrCc(2);
    float drive_k = KnobOrCc(3);
    float env_amt = 2.f * KnobOrCc(4) - 1.f;
    float mod_k   = KnobOrCc(5);

    bool trails = pdip[0];
    bool dark   = pdip[1];
    texture     = pdip[2];

    am_depth = mod_mode != 2 ? 0.9f * mod_k : 0.f;
    fm_depth = mod_mode != 0 ? mod_k : 0.f;

    // ---- reverb type change: clear the memory over the next blocks
    if(rev_next != rev_type && clear_pos >= kPool)
    {
        rev_type  = rev_next;
        clear_pos = 0;
        wet_fade  = 0.f;
    }
    if(clear_pos < kPool)
    {
        size_t n = kPool - clear_pos < 4096 ? kPool - clear_pos : 4096;
        for(size_t i = 0; i < n; i++)
            pool[clear_pos + i] = 0.f;
        clear_pos += n;
        if(clear_pos >= kPool)
        {
            hall.Reset();
            grainer.Reset();
            yl_prev = yl_cur = yr_prev = yr_cur = 0.f;
            type_set = -1;
        }
    }

    // ---- decay
    float rt   = freeze ? 600.f : 0.3f * powf(200.f, decay_k);
    float edge = (!freeze && decay_k > 0.97f) ? (decay_k - 0.97f) / 0.03f : 0.f;
    if(type_set != (int)rev_type || fabsf(rt - rt_set) > 0.005f * rt_set
       || fabsf(edge - edge_set) > 0.01f)
    {
        rt_set   = rt;
        edge_set = edge;
        type_set = (int)rev_type;
        switch(rev_type)
        {
            case REV_HALL: hall.SetDecay(rt); break;
            case REV_METAL: metal.SetDecay(rt, edge); break;
            default: grainer.SetDecay(rt); break;
        }
    }

    // ---- clock and filters
    clock_target = 12000.f + 36000.f * clock_k;
    if(clock_target > samplerate)
        clock_target = samplerate;
    fonepole(clock_hz, clock_target, 0.02f);
    float ratio = clock_hz / samplerate;
    aa_in.Set(0.42f * clock_hz, samplerate);
    float tone_fc = dark ? 2500.f : fminf(0.42f * clock_hz, 15000.f);
    tone_l.Set(tone_fc, samplerate);
    tone_r.Set(tone_fc, samplerate);

    sat.SetBlock(drive_k, env_amt);

    bool running = clear_pos >= kPool;

    for(size_t i = 0; i < size; i++)
    {
        float dry = in[0][i];
        float x   = use_notch ? hum_notch.Process(dry) : dry;

        float s = sat.Process(x, noise_mode, (float)i / size);

        float rev_in = (bypass ? 0.f : s);
        float xin    = aa_in.Process(rev_in);

        if(running)
        {
            float p0 = phase;
            phase += ratio;
            if(phase >= 1.f)
            {
                phase -= 1.f;
                float f  = (1.f - p0) / ratio;
                float xi = x_prev + f * (xin - x_prev);
                float l, r;
                ProcessDomain(xi, l, r);
                yl_prev = yl_cur;
                yr_prev = yr_cur;
                yl_cur  = l;
                yr_cur  = r;
            }
        }
        x_prev = xin;

        // phase = position between the last two reverb samples, in reverb periods
        float wl = tone_l.Process(yl_prev + phase * (yl_cur - yl_prev));
        float wr = tone_r.Process(yr_prev + phase * (yr_cur - yr_prev));

        if(running && wet_fade < 1.f)
            wet_fade = fminf(1.f, wet_fade + 1.f / (0.03f * samplerate));
        // soft limit: long decays and the Metal edge can build up past full scale
        wl = SoftClip(wl * wet_fade * kWetGain);
        wr = SoftClip(wr * wet_fade * kWetGain);

        fonepole(mix_smooth, mix_target, 0.0005f);
        float dry_lv = fminf(1.f, 2.f * (1.f - mix_smooth));
        float wet_lv = fminf(1.f, 2.f * mix_smooth);

        if(bypass)
        {
            float t   = trails ? wet_lv : 0.f;
            out[0][i] = dry + wl * t;
            out[1][i] = dry + wr * t;
        }
        else
        {
            out[0][i] = s * dry_lv + wl * wet_lv;
            out[1][i] = s * dry_lv + wr * wet_lv;
        }
    }

    sat.EndBlock();
    sample_clock += size;

#ifdef MARBLE_LOAD_DEBUG
    cpu_load.OnBlockEnd();
#endif
}

// ================================================================ main

int main(void)
{
    hw.Init(true);
    samplerate = hw.AudioSampleRate();
    hw.SetAudioBlockSize(kBlockSize);

    switch1[0] = Funbox::SWITCH_1_LEFT;
    switch1[1] = Funbox::SWITCH_1_RIGHT;
    switch2[0] = Funbox::SWITCH_2_LEFT;
    switch2[1] = Funbox::SWITCH_2_RIGHT;
    switch3[0] = Funbox::SWITCH_3_LEFT;
    switch3[1] = Funbox::SWITCH_3_RIGHT;
    dip[0]     = Funbox::SWITCH_DIP_1;
    dip[1]     = Funbox::SWITCH_DIP_2;
    dip[2]     = Funbox::SWITCH_DIP_3;
    dip[3]     = Funbox::SWITCH_DIP_4;

    for(int i = 0; i < 2; i++)
        pswitch1[i] = pswitch2[i] = pswitch3[i] = false;
    for(int i = 0; i < 4; i++)
        pdip[i] = false;
    updateSwitch1();
    updateSwitch2();
    updateSwitch3();
    rev_type = rev_next;

    param1.Init(hw.knob[Funbox::KNOB_1], 0.0f, 1.0f, Parameter::LINEAR);
    param2.Init(hw.knob[Funbox::KNOB_2], 0.0f, 1.0f, Parameter::LINEAR);
    param3.Init(hw.knob[Funbox::KNOB_3], 0.0f, 1.0f, Parameter::LINEAR);
    param4.Init(hw.knob[Funbox::KNOB_4], 0.0f, 1.0f, Parameter::LINEAR);
    param5.Init(hw.knob[Funbox::KNOB_5], 0.0f, 1.0f, Parameter::LINEAR);
    param6.Init(hw.knob[Funbox::KNOB_6], 0.0f, 1.0f, Parameter::LINEAR);
    expr.Init(hw.expression, 0.0f, 1.0f, Parameter::LINEAR);

    for(size_t i = 0; i < kPool; i++)
        pool[i] = 0.f;
    hall.Init();
    metal.Init();
    grainer.Init();
    post.Init();

    sat.Init(samplerate);
    hum_notch.Init(samplerate / kBlockSize, samplerate, 100.f, -40.f);
    use_notch = samplerate / kBlockSize < 0.45f * samplerate;

    led1.Init(hw.seed.GetPin(Funbox::LED_1), false);
    led2.Init(hw.seed.GetPin(Funbox::LED_2), false);
    led1.Update();
    led2.Update();

    hw.InitMidi();
    hw.midi.StartReceive();

    for(int i = 0; i < kNumKnobs; i++)
    {
        cc_active[i]   = false;
        cc_value[i]    = 0.f;
        cc_knob_ref[i] = 0.f;
        knob_now[i]    = 0.f;
    }

#ifdef MARBLE_LOAD_DEBUG
    hw.seed.StartLog(false);
    cpu_load.Init(samplerate, kBlockSize);
    uint32_t last_print = System::GetNow();
#endif

    hw.StartAdc();
    hw.StartAudio(AudioCallback);
    while(1)
    {
        hw.midi.Listen();
        while(hw.midi.HasEvents())
        {
            MidiEvent e = hw.midi.PopEvent();
            PushMidiEvent(e);
        }

#ifdef MARBLE_LOAD_DEBUG
        if(System::GetNow() - last_print >= 1000)
        {
            last_print = System::GetNow();
            hw.seed.PrintLine("CPU avg " FLT_FMT3 "  max " FLT_FMT3,
                              FLT_VAR3(cpu_load.GetAvgCpuLoad() * 100.f),
                              FLT_VAR3(cpu_load.GetMaxCpuLoad() * 100.f));
            cpu_load.Reset();
        }
#endif
    }
}
