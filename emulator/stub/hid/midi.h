// FunBox emulator: host version of libDaisy hid/midi.h (UART MIDI handler).
// The real MidiParser (libDaisy hid/midi_parser.cpp) turns the bytes from the host
// into MidiEvents; this class gives them to the effect's main loop.
#pragma once
#ifndef DSY_MIDI_H
#define DSY_MIDI_H

#include <cstddef>
#include <cstdint>
#include "daisy_core.h"
#include "hid/midi_parser.h" // includes MidiEvent.h (which has no include guard)

namespace daisy
{
class MidiUartTransport
{
  public:
    struct Config
    {
        int     periph = 0;
        Pin     rx;
        Pin     tx;
        uint8_t* rx_buffer      = nullptr;
        size_t   rx_buffer_size = 0;
    };
};

class MidiUartHandler
{
  public:
    struct Config
    {
        MidiUartTransport::Config transport_config;
    };

    void Init(Config config);
    void StartReceive();
    void Listen();
    bool HasEvents() const;
    MidiEvent PopEvent();
    void SendMessage(uint8_t *bytes, size_t size) {}
};

} // namespace daisy

#endif
