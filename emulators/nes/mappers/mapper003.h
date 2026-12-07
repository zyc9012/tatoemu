#pragma once

#include "mapper.h"

namespace nes {

// Mapper 3: CNROM
class Mapper003 : public Mapper {
public:
    Mapper003(Cartridge* cartridge);
    void reset() override;
    
    void cpuWrite(u16 address, u8 value) override;
    
    void saveState(Buffer* buf) override;
    void loadState(Buffer* buf) override;
    
private:
    template <typename Visit> void visitState(Visit visit);
    void updateBanks();

    u8 m_chrBank;
};

} // namespace nes
