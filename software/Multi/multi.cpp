#include "daisy_petal.h"
#include "daisysp.h"
#include "funbox.h"
#include "effect.h"
#include "granite_fx.h"
#include "drive_fx.h"
#include "octave_fx.h"
#include <cmath>

//
// Multi: several effects in one firmware for the GuitarML Funbox_v3/Daisy Seed platform.
// Switch 2 selects the effect: left = Granite (granular delay), center = Drive, right = Octave.
// Only the active effect runs. A short crossfade prevents clicks when the effect changes.
//

using namespace daisy;
using namespace daisysp;
using namespace funbox;  // This is important for mapping the correct controls to the Daisy Seed on Funbox PCB
using namespace multi;

// Declare a local daisy_petal for hardware access
DaisyPetal hw;
Parameter param1, param2, param3, param4, param5, param6;

#ifdef MULTI_LOAD_DEBUG
CpuLoadMeter cpu_load;
uint32_t     reset_flags; // Why the Daisy (re)started: RCC->RSR at power-on

void PrintResetReason()
{
    hw.seed.Print("Last reset:");
    if(reset_flags & RCC_RSR_PORRSTF)   hw.seed.Print(" POWER-ON");
    if(reset_flags & RCC_RSR_PINRSTF)   hw.seed.Print(" RESET-PIN");
    if(reset_flags & RCC_RSR_BORRSTF)   hw.seed.Print(" BROWN-OUT(supply voltage too low)");
    if(reset_flags & RCC_RSR_SFTRSTF)   hw.seed.Print(" SOFTWARE");
    if(reset_flags & RCC_RSR_IWDG1RSTF) hw.seed.Print(" WATCHDOG");
    if(reset_flags & RCC_RSR_WWDG1RSTF) hw.seed.Print(" WINDOW-WATCHDOG");
    if(reset_flags & RCC_RSR_LPWRRSTF)  hw.seed.Print(" LOW-POWER");
    hw.seed.PrintLine(" (RSR 0x%08lx)", (unsigned long)reset_flags);
}
#endif

bool            bypass;

bool            pswitch1[2], pswitch2[2], pswitch3[2], pdip[4];
int             switch1[2], switch2[2], switch3[2], dip[4];

Led led1, led2;

// Block size 4 moves the callback noise to 12 kHz (least audible on the Funbox v3 + Seed3)
constexpr size_t kBlockSize = 4;

float samplerate;

float DSY_SDRAM_BSS granite_buffer[GraniteFx::kBufferSize];

GraniteFx granite;
DriveFx   drive;
OctaveFx  octave;

constexpr int kNumEffects = 3;
Effect*       effects[kNumEffects] = {&granite, &drive, &octave};

// Effect change with a crossfade: both effects run during the fade
constexpr float kFadeTime = 0.02f; // 20 ms
int   active_fx   = 0;
int   target_fx   = 0;
int   fading_from = -1; // -1 = no fade
float fade_pos    = 0.f;
float fade_inc    = 0.f;

Controls controls;

// Upload mode: hold both footswitches for 3 seconds. The LEDs blink slowly from 1 second.
constexpr float kBootHoldMs  = 3000.f;
constexpr float kBootBlinkMs = 1000.f;
volatile bool   enter_bootloader = false;

// Notch filters against the callback noise (DIP 3), same as the hum test firmware
struct Notch
{
    double b0, b1, b2, a1, a2, x1, x2, y1, y2;

