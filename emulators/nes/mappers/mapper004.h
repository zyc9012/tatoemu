#pragma once

#include "mapper.h"

namespace nes {

// Mapper 4: MMC3 (TxROM)
class Mapper004 : public Mapper {
public:
    Mapper004(Cartridge* cartridge);
    void reset() override;
    
    void cpuWrite(u16 address, u8 value) override;
    
    void notifyPPUAddress(u16 address) override;
    
    void saveState(Buffer* buf) override;
    void loadState(Buffer* buf) override;
    
protected:
    // Defined here rather than in the .cpp because Mapper074 walks it too.
    template <typename Visit> void visitState(Visit visit) {
        Mapper::visitState(visit);
        visit(m_bankSelect);
        visit(m_bankData);
        visit(m_irqLatch);
        visit(m_irqCounter);
        visit(m_irqEnable);
        visit(m_irqReload);
        visit(m_prgRAMEnable);
        visit(m_a12Low);
        // Saved as the cycles A12 has been low, since the clock it was
        // measured against isn't saved
        u8 a12LowCycles = getA12LowCycles();
        visit(a12LowCycles);
        if constexpr (Visit::loading) {
            setA12LowCycles(a12LowCycles);
        }
    }

    void updateBanks();
    // Maps one 1 KB CHR page; Mapper074 puts some banks in CHR RAM instead
    virtual void mapCHRBank(u16 address, u8 bank);
    void clockIRQCounter();
    u8 getA12LowCycles() const;
    void setA12LowCycles(u8 cycles);
    
    u8 m_bankSelect;
    u8 m_bankData[8];
    
    u8 m_irqLatch;
    u8 m_irqCounter;
    bool m_irqEnable;
    bool m_irqReload;

    // A12 filter: A12 has been low on the PPU bus since this CPU cycle
    bool m_a12Low;
    u64 m_a12LowSince;
    
    bool m_prgRAMEnable;
};

} // namespace nes

