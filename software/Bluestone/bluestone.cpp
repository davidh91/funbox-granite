#include "daisy_petal.h"
#include "daisysp.h"
#include "funbox.h"
#include <cmath>

//
// Bluestone: crystal echoes through an animated resonant filter bank.
// Chain (wet only): pitch-shifting splice delay -> 8-band sequenced
// filters -> drive -> plate. FunBox v3 / Daisy Seed.
//

using namespace daisy;
using namespace daisysp;
using namespace funbox;

DaisyPetal hw;
Parameter  param1, param2, param3, param4, param5, param6;

#ifdef BLUESTONE_LOAD_DEBUG
CpuLoadMeter cpu_load;
#endif

bool bypass = true;

bool pswitch1[2], pswitch2[2], pswitch3[2], pdip[4];
int  switch1[2], switch2[2], switch3[2], dip[4];
Led  led1, led2;

constexpr size_t kBlockSize = 4;
float            samplerate = 48000.f;

// ================================================================ levels

constexpr float kDryLeak     = 0.f;  // dry part that goes into the filters with crystals on
constexpr float kCrystalGain = 0.5f;
constexpr float kMurfDrive   = 1.4f;
constexpr float kMurfGain  = 12.f;
constexpr float kOutGain   = 1.0f;

// ================================================================ tempo

constexpr int kTicksPerBeat = 24;
constexpr int kRing         = kTicksPerBeat + 1;

double   beat_pos     = 0.0;
float    tap_spb      = 24000.f;
float    clock_spb    = 24000.f;
uint32_t sample_clock = 0;
bool     sync_enabled = true;
uint32_t tick_times[kRing];
int      tick_count = 0;
uint32_t clk_ticks  = 0;
bool     grid_reset = false;

uint32_t last_tap = 0;
bool     have_tap = false;
float    tap_hist[3];
int      tap_n = 0;

float beat_led   = 0.f;
long  last_beat  = -1;

bool ClockLocked()
{
    return sync_enabled && tick_count >= 7
           && (sample_clock - tick_times[(tick_count - 1) % kRing])
                  < (uint32_t)(0.5f * samplerate);
}

void OnClockTick()
{
    if(tick_count > 0
       && sample_clock - tick_times[(tick_count - 1) % kRing]
              >= (uint32_t)(0.5f * samplerate))
        tick_count = 0;

    tick_times[tick_count % kRing] = sample_clock;
    tick_count++;
    if(tick_count >= 2 * kRing)
        tick_count -= kRing;

    int intervals = tick_count - 1 < kTicksPerBeat ? tick_count - 1 : kTicksPerBeat;
    if(intervals >= 1)
    {
        uint32_t newest = tick_times[(tick_count - 1) % kRing];
        uint32_t oldest = tick_times[(tick_count - 1 - intervals) % kRing];
        clock_spb       = (float)(newest - oldest) * kTicksPerBeat / intervals;
    }
    clk_ticks++;
}

void OnClockStart()
{
    clk_ticks  = 0;
    beat_pos   = 0.0;
    grid_reset = true;
}

void OnTap()
{
    uint32_t now = sample_clock;
    float    dt  = (float)(now - last_tap);
    if(have_tap && dt > 0.15f * samplerate && dt < 2.f * samplerate)
    {
        tap_hist[tap_n % 3] = dt;
        tap_n++;
        int   n   = tap_n < 3 ? tap_n : 3;
        float sum = 0.f;
        for(int i = 0; i < n; i++)
            sum += tap_hist[i];
        tap_spb = sum / n;
    }
    else
        tap_n = 0;
    last_tap = now;
    have_tap = true;
    beat_pos = std::floor(beat_pos) + 1.0;
}

// ================================================================ crystals

constexpr size_t kCBufSize = 48000 * 10;
float DSY_SDRAM_BSS cbuf[kCBufSize];
size_t              cw = 0;

struct Grain
{
    bool  active;
    float t, len, xf, d, rate;
    bool  rev;
};

Grain grains[2];

constexpr int   kNumSplice = 7;
constexpr float kSpliceBeats[kNumSplice] = {0.125f, 0.25f, 0.5f, 1.f, 1.5f, 2.f, 4.f};
constexpr int   kNumDelay = 7;
constexpr float kDelayBeats[kNumDelay] = {0.125f, 0.25f, 0.375f, 0.5f, 0.75f, 1.f, 2.f};

