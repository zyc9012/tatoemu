#include "mapper163.h"
#include "../consts.h"
#include "../ppu.h"
#include <cstring>

namespace nes {

Mapper163::Mapper163(Cartridge* cartridge)
    : Mapper(cartridge) {
}

void Mapper163::reset() {
    Mapper::reset();
    std::memset(m_registers, 0, sizeof(m_registers));
    m_autoSwitchCHR = false;
    
    // "Initial value of this register is 1, initial value of 'trigger' is 0."
    m_toggle = true;
    m_registers[4] = 0;
    
    m_prgBank = 0;
    m_chrBank0 = 0;
    m_chrBank1 = 0;
    updateBanks();
}

void Mapper163::updateBanks() {
    mapPRGRAM();
    mapPRG(0x8000, 32, m_prgBank);
    mapCHR(0x0000, 4, m_chrBank0);
    mapCHR(0x1000, 4, m_chrBank1);
}

void Mapper163::updateState() {
    // PRG page: (_registers[0] & 0x0F) | ((_registers[2] & 0x0F) << 4)
    m_prgBank = (m_registers[0] & 0x0F) | ((m_registers[2] & 0x0F) << 4);
    
    // Auto-switch CHR: (_registers[0] & 0x80) == 0x80
    m_autoSwitchCHR = (m_registers[0] & 0x80) == 0x80;
}

u8 Mapper163::cpuRead(u16 address) {
    // Register reads ($5000-$5FFF)
    if (address >= 0x5000 && address <= 0x5FFF) {
        switch (address & 0x7700) {
            case 0x5100:
                // Copy protection stuff - based on FCEUX's implementation
                return m_registers[3] | m_registers[1] | m_registers[0] | (m_registers[2] ^ 0xFF);
                
            case 0x5500:
                if (m_toggle) {
                    return m_registers[3] | m_registers[0];
                }
                return 0;
        }
        return 4;  // Default return value
    }
    
    // PRG RAM and ROM
    return Mapper::cpuRead(address);
}

void Mapper163::cpuWrite(u16 address, u8 value) {
    if (address >= 0x6000 && address < 0x8000) {
        writePRGRAM(address, value);
        return;
    }
    
    // Register writes ($5000-$5FFF)
    if (address >= 0x5000 && address <= 0x5FFF) {
        // "(Address is masked with 0x7300, except for 5101)"
        if (address == 0x5101) {
            if (m_registers[4] != 0 && value == 0) {
                // "If the value of this register is changed from nonzero to zero,
                // 'trigger' is toggled (XORed with 1)"
                m_toggle = !m_toggle;
            }
            m_registers[4] = value;
        } else if (address == 0x5100 && value == 6) {
            // Special case: write 6 to $5100 selects PRG bank 3
            m_prgBank = 3;
        } else {
            switch (address & 0x7300) {
                case 0x5000: {
                    m_registers[0] = value;
                    // If bit 7 is clear and scanline < 128, switch CHR banks
                    PPU* ppu = m_cartridge->getPPU();
                    if (!(m_registers[0] & 0x80) && ppu && ppu->getScanline() < 128) {
                        m_chrBank0 = 0;
                        m_chrBank1 = 1;
                    }
                    updateState();
                    break;
                }
                    
                case 0x5100:
                    m_registers[1] = value;
                    if (value == 6) {
                        m_prgBank = 3;
                    }
                    break;
                    
                case 0x5200:
                    m_registers[2] = value;
                    updateState();
                    break;
                    
                case 0x5300:
                    m_registers[3] = value;
                    break;
            }
        }
    }
    updateBanks();
}

u8 Mapper163::readCHR(u16 address) {
    // Handle auto-switch CHR based on scanline (similar to NotifyVramAddressChange)
    if (m_autoSwitchCHR) {
        PPU* ppu = m_cartridge->getPPU();
        if (ppu && ppu->getCycle() > 256) {
            u16 scanline = ppu->getScanline();
            if (scanline == 239 || scanline == 127) {
                u8 bank = scanline == 127 ? 1 : 0;
                if (m_chrBank0 != bank || m_chrBank1 != bank) {
                    m_chrBank0 = bank;
                    m_chrBank1 = bank;
                    updateBanks();
                }
            }
        }
    }

    return Mapper::readCHR(address);
}

template <typename Visit>
void Mapper163::visitState(Visit visit) {
    Mapper::visitState(visit);
    visit(m_registers);
    visit(m_toggle);
    visit(m_autoSwitchCHR);
    visit(m_prgBank);
    visit(m_chrBank0);
    visit(m_chrBank1);
}

void Mapper163::saveState(Buffer* buf) {
    visitState(StateWriter{buf});
}

void Mapper163::loadState(Buffer* buf) {
    visitState(StateReader{buf});
    updateBanks();
}

} // namespace nes
