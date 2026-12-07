#include "mapper069.h"
#include "../consts.h"
#include <cstring>
#include <algorithm>

namespace nes {

Mapper069::Mapper069(Cartridge* cartridge)
    : Mapper(cartridge)
    , m_workRAM(0x8000, 0) {  // 32KB work RAM
}

void Mapper069::reset() {
    Mapper::reset();
    m_chrWritable = false;  // CHR ROM
    m_command = 0;
    m_workRAMValue = 0;
    m_irqEnabled = false;
    m_irqCounterEnabled = false;
    m_irqCounter = 0;
    std::memset(m_chrBanks, 0, sizeof(m_chrBanks));
    std::memset(m_prgBanks, 0, sizeof(m_prgBanks));
    std::fill(m_workRAM.begin(), m_workRAM.end(), 0);
    updateBanks();
    updateWorkRAM();
}

void Mapper069::updateBanks() {
    // PRG: 3 switchable banks at $8000, $A000, $C000, last bank fixed at $E000
    mapPRG(0x8000, 8, m_prgBanks[0]);
    mapPRG(0xA000, 8, m_prgBanks[1]);
    mapPRG(0xC000, 8, m_prgBanks[2]);
    mapPRG(0xE000, 8, getPRGBankCount(8) - 1);
    
    // CHR: 8 banks of 1KB
    for (int i = 0; i < 8; i++) {
        mapCHR(i * 0x400, 1, m_chrBanks[i]);
    }
}

void Mapper069::updateWorkRAM() {
    // Work RAM mapping: $6000-$7FFF
    // Bit 6: Enable work RAM (1 = work RAM, 0 = PRG ROM)
    // Bit 7: When work RAM enabled, access type (1 = ReadWrite, 0 = ReadOnly)
    // Bits 0-5: Page number (0x3F = 6 bits, wraps since we have 32KB = 4 pages of 8KB)
    u8 page = m_workRAMValue & 0x3F;
    if (m_workRAMValue & 0x40) {
        mapPRGRAM(m_workRAM.data() + (page % 4) * 0x2000, (m_workRAMValue & 0x80) != 0);
    } else {
        std::vector<u8>& prg = m_cartridge->getPRG();
        u32 prgBanks = static_cast<u32>(prg.size()) / 0x2000;
        mapPRGRAM(prgBanks > 0 ? prg.data() + (page % prgBanks) * 0x2000 : nullptr, false);
    }
}

void Mapper069::cpuWrite(u16 address, u8 value) {
    if (address >= 0x6000 && address < 0x8000) {
        writePRGRAM(address, value);
    } else if (address >= 0x8000 && address < 0xA000) {
        // Command register ($8000-$9FFF)
        m_command = value & 0x0F;
    } else if (address >= 0xA000 && address < 0xC000) {
        // Data register ($A000-$BFFF)
        switch (m_command) {
            case 0: case 1: case 2: case 3: case 4: case 5: case 6: case 7:
                // CHR bank select (commands 0-7)
                m_chrBanks[m_command] = value;
                updateBanks();
                break;
                
            case 8:
                // Work RAM register
                m_workRAMValue = value;
                updateWorkRAM();
                break;
                
            case 9: case 0xA: case 0xB:
                // PRG bank select (commands 9-A-B)
                m_prgBanks[m_command - 9] = value & 0x3F;
                updateBanks();
                break;
                
            case 0xC:
                // Mirroring
                switch (value & 0x03) {
                    case 0: m_mirrorMode = MirrorMode::VERTICAL; break;
                    case 1: m_mirrorMode = MirrorMode::HORIZONTAL; break;
                    case 2: m_mirrorMode = MirrorMode::SINGLE_SCREEN_A; break;
                    case 3: m_mirrorMode = MirrorMode::SINGLE_SCREEN_B; break;
                }
                break;
                
            case 0xD:
                // IRQ control
                m_irqEnabled = (value & 0x01) != 0;
                m_irqCounterEnabled = (value & 0x80) != 0;
                m_cartridge->getCPU()->irq(0);
                break;
                
            case 0xE:
                // IRQ counter low byte
                m_irqCounter = (m_irqCounter & 0xFF00) | value;
                break;
                
            case 0xF:
                // IRQ counter high byte
                m_irqCounter = (m_irqCounter & 0x00FF) | (static_cast<u16>(value) << 8);
                break;
        }
    } else if (address >= 0xC000 && address < 0xE000) {
        // Audio register ($C000-$DFFF) - not implemented
        (void)value;
    } else if (address >= 0xE000) {
        // Audio register ($E000-$FFFF) - not implemented
        (void)value;
    }
}

void Mapper069::clockAudio() {
    // FME-7 IRQ counter decrements on CPU cycles
    // This is called every CPU cycle from APU::step()
    if (m_irqCounterEnabled) {
        m_irqCounter--;
        // When counter wraps from 0 to 0xFFFF, trigger IRQ if enabled
        if (m_irqCounter == 0xFFFF) {
            if (m_irqEnabled) {
                m_cartridge->getCPU()->irq(1);
            }
        }
    }
}

template <typename Visit>
void Mapper069::visitState(Visit visit) {
    Mapper::visitState(visit);
    visit(m_command);
    visit(m_chrBanks);
    visit(m_prgBanks);
    visit(m_workRAMValue);
    visit(m_irqEnabled);
    visit(m_irqCounterEnabled);
    visit(m_irqCounter);
    
    // Work RAM, sized by the state rather than by the cartridge
    u32 workRAMSize = static_cast<u32>(m_workRAM.size());
    visit(workRAMSize);
    if constexpr (Visit::loading) {
        if (workRAMSize != m_workRAM.size()) {
            m_workRAM.resize(workRAMSize);
        }
    }
    visit.bytes(m_workRAM.data(), workRAMSize);
}

void Mapper069::saveState(Buffer* buf) {
    visitState(StateWriter{buf});
}

void Mapper069::loadState(Buffer* buf) {
    visitState(StateReader{buf});
    
    updateBanks();
    updateWorkRAM();
}

} // namespace nes
