#include "mapper178.h"
#include "../consts.h"

namespace nes {

Mapper178::Mapper178(Cartridge* cartridge)
    : Mapper(cartridge) {
}

void Mapper178::reset() {
    Mapper::reset();
    m_prgBank = 0;
    m_prgLow = 0;
    m_prgHigh = 0;
    updateBanks();
}

void Mapper178::updateBanks() {
    mapPRGRAM();
    mapPRG(0x8000, 32, m_prgBank);
    mapCHR(0x0000, 8, 0);
}

void Mapper178::cpuWrite(u16 address, u8 value) {
    if (address >= 0x6000 && address < 0x8000) {
        writePRGRAM(address, value);
    } else if (address >= 0x4800 && address <= 0x4802) {
        switch (address & 0x03) {
            case 0: // $4800 - Mirroring control
                m_mirrorMode = (value & 0x01) ? MirrorMode::HORIZONTAL : MirrorMode::VERTICAL;
                break;
            case 1: // $4801 - PRG bank low
                m_prgLow = (value >> 1) & 0x0F;
                m_prgBank = m_prgLow + (m_prgHigh << 2);
                updateBanks();
                break;
            case 2: // $4802 - PRG bank high
                m_prgHigh = value;
                // PRG bank will be updated when $4801 is next written
                break;
        }
    }
}

template <typename Visit>
void Mapper178::visitState(Visit visit) {
    Mapper::visitState(visit);
    visit(m_prgBank);
    visit(m_prgLow);
    visit(m_prgHigh);
}

void Mapper178::saveState(Buffer* buf) {
    visitState(StateWriter{buf});
}

void Mapper178::loadState(Buffer* buf) {
    visitState(StateReader{buf});
    updateBanks();
}

} // namespace nes