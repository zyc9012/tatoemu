#include "mapper025.h"
#include "../consts.h"
#include <cstring>

namespace nes {

Mapper025::Mapper025(Cartridge* cartridge)
    : Mapper(cartridge) {
}

void Mapper025::reset() {
    Mapper::reset();
    std::memset(m_prgBank, 0, sizeof(m_prgBank));
    std::memset(m_chrBank, 0, sizeof(m_chrBank));
    std::memset(m_chrBankHigh, 0, sizeof(m_chrBankHigh));
    m_prgSwapMode = 0;
    m_irqLatch = 0;
    m_irqCounter = 0;
    m_irqPrescaler = 0;
    m_irqPrescalerCounter = 0;
    m_irqEnable = false;
    m_irqEnableOnAck = false;
    m_irqMode = false;
    updateBanks();
}

void Mapper025::updateBanks() {
    u32 prgBanks8k = getPRGBankCount(8);

    mapPRGRAM();

    // PRG banks
    if (m_prgSwapMode & 0x02) {
        // Swap mode: $C000 switchable, $8000 fixed to second-to-last
        mapPRG(0x8000, 8, prgBanks8k - 2);
        mapPRG(0xA000, 8, m_prgBank[1]);
        mapPRG(0xC000, 8, m_prgBank[0]);
    } else {
        // Normal mode: $8000 switchable, $C000 fixed to second-to-last
        mapPRG(0x8000, 8, m_prgBank[0]);
        mapPRG(0xA000, 8, m_prgBank[1]);
        mapPRG(0xC000, 8, prgBanks8k - 2);
    }
    mapPRG(0xE000, 8, prgBanks8k - 1);

    // CHR banks (combine low and high nibbles)
    for (int i = 0; i < 8; i++) {
        u32 bank = m_chrBank[i] | (m_chrBankHigh[i] << 4);
        mapCHR(i * 0x400, 1, bank);
    }
}

void Mapper025::cpuWrite(u16 address, u8 value) {
    if (address >= 0x6000 && address < 0x8000) {
        writePRGRAM(address, value);
        return;
    }
    
    // Mapper 25 (VRC4b/VRC4d) - OR both variants together for compatibility
    // VRC4b: A1, A0 -> A0, A1 (swap)
    // VRC4d: A3, A2 -> A0, A1
    // ORing both values makes most games work
    u16 a0 = ((address >> 1) & 0x01) | ((address >> 3) & 0x01);  // VRC4b: A1, VRC4d: A3
    u16 a1 = ((address >> 0) & 0x01) | ((address >> 2) & 0x01);  // VRC4b: A0, VRC4d: A2
    u16 reg = (address & 0xF000) | (a1 << 1) | a0;
    
    if (reg >= 0x8000 && reg <= 0x8006) {
        m_prgBank[0] = value & 0x1F; 
        updateBanks();
    } else if (reg >= 0x9000 && reg <= 0x9001) {
        switch (value & 0x03) {
            case 0: m_mirrorMode = MirrorMode::VERTICAL; break;
            case 1: m_mirrorMode = MirrorMode::HORIZONTAL; break;
            case 2: m_mirrorMode = MirrorMode::SINGLE_SCREEN_A; break;
            case 3: m_mirrorMode = MirrorMode::SINGLE_SCREEN_B; break;
        }
    } else if (reg >= 0x9002 && reg <= 0x9003) {
        m_prgSwapMode = value;
        updateBanks();
    } else if (reg >= 0xA000 && reg <= 0xA006) {
        m_prgBank[1] = value & 0x1F;
        updateBanks();
    } else if (reg >= 0xB000 && reg <= 0xE006) {
        u8 regNumber = ((((reg >> 12) & 0x07) - 3) << 1) + ((reg >> 1) & 0x01);
        bool lowBits = (reg & 0x01) == 0x00;
        if (lowBits) {
            m_chrBank[regNumber] = value & 0x0F;
        } else {
            m_chrBankHigh[regNumber] = value & 0x1F;
        }
        updateBanks();
    } else if (reg == 0xF000) {
        m_irqLatch = (m_irqLatch & 0xF0) | (value & 0x0F);
        m_cartridge->getCPU()->irq(0);
    } else if (reg == 0xF001) {
        m_irqLatch = (m_irqLatch & 0x0F) | ((value & 0x0F) << 4);
        m_cartridge->getCPU()->irq(0);
    } else if (reg == 0xF002) {
        m_irqEnableOnAck = (value & 0x01) != 0;
        m_irqEnable = (value & 0x02) != 0;
        m_irqMode = (value & 0x04) != 0;
        if (m_irqEnable) {
            m_irqCounter = m_irqLatch;
            m_irqPrescalerCounter = 341;
        }
        m_cartridge->getCPU()->irq(0);
    } else if (reg == 0xF003) {
        m_irqEnable = m_irqEnableOnAck;
        m_cartridge->getCPU()->irq(0);
    }
}

void Mapper025::scanlineCounter() {
    // VRC4 IRQ is clocked per CPU cycle (see clockAudio).
    // Leave empty to avoid double-clocking when Core calls this at PPU scanline time.
}

void Mapper025::clockAudio() {
    if (!m_irqEnable) return;
    
    if (m_irqMode) {
        // Cycle mode: clock every CPU cycle.
        if (m_irqCounter == 0xFF) {
            m_irqCounter = m_irqLatch;
            m_cartridge->getCPU()->irq(1);
        } else {
            m_irqCounter++;
        }
    } else {
        // Scanline mode: divide CPU cycles down to ~341 PPU cycles.
        m_irqPrescalerCounter -= 3;  // 3 PPU cycles per CPU cycle
        if (m_irqPrescalerCounter <= 0) {
            m_irqPrescalerCounter += 341;
            
            if (m_irqCounter == 0xFF) {
                m_irqCounter = m_irqLatch;
                m_cartridge->getCPU()->irq(1);
            } else {
                m_irqCounter++;
            }
        }
    }
}

template <typename Visit>
void Mapper025::visitState(Visit visit) {
    Mapper::visitState(visit);
    visit(m_prgBank);
    visit(m_chrBank);
    visit(m_chrBankHigh);
    visit(m_prgSwapMode);
    visit(m_irqLatch);
    visit(m_irqCounter);
    visit(m_irqPrescaler);
    visit(m_irqPrescalerCounter);
    visit(m_irqEnable);
    visit(m_irqEnableOnAck);
    visit(m_irqMode);
}

void Mapper025::saveState(Buffer* buf) {
    visitState(StateWriter{buf});
}

void Mapper025::loadState(Buffer* buf) {
    visitState(StateReader{buf});
    updateBanks();
}

} // namespace nes

