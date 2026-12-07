#pragma once

#include "mapper.h"

namespace nes {

// Mapper 0: NROM - No mapper (simple ROM)
class Mapper000 : public Mapper {
public:
    Mapper000(Cartridge* cartridge);
    void reset() override;
    void cpuWrite(u16 address, u8 value) override;
};

} // namespace nes
