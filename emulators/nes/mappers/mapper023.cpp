#include "mapper023.h"
#include "../consts.h"
#include <cstring>

namespace nes {

Mapper023::Mapper023(Cartridge* cartridge)
    : Mapper(cartridge) {
}

void Mapper023::reset() {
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

void Mapper023::updateBanks() {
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
        u8 bank = m_chrBank[i] | (m_chrBankHigh[i] << 4);
        mapCHR(i * 0x400, 1, bank);
    }
}

void Mapper023::cpuWrite(u16 address, u8 value) {
    if (address >= 0x6000 && address < 0x8000) {
        writePRGRAM(address, value);
        return;
    }
    
    // VRC2b/VRC4 address line mapping: A0 and A1 swapped
    // Mapper 23 uses A0 and A1 directly
    u16 reg = (address & 0xF000) | ((address & 0x03));
    
    switch (reg) {
        case 0x8000: case 0x8001: case 0x8002: case 0x8003:
            m_prgBank[0] = value & 0x1F;
            updateBanks();
            break;
            
        case 0x9000: case 0x9001:
            switch (value & 0x03) {
                case 0: m_mirrorMode = MirrorMode::VERTICAL; break;
                case 1: m_mirrorMode = MirrorMode::HORIZONTAL; break;
                case 2: m_mirrorMode = MirrorMode::SINGLE_SCREEN_A; break;
                case 3: m_mirrorMode = MirrorMode::SINGLE_SCREEN_B; break;
            }
            break;
            
        case 0x9002: case 0x9003:
            m_prgSwapMode = value;
            updateBanks();
            break;
            
        case 0xA000: case 0xA001: case 0xA002: case 0xA003:
            m_prgBank[1] = value & 0x1F;
            updateBanks();
            break;
            
        case 0xB000:
            m_chrBank[0] = value & 0x0F;
            updateBanks();
            break;
        case 0xB001:
            m_chrBankHigh[0] = value & 0x1F;
            updateBanks();
            break;
        case 0xB002:
            m_chrBank[1] = value & 0x0F;
            updateBanks();
            break;
        case 0xB003:
            m_chrBankHigh[1] = value & 0x1F;
            updateBanks();
            break;
            
        case 0xC000:
            m_chrBank[2] = value & 0x0F;
            updateBanks();
            break;
        case 0xC001:
            m_chrBankHigh[2] = value & 0x1F;
            updateBanks();
            break;
        case 0xC002:
            m_chrBank[3] = value & 0x0F;
            updateBanks();
            break;
        case 0xC003:
            m_chrBankHigh[3] = value & 0x1F;
            updateBanks();
            break;
            
        case 0xD000:
            m_chrBank[4] = value & 0x0F;
            updateBanks();
            break;
        case 0xD001:
            m_chrBankHigh[4] = value & 0x1F;
            updateBanks();
            break;
        case 0xD002:
            m_chrBank[5] = value & 0x0F;
            updateBanks();
            break;
        case 0xD003:
            m_chrBankHigh[5] = value & 0x1F;
            updateBanks();
            break;
            
        case 0xE000:
            m_chrBank[6] = value & 0x0F;
            updateBanks();
            break;
        case 0xE001:
            m_chrBankHigh[6] = value & 0x1F;
            updateBanks();
            break;
        case 0xE002:
            m_chrBank[7] = value & 0x0F;
            updateBanks();
            break;
        case 0xE003:
            m_chrBankHigh[7] = value & 0x1F;
            updateBanks();
            break;
            
        case 0xF000:
            m_irqLatch = (m_irqLatch & 0xF0) | (value & 0x0F);
            m_cartridge->getCPU()->irq(0);
            break;
        case 0xF001:
            m_irqLatch = (m_irqLatch & 0x0F) | ((value & 0x0F) << 4);
            m_cartridge->getCPU()->irq(0);
            break;
        case 0xF002:
            m_irqEnableOnAck = (value & 0x01) != 0;
            m_irqEnable = (value & 0x02) != 0;
            m_irqMode = (value & 0x04) != 0;
            if (m_irqEnable) {
                m_irqCounter = m_irqLatch;
                m_irqPrescalerCounter = 341;
            }
            m_cartridge->getCPU()->irq(0);
            break;
        case 0xF003:
            m_irqEnable = m_irqEnableOnAck;
            m_cartridge->getCPU()->irq(0);
            break;
    }
}

void Mapper023::clockCPU() {
    // The VRC4 IRQ counts CPU cycles, including during vblank and with
    // rendering off. Scanline mode just divides them down by 341/3.
    if (!m_irqEnable) return;

    if (!m_irqMode) {
        m_irqPrescalerCounter -= 3;
        if (m_irqPrescalerCounter > 0) {
            return;
        }
        m_irqPrescalerCounter += 341;
    }

    if (m_irqCounter == 0xFF) {
        m_irqCounter = m_irqLatch;
        m_cartridge->getCPU()->irq(1);
    } else {
        m_irqCounter++;
    }
}

template <typename Visit>
void Mapper023::visitState(Visit visit) {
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

void Mapper023::saveState(Buffer* buf) {
    visitState(StateWriter{buf});
}

void Mapper023::loadState(Buffer* buf) {
    visitState(StateReader{buf});
    updateBanks();
}

} // namespace nes

