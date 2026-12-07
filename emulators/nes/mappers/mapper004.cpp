#include "mapper004.h"
#include "../consts.h"
#include <algorithm>
#include <cstring>
namespace nes {

Mapper004::Mapper004(Cartridge* cartridge)
    : Mapper(cartridge) {
}

void Mapper004::reset() {
    Mapper::reset();
    m_bankSelect = 0;
    m_irqLatch = 0;
    m_irqCounter = 0;
    m_irqEnable = false;
    m_irqReload = false;
    m_a12Low = false;
    m_a12LowSince = 0;
    m_prgRAMEnable = true;
    m_bankData[0] = 0;
    m_bankData[1] = 2;
    m_bankData[2] = 4;
    m_bankData[3] = 5;
    m_bankData[4] = 6;
    m_bankData[5] = 7;
    m_bankData[6] = 0;
    m_bankData[7] = 1;
    updateBanks();
}

void Mapper004::updateBanks() {
    u32 prgBanks = getPRGBankCount(8);

    if (m_prgRAMEnable) {
        mapPRGRAM();
    } else {
        mapPRGRAM(nullptr, false);
    }

    // PRG bank layout depends on bit 6 of bank select
    if (m_bankSelect & 0x40) {
        // $C000 swappable, $8000 fixed to second-to-last bank
        mapPRG(0x8000, 8, prgBanks - 2);
        mapPRG(0xA000, 8, m_bankData[7]);
        mapPRG(0xC000, 8, m_bankData[6]);
    } else {
        // $8000 swappable, $C000 fixed to second-to-last bank
        mapPRG(0x8000, 8, m_bankData[6]);
        mapPRG(0xA000, 8, m_bankData[7]);
        mapPRG(0xC000, 8, prgBanks - 2);
    }
    mapPRG(0xE000, 8, prgBanks - 1);

    // CHR bank layout depends on bit 7 of bank select: R0/R1 are 2KB banks at
    // $0000, R2-R5 1KB banks at $1000, or the other way around.
    u16 r0r1 = (m_bankSelect & 0x80) ? 0x1000 : 0x0000;
    u16 r2r5 = r0r1 ^ 0x1000;
    mapCHRBank(r0r1 + 0x0000, m_bankData[0] & 0xFE);
    mapCHRBank(r0r1 + 0x0400, m_bankData[0] | 0x01);
    mapCHRBank(r0r1 + 0x0800, m_bankData[1] & 0xFE);
    mapCHRBank(r0r1 + 0x0C00, m_bankData[1] | 0x01);
    for (u16 i = 0; i < 4; i++) {
        mapCHRBank(r2r5 + i * 0x0400, m_bankData[2 + i]);
    }
}

void Mapper004::mapCHRBank(u16 address, u8 bank) {
    mapCHR(address, 1, bank);
}

void Mapper004::cpuWrite(u16 address, u8 value) {
    if (address >= 0x6000 && address < 0x8000) {
        writePRGRAM(address, value);
    } else if (address >= 0x8000) {
        switch (address & 0xE001) {
            case 0x8000:
                // Bank select
                m_bankSelect = value;
                updateBanks();
                break;
                
            case 0x8001:
                // Bank data
                m_bankData[m_bankSelect & 0x07] = value;
                updateBanks();
                break;
                
            case 0xA000:
                // Mirroring
                if (value & 0x01) {
                    m_mirrorMode = MirrorMode::HORIZONTAL;
                } else {
                    m_mirrorMode = MirrorMode::VERTICAL;
                }
                break;
                
            case 0xA001:
                // PRG RAM protect
                m_prgRAMEnable = (value & 0x80) != 0;
                updateBanks();
                break;
                
            case 0xC000:
                // IRQ latch
                m_irqLatch = value;
                break;
                
            case 0xC001:
                // IRQ reload
                m_irqReload = true;
                m_irqCounter = 0;
                break;
                
            case 0xE000:
                // IRQ disable
                m_irqEnable = false;
                m_cartridge->getCPU()->irq(0);
                break;
                
            case 0xE001:
                // IRQ enable
                m_irqEnable = true;
                break;
        }
    }
}

void Mapper004::notifyPPUAddress(u16 address) {
    if (address & 0x1000) {
        // The counter is clocked by A12 rising after at least three CPU cycles
        // low. This filters out the short dips between background fetches when
        // the background uses $1000, so the clock lands on the sprite fetches
        // (dot ~260) or on the next line's prefetch (dot ~324).
        if (m_a12Low && m_cartridge->getCPUClock() - m_a12LowSince >= 3) {
            clockIRQCounter();
        }
        m_a12Low = false;
    } else if (!m_a12Low) {
        m_a12Low = true;
        m_a12LowSince = m_cartridge->getCPUClock();
    }
}

void Mapper004::clockIRQCounter() {
    if (m_irqCounter == 0 || m_irqReload) {
        m_irqCounter = m_irqLatch;
        m_irqReload = false;
    } else {
        m_irqCounter--;
    }
    
    if (m_irqCounter == 0 && m_irqEnable) {
        m_cartridge->getCPU()->irq(1);
    }
}

u8 Mapper004::getA12LowCycles() const {
    if (!m_a12Low) {
        return 0;
    }
    return static_cast<u8>(std::min<u64>(m_cartridge->getCPUClock() - m_a12LowSince, 0xFF));
}

void Mapper004::setA12LowCycles(u8 cycles) {
    m_a12LowSince = m_cartridge->getCPUClock() - cycles;
}

void Mapper004::saveState(Buffer* buf) {
    visitState(StateWriter{buf});
}

void Mapper004::loadState(Buffer* buf) {
    visitState(StateReader{buf});
    updateBanks();
}

} // namespace nes

