#include "mapper073.h"
#include "../consts.h"

namespace nes {

Mapper073::Mapper073(Cartridge* cartridge)
    : Mapper(cartridge) {
}

void Mapper073::reset() {
    Mapper::reset();
    m_prgBank = 0;
    m_irqLatch = 0;
    m_irqCounter = 0;
    m_irqEnable = false;
    m_irqEnableOnAck = false;
    m_irqMode = false;
    updateBanks();
}

void Mapper073::updateBanks() {
    mapPRGRAM();
    mapPRG(0x8000, 16, m_prgBank);
    mapPRG(0xC000, 16, getPRGBankCount(16) - 1);  // Fixed to last bank
    mapCHR(0x0000, 8, 0);
}

void Mapper073::cpuWrite(u16 address, u8 value) {
    if (address >= 0x6000 && address < 0x8000) {
        writePRGRAM(address, value);
        return;
    }
    
    switch (address & 0xF000) {
        case 0x8000:
            // IRQ latch bits 0-3
            m_irqLatch = (m_irqLatch & 0xFFF0) | (value & 0x0F);
            break;
        case 0x9000:
            // IRQ latch bits 4-7
            m_irqLatch = (m_irqLatch & 0xFF0F) | ((value & 0x0F) << 4);
            break;
        case 0xA000:
            // IRQ latch bits 8-11
            m_irqLatch = (m_irqLatch & 0xF0FF) | ((value & 0x0F) << 8);
            break;
        case 0xB000:
            // IRQ latch bits 12-15
            m_irqLatch = (m_irqLatch & 0x0FFF) | ((value & 0x0F) << 12);
            break;
        case 0xC000:
            // IRQ control
            m_irqEnableOnAck = (value & 0x01) != 0;
            m_irqEnable = (value & 0x02) != 0;
            m_irqMode = (value & 0x04) != 0;  // 0 = 16-bit, 1 = 8-bit (low byte only)
            if (m_irqEnable) {
                m_irqCounter = m_irqLatch;
            }
            m_cartridge->getCPU()->irq(0);
            break;
        case 0xD000:
            // IRQ acknowledge
            m_irqEnable = m_irqEnableOnAck;
            m_cartridge->getCPU()->irq(0);
            break;
        case 0xF000:
            // PRG bank select
            m_prgBank = value & 0x0F;
            updateBanks();
            break;
    }
}

void Mapper073::scanlineCounter() {
    // VRC3 IRQ is clocked by CPU cycles, not by scanlines/A12 edges.
    // Actual ticking happens in clockAudio() which is run every CPU cycle.
}

void Mapper073::clockAudio() {
    if (!m_irqEnable) {
        return;
    }
    
    // Clock the IRQ counter once per CPU cycle (called from APU::step).
    if (m_irqMode) {
        // 8-bit mode: increment the low byte only
        u8 low = static_cast<u8>(m_irqCounter & 0x00FF);
        low++;
        if (low == 0x00) {
            // Overflow: reload low byte from latch and assert IRQ
            m_irqCounter = (m_irqCounter & 0xFF00) | (m_irqLatch & 0x00FF);
            m_cartridge->getCPU()->irq(1);
        } else {
            m_irqCounter = (m_irqCounter & 0xFF00) | low;
        }
    } else {
        // 16-bit mode: increment full counter
        m_irqCounter++;
        if (m_irqCounter == 0x0000) {
            m_irqCounter = m_irqLatch;
            m_cartridge->getCPU()->irq(1);
        }
    }
}

template <typename Visit>
void Mapper073::visitState(Visit visit) {
    Mapper::visitState(visit);
    visit(m_prgBank);
    visit(m_irqLatch);
    visit(m_irqCounter);
    visit(m_irqEnable);
    visit(m_irqEnableOnAck);
    visit(m_irqMode);
}

void Mapper073::saveState(Buffer* buf) {
    visitState(StateWriter{buf});
}

void Mapper073::loadState(Buffer* buf) {
    visitState(StateReader{buf});
    updateBanks();
}

} // namespace nes

