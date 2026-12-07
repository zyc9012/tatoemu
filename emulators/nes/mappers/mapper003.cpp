#include "mapper003.h"
#include "../consts.h"

namespace nes {

Mapper003::Mapper003(Cartridge* cartridge)
    : Mapper(cartridge) {
}

void Mapper003::reset() {
    Mapper::reset();
    m_chrWritable = false;  // CHR ROM
    m_chrBank = 0;
    updateBanks();
}

void Mapper003::updateBanks() {
    mapPRGRAM();
    mapPRG(0x8000, 32, 0);
    mapCHR(0x0000, 8, m_chrBank);
}

void Mapper003::cpuWrite(u16 address, u8 value) {
    if (address >= 0x6000 && address < 0x8000) {
        writePRGRAM(address, value);
    } else if (address >= 0x8000) {
        m_chrBank = value & 0x03;  // Usually only 2 bits used
        updateBanks();
    }
}

template <typename Visit>
void Mapper003::visitState(Visit visit) {
    Mapper::visitState(visit);
    visit(m_chrBank);
}

void Mapper003::saveState(Buffer* buf) {
    visitState(StateWriter{buf});
}

void Mapper003::loadState(Buffer* buf) {
    visitState(StateReader{buf});
    updateBanks();
}

} // namespace nes
