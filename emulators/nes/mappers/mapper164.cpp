#include "mapper164.h"
#include "../consts.h"

namespace nes {

Mapper164::Mapper164(Cartridge* cartridge)
    : Mapper(cartridge) {
}

void Mapper164::reset() {
    Mapper::reset();
    m_prgBank = 0x0F;
    updateBanks();
}

void Mapper164::updateBanks() {
    mapPRGRAM();
    mapPRG(0x8000, 32, m_prgBank);
    mapCHR(0x0000, 8, 0);
}

void Mapper164::cpuWrite(u16 address, u8 value) {
    if (address >= 0x6000 && address < 0x8000) {
        writePRGRAM(address, value);
    } else if (address >= 0x5000 && address < 0x6000) {
        switch (address & 0x7300) {
            case 0x5000:
                m_prgBank = (m_prgBank & 0xF0) | (value & 0x0F);
                break;
            case 0x5100:
                m_prgBank = (m_prgBank & 0x0F) | ((value & 0x0F) << 4);
                break;
        }

        updateBanks();
    }
}

template <typename Visit>
void Mapper164::visitState(Visit visit) {
    Mapper::visitState(visit);
    visit(m_prgBank);
    // Bank offsets used to be stored here; keep the space so states still load
    u32 unusedOffsets[2] = {};
    visit(unusedOffsets);
}

void Mapper164::saveState(Buffer* buf) {
    visitState(StateWriter{buf});
}

void Mapper164::loadState(Buffer* buf) {
    visitState(StateReader{buf});
    updateBanks();
}

} // namespace nes