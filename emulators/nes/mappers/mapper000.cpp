#include "mapper000.h"
#include "../consts.h"

namespace nes {

Mapper000::Mapper000(Cartridge* cartridge) : Mapper(cartridge) {
}

void Mapper000::reset() {
    Mapper::reset();
    // CHR RAM (if no CHR ROM)
    m_chrWritable = m_cartridge->getCHR().size() == CHR_ROM_BANK_SIZE;
    mapPRGRAM();
    mapPRG(0x8000, 32, 0);  // 16 KB of PRG ROM is mirrored
    mapCHR(0x0000, 8, 0);
}

void Mapper000::cpuWrite(u16 address, u8 value) {
    if (address >= 0x6000 && address < 0x8000) {
        writePRGRAM(address, value);
    }
    // ROM writes are ignored
}

} // namespace nes