int   splice_zone = -1, delay_zone = -1;
float splice_beats = 1.f, delay_beats = 0.5f;
long  last_grain   = -1;

float oct_ratio = 0.f;  // 0 = crystals off
float recycle   = 0.f;
float fb_hp = 0.f, fb_hp_x = 0.f, fb_lp = 0.f;
float fb_hp_c, fb_lp_c, fb_hp_c2;
float murf_hp = 0.f, murf_hp_x = 0.f;
float crystal_prev = 0.f;
float leak_smooth  = 1.f;

inline float ReadLag(float lag)
{
    float  maxlag = (float)(kCBufSize - 2);
    if(lag > maxlag) lag = maxlag;
    if(lag < 1.f) lag = 1.f;
    size_t li = (size_t)lag;
    float  fr = lag - li;
    size_t i0 = (cw + kCBufSize - li) % kCBufSize;
    size_t i1 = (i0 + kCBufSize - 1) % kCBufSize;
    return cbuf[i0] + fr * (cbuf[i1] - cbuf[i0]);
}

inline float Smooth(float u) { return u * u * (3.f - 2.f * u); }

void StartGrain(float spb)
{
    float S = splice_beats * spb;
    float D = delay_beats * spb;
    if(S > 2.5f * samplerate) S = 2.5f * samplerate;
    if(D > 2.0f * samplerate) D = 2.0f * samplerate;
    if(S < 0.02f * samplerate) S = 0.02f * samplerate;

    float X = 0.010f * samplerate;
    if(X > 0.25f * S) X = 0.25f * S;
    if(X > 0.4f * D) X = 0.4f * D;

    Grain* g = &grains[0];
    if(g->active)
    {
        g = &grains[1];
        if(g->active)
        {
            float r0 = grains[0].len + grains[0].xf - grains[0].t;
            float r1 = grains[1].len + grains[1].xf - grains[1].t;
            g        = r0 < r1 ? &grains[0] : &grains[1];
        }
    }
    g->active = true;
    g->t      = 0.f;
    g->len    = S;
    g->xf     = X;
    g->d      = D;
    g->rate   = oct_ratio;
    g->rev    = pdip[1];
}

inline float GrainLag(const Grain& g)
{
    if(g.rev)
        return g.d + (1.f + g.rate) * g.t;
    if(g.rate > 1.f)
        return g.d + (g.rate - 1.f) * (g.len - g.t);
    return g.d + (1.f - g.rate) * g.t;
}

inline float ProcessGrains()
{
    float out = 0.f;
    for(int h = 0; h < 2; h++)
    {
        Grain& g = grains[h];
        if(!g.active)
            continue;
        float w;
        if(g.t < g.xf)
            w = Smooth(g.t / g.xf);
        else if(g.t > g.len)
            w = 1.f - Smooth((g.t - g.len) / g.xf);
        else
            w = 1.f;
        out += w * ReadLag(GrainLag(g));
        g.t += 1.f;
        if(g.t >= g.len + g.xf)
            g.active = false;
    }
    return out;
}

// ================================================================ filter bank

struct BandSvf
{
    float ic1 = 0.f, ic2 = 0.f, a1, a2, a3, k;

    void Set(float f, float q, float sr)
    {
        float g = tanf(PI_F * f / sr);
        k       = 1.f / q;
        a1      = 1.f / (1.f + g * (g + k));
        a2      = g * a1;
        a3      = g * a2;
    }

    inline void Process(float x, float& lp, float& bp)
    {
        float v3 = x - ic2;
        float v1 = a1 * ic1 + a2 * v3;
        float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1      = 2.f * v1 - ic1;
        ic2      = 2.f * v2 - ic2;
        lp       = v2;
        bp       = v1;
    }
};

constexpr int   kBands = 8;
constexpr float kBassHz[kBands] = {110.f, 160.f, 240.f, 350.f, 525.f, 775.f, 1200.f, 1800.f};
constexpr float kMidsHz[kBands] = {200.f, 300.f, 450.f, 675.f, 1000.f, 1500.f, 2200.f, 3400.f};
constexpr float kBandLevel[kBands] = {0.82f, 0.82f, 0.5f, 0.46f, 0.82f, 0.82f, 0.73f, 0.57f};
constexpr float kBandQ = 5.f;

BandSvf bands[kBands];
bool mids_set = false;

