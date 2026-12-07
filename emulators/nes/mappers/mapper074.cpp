#include "mapper074.h"
#include "../consts.h"
#include <cstring>

namespace nes {

Mapper074::Mapper074(Cartridge* cartridge)
    : Mapper004(cartridge) {
}

void Mapper074::reset() {
    Mapper004::reset();
    std::memset(m_chrRAM, 0, sizeof(m_chrRAM));
    std::memset(m_chrRAMBank, false, sizeof(m_chrRAMBank));
    std::memset(m_chrBankValue, 0, sizeof(m_chrBankValue));
    updateBanks();
}

void Mapper074::mapCHRBank(u16 address, u8 bank) {
    u8 page = address >> 10;
    m_chrBankValue[page] = bank;
    m_chrRAMBank[page] = isCHRRAMBank(bank);
    if (m_chrRAMBank[page]) {
        mapCHRPage(address, m_chrRAM + (bank - 0x08) * 0x0400, true);
    } else {
        mapCHR(address, 1, bank);
    }
}

bool Mapper074::isCHRRAMBank(u8 bank) const {
    // Banks 0x08-0x09 use CHR RAM
    return bank >= 0x08 && bank <= 0x09;
}

template <typename Visit>
void Mapper074::visitState(Visit visit) {
    Mapper004::visitState(visit);
    // The CHR RAM this mapper adds on top of MMC3
    visit(m_chrRAMBank);
    visit(m_chrBankValue);
    visit(m_chrRAM);
}

void Mapper074::saveState(Buffer* buf) {
    visitState(StateWriter{buf});
}

void Mapper074::loadState(Buffer* buf) {
    visitState(StateReader{buf});
    updateBanks();
}

} // namespace nes
