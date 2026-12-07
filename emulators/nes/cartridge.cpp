#include "cartridge.h"
#include "../config.h"
#include "cpu.h"
#include "ppu.h"
#include "../../utilities/zip_reader.h"
#include "mappers/mapper.h"
#include <set>
#include <utility>

namespace nes {

Cartridge::Cartridge()
    : m_cpu(nullptr)
    , m_ppu(nullptr)
    , m_loaded(false) {
}

Cartridge::~Cartridge() {
    if (m_rom.hasBattery && m_loaded) {
        saveBattery();
    }
}

bool Cartridge::load(const fs::path& filename) {
    const std::string ext = toLower(filename.extension().string());
    std::vector<u8> romData;

    if (ext == ".zip") {
        // Handle ZIP files
        util::ZipReader zip;
        if (!zip.open(filename)) {
            log_error("Failed to open ZIP file: %s", filename.string().c_str());
            return false;
        }

        // Find and extract NES ROM file from ZIP
        std::string romFilename;
        std::set<std::string> extensions = {".nes"};

        if (!zip.findAndExtractFile(extensions, romData, romFilename, true)) {
            zip.close();
            return false;
        }

        zip.close();
        log_info("Extracted %s from ZIP", romFilename.c_str());
    } else {
        // Handle regular files
        FILE* file = fopen(filename.string().c_str(), "rb");
        if (!file) {
            log_error("Failed to open ROM file: %s", filename.string().c_str());
            return false;
        }

        // Read entire file
        fseek(file, 0, SEEK_END);
        size_t file_size = ftell(file);
        fseek(file, 0, SEEK_SET);
        romData.resize(file_size);
        fread(romData.data(), 1, file_size, file);
        fclose(file);
    }
    
    ROMImage rom;
    if (!parseINES(romData, rom)) {
        return false;
    }
    m_rom = std::move(rom);
    
    m_romFilename = filename;
    m_title = filename.stem().string();
    
    m_mapper = Mapper::create(m_rom.mapperNumber, this);
    
    if (!m_mapper) {
        log_error("Unsupported mapper: %d (%d)", m_rom.mapperNumber, m_rom.subMapper);
        return false;
    }
    
    // Load battery-backed RAM if present
    if (m_rom.hasBattery) {
        loadBattery();
    }
    
    m_loaded = true;
    m_mapper->setBaseMirrorMode(m_rom.mirrorMode);
    m_mapper->reset();
    
    logROMInfo();
    
    return true;
}

void Cartridge::logROMInfo() const {
    log_info("Loaded ROM: %s", m_title.c_str());
    log_info("  Format: %s", m_rom.isNES20 ? "NES 2.0" : "iNES");
    log_info("  Mapper: %d (%d)", m_rom.mapperNumber, m_rom.subMapper);
    log_info("  PRG ROM: %d x 16KB", static_cast<int>(m_rom.prgBanks));
    log_info("  CHR ROM: %d x 8KB", static_cast<int>(m_rom.chrBanks));
    
    // Print RAM sizes
    size_t prgRAMSize = m_rom.prgRAM.size();
    if (prgRAMSize > 0) {
        if (prgRAMSize >= 1024) {
            log_info_nn("  PRG RAM: %dKB", static_cast<int>(prgRAMSize / 1024));
        } else {
            log_info_nn("  PRG RAM: %d bytes", static_cast<int>(prgRAMSize));
        }
        if (m_rom.hasBattery) {
            log_info_nn(" (battery-backed)");
        }
        log_info("");
    }
    
    // CHR RAM is only allocated if there's no CHR ROM
    if (m_rom.chrBanks == 0) {
        size_t chrRAMSize = m_rom.chrROM.size();
        if (chrRAMSize > 0) {
            if (chrRAMSize >= 1024) {
                log_info("  CHR RAM: %dKB", static_cast<int>(chrRAMSize / 1024));
            } else {
                log_info("  CHR RAM: %d bytes", static_cast<int>(chrRAMSize));
            }
        }
    }
    
    log_info_nn("  Mirroring: ");
    switch (m_rom.mirrorMode) {
        case MirrorMode::HORIZONTAL:
            log_info_nn("Horizontal");
            break;
        case MirrorMode::VERTICAL:
            log_info_nn("Vertical");
            break;
        case MirrorMode::SINGLE_SCREEN_A:
            log_info_nn("Single Screen A");
            break;
        case MirrorMode::SINGLE_SCREEN_B:
            log_info_nn("Single Screen B");
            break;
        case MirrorMode::FOUR_SCREEN:
            log_info_nn("Four Screen");
            break;
        default:
            log_info_nn("Unknown");
            break;
    }
    log_info("");
    log_info("  Battery: %s", m_rom.hasBattery ? "Yes" : "No");
    log_info("  Trainer: %s", m_rom.hasTrainer ? "Yes" : "No");
}

void Cartridge::reset() {
    m_mapper->reset();
}

u32 Cartridge::getCPUCycles() const {
    return m_cpu->getCycles();
}

u8 Cartridge::cpuRead(u16 address) {
    return m_mapper->cpuRead(address);
}

void Cartridge::cpuWrite(u16 address, u8 value) {
    m_mapper->cpuWrite(address, value);
}

u8 Cartridge::readCHR(u16 address) {
    return m_mapper->readCHR(address);
}

void Cartridge::writeCHR(u16 address, u8 value) {
    m_mapper->writeCHR(address, value);
}

u8 Cartridge::readCIRAM(u16 address) const {
    return m_ppu->readCIRAM(address);
}

void Cartridge::writeCIRAM(u16 address, u8 value) {
    m_ppu->writeCIRAM(address, value);
}

u8* Cartridge::getCIRAM() {
    return m_ppu->getCIRAM();
}

bool Cartridge::readNametable(u16 address, u8& value) {
    return m_mapper->readNametable(address, value);
}

bool Cartridge::writeNametable(u16 address, u8 value) {
    return m_mapper->writeNametable(address, value);
}

MirrorMode Cartridge::getMirrorMode() const {
    return m_mapper->getMirrorMode();
}

void Cartridge::scanlineCounter() {
    m_mapper->scanlineCounter();
}

void Cartridge::clockCPU() {
    m_mapper->clockCPU();
}

void Cartridge::notifyPPUAddress(u16 address) {
    m_mapper->notifyPPUAddress(address);
}

void Cartridge::clockAudio() {
    m_mapper->clockAudio();
}

float Cartridge::getExpansionAudio() const {
    return m_mapper->getAudioOutput();
}

bool Cartridge::hasExpansionAudio() const {
    return m_mapper->hasExpansionAudio();
}

void Cartridge::saveBattery() const {
    if (!::Config::SaveFiles) {
        return;
    }

    if (!m_rom.hasBattery || m_rom.prgRAM.empty()) {
        return;
    }
    
    fs::path savePath = m_romFilename;
    savePath.replace_extension(".sav");
    
    FILE* file = fopen(savePath.string().c_str(), "wb");
    if (file) {
        fwrite(m_rom.prgRAM.data(), 1, m_rom.prgRAM.size(), file);
        fclose(file);
        log_info("Battery data saved to: %s", savePath.string().c_str());
    }
}

void Cartridge::loadBattery() {
    if (!::Config::SaveFiles) {
        return;
    }

    if (!m_rom.hasBattery || m_rom.prgRAM.empty()) {
        return;
    }
    
    fs::path savePath = m_romFilename;
    savePath.replace_extension(".sav");
    
    FILE* file = fopen(savePath.string().c_str(), "rb");
    if (file) {
        fread(m_rom.prgRAM.data(), 1, m_rom.prgRAM.size(), file);
        fclose(file);
        log_info("Battery data loaded from: %s", savePath.string().c_str());
    }
}

template <typename Visit>
void Cartridge::visitState(Visit visit) {
    visit(m_rom.mirrorMode);
    
    // PRG RAM, sized by the state rather than by the cartridge
    u32 prgRAMSize = static_cast<u32>(m_rom.prgRAM.size());
    visit(prgRAMSize);
    if constexpr (Visit::loading) {
        m_rom.prgRAM.resize(prgRAMSize);
    }
    visit.bytes(m_rom.prgRAM.data(), m_rom.prgRAM.size());
    
    // Only CHR RAM belongs in a state; CHR ROM comes from the file
    if (m_rom.chrBanks == 0) {
        u32 chrSize = static_cast<u32>(m_rom.chrROM.size());
        visit(chrSize);
        if constexpr (Visit::loading) {
            m_rom.chrROM.resize(chrSize);
        }
        visit.bytes(m_rom.chrROM.data(), m_rom.chrROM.size());
    }
}

void Cartridge::saveState(Buffer* buf) {
    visitState(StateWriter{buf});
    
    // The mapper is reached through a virtual call, so it walks itself.
    m_mapper->saveState(buf);
}

void Cartridge::loadState(Buffer* buf) {
    visitState(StateReader{buf});
    
    m_mapper->loadState(buf);
}

} // namespace nes
