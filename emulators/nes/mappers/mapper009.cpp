#include "mapper009.h"
#include "../consts.h"

namespace nes {

Mapper009::Mapper009(Cartridge* cartridge)
    : Mapper(cartridge) {
}

void Mapper009::reset() {
    Mapper::reset();
    m_chrWritable = false;  // CHR ROM
    m_prgBank = 0;
    m_leftLatch = 1;
    m_rightLatch = 1;
    m_leftCHRPage[0] = 0;
    m_leftCHRPage[1] = 0;
    m_rightCHRPage[0] = 0;
    m_rightCHRPage[1] = 0;
    updateBanks();
}

void Mapper009::updateBanks() {
    u32 prgBanks = getPRGBankCount(8);

    mapPRGRAM();
    // $8000 switchable, the last three 8KB banks fixed
    mapPRG(0x8000, 8, m_prgBank);
    mapPRG(0xA000, 8, prgBanks - 3);
    mapPRG(0xC000, 8, prgBanks - 2);
    mapPRG(0xE000, 8, prgBanks - 1);

    mapCHR(0x0000, 4, m_leftCHRPage[m_leftLatch]);
    mapCHR(0x1000, 4, m_rightCHRPage[m_rightLatch]);
}

void Mapper009::cpuWrite(u16 address, u8 value) {
    if (address >= 0x6000 && address < 0x8000) {
        writePRGRAM(address, value);
    } else if (address >= 0xA000 && address < 0xB000) {
        // PRG bank select ($A000-$AFFF)
        m_prgBank = value & 0x0F;
        updateBanks();
    } else if (address >= 0xB000 && address < 0xC000) {
        // Left CHR page 0 ($B000-$BFFF)
        m_leftCHRPage[0] = value & 0x1F;
        if (m_leftLatch == 0) {
            updateBanks();
        }
    } else if (address >= 0xC000 && address < 0xD000) {
        // Left CHR page 1 ($C000-$CFFF)
        m_leftCHRPage[1] = value & 0x1F;
        if (m_leftLatch == 1) {
            updateBanks();
        }
    } else if (address >= 0xD000 && address < 0xE000) {
        // Right CHR page 0 ($D000-$DFFF)
        m_rightCHRPage[0] = value & 0x1F;
        if (m_rightLatch == 0) {
            updateBanks();
        }
    } else if (address >= 0xE000 && address < 0xF000) {
        // Right CHR page 1 ($E000-$EFFF)
        m_rightCHRPage[1] = value & 0x1F;
        if (m_rightLatch == 1) {
            updateBanks();
        }
    } else if (address >= 0xF000) {
        // Mirroring ($F000-$FFFF)
        m_mirrorMode = (value & 0x01) ? MirrorMode::HORIZONTAL : MirrorMode::VERTICAL;
    }
}

u8 Mapper009::readCHR(u16 address) {
    u8 value = Mapper::readCHR(address);

    // Fetching tile $FD or $FE of either half flips that half's latch,
    // after this read
    u16 tile = address & 0x0FF8;
    u8& latch = address < 0x1000 ? m_leftLatch : m_rightLatch;
    u8 newLatch = tile == 0x0FD8 ? 0 : tile == 0x0FE8 ? 1 : latch;
    if (newLatch != latch) {
        latch = newLatch;
        updateBanks();
    }
    return value;
}

template <typename Visit>
void Mapper009::visitState(Visit visit) {
    Mapper::visitState(visit);
    visit(m_prgBank);
    visit(m_leftCHRPage);
    visit(m_rightCHRPage);
    visit(m_leftLatch);
    visit(m_rightLatch);
}

void Mapper009::saveState(Buffer* buf) {
    visitState(StateWriter{buf});
}

void Mapper009::loadState(Buffer* buf) {
    visitState(StateReader{buf});
    updateBanks();
}

} // namespace nes
