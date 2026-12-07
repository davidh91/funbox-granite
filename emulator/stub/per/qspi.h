// FunBox emulator: host version of libDaisy per/qspi.h.
// The flash is a file per effect (see runtime), so PersistentStorage keeps its
// settings between sessions. Erased flash reads as 0xFF, as on the chip.
#pragma once
#ifndef DSY_QSPI_H
#define DSY_QSPI_H

#include <cstdint>
#include "daisy_core.h"

namespace daisy
{
class QSPIHandle
{
  public:
    enum Result
    {
        OK = 0,
        ERR
    };

    enum Status
    {
        GOOD = 0,
        E_HAL_ERROR,
        E_SWITCHING_MODES,
        E_INVALID_MODE,
    };

    struct Config
    {
        enum Device
        {
            IS25LP080D,
            IS25LP064A,
            DEVICE_LAST,
        };
        enum Mode
        {
            MEMORY_MAPPED,
            INDIRECT_POLLING,
            MODE_LAST,
        };
        Device device = IS25LP064A;
        Mode   mode   = MEMORY_MAPPED;
    };

    Result Init(const Config &config) { return OK; }
    Result DeInit() { return OK; }
    Result WritePage(uint32_t address, uint32_t size, uint8_t *buffer)
    {
        return Write(address, size, buffer);
    }
    Result Write(uint32_t address, uint32_t size, uint8_t *buffer);
    Result Erase(uint32_t start_addr, uint32_t end_addr);
    Result EraseSector(uint32_t address);
    void  *GetData(uint32_t offset = 0);
    const Config &GetConfig() const { return config_; }
    Status GetStatus() { return GOOD; }

  private:
    Config config_;
};
} // namespace daisy

#endif