void SetBands()
{
    const float* hz = mids_set ? kMidsHz : kBassHz;
    for(int b = 0; b < kBands; b++)
        bands[b].Set(hz[b], b == 0 ? 0.9f : kBandQ, samplerate);
}

// ---------------------------------------------------------------- patterns
// Bit s of on[b] = band b triggers on step s of its own loop of len[b] steps.

// Patterns from the MF-105M MuRF, BASS voicing. Band 0 = 110 Hz ... band 7 = 1.8 kHz.

struct Pattern
{
    uint8_t  len[kBands];
    uint32_t on[kBands];
};

#define B(s) (1u << ((s) - 1))
constexpr uint32_t kOdd = 0x55555555u;

// Pattern 10, "Folded Rhythmicon": each band loops with its own length
constexpr Pattern kFoldedRhythmicon = {
    {4, 5, 6, 7, 8, 3, 2, 1},
    {B(1), B(1), B(1), B(1), B(1), B(1), B(1), B(1)}};

// Pattern 11, "Breakbeat"
constexpr uint32_t kBbLow = B(1) | B(4) | B(7) | B(11) | B(14) | B(16) | B(17) | B(20)
                            | B(27) | B(28) | B(31);
constexpr uint32_t kBbMid = B(5) | B(8) | B(10) | B(13) | B(21) | B(24) | B(26) | B(29)
                            | B(31) | B(32);
constexpr Pattern kBreakbeat = {
    {32, 32, 32, 32, 32, 32, 32, 32},
    {kBbLow,
     kBbLow,
     kBbMid,
     kBbMid,
     kBbMid | B(12),
     B(1) | B(4) | B(5) | B(8) | B(10) | B(12) | B(13) | B(16) | B(17) | B(20) | B(21)
         | B(24) | B(25) | B(28) | B(29) | B(32),
     kOdd,
     B(1) | B(5) | B(7) | B(9) | B(13) | B(15) | B(17) | B(19) | B(21) | B(25) | B(27)
         | B(29)}};

// Pattern 12, "Big Beat": only odd steps fire
constexpr uint32_t kBigLow = B(1) | B(3) | B(9) | B(17) | B(23) | B(25) | B(27);
constexpr uint32_t kBigMid = B(5) | B(7) | B(13) | B(21) | B(29) | B(31);
constexpr Pattern kBigBeat = {
    {32, 32, 32, 32, 32, 32, 32, 32},
    {kBigLow,
     kBigLow,
     kBigMid,
     kBigMid,
     kBigMid,
     B(3) | B(7) | B(11) | B(15) | B(19) | B(23) | B(27) | B(31),
     B(1) | B(5) | B(9) | B(13) | B(17) | B(21) | B(25) | B(29),
     kOdd}};

#undef B

const Pattern* pattern = &kBigBeat;

// ---------------------------------------------------------------- envelopes

struct Env
{
    float   lvl = 0.f;
    uint8_t st  = 0;  // 0 idle, 1 attack, 2 decay
};

Env   envs[kBands];
float env_atk_inc  = 0.001f;
float env_dec_coef = 0.999f;
float rate_beats   = 0.25f;
long  last_step    = -1;

// Envelope knob, as fractions of one step. Noon = short punchy pulse
// (measured from the MF-105S at 1/16 steps), 3 o'clock = long swirly
// crossfade, full = "backwards" swell.
constexpr int   kEnvPts = 6;
constexpr float kEnvK[kEnvPts]   = {0.f, 0.2f, 0.5f, 0.65f, 0.85f, 1.f};
constexpr float kEnvAtk[kEnvPts] = {0.01f, 0.04f, 0.16f, 0.6f, 1.4f, 1.8f};
constexpr float kEnvTau[kEnvPts] = {0.06f, 0.14f, 0.24f, 0.9f, 0.15f, 0.05f};

float Interp(const float* xs, const float* ys, int n, float x)
{
    if(x <= xs[0]) return ys[0];
    for(int i = 1; i < n; i++)
        if(x <= xs[i])
            return ys[i - 1] + (ys[i] - ys[i - 1]) * (x - xs[i - 1]) / (xs[i] - xs[i - 1]);
    return ys[n - 1];
}

void TriggerStep(long step)
{
    for(int b = 0; b < kBands; b++)
    {
        long s = step % pattern->len[b];
        if((pattern->on[b] >> s) & 1u)
            envs[b].st = 1;
    }
}

