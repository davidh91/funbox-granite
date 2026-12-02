// FunBox emulator: implementation of the host versions of the libDaisy hardware
// classes. They connect to the emulator runtime (runtime/runtime.cpp).
#include "daisy_petal.h"
#include "../runtime/runtime.h"

#include <chrono>

namespace daisy
{
// ------------------------------------------------------------------ System

uint32_t System::GetNow()
{
    return static_cast<uint32_t>(fbrt::Samples() * 1000ull
                                 / static_cast<uint64_t>(fbrt::SampleRate()));
}

uint32_t System::GetUs()
{
    return static_cast<uint32_t>(fbrt::Samples() * 1000000ull
                                 / static_cast<uint64_t>(fbrt::SampleRate()));
}

uint32_t System::GetTick()
{
    using namespace std::chrono;
    return static_cast<uint32_t>(
        duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count());
}

uint32_t System::GetTickFreq()
{
    return 1000000;
}

void System::Delay(uint32_t delay_ms)
{
    fbrt::Delay(delay_ms);
}

void System::DelayUs(uint32_t delay_us)
{
    fbrt::DelayUs(delay_us);
}

void System::DelayTicks(uint32_t delay_ticks)
{
    fbrt::DelayUs(delay_ticks);
}

void System::ResetToBootloader(BootloaderMode mode)
{
    fbrt::ResetToBootloader();
}

// ------------------------------------------------------------------ GPIO, LED

bool GPIO::Read()
{
    return fbrt::ReadPin(pin_);
}

Led::~Led() {}

void Led::Init(Pin pin, bool invert, float samplerate)
{
    pin_    = pin;
    bright_ = 0.f;
    fbrt::RegisterLed(this);
}

// ------------------------------------------------------------------ QSPI flash

QSPIHandle::Result QSPIHandle::Write(uint32_t address, uint32_t size, uint8_t* buffer)
{
    fbrt::FlashWrite(address, size, buffer);
    return OK;
}

QSPIHandle::Result QSPIHandle::Erase(uint32_t start_addr, uint32_t end_addr)
{
    fbrt::FlashErase(start_addr, end_addr);
    return OK;
}

QSPIHandle::Result QSPIHandle::EraseSector(uint32_t address)
{
    uint32_t start = address & ~0xFFFu; // 4 kB sectors
    fbrt::FlashErase(start, start + 4096);
    return OK;
}

void* QSPIHandle::GetData(uint32_t offset)
{
    return fbrt::FlashData(offset);
}

// ------------------------------------------------------------------ MIDI

void MidiUartHandler::Init(Config config) {}

void MidiUartHandler::StartReceive()
{
    fbrt::MidiStart();
}

void MidiUartHandler::Listen() {}

bool MidiUartHandler::HasEvents() const
{
    return fbrt::MidiHasEvents();
}

MidiEvent MidiUartHandler::PopEvent()
{
    return fbrt::MidiPop();
}

// ------------------------------------------------------------------ DaisySeed

Pin DaisySeed::GetPin(uint8_t pin_idx)
{
    static const Pin pins[33] = {
        seed::D0,  seed::D1,  seed::D2,  seed::D3,  seed::D4,  seed::D5,  seed::D6,
        seed::D7,  seed::D8,  seed::D9,  seed::D10, seed::D11, seed::D12, seed::D13,
        seed::D14, seed::D15, seed::D16, seed::D17, seed::D18, seed::D19, seed::D20,
        seed::D21, seed::D22, seed::D23, seed::D24, seed::D25, seed::D26, seed::D27,
        seed::D28, seed::D29, seed::D30, seed::D31, seed::D32,
    };
    return pins[pin_idx < 33 ? pin_idx : 0];
}

// ------------------------------------------------------------------ DaisyPetal

// Switch pins of the FunBox (mod/daisy_petal.cpp)
static const Pin kSwitchPins[DaisyPetal::SW_LAST] = {seed::D25,
                                                     seed::D26,
                                                     seed::D14,
                                                     seed::D13,
                                                     seed::D7,
                                                     seed::D10,
                                                     seed::D2,
                                                     seed::D4,
                                                     seed::D1,
                                                     seed::D3,
                                                     seed::D5,
                                                     seed::D6};

void DaisyPetal::Init(bool boost)
{
    fbrt::SetSampleRate(48000.f);
    fbrt::SetBlockSize(48);
    for(size_t i = 0; i < SW_LAST; i++)
        switches[i].Init(kSwitchPins[i]);
    for(int i = 0; i < KNOB_LAST; i++)
        knob[i].Init(fbrt::AdcPtr(i), AudioCallbackRate());
    expression.Init(fbrt::AdcPtr(KNOB_LAST), AudioCallbackRate());
    SetAudioBlockSize(48);
}

void DaisyPetal::DelayMs(size_t del)
{
    System::Delay(static_cast<uint32_t>(del));
}

void DaisyPetal::StartAudio(AudioHandle::InterleavingAudioCallback cb)
{
    fbrt::LogText("[emulator] interleaved audio callbacks are not supported\n");
}

void DaisyPetal::StartAudio(AudioHandle::AudioCallback cb)
{
    fbrt::StartAudio(cb);
}

void DaisyPetal::ChangeAudioCallback(AudioHandle::InterleavingAudioCallback cb)
{
    fbrt::LogText("[emulator] interleaved audio callbacks are not supported\n");
}

void DaisyPetal::ChangeAudioCallback(AudioHandle::AudioCallback cb)
{
    fbrt::StartAudio(cb);
}

void DaisyPetal::StopAudio()
{
    fbrt::StopAudio();
}

void DaisyPetal::SetAudioSampleRate(SaiHandle::Config::SampleRate samplerate)
{
    float sr = 48000.f;
    switch(samplerate)
    {
        case SaiHandle::Config::SampleRate::SAI_8KHZ: sr = 8000.f; break;
        case SaiHandle::Config::SampleRate::SAI_16KHZ: sr = 16000.f; break;
        case SaiHandle::Config::SampleRate::SAI_32KHZ: sr = 32000.f; break;
        case SaiHandle::Config::SampleRate::SAI_48KHZ: sr = 48000.f; break;
        case SaiHandle::Config::SampleRate::SAI_96KHZ: sr = 96000.f; break;
        case SaiHandle::Config::SampleRate::SAI_192KHZ: sr = 192000.f; break;
    }
    fbrt::SetSampleRate(sr);
    SetHidUpdateRates();
}

float DaisyPetal::AudioSampleRate()
{
    return fbrt::SampleRate();
}

void DaisyPetal::SetAudioBlockSize(size_t size)
{
    fbrt::SetBlockSize(size);
    SetHidUpdateRates();
}

size_t DaisyPetal::AudioBlockSize()
{
    return fbrt::BlockSize();
}

float DaisyPetal::AudioCallbackRate()
{
    return fbrt::SampleRate() / static_cast<float>(fbrt::BlockSize());
}

void DaisyPetal::ProcessAnalogControls()
{
    for(size_t i = 0; i < KNOB_LAST; i++)
        knob[i].Process();
    expression.Process();
}

void DaisyPetal::ProcessDigitalControls()
{
    for(size_t i = 0; i < SW_LAST; i++)
        switches[i].Debounce();
}

float DaisyPetal::GetKnobValue(Knob k)
{
    return knob[k].Value();
}

float DaisyPetal::GetExpression()
{
    return expression.Value();
}

void DaisyPetal::InitMidi()
{
    MidiUartHandler::Config midi_config;
    midi_config.transport_config.rx = seed::D30;
    midi_config.transport_config.tx = seed::D29;
    midi.Init(midi_config);
}

void DaisyPetal::SetHidUpdateRates()
{
    for(size_t i = 0; i < KNOB_LAST; i++)
        knob[i].SetSampleRate(AudioCallbackRate());
    expression.SetSampleRate(AudioCallbackRate());
}
} // namespace daisy
