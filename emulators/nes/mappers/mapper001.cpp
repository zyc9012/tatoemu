#include "mapper001.h"
#include "../consts.h"

namespace nes {

Mapper001::Mapper001(Cartridge* cartridge)
    : Mapper(cartridge) {
}

void Mapper001::reset() {
    Mapper::reset();
    m_shiftRegister = 0x10;
    m_shiftCount = 0;
    m_lastWriteCycle = 0;
    m_control = 0x0C;  // PRG mode 3, CHR mode 0
    m_chrBank0 = 0;
    m_chrBank1 = 0;
    m_prgBank = 0;
    m_lastCHRReg = 0xA000;
    updateBanks();
}

void Mapper001::updateBanks() {
    u32 prgSize = static_cast<u32>(m_cartridge->getPRG().size());

    // SUROM support: 512KB carts use bit 4 of CHR register for PRG page selection
    u8 prgPageSelect = 0;
    if (prgSize == 0x80000) {
        // Use the last written CHR register to determine PRG page
        u8 extraReg = (m_lastCHRReg == 0xC000 && (m_control & 0x10)) ? m_chrBank1 : m_chrBank0;
        prgPageSelect = extraReg & 0x10;  // bit 4 of CHR register becomes bit 4 of PRG bank select
    }

    mapPRGRAM();

    // PRG bank switching
    u8 prgMode = (m_control >> 2) & 0x03;

    switch (prgMode) {
        case 0:
        case 1:
            // 32KB mode (ignore low bit of bank number)
            mapPRG(0x8000, 16, (m_prgBank & 0xFE) | prgPageSelect);
            mapPRG(0xC000, 16, ((m_prgBank & 0xFE) | prgPageSelect) + 1);
            break;
        case 2:
            // Fix first bank, switch second
            mapPRG(0x8000, 16, 0 | prgPageSelect);
            mapPRG(0xC000, 16, m_prgBank | prgPageSelect);
            break;
        case 3:
            // Switch first bank, fix last
            mapPRG(0x8000, 16, m_prgBank | prgPageSelect);
            mapPRG(0xC000, 16, 0x0F | prgPageSelect);
            break;
    }
    
    // CHR bank switching
    bool chrMode = (m_control & 0x10) != 0;
    
    if (chrMode) {
        // 4KB mode
        mapCHR(0x0000, 4, m_chrBank0);
        mapCHR(0x1000, 4, m_chrBank1);
    } else {
        // 8KB mode
        mapCHR(0x0000, 4, m_chrBank0 & 0x1E);
        mapCHR(0x1000, 4, (m_chrBank0 & 0x1E) + 1);
    }
}

void Mapper001::cpuWrite(u16 address, u8 value) {
    if (address >= 0x6000 && address < 0x8000) {
        writePRGRAM(address, value);
    } else if (address >= 0x8000) {
        u64 currentCycle = m_cartridge->getCPUCycles();
        
        // Ignore consecutive writes (within 2 cycles) unless it's a reset (bit 7 set)
        // This handles read-modify-write instructions like INC/DEC/ASL/LSR/ROL/ROR
        // NOTE: Always update lastWriteCycle, even when filtering
        bool shouldFilter = !(value & 0x80) && (currentCycle - m_lastWriteCycle) < 2;
        m_lastWriteCycle = currentCycle;  // Always update!
        
        if (shouldFilter) {
            return;
        }
        
        // Register writes
        if (value & 0x80) {
            // Reset shift register
            m_shiftRegister = 0x10;
            m_shiftCount = 0;
            m_control |= 0x0C;
            updateBanks();
        } else {
            // Shift in bit
            m_shiftRegister >>= 1;
            m_shiftRegister |= (value & 1) << 4;
            m_shiftCount++;
            
            if (m_shiftCount == 5) {
                // Write to internal register
                u8 reg = (address >> 13) & 0x03;
                
                switch (reg) {
                    case 0:  // $8000-$9FFF: Control
                        m_control = m_shiftRegister;
                        break;
                    case 1:  // $A000-$BFFF: CHR bank 0
                        m_chrBank0 = m_shiftRegister & 0x1F;
                        m_lastCHRReg = address;
                        break;
                    case 2:  // $C000-$DFFF: CHR bank 1
                        m_chrBank1 = m_shiftRegister & 0x1F;
                        m_lastCHRReg = address;
                        break;
                    case 3:  // $E000-$FFFF: PRG bank
                        m_prgBank = m_shiftRegister & 0x0F;
                        break;
                }
                
                m_shiftRegister = 0x10;
                m_shiftCount = 0;
                updateBanks();
            }
        }
    }
}

MirrorMode Mapper001::getMirrorMode() const {
    switch (m_control & 0x03) {
        case 0: return MirrorMode::SINGLE_SCREEN_A;
        case 1: return MirrorMode::SINGLE_SCREEN_B;
        case 2: return MirrorMode::VERTICAL;
        case 3: return MirrorMode::HORIZONTAL;
        default: return MirrorMode::HORIZONTAL;
    }
}

template <typename Visit>
void Mapper001::visitState(Visit visit) {
    Mapper::visitState(visit);
    visit(m_shiftRegister);
    visit(m_shiftCount);
    visit(m_lastWriteCycle);
    visit(m_control);
    visit(m_chrBank0);
    visit(m_chrBank1);
    visit(m_prgBank);
    visit(m_lastCHRReg);
}

void Mapper001::saveState(Buffer* buf) {
    visitState(StateWriter{buf});
}

void Mapper001::loadState(Buffer* buf) {
    visitState(StateReader{buf});
    updateBanks();
}

} // namespace nes