inline void TickEnv(Env& e)
{
    if(e.st == 1)
    {
        e.lvl += env_atk_inc;
        if(e.lvl >= 1.f)
        {
            e.lvl = 1.f;
            e.st  = 2;
        }
    }
    else if(e.st == 2)
    {
        e.lvl *= env_dec_coef;
        if(e.lvl < 1e-4f)
        {
            e.lvl = 0.f;
            e.st  = 0;
        }
    }
}

// ================================================================ plate (Dattorro)

constexpr size_t kPlatePool = 100000;
float DSY_SDRAM_BSS plate_pool[kPlatePool];

struct DLine
{
    float* buf;
    int    size;
    int    w;

    void Init(float*& pool, int n)
    {
        buf  = pool;
        size = n;
        w    = 0;
        for(int i = 0; i < n; i++)
            buf[i] = 0.f;
        pool += n;
    }
    inline void  Write(float x) { buf[w] = x; if(++w >= size) w = 0; }
    inline float Tap(int d) const
    {
        if(d > size) d = size;
        int i = w - d;
        if(i < 0) i += size;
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

inline float Allpass(DLine& l, float x, float g)
{
    float d = l.Tap(l.size);
    float v = x + g * d;
    l.Write(v);
    return d - g * v;
}

struct Plate
{
    DLine in1, in2, in3, in4, ap1, d1, ap2, d2, ap3, d3, ap4, d4;
    float s, exc, n_ap1, n_ap3;
    float lfo_s = 0.f, lfo_c = 1.f, lfo_cw, lfo_sw;
    float bw_z = 0.f, damp_l = 0.f, damp_r = 0.f, fb_l = 0.f, fb_r = 0.f;
    int   tl[7], tr[7];

    static constexpr float kDecay = 0.55f;
    static constexpr float kDamp  = 0.35f;
    static constexpr float kBw    = 0.65f;

    int N(float n) const { int v = (int)(n * s + 0.5f); return v < 2 ? 2 : v; }

    void Init(float sr)
    {
        s = sr / 29761.f;
        if(s > 4.f) s = 4.f;
        exc   = 16.f * s;
        n_ap1 = (float)N(672);
        n_ap3 = (float)N(908);
        float* p = plate_pool;
        in1.Init(p, N(142));
        in2.Init(p, N(107));
        in3.Init(p, N(379));
        in4.Init(p, N(277));
        ap1.Init(p, (int)(n_ap1 + 2.f * exc) + 2);
        d1.Init(p, N(4453));
        ap2.Init(p, N(1800));
        d2.Init(p, N(3720));
        ap3.Init(p, (int)(n_ap3 + 2.f * exc) + 2);
        d3.Init(p, N(4217));
        ap4.Init(p, N(2656));
        d4.Init(p, N(3163));
        lfo_cw = cosf(TWOPI_F * 0.8f / sr);
        lfo_sw = sinf(TWOPI_F * 0.8f / sr);

        const float kl[7] = {266, 2974, 1913, 1996, 1990, 187, 1066};
        const float kr[7] = {353, 3627, 1228, 2673, 2111, 335, 121};
        for(int i = 0; i < 7; i++)
        {
            tl[i] = N(kl[i]);
            tr[i] = N(kr[i]);
        }
    }

    inline float ModAllpass(DLine& l, float n, float m, float x, float g)
    {
        float d = l.TapF(n + exc * (1.f + m));
        float v = x + g * d;
        l.Write(v);
        return d - g * v;
    }

    void Process(float x, float& out_l, float& out_r)
    {
        bw_z += kBw * (x - bw_z);
        float v = Allpass(in1, bw_z, 0.75f);
        v       = Allpass(in2, v, 0.75f);
        v       = Allpass(in3, v, 0.625f);
        v       = Allpass(in4, v, 0.625f);

        // quadrature oscillator; the gain term keeps its amplitude at 1
        float ns  = lfo_s * lfo_cw + lfo_c * lfo_sw;
        float nc  = lfo_c * lfo_cw - lfo_s * lfo_sw;
        float fix = 1.5f - 0.5f * (ns * ns + nc * nc);
        lfo_s     = ns * fix;
        lfo_c     = nc * fix;
        float ms  = lfo_s;
        float mc  = lfo_c;

        // left tank
        float a = ModAllpass(ap1, n_ap1, ms, v + kDecay * fb_r, -0.7f);
        float b = d1.Tap(d1.size);
        d1.Write(a);
        damp_l += (1.f - kDamp) * (b - damp_l);
        float c = Allpass(ap2, damp_l * kDecay, 0.5f);
        float e = d2.Tap(d2.size);
        d2.Write(c);
        fb_l = e;

        // right tank
        a = ModAllpass(ap3, n_ap3, mc, v + kDecay * fb_l, -0.7f);
        b = d3.Tap(d3.size);
        d3.Write(a);
        damp_r += (1.f - kDamp) * (b - damp_r);
        c = Allpass(ap4, damp_r * kDecay, 0.5f);
        e = d4.Tap(d4.size);
        d4.Write(c);
        fb_r = e;

        out_l = 0.6f
                * (d3.Tap(tl[0]) + d3.Tap(tl[1]) - ap4.Tap(tl[2]) + d4.Tap(tl[3])
                   - d1.Tap(tl[4]) - ap2.Tap(tl[5]) - d2.Tap(tl[6]));
        out_r = 0.6f
                * (d1.Tap(tr[0]) + d1.Tap(tr[1]) - ap2.Tap(tr[2]) + d2.Tap(tr[3])
                   - d3.Tap(tr[4]) - ap4.Tap(tr[5]) - d4.Tap(tr[6]));
    }
};

Plate plate;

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
        x2 = x1;
        x1 = in;
        y2 = y1;
        y1 = y;
        return (float)y;
    }
};

