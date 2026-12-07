#include "mapper010.h"
#include "../consts.h"

namespace nes {

Mapper010::Mapper010(Cartridge* cartridge)
    : Mapper(cartridge) {
}

void Mapper010::reset() {
    Mapper::reset();
    m_chrWritable = false;  // CHR ROM
    m_prgBank = 0;
    m_chrBank0FD = 0;
    m_chrBank0FE = 0;
    m_chrBank1FD = 0;
    m_chrBank1FE = 0;
    m_latch0 = 0xFE;
    m_latch1 = 0xFE;
    updateBanks();
}

void Mapper010::cpuWrite(u16 address, u8 value) {
    if (address >= 0x6000 && address < 0x8000) {
        writePRGRAM(address, value);
        return;
    }

    if (address >= 0xA000 && address < 0xB000) {
        // PRG bank select
        m_prgBank = value & 0x0F;
    } else if (address >= 0xB000 && address < 0xC000) {
        // CHR bank 0 select ($FD)
        m_chrBank0FD = value;
    } else if (address >= 0xC000 && address < 0xD000) {
        // CHR bank 0 select ($FE)
        m_chrBank0FE = value;
    } else if (address >= 0xD000 && address < 0xE000) {
        // CHR bank 1 select ($FD)
        m_chrBank1FD = value;
    } else if (address >= 0xE000 && address < 0xF000) {
        // CHR bank 1 select ($FE)
        m_chrBank1FE = value;
    } else if (address >= 0xF000) {
        // Mirroring
        m_mirrorMode = (value & 0x01) ? MirrorMode::HORIZONTAL : MirrorMode::VERTICAL;
    }
    updateBanks();
}

u8 Mapper010::readCHR(u16 address) {
    u8 value = Mapper::readCHR(address);

    // Fetching tile $FD or $FE of either half flips that half's latch,
    // after this read
    u16 tile = address & 0x0FF8;
    u8& latch = address < 0x1000 ? m_latch0 : m_latch1;
    u8 newLatch = tile == 0x0FD8 ? 0xFD : tile == 0x0FE8 ? 0xFE : latch;
    if (newLatch != latch) {
        latch = newLatch;
        updateBanks();
    }
    return value;
}

void Mapper010::updateBanks() {
    mapPRGRAM();
    mapPRG(0x8000, 16, m_prgBank);
    mapPRG(0xC000, 16, getPRGBankCount(16) - 1);  // Fixed to last bank

    mapCHR(0x0000, 4, m_latch0 == 0xFD ? m_chrBank0FD : m_chrBank0FE);
    mapCHR(0x1000, 4, m_latch1 == 0xFD ? m_chrBank1FD : m_chrBank1FE);
}

template <typename Visit>
void Mapper010::visitState(Visit visit) {
    Mapper::visitState(visit);
    visit(m_prgBank);
    visit(m_chrBank0FD);
    visit(m_chrBank0FE);
    visit(m_chrBank1FD);
    visit(m_chrBank1FE);
    visit(m_latch0);
    visit(m_latch1);
}

void Mapper010::saveState(Buffer* buf) {
    visitState(StateWriter{buf});
}

void Mapper010::loadState(Buffer* buf) {
    visitState(StateReader{buf});
    updateBanks();
}

} // namespace nes

