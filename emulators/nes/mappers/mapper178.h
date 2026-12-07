#pragma once

#include "mapper.h"

namespace nes {

// Mapper 178: Waixing
class Mapper178 : public Mapper {
public:
    Mapper178(Cartridge* cartridge);
    void reset() override;

    void cpuWrite(u16 address, u8 value) override;

    void saveState(Buffer* buf) override;
    void loadState(Buffer* buf) override;

private:
    template <typename Visit> void visitState(Visit visit);
    void updateBanks();

    u8 m_prgBank;
    u8 m_prgLow; // Low 4 bits of PRG bank
    u8 m_prgHigh; // High bits of PRG bank
};

} // namespace nes