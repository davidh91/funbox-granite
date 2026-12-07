// FunBox emulator: the C interface between a host (plugin shell, fbrender) and
// an effect library (one per effect, built from the unchanged effect sources).
//
// Threading:
//  - fb_boot() starts the firmware thread, which runs the effect's main().
//  - All other calls come from one host thread (the audio thread), except
//    fb_read_log() and fb_get_led(), which are safe from any thread.
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FB_EFFECT_API_VERSION 1

// Funbox control indices (same order as include/funbox.h)
enum FbSwitch
{
    FB_FOOTSWITCH_1 = 0,
    FB_FOOTSWITCH_2,
    FB_SWITCH_1_LEFT,
    FB_SWITCH_1_RIGHT,
    FB_SWITCH_2_LEFT,
    FB_SWITCH_2_RIGHT,
    FB_SWITCH_3_LEFT,
    FB_SWITCH_3_RIGHT,
    FB_DIP_1,
    FB_DIP_2,
    FB_DIP_3,
    FB_DIP_4,
    FB_NUM_SWITCHES
};

enum FbBootResult
{
    FB_BOOT_OK = 0,            // main() started the audio
    FB_BOOT_NO_AUDIO = 1,      // main() did not call StartAudio() in time
    FB_BOOT_MAIN_RETURNED = 2, // main() returned before StartAudio()
};

typedef struct FbEffectApi
{
    int version; // FB_EFFECT_API_VERSION

    // Start the effect: run main() on the firmware thread until it calls StartAudio().
    // Returns an FbBootResult.
    int (*boot)(void);

    // Audio format that the effect asked for (valid after boot)
    float (*sample_rate)(void);
    int (*block_size)(void);

    // Process exactly one effect block (block_size frames). Non-interleaved stereo.
    // Returns 0 when the effect produced no audio (not started, stopped, reset).
    int (*process_block)(const float* in_l,
                         const float* in_r,
                         float*       out_l,
                         float*       out_r);

    // Controls. knob: 0..5 = Ctrl 1..6, value 0..1. Switch: FbSwitch index.
    void (*set_knob)(int knob, float value);
    void (*set_expression)(float value);
    void (*set_switch)(int sw, int pressed);

    // LED 1 / LED 2 brightness 0..1 (after the gamma of the effect's Led class)
    float (*get_led)(int led);

    // Raw MIDI bytes for the next block. The runtime waits (max ~2 ms) until the
    // effect's main loop has read them, so they land on the correct block.
    void (*push_midi)(const uint8_t* bytes, int len);

    // Console text from PrintLine()/Print() and runtime messages. Returns bytes copied.
    int (*read_log)(char* buf, int max_len);

    // 1 when the effect asked for a reset (ResetToBootloader); the host should reboot it.
    int (*reset_requested)(void);

    // Stop the firmware thread. Returns 1 when the thread ended (the library can be
    // unloaded), 0 when it did not end in time (keep the library loaded).
    int (*shutdown)(void);
} FbEffectApi;

#if defined(_WIN32)
#define FB_EXPORT __declspec(dllexport)
#else
#define FB_EXPORT __attribute__((visibility("default")))
#endif

typedef const FbEffectApi* (*FbGetEffectApiFn)(void);

#ifdef __cplusplus
}
#endif
