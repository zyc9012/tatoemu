#include "mapper002.h"
#include "../consts.h"

namespace nes {

Mapper002::Mapper002(Cartridge* cartridge)
    : Mapper(cartridge) {
}

void Mapper002::reset() {
    Mapper::reset();
    m_prgBank = 0;
    updateBanks();
}

void Mapper002::updateBanks() {
    mapPRGRAM();
    mapPRG(0x8000, 16, m_prgBank);
    mapPRG(0xC000, 16, getPRGBankCount(16) - 1);  // Fixed to last bank
    mapCHR(0x0000, 8, 0);
}

void Mapper002::cpuWrite(u16 address, u8 value) {
    if (address >= 0x6000 && address < 0x8000) {
        writePRGRAM(address, value);
    } else if (address >= 0x8000) {
        m_prgBank = value;
        updateBanks();
    }
}

template <typename Visit>
void Mapper002::visitState(Visit visit) {
    Mapper::visitState(visit);
    visit(m_prgBank);
}

void Mapper002::saveState(Buffer* buf) {
    visitState(StateWriter{buf});
}

void Mapper002::loadState(Buffer* buf) {
    visitState(StateReader{buf});
    updateBanks();
}

} // namespace nes