    void Init(float freq, float sample_rate, float q, float gain_db)
    {
        double a     = pow(10.0, gain_db / 40.0);
        double w0    = 2.0 * M_PI * freq / sample_rate;
        double alpha = sin(w0) / (2.0 * q);
        double a0    = 1.0 + alpha / a;
        b0 = (1.0 + alpha * a) / a0;
        b1 = (-2.0 * cos(w0)) / a0;
        b2 = (1.0 - alpha * a) / a0;
        a1 = (-2.0 * cos(w0)) / a0;
        a2 = (1.0 - alpha / a) / a0;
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

constexpr int kMaxNotches = 16;
Notch         notches[kMaxNotches];
int           num_notches = 0;

void InitNotches(float sample_rate, size_t block_size)
{
    float base  = sample_rate / block_size;
    num_notches = 0;
    for(int h = 1; h <= kMaxNotches; h++)
    {
        float freq = base * h;
        if(freq >= 20000.f || freq >= 0.45f * sample_rate)
            break;
        notches[num_notches++].Init(freq, sample_rate, 100.f, -40.f);
    }
}


int SwitchPosition(const bool* pswitch)
{
    if(pswitch[0])
        return kLeft;
    if(pswitch[1])
        return kRight;
    return kCenter;
}

void updateSwitch2() // Effect select: left=Granite, center=Drive, right=Octave
{
    target_fx = SwitchPosition(pswitch2);
}


void UpdateButtons()
{
    // (De-)Activate bypass and toggle LED when left footswitch is let go
    if(hw.switches[Funbox::FOOTSWITCH_1].FallingEdge())
    {
        bypass = !bypass;
        effects[active_fx]->OnBypass(bypass);
    }

    // The right footswitch has a different function in each effect
    if(hw.switches[Funbox::FOOTSWITCH_2].RisingEdge())
    {
        effects[active_fx]->OnFootswitch2();
    }

    // Both footswitches held: count down to upload mode
    float held = fminf(hw.switches[Funbox::FOOTSWITCH_1].TimeHeldMs(),
                       hw.switches[Funbox::FOOTSWITCH_2].TimeHeldMs());
    if(held >= kBootHoldMs)
        enter_bootloader = true; // The main loop does the jump

    if(held >= kBootBlinkMs)
    {
        bool on = (System::GetNow() / 250) % 2 == 0; // 2 Hz blink
        led1.Set(on ? 1.0f : 0.0f);
        led2.Set(on ? 1.0f : 0.0f);
    }
    else
    {
        led1.Set(bypass ? 0.0f : 1.0f);
        led2.Set(bypass ? 0.0f : effects[active_fx]->Led2());
    }

    led1.Update();
    led2.Update();
}


// Stop the audio, flash the LEDs, and restart into the STM32 DFU bootloader (same as Boot + Reset)
void EnterBootloader()
{
    hw.StopAudio();
    for(int i = 0; i < 6; i++)
    {
        led1.Set(i % 2 == 0 ? 1.0f : 0.0f);
        led2.Set(i % 2 == 0 ? 0.0f : 1.0f);
        led1.Update();
        led2.Update();
        System::Delay(100);
    }
    led1.Set(1.0f);
    led2.Set(1.0f);
    led1.Update();
    led2.Update();
    System::ResetToBootloader(System::BootloaderMode::STM);
}


void UpdateSwitches()
{
    // Detect any changes in switch positions (3 On-Off-On switches and Dip switches)

    // 3-way Switch 1
    for(int i=0; i<2; i++) {
        if (hw.switches[switch1[i]].Pressed() != pswitch1[i]) {
            pswitch1[i] = hw.switches[switch1[i]].Pressed();
        }
    }

    // 3-way Switch 2
    bool changed2 = false;
    for(int i=0; i<2; i++) {
        if (hw.switches[switch2[i]].Pressed() != pswitch2[i]) {
            pswitch2[i] = hw.switches[switch2[i]].Pressed();
            changed2 = true;
        }
    }
    if (changed2)
        updateSwitch2();

    // 3-way Switch 3
    for(int i=0; i<2; i++) {
        if (hw.switches[switch3[i]].Pressed() != pswitch3[i]) {
            pswitch3[i] = hw.switches[switch3[i]].Pressed();
        }
    }

    // Dip switches
    for(int i=0; i<4; i++) {
        if (hw.switches[dip[i]].Pressed() != pdip[i]) {
            pdip[i] = hw.switches[dip[i]].Pressed();
        }
    }

    // Switch 1, switch 3 and the DIPs change meaning per effect
    controls.sw1 = SwitchPosition(pswitch1);
    controls.sw3 = SwitchPosition(pswitch3);
    for(int i = 0; i < 4; i++)
        controls.dip[i] = pdip[i];
}


// This runs at a fixed rate, to prepare audio samples
static void AudioCallback(AudioHandle::InputBuffer  in,
                          AudioHandle::OutputBuffer out,
                          size_t                    size)
{
#ifdef MULTI_LOAD_DEBUG
    cpu_load.OnBlockStart();
#endif

    hw.ProcessAnalogControls();
    hw.ProcessDigitalControls();

    UpdateButtons();
    UpdateSwitches();

    controls.knob[0] = param1.Process();
    controls.knob[1] = param2.Process();
    controls.knob[2] = param3.Process();
    controls.knob[3] = param4.Process();
    controls.knob[4] = param5.Process();
    controls.knob[5] = param6.Process();

    // Start a crossfade to the selected effect
    if(fading_from < 0 && target_fx != active_fx)
    {
        fading_from = active_fx;
        active_fx   = target_fx;
        fade_pos    = 0.f;
        effects[active_fx]->Activate();
    }

    effects[active_fx]->SetControls(controls);
    if(fading_from >= 0)
        effects[fading_from]->SetControls(controls);

    bool notch_on = pdip[2];

    for(size_t i = 0; i < size; i++)
    {
        float dry   = in[0][i];
        float input = dry;
        if(notch_on)
        {
            for(int n = 0; n < num_notches; n++)
                input = notches[n].Process(input);
        }

        float out_l, out_r;
        effects[active_fx]->Process(input, dry, bypass, out_l, out_r);

        if(fading_from >= 0)
        {
            float old_l, old_r;
            effects[fading_from]->Process(input, dry, bypass, old_l, old_r);
            out_l = old_l + fade_pos * (out_l - old_l);
            out_r = old_r + fade_pos * (out_r - old_r);
            fade_pos += fade_inc;
            if(fade_pos >= 1.f)
            {
                effects[fading_from]->Deactivate();
                fading_from = -1;
            }
        }

        // Inactive effects keep listening (Granite keeps its buffer filled)
        for(int e = 0; e < kNumEffects; e++)
            if(e != active_fx && e != fading_from)
                effects[e]->Listen(input);

        out[0][i] = out_l;
        out[1][i] = out_r;
    }

#ifdef MULTI_LOAD_DEBUG
    cpu_load.OnBlockEnd();
#endif
}


int main(void)
{
#ifdef MULTI_LOAD_DEBUG
    reset_flags = RCC->RSR;
    RCC->RSR |= RCC_RSR_RMVF; // Clear the flags, so the next reset shows only its own reason
#endif
    hw.Init(true); // Boost: CPU at 480 MHz
    samplerate = hw.AudioSampleRate();

    hw.SetAudioBlockSize(kBlockSize);

    switch1[0]= Funbox::SWITCH_1_LEFT;
    switch1[1]= Funbox::SWITCH_1_RIGHT;
    switch2[0]= Funbox::SWITCH_2_LEFT;
    switch2[1]= Funbox::SWITCH_2_RIGHT;
    switch3[0]= Funbox::SWITCH_3_LEFT;
    switch3[1]= Funbox::SWITCH_3_RIGHT;
    dip[0]= Funbox::SWITCH_DIP_1;
    dip[1]= Funbox::SWITCH_DIP_2;
    dip[2]= Funbox::SWITCH_DIP_3;
    dip[3]= Funbox::SWITCH_DIP_4;

    pswitch1[0]= false;
    pswitch1[1]= false;
    pswitch2[0]= false;
    pswitch2[1]= false;
    pswitch3[0]= false;
    pswitch3[1]= false;
    pdip[0]= false;
    pdip[1]= false;
    pdip[2]= false;
    pdip[3]= false;

    param1.Init(hw.knob[Funbox::KNOB_1], 0.0f, 1.0f, Parameter::LINEAR);
    param2.Init(hw.knob[Funbox::KNOB_2], 0.0f, 1.0f, Parameter::LINEAR);
    param3.Init(hw.knob[Funbox::KNOB_3], 0.0f, 1.0f, Parameter::LINEAR);
    param4.Init(hw.knob[Funbox::KNOB_4], 0.0f, 1.0f, Parameter::LINEAR);
    param5.Init(hw.knob[Funbox::KNOB_5], 0.0f, 1.0f, Parameter::LINEAR);
    param6.Init(hw.knob[Funbox::KNOB_6], 0.0f, 1.0f, Parameter::LINEAR);

    granite.Init(samplerate, granite_buffer);
    drive.Init(samplerate);
    octave.Init(samplerate);
    InitNotches(samplerate, kBlockSize);
    fade_inc = 1.f / (kFadeTime * samplerate);

    // Start with the effect of the current Switch 2 position, without a fade
    for(int i = 0; i < 16; i++) // The switch debounce needs several reads
    {
        hw.ProcessDigitalControls();
        System::Delay(1);
    }
    UpdateSwitches();
    updateSwitch2();
    active_fx = target_fx;
    effects[active_fx]->Activate();

    // Init the LEDs and set activate bypass
    led1.Init(hw.seed.GetPin(Funbox::LED_1),false);
    led1.Update();
    bypass = true;

    led2.Init(hw.seed.GetPin(Funbox::LED_2),false);
    led2.Update();

#ifdef MULTI_LOAD_DEBUG
    hw.seed.StartLog(false);
    cpu_load.Init(samplerate, kBlockSize);
#endif

    hw.StartAdc();
    hw.StartAudio(AudioCallback);
    while(1)
    {
        if(enter_bootloader)
            EnterBootloader();
#ifdef MULTI_LOAD_DEBUG
        System::Delay(100);
        static int prints = 0;
        if(++prints < 10)
            continue;
        prints = 0;
        PrintResetReason();
        hw.seed.PrintLine("Effect %d  CPU avg " FLT_FMT3 "  max " FLT_FMT3
                          " | knobs %d %d %d %d %d %d | sw1 %d sw3 %d | dip %d%d%d%d | bypass %d led2 %d",
                          active_fx + 1,
                          FLT_VAR3(cpu_load.GetAvgCpuLoad() * 100.f),
                          FLT_VAR3(cpu_load.GetMaxCpuLoad() * 100.f),
                          (int)(controls.knob[0] * 100.f), (int)(controls.knob[1] * 100.f),
                          (int)(controls.knob[2] * 100.f), (int)(controls.knob[3] * 100.f),
                          (int)(controls.knob[4] * 100.f), (int)(controls.knob[5] * 100.f),
                          controls.sw1, controls.sw3,
                          controls.dip[0], controls.dip[1], controls.dip[2], controls.dip[3],
                          bypass, (int)(effects[active_fx]->Led2() * 100.f));
        cpu_load.Reset();
#else
        System::Delay(10);
#endif
    }
}