constexpr int kMaxNotch = 16;
Notch         notches[kMaxNotch];
int           num_notch = 0;

void InitNotches(float sr, size_t bs)
{
    float base = sr / bs;
    num_notch  = 0;
    for(int h = 1; h <= kMaxNotch; h++)
    {
        float f = base * h;
        if(f >= 20000.f || f >= 0.45f * sr)
            break;
        notches[num_notch++].Init(f, sr, 100.f, -40.f);
    }
}

// ================================================================ MIDI

constexpr uint8_t kCcKnobFirst = 20;
constexpr uint8_t kCcBypass    = 103;
constexpr uint8_t kCcSync      = 104;
constexpr int     kNumKnobs    = 6;
constexpr float   kKnobTake    = 0.02f;

struct MidiMsg
{
    uint8_t kind;
    uint8_t cc;
    uint8_t value;
};

constexpr uint32_t kMidiQSz = 128;
MidiMsg            midi_q[kMidiQSz];
volatile uint32_t  midi_head = 0;
volatile uint32_t  midi_tail = 0;

void PushMidiEvent(MidiEvent& e)
{
    MidiMsg m;
    if(e.type == ControlChange)
    {
        ControlChangeEvent p = e.AsControlChange();
        m                    = {0, p.control_number, p.value};
    }
    else if(e.type == SystemRealTime && e.srt_type == TimingClock)
        m = {1, 0, 0};
    else if(e.type == SystemRealTime && e.srt_type == Start)
        m = {2, 0, 0};
    else
        return;

    if(midi_head - midi_tail >= kMidiQSz)
        return;
    midi_q[midi_head % kMidiQSz] = m;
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
    if(m.kind == 1)
    {
        OnClockTick();
        return;
    }
    if(m.kind == 2)
    {
        OnClockStart();
        return;
    }

    if(m.cc >= kCcKnobFirst && m.cc < kCcKnobFirst + kNumKnobs)
    {
        int i          = m.cc - kCcKnobFirst;
        cc_active[i]   = true;
        cc_value[i]    = m.value / 127.f;
        cc_knob_ref[i] = knob_now[i];
    }
    else if(m.cc == kCcBypass)
        bypass = m.value < 64;
    else if(m.cc == kCcSync)
        sync_enabled = m.value >= 64;
}

int SelectZone(float v, int n, int cur)
{
    float zf = v * n;
    if(cur >= 0 && cur < n && zf > cur - 0.1f && zf < cur + 1.1f)
        return cur;
    int z = (int)zf;
    return z < 0 ? 0 : (z >= n ? n - 1 : z);
}

// ================================================================ controls

void updateSwitch1()
{
    if(pswitch1[0])
        oct_ratio = 0.5f;
    else if(pswitch1[1])
        oct_ratio = 2.f;
    else
        oct_ratio = 0.f;
}

