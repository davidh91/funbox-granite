// FunBox emulator runtime: runs the effect's main() on a firmware thread, gives the
// host the C API (fb_effect_api.h), and provides the state behind the stub classes.
#include "runtime.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdarg>
#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "fb_effect_api.h"
#include "funbox.h"
#include "hid/midi_parser.h"

#ifndef FB_EFFECT_NAME
#define FB_EFFECT_NAME "effect"
#endif

using namespace daisy;
using Clock = std::chrono::steady_clock;

namespace
{
// Thrown in the firmware thread to leave main() (stop, reset)
struct FirmwareExit
{
};

struct Runtime
{
    // Audio
    std::atomic<AudioHandle::AudioCallback> callback{nullptr};
    std::atomic<bool>                       audio_on{false};
    std::atomic<float>                      sample_rate{48000.f};
    std::atomic<size_t>                     block_size{48};
    std::atomic<uint64_t>                   samples{0};

    // Controls: raw ADC values (0..65535) and switch states
    uint16_t          adc[7] = {};
    std::atomic<bool> pressed[FB_NUM_SWITCHES];

    std::mutex        led_mutex;
    std::vector<Led*> leds;

    // Firmware thread
    std::thread             thread;
    std::atomic<bool>       stop{false};
    std::atomic<bool>       main_done{false};
    std::atomic<bool>       audio_started{false};
    std::atomic<bool>       reset{false};
    std::atomic<uint32_t>   loop_count{0};
    std::atomic<bool>       handshake{false};
    std::mutex              wake_mutex;
    std::condition_variable wake;

    // MIDI
    std::atomic<bool>     midi_on{false};
    MidiParser            parser;
    std::mutex            midi_mutex;
    std::deque<MidiEvent> midi_queue;

    // Console
    std::mutex  log_mutex;
    std::string log;

