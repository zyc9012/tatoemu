#include "mapper.h"
#include "mapper000.h"
#include "mapper001.h"
#include "mapper002.h"
#include "mapper003.h"
#include "mapper004.h"
#include "mapper005.h"
#include "mapper009.h"
#include "mapper010.h"
#include "mapper019.h"
#include "mapper023.h"
#include "mapper024.h"
#include "mapper025.h"
#include "mapper026.h"
#include "mapper069.h"
#include "mapper073.h"
#include "mapper074.h"
#include "mapper162.h"
#include "mapper163.h"
#include "mapper164.h"
#include "mapper178.h"
#include <algorithm>

namespace nes {

std::array<u8, 0x2000> Mapper::s_unmappedPage{};

Mapper::Mapper(Cartridge* cartridge)
    : m_cartridge(cartridge)
    , m_prgRAMPage(s_unmappedPage.data()) {
    m_prgPages.fill(s_unmappedPage.data());
    m_chrPages.fill(s_unmappedPage.data());
}

u8 Mapper::cpuRead(u16 address) {
    if (address >= 0x8000) {
        return m_prgPages[(address >> 13) & 0x03][address & 0x1FFF];
    }
    if (address >= 0x6000) {
        return m_prgRAMPage[address & 0x1FFF];
    }
    return 0;
}

void Mapper::mapPRG(u16 address, u32 sizeKB, u32 bank) {
    std::vector<u8>& prg = m_cartridge->getPRG();
    if (prg.empty()) {
        return;
    }
    u32 size = static_cast<u32>(prg.size());
    u32 offset = (bank % getPRGBankCount(sizeKB)) * sizeKB * 0x400;
    u32 first = (address - 0x8000) >> 13;
    for (u32 page = 0; page < sizeKB / 8 && first + page < 4; page++) {
        m_prgPages[first + page] = prg.data() + (offset + page * 0x2000) % size;
    }
}

void Mapper::mapCHR(u16 address, u32 sizeKB, u32 bank) {
    if (m_cartridge->getCHR().empty()) {
        return;
    }
    u32 first = (address & 0x1FFF) >> 10;
    for (u32 page = 0; page < sizeKB && first + page < 8; page++) {
        m_chrPages[first + page] = getCHRPage(sizeKB, bank, page);
        m_chrPageWritable[first + page] = m_cartridge->hasCHRRAM();
    }
}

u8* Mapper::getCHRPage(u32 sizeKB, u32 bank, u32 page) const {
    std::vector<u8>& chr = m_cartridge->getCHR();
    if (chr.empty()) {
        return s_unmappedPage.data();
    }
    u32 size = static_cast<u32>(chr.size());
    u32 bankSize = sizeKB * 0x400;
    u32 offset = (bank % std::max<u32>(1, size / bankSize)) * bankSize;
    return chr.data() + (offset + page * 0x400) % size;
}

void Mapper::mapCHRPage(u16 address, u8* page, bool writable) {
    u32 index = (address & 0x1FFF) >> 10;
    m_chrPages[index] = page ? page : s_unmappedPage.data();
    m_chrPageWritable[index] = page && writable;
}

void Mapper::mapPRGPage(u16 address, u8* page) {
    m_prgPages[((address - 0x8000) >> 13) & 0x03] = page ? page : s_unmappedPage.data();
}

u32 Mapper::getPRGBankCount(u32 sizeKB) const {
    return std::max<u32>(1, static_cast<u32>(m_cartridge->getPRG().size()) / (sizeKB * 0x400));
}

void Mapper::mapPRGRAM() {
    std::vector<u8>& ram = m_cartridge->getPRGRAM();
    mapPRGRAM(ram.size() >= 0x2000 ? ram.data() : nullptr, true);
}

void Mapper::mapPRGRAM(u8* page, bool writable) {
    m_prgRAMPage = page ? page : s_unmappedPage.data();
    m_prgRAMWritable = page && writable;
}

void Mapper::writePRGRAM(u16 address, u8 value) {
    if (m_prgRAMWritable) {
        m_prgRAMPage[address & 0x1FFF] = value;
    }
}

std::unique_ptr<Mapper> Mapper::create(u16 number, Cartridge* cartridge) {
    switch (number) {
        case 0: return std::make_unique<Mapper000>(cartridge);
        case 1: return std::make_unique<Mapper001>(cartridge);
        case 2: return std::make_unique<Mapper002>(cartridge);
        case 3: return std::make_unique<Mapper003>(cartridge);
        case 4: return std::make_unique<Mapper004>(cartridge);
        case 5: return std::make_unique<Mapper005>(cartridge);
        case 9: return std::make_unique<Mapper009>(cartridge);
        case 10: return std::make_unique<Mapper010>(cartridge);
        case 19: return std::make_unique<Mapper019>(cartridge);
        case 23: return std::make_unique<Mapper023>(cartridge);
        case 24: return std::make_unique<Mapper024>(cartridge);
        case 25: return std::make_unique<Mapper025>(cartridge);
        case 26: return std::make_unique<Mapper026>(cartridge);
        case 69: return std::make_unique<Mapper069>(cartridge);
        case 73: return std::make_unique<Mapper073>(cartridge);
        case 74: return std::make_unique<Mapper074>(cartridge);
        case 162: return std::make_unique<Mapper162>(cartridge);
        case 163: return std::make_unique<Mapper163>(cartridge);
        case 164: return std::make_unique<Mapper164>(cartridge);
        case 178: return std::make_unique<Mapper178>(cartridge);
        default: return nullptr;
    }
}

} // namespace nes