void updateSwitch2()
{
    if(pswitch2[0])
        pattern = &kFoldedRhythmicon;
    else if(pswitch2[1])
        pattern = &kBreakbeat;
    else
        pattern = &kBigBeat;
}

void updateSwitch3()
{
    if(pswitch3[0])
        rate_beats = 0.5f;
    else if(pswitch3[1])
        rate_beats = 0.125f;
    else
        rate_beats = 0.25f;
}

void UpdateButtons()
{
    if(hw.switches[Funbox::FOOTSWITCH_1].FallingEdge())
        bypass = !bypass;

    if(hw.switches[Funbox::FOOTSWITCH_2].RisingEdge() && !ClockLocked())
        OnTap();

    led1.Set(bypass ? 0.0f : 1.0f);
    led2.Set(beat_led > 0.f ? 1.0f : 0.0f);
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

    if(pdip[0] != mids_set)
    {
        mids_set = pdip[0];
        SetBands();
    }
}

// ================================================================ audio

float mix_target = 0.5f, mix_smooth = 0.5f;
float drive_target = 0.f, drive_smooth = 0.f;

static void AudioCallback(AudioHandle::InputBuffer  in,
                          AudioHandle::OutputBuffer out,
                          size_t                    size)
{
#ifdef BLUESTONE_LOAD_DEBUG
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

    while(midi_tail != midi_head)
    {
        HandleMidi(midi_q[midi_tail % kMidiQSz]);
        asm volatile("" ::: "memory");
        midi_tail = midi_tail + 1;
    }

    UpdateButtons();
    UpdateSwitches();

    mix_target   = KnobOrCc(0);
    splice_zone  = SelectZone(KnobOrCc(1), kNumSplice, splice_zone);
    delay_zone   = SelectZone(KnobOrCc(2), kNumDelay, delay_zone);
    recycle      = 0.92f * KnobOrCc(3);
    float env_k  = KnobOrCc(4);
    drive_target = KnobOrCc(5);

    splice_beats = kSpliceBeats[splice_zone];
    delay_beats  = kDelayBeats[delay_zone];

    // ---- tempo
    bool  clk = ClockLocked();
    float spb = clk ? clock_spb : tap_spb;
    float lo = samplerate * 60.f / 300.f, hi = samplerate * 60.f / 40.f;
    if(spb < lo) spb = lo;
    if(spb > hi) spb = hi;
    double beat_inc  = 1.0 / spb;
    double tick_beat = clk_ticks > 0 ? (clk_ticks - 1) / (double)kTicksPerBeat : 0.0;

    if(grid_reset)
    {
        last_step  = -1;
        last_grain = -1;
        last_beat  = -1;
        grid_reset = false;
    }

    // ---- envelopes
    float step_len = rate_beats * spb;
    float atk      = Interp(kEnvK, kEnvAtk, kEnvPts, env_k) * step_len;
    float tau      = Interp(kEnvK, kEnvTau, kEnvPts, env_k) * step_len;
    env_atk_inc    = 1.f / fmaxf(atk, 8.f);
    env_dec_coef   = expf(-1.f / fmaxf(tau, 8.f));

    bool trails = pdip[2];
    bool notch  = pdip[3];

    float leak_target = oct_ratio > 0.f ? kDryLeak : 1.f;

    // ---- drive and plate amount
    fonepole(drive_smooth, drive_target, 0.002f * size);
    float drv_g    = 1.f + 7.f * drive_smooth;
    float drv_comp = 1.f / powf(drv_g, 0.7f);
    float pm       = 0.6f * drive_smooth;

    double inv_splice = 1.0 / splice_beats;
    double inv_rate   = 1.0 / rate_beats;

    for(size_t i = 0; i < size; i++)
    {
        float dry   = in[0][i];
        float input = dry;
        if(notch)
            for(int n = 0; n < num_notch; n++)
                input = notches[n].Process(input);

        // ---- clock
        beat_pos += beat_inc;
        if(clk)
        {
            if(beat_pos < tick_beat)
                beat_pos = tick_beat;
            else if(beat_pos > tick_beat + 1.0 / kTicksPerBeat)
                beat_pos = tick_beat + 1.0 / kTicksPerBeat;
        }

        long beat = (long)std::floor(beat_pos);
        if(beat != last_beat)
        {
            last_beat = beat;
            beat_led  = 0.06f * samplerate;
        }

        if(bypass && !trails)
        {
            cbuf[cw] = input;
            cw       = (cw + 1) % kCBufSize;
            out[0][i] = dry;
            out[1][i] = dry;
            continue;
        }

        float chain_in = bypass ? 0.f : input;

        // ---- crystals
        long gi = (long)std::floor(beat_pos * inv_splice);
        if(gi != last_grain)
        {
            last_grain = gi;
            if(oct_ratio > 0.f)
                StartGrain(spb);
        }
        float crystal = ProcessGrains();

        float fb = crystal_prev;
        fb_hp    = fb_hp_c * (fb_hp + fb - fb_hp_x);
        fb_hp_x  = fb;
        fb_lp += fb_lp_c * (fb_hp - fb_lp);
        cbuf[cw] = chain_in + SoftClip(recycle * fb_lp);
        cw       = (cw + 1) % kCBufSize;
        crystal_prev = crystal;

        // ---- filter bank
        fonepole(leak_smooth, leak_target, 0.002f);
        float mx = chain_in * leak_smooth + crystal * kCrystalGain;
        murf_hp  = fb_hp_c2 * (murf_hp + mx - murf_hp_x);
        murf_hp_x = mx;
        mx        = SoftClip(murf_hp * kMurfDrive) / kMurfDrive;

        long si = (long)std::floor(beat_pos * inv_rate);
        if(si != last_step)
        {
            last_step = si;
            TriggerStep(si);
        }

        float odd = 0.f, even = 0.f;
        for(int b = 0; b < kBands; b++)
        {
            float lp, bp;
            bands[b].Process(mx, lp, bp);
            TickEnv(envs[b]);
            float y = (b == 0 ? lp : bands[b].k * bp) * kBandLevel[b] * envs[b].lvl;
            if(b & 1)
                even += y;
            else
                odd += y;
        }
        float wl = (odd + 0.5f * even) * kMurfGain;
        float wr = (even + 0.5f * odd) * kMurfGain;

        // ---- drive -> plate
        wl = SoftClip(wl * drv_g) * drv_comp;
        wr = SoftClip(wr * drv_g) * drv_comp;

        float rl, rr;
        plate.Process(0.5f * (wl + wr), rl, rr);
        wl += pm * rl;
        wr += pm * rr;

        // ---- mix
        fonepole(mix_smooth, mix_target, 0.0005f);
        float dry_lv = bypass ? 1.f : fminf(1.f, 2.f * (1.f - mix_smooth));
        float wet_lv = fminf(1.f, 2.f * mix_smooth) * kOutGain;

        out[0][i] = dry * dry_lv + wl * wet_lv;
        out[1][i] = dry * dry_lv + wr * wet_lv;
    }

    if(beat_led > 0.f)
        beat_led -= size;
    sample_clock += size;

#ifdef BLUESTONE_LOAD_DEBUG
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

    param1.Init(hw.knob[Funbox::KNOB_1], 0.0f, 1.0f, Parameter::LINEAR);
    param2.Init(hw.knob[Funbox::KNOB_2], 0.0f, 1.0f, Parameter::LINEAR);
    param3.Init(hw.knob[Funbox::KNOB_3], 0.0f, 1.0f, Parameter::LINEAR);
    param4.Init(hw.knob[Funbox::KNOB_4], 0.0f, 1.0f, Parameter::LINEAR);
    param5.Init(hw.knob[Funbox::KNOB_5], 0.0f, 1.0f, Parameter::LINEAR);
    param6.Init(hw.knob[Funbox::KNOB_6], 0.0f, 1.0f, Parameter::LINEAR);

    for(size_t i = 0; i < kCBufSize; i++)
        cbuf[i] = 0.f;
    grains[0].active = grains[1].active = false;

    tap_spb   = samplerate * 0.5f;
    clock_spb = tap_spb;
    fb_hp_c   = 1.f / (1.f + TWOPI_F * 150.f / samplerate);
    fb_lp_c   = 1.f - expf(-TWOPI_F * 5500.f / samplerate);
    fb_hp_c2  = 1.f / (1.f + TWOPI_F * 70.f / samplerate);

    SetBands();
    plate.Init(samplerate);
    InitNotches(samplerate, kBlockSize);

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

#ifdef BLUESTONE_LOAD_DEBUG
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

#ifdef BLUESTONE_LOAD_DEBUG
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