    // Flash
    std::mutex           flash_mutex;
    std::vector<uint8_t> flash;
    uint32_t             flash_used = 0;
};

Runtime& R()
{
    static Runtime r;
    return r;
}

// Funbox switch pins (mod/daisy_petal.cpp), in FbSwitch order
const Pin kSwitchPins[FB_NUM_SWITCHES] = {seed::D25,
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

// Ctrl 1..6 -> ADC channel (include/funbox.h)
const int kKnobChannel[6] = {funbox::Funbox::KNOB_1,
                             funbox::Funbox::KNOB_2,
                             funbox::Funbox::KNOB_3,
                             funbox::Funbox::KNOB_4,
                             funbox::Funbox::KNOB_5,
                             funbox::Funbox::KNOB_6};

constexpr uint32_t kFlashSize = 8 * 1024 * 1024;

std::string FlashPath()
{
    std::string dir;
#if defined(_WIN32)
    const char* appdata = std::getenv("APPDATA");
    dir = appdata ? std::string(appdata) + "\\FunBoxEmulator" : ".";
#elif defined(__APPLE__)
    const char* home = std::getenv("HOME");
    dir = home ? std::string(home) + "/Library/Application Support/FunBoxEmulator"
               : ".";
#else
    const char* home = std::getenv("HOME");
    dir = home ? std::string(home) + "/.funbox-emulator" : ".";
#endif
    if(const char* over = std::getenv("FB_FLASH_DIR"))
        dir = over;
    return dir + "/" FB_EFFECT_NAME ".flash";
}

void EnsureFlash()
{
    Runtime& r = R();
    if(!r.flash.empty())
        return;
    r.flash.assign(kFlashSize, 0xFF); // Erased flash
    std::ifstream f(FlashPath(), std::ios::binary);
    if(f)
    {
        f.read(reinterpret_cast<char*>(r.flash.data()), kFlashSize);
        r.flash_used = static_cast<uint32_t>(f.gcount());
    }
}

void SaveFlash()
{
    Runtime&    r    = R();
    std::string path = FlashPath();
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(path).parent_path(), ec);
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if(f)
        f.write(reinterpret_cast<const char*>(r.flash.data()), r.flash_used);
    else
        fbrt::Logf("[emulator] cannot write flash file %s\n", path.c_str());
}

void FirmwareThread()
{
    Runtime& r = R();
    try
    {
        fb_effect_main();
        fbrt::LogText("[emulator] main() returned\n");
    }
    catch(const FirmwareExit&)
    {
    }
    catch(...)
    {
        fbrt::LogText("[emulator] exception in main()\n");
    }
    r.main_done = true;
}

// ------------------------------------------------------------------ C API

int ApiBoot()
{
    Runtime& r = R();
    // The host sets the knobs and switches before boot, as on a pedal at power-on
    r.thread = std::thread(FirmwareThread);

    auto start = Clock::now();
    while(!r.audio_started && !r.main_done)
    {
        if(Clock::now() - start > std::chrono::seconds(20))
            return FB_BOOT_NO_AUDIO;
        std::this_thread::sleep_for(std::chrono::microseconds(200));
    }
    if(!r.audio_started)
        return FB_BOOT_MAIN_RETURNED;
    return FB_BOOT_OK;
}

float ApiSampleRate()
{
    return R().sample_rate;
}

int ApiBlockSize()
{
    return static_cast<int>(R().block_size);
}

int ApiProcessBlock(const float* in_l, const float* in_r, float* out_l, float* out_r)
{
    Runtime&                       r  = R();
    AudioHandle::AudioCallback     cb = r.callback;
    size_t                         n  = r.block_size;
    if(!r.audio_on || cb == nullptr)
    {
        std::memset(out_l, 0, n * sizeof(float));
        std::memset(out_r, 0, n * sizeof(float));
        return 0;
    }
    const float* ins[2]  = {in_l, in_r};
    float*       outs[2] = {out_l, out_r};
    cb(ins, outs, n);
    r.samples += n;
    return 1;
}

void ApiSetKnob(int knob, float value)
{
    if(knob < 0 || knob >= 6)
        return;
    value = value < 0.f ? 0.f : (value > 1.f ? 1.f : value);
    R().adc[kKnobChannel[knob]] = static_cast<uint16_t>(value * 65535.f + 0.5f);
}

void ApiSetExpression(float value)
{
    value      = value < 0.f ? 0.f : (value > 1.f ? 1.f : value);
    R().adc[6] = static_cast<uint16_t>(value * 65535.f + 0.5f);
}

void ApiSetSwitch(int sw, int pressed)
{
    if(sw >= 0 && sw < FB_NUM_SWITCHES)
        R().pressed[sw] = pressed != 0;
}

float ApiGetLed(int led)
{
    Runtime& r = R();
    Pin      p = DaisySeed::GetPin(led == 0 ? funbox::Funbox::LED_1
                                            : funbox::Funbox::LED_2);
    std::lock_guard<std::mutex> lock(r.led_mutex);
    for(Led* l : r.leds)
        if(l->GetPin() == p)
            return l->Brightness();
    return 0.f;
}

void ApiPushMidi(const uint8_t* bytes, int len)
{
    Runtime& r = R();
    if(!r.midi_on || len <= 0)
        return;
    {
        std::lock_guard<std::mutex> lock(r.midi_mutex);
        for(int i = 0; i < len; i++)
        {
            MidiEvent e;
            if(r.parser.Parse(bytes[i], &e))
                r.midi_queue.push_back(e);
        }
    }
    if(r.main_done)
        return;

    // Handshake: wait until the main loop has done one full turn after the push,
    // so the effect has read the event before the next audio block.
    uint32_t start_count = r.loop_count;
    r.handshake          = true;
    r.wake.notify_all();
    auto start = Clock::now();
    while(r.loop_count - start_count < 2 && !r.main_done)
    {
        if(Clock::now() - start > std::chrono::milliseconds(2))
            break;
        std::this_thread::yield();
    }
    r.handshake = false;
}

int ApiReadLog(char* buf, int max_len)
{
    Runtime&                    r = R();
    std::lock_guard<std::mutex> lock(r.log_mutex);
    int n = static_cast<int>(r.log.size()) < max_len ? static_cast<int>(r.log.size())
                                                      : max_len;
    std::memcpy(buf, r.log.data(), n);
    r.log.erase(0, n);
    return n;
}

int ApiResetRequested()
{
    return R().reset ? 1 : 0;
}

int ApiShutdown()
{
    Runtime& r = R();
    r.audio_on = false;
    r.stop     = true;
    r.wake.notify_all();
    if(!r.thread.joinable())
        return 1;
    auto start = Clock::now();
    while(!r.main_done)
    {
        if(Clock::now() - start > std::chrono::seconds(2))
        {
            fbrt::LogText("[emulator] the firmware thread does not stop\n");
            r.thread.detach();
            return 0;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    r.thread.join();
    return 1;
}

const FbEffectApi kApi = {FB_EFFECT_API_VERSION,
                          ApiBoot,
                          ApiSampleRate,
                          ApiBlockSize,
                          ApiProcessBlock,
                          ApiSetKnob,
                          ApiSetExpression,
                          ApiSetSwitch,
                          ApiGetLed,
                          ApiPushMidi,
                          ApiReadLog,
                          ApiResetRequested,
                          ApiShutdown};

} // namespace

extern "C" FB_EXPORT const FbEffectApi* fb_effect_api(void)
{
    return &kApi;
}

// ------------------------------------------------------------------ main loop hook

bool fb_main_loop_tick()
{
    // On a stop, leave main() with an exception, never by the end of the loop:
    // the renamed main() (int fb_effect_main) usually has no return statement after
    // its while(1), so falling off its end is undefined behaviour (clang-cl turns it
    // into an endless loop or a crash).
    Runtime& r = R();
    r.loop_count++;
    if(r.stop)
        throw FirmwareExit();
    if(!r.handshake)
    {
        // Do not use a full CPU core for a busy loop; wake up at once for MIDI
        std::unique_lock<std::mutex> lock(r.wake_mutex);
        r.wake.wait_for(lock, std::chrono::microseconds(100));
    }
    if(r.stop)
        throw FirmwareExit();
    return true;
}

// ------------------------------------------------------------------ fbrt

namespace fbrt
{
void LogText(const char* text)
{
    Runtime&                    r = R();
    std::lock_guard<std::mutex> lock(r.log_mutex);
    if(r.log.size() < 1 << 20)
        r.log += text;
}

void Logf(const char* format, ...)
{
    char    buf[512];
    va_list args;
    va_start(args, format);
    std::vsnprintf(buf, sizeof(buf), format, args);
    va_end(args);
    LogText(buf);
}

bool ReadPin(Pin pin)
{
    for(int i = 0; i < FB_NUM_SWITCHES; i++)
        if(kSwitchPins[i] == pin)
            return !R().pressed[i]; // Pull-up: pressed = low
    return true;
}

uint16_t* AdcPtr(int channel)
{
    return &R().adc[channel];
}

void RegisterLed(Led* led)
{
    Runtime&                    r = R();
    std::lock_guard<std::mutex> lock(r.led_mutex);
    if(std::find(r.leds.begin(), r.leds.end(), led) == r.leds.end())
        r.leds.push_back(led);
}

void UnregisterLed(Led* led)
{
    Runtime&                    r = R();
    std::lock_guard<std::mutex> lock(r.led_mutex);
    r.leds.erase(std::remove(r.leds.begin(), r.leds.end(), led), r.leds.end());
}

void SetSampleRate(float sample_rate)
{
    R().sample_rate = sample_rate;
}

float SampleRate()
{
    return R().sample_rate;
}

void SetBlockSize(size_t size)
{
    R().block_size = size > 0 ? size : 1;
}

size_t BlockSize()
{
    return R().block_size;
}

void StartAudio(AudioHandle::AudioCallback cb)
{
    Runtime& r     = R();
    r.callback      = cb;
    r.audio_on      = true;
    r.audio_started = true;
}

void StopAudio()
{
    R().audio_on = false;
}

uint64_t Samples()
{
    return R().samples;
}

void Delay(uint32_t ms)
{
    DelayUs(ms * 1000);
}

void DelayUs(uint32_t us)
{
    // Wait for virtual time. Before the audio runs (or when it is stopped),
    // virtual time does not move: then wait for real time.
    Runtime& r        = R();
    float    sr       = r.sample_rate;
    uint64_t target   = r.samples + static_cast<uint64_t>(us * (double)sr / 1e6);
    auto     start    = Clock::now();
    auto     real_max = std::chrono::microseconds(us);
    while(true)
    {
        if(r.stop)
            throw FirmwareExit();
        if(r.audio_on)
        {
            if(r.samples >= target)
                return;
        }
        else if(Clock::now() - start >= real_max)
            return;
        std::unique_lock<std::mutex> lock(r.wake_mutex);
        r.wake.wait_for(lock, std::chrono::microseconds(100));
    }
}

void ResetToBootloader()
{
    Runtime& r = R();
    LogText("[emulator] ResetToBootloader(): the effect restarts\n");
    r.audio_on = false;
    r.reset    = true;
    throw FirmwareExit();
}

void MidiStart()
{
    R().midi_on = true;
}

bool MidiHasEvents()
{
    Runtime&                    r = R();
    std::lock_guard<std::mutex> lock(r.midi_mutex);
    return !r.midi_queue.empty();
}

MidiEvent MidiPop()
{
    Runtime&                    r = R();
    std::lock_guard<std::mutex> lock(r.midi_mutex);
    MidiEvent                   e{};
    if(!r.midi_queue.empty())
    {
        e = r.midi_queue.front();
        r.midi_queue.pop_front();
    }
    return e;
}

uint8_t* FlashData(uint32_t offset)
{
    Runtime&                    r = R();
    std::lock_guard<std::mutex> lock(r.flash_mutex);
    EnsureFlash();
    return r.flash.data() + (offset < kFlashSize ? offset : 0);
}

void FlashErase(uint32_t start, uint32_t end)
{
    Runtime&                    r = R();
    std::lock_guard<std::mutex> lock(r.flash_mutex);
    EnsureFlash();
    end = end < kFlashSize ? end : kFlashSize;
    if(start < end)
        std::memset(r.flash.data() + start, 0xFF, end - start);
}

void FlashWrite(uint32_t address, uint32_t size, const uint8_t* data)
{
    Runtime&                    r = R();
    std::lock_guard<std::mutex> lock(r.flash_mutex);
    EnsureFlash();
    if(address >= kFlashSize)
        return;
    size = address + size <= kFlashSize ? size : kFlashSize - address;
    std::memcpy(r.flash.data() + address, data, size);
    if(address + size > r.flash_used)
        r.flash_used = address + size;
    SaveFlash();
}
} // namespace fbrt
