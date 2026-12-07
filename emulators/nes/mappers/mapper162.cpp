#include "mapper162.h"
#include "../consts.h"

namespace nes {

Mapper162::Mapper162(Cartridge* cartridge)
    : Mapper(cartridge) {
}

void Mapper162::reset() {
    Mapper::reset();
    m_regs[0] = 3;
    m_regs[1] = 0;
    m_regs[2] = 0;
    m_regs[3] = 7;
    updateState();
}

void Mapper162::updateState() {
    // PRG banking logic based on regs[3] & 0x5
    u32 prgBank;
    switch (m_regs[3] & 0x5) {
        case 0:
            prgBank = (m_regs[0] & 0x0C) | (m_regs[1] & 0x02) | ((m_regs[2] & 0x0F) << 4);
            break;
        case 1:
            prgBank = (m_regs[0] & 0x0C) | ((m_regs[2] & 0x0F) << 4);
            break;
        case 4:
            prgBank = (m_regs[0] & 0x0E) | ((m_regs[1] >> 1) & 0x01) | ((m_regs[2] & 0x0F) << 4);
            break;
        case 5:
            prgBank = (m_regs[0] & 0x0F) | ((m_regs[2] & 0x0F) << 4);
            break;
        default:
            prgBank = 0;
            break;
    }

    mapPRGRAM();
    mapPRG(0x8000, 32, prgBank);
    mapCHR(0x0000, 8, 0);  // CHR is fixed to bank 0
}

void Mapper162::cpuWrite(u16 address, u8 value) {
    if (address >= 0x6000 && address < 0x8000) {
        writePRGRAM(address, value);
    } else if (address >= 0x5000 && address < 0x6000) {
        // Register write
        m_regs[(address >> 8) & 0x03] = value;
        updateState();
    }
}

template <typename Visit>
void Mapper162::visitState(Visit visit) {
    Mapper::visitState(visit);
    visit(m_regs);
    // Bank offsets used to be stored here; keep the space so states still load
    u32 unusedOffsets[2] = {};
    visit(unusedOffsets);
}

void Mapper162::saveState(Buffer* buf) {
    visitState(StateWriter{buf});
}

void Mapper162::loadState(Buffer* buf) {
    visitState(StateReader{buf});
    updateState();
}

} // namespace nes