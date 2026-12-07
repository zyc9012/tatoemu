#include "ines.h"
#include <algorithm>

namespace nes {

bool parseINES(const std::vector<u8>& data, ROMImage& image) {
    if (data.size() < INES_HEADER_SIZE) {
        log_error("ROM file too small");
        return false;
    }
    
    // Check for "NES\x1A" magic bytes
    if (data[0] != 'N' || data[1] != 'E' || data[2] != 'S' || data[3] != 0x1A) {
        log_error("Invalid iNES header");
        return false;
    }
    
    // Check if this is NES 2.0 format
    // NES 2.0 is detected by: (Byte7 & 0x0C) == 0x08
    u8 flags7 = data[7];
    image.isNES20 = ((flags7 & 0x0C) == 0x08);
    
    u8 prgCount = data[4];
    u8 chrCount = data[5];
    u8 flags6 = data[6];
    
    // Mapper number
    if (image.isNES20) {
        // NES 2.0: Mapper = ((Byte8 & 0x0F) << 8) | (Byte7 & 0xF0) | (Byte6 >> 4)
        u8 byte8 = data[8];
        image.mapperNumber = ((byte8 & 0x0F) << 8) | (flags7 & 0xF0) | (flags6 >> 4);
        image.subMapper = (byte8 & 0xF0) >> 4;
    } else {
        // iNES: Mapper = (Byte7 & 0xF0) | (Byte6 >> 4)
        image.mapperNumber = (flags7 & 0xF0) | (flags6 >> 4);
        image.subMapper = 0;
    }
    
    // Mirroring
    if (flags6 & 0x08) {
        image.mirrorMode = MirrorMode::FOUR_SCREEN;
    } else if (flags6 & 0x01) {
        image.mirrorMode = MirrorMode::VERTICAL;
    } else {
        image.mirrorMode = MirrorMode::HORIZONTAL;
    }
    
    // Battery-backed RAM
    image.hasBattery = (flags6 & 0x02) != 0;
    
    // Trainer
    image.hasTrainer = (flags6 & 0x04) != 0;
    
    // Calculate PRG ROM size
    size_t prgSize;
    if (image.isNES20) {
        u8 byte9 = data[9];
        if ((byte9 & 0x0F) == 0x0F) {
            // Exponential format: size = (2^exponent) * (multiplier * 2 + 1)
            u8 exponent = prgCount >> 2;
            u8 multiplier = prgCount & 0x03;
            if (exponent > 60) {
                log_error("Unsupported PRG ROM size (exponent too large)");
                return false;
            }
            u64 multiplierValue = multiplier * 2 + 1;
            u64 size = multiplierValue * (static_cast<u64>(1) << exponent);
            if (size > 0xFFFFFFFF) {
                log_error("Unsupported PRG ROM size (too large)");
                return false;
            }
            prgSize = static_cast<size_t>(size);
            size_t banks = (prgSize + PRG_ROM_BANK_SIZE - 1) / PRG_ROM_BANK_SIZE;
            image.prgBanks = (banks > 255) ? 255 : static_cast<u8>(banks);
        } else {
            // Linear format: size = (((Byte9 & 0x0F) << 8) | PrgCount) * 0x4000
            u16 banks = ((byte9 & 0x0F) << 8) | prgCount;
            prgSize = banks * PRG_ROM_BANK_SIZE;
            image.prgBanks = (banks > 255) ? 255 : static_cast<u8>(banks);
        }
    } else {
        // iNES format
        if (prgCount == 0) {
            prgSize = 256 * PRG_ROM_BANK_SIZE;  // 0 means 256 banks
            image.prgBanks = 255;  // Cap at 255 for display (actual size is correct)
        } else {
            prgSize = prgCount * PRG_ROM_BANK_SIZE;
            image.prgBanks = prgCount;
        }
    }
    
    // Calculate CHR ROM size
    size_t chrSize;
    if (image.isNES20) {
        u8 byte9 = data[9];
        if ((byte9 & 0xF0) == 0xF0) {
            // Exponential format: size = (2^exponent) * (multiplier * 2 + 1)
            u8 exponent = chrCount >> 2;
            u8 multiplier = chrCount & 0x03;
            if (exponent > 60) {
                log_error("Unsupported CHR ROM size (exponent too large)");
                return false;
            }
            u64 multiplierValue = multiplier * 2 + 1;
            u64 size = multiplierValue * (static_cast<u64>(1) << exponent);
            if (size > 0xFFFFFFFF) {
                log_error("Unsupported CHR ROM size (too large)");
                return false;
            }
            chrSize = static_cast<size_t>(size);
            size_t banks = (chrSize + CHR_ROM_BANK_SIZE - 1) / CHR_ROM_BANK_SIZE;
            image.chrBanks = (banks > 255) ? 255 : static_cast<u8>(banks);
        } else {
            // Linear format: size = (((Byte9 & 0xF0) << 4) | ChrCount) * 0x2000
            u16 banks = ((byte9 & 0xF0) << 4) | chrCount;
            chrSize = banks * CHR_ROM_BANK_SIZE;
            image.chrBanks = (banks > 255) ? 255 : static_cast<u8>(banks);
        }
    } else {
        // iNES format
        chrSize = chrCount * CHR_ROM_BANK_SIZE;
        image.chrBanks = chrCount;
    }
    
    // Calculate PRG RAM sizes (NES 2.0)
    size_t prgRAMSize = 0x2000;  // Default 8KB
    if (image.isNES20) {
        u8 byte10 = data[10];
        // Work RAM (non-battery): lower nibble
        u8 workRAMExp = byte10 & 0x0F;
        size_t workRAMSize = 0;
        if (workRAMExp > 0) {
            workRAMSize = 128 * (static_cast<size_t>(1) << (workRAMExp - 1));
        }
        // Save RAM (battery): upper nibble
        u8 saveRAMExp = (byte10 & 0xF0) >> 4;
        size_t saveRAMSize = 0;
        if (saveRAMExp > 0) {
            saveRAMSize = 128 * (static_cast<size_t>(1) << (saveRAMExp - 1));
        }
        // Use the larger of the two, or default to 8KB if both are 0
        prgRAMSize = (workRAMSize > 0 || saveRAMSize > 0) ? 
                     std::max(workRAMSize, saveRAMSize) : 0x2000;
    }
    
    // Calculate CHR RAM sizes (NES 2.0)
    size_t chrRAMSize = 0;
    if (image.isNES20) {
        u8 byte11 = data[11];
        // CHR RAM: lower nibble
        u8 chrRAMExp = byte11 & 0x0F;
        if (chrRAMExp > 0) {
            chrRAMSize = 128 * (static_cast<size_t>(1) << (chrRAMExp - 1));
        }
        // Save CHR RAM: upper nibble (for battery-backed CHR RAM)
        u8 saveCHRRAMExp = (byte11 & 0xF0) >> 4;
        if (saveCHRRAMExp > 0) {
            size_t saveCHRRAMSize = 128 * (static_cast<size_t>(1) << (saveCHRRAMExp - 1));
            if (saveCHRRAMSize > chrRAMSize) {
                chrRAMSize = saveCHRRAMSize;
            }
        }
    }
    
    // Calculate data offsets
    size_t offset = INES_HEADER_SIZE;
    if (image.hasTrainer) {
        // Load trainer data (512 bytes, mapped at $7000-$71FF)
        if (offset + 512 > data.size()) {
            log_error("Trainer data too small");
            return false;
        }
        image.trainer.assign(data.begin() + offset, data.begin() + offset + 512);
        offset += 512;
    }
    
    // PRG ROM
    if (offset + prgSize > data.size()) {
        log_error("PRG ROM data too small");
        return false;
    }
    image.prgROM.assign(data.begin() + offset, data.begin() + offset + prgSize);
    offset += prgSize;
    
    // CHR ROM (or allocate CHR RAM)
    if (chrSize > 0) {
        if (offset + chrSize > data.size()) {
            log_error("CHR ROM data too small");
            return false;
        }
        image.chrROM.assign(data.begin() + offset, data.begin() + offset + chrSize);
    } else {
        // Allocate CHR RAM (use NES 2.0 size if specified, otherwise default 8KB)
        size_t allocatedCHRRAMSize = (chrRAMSize > 0) ? chrRAMSize : CHR_ROM_BANK_SIZE;
        image.chrROM.resize(allocatedCHRRAMSize, 0);
    }
    
    // Allocate PRG RAM
    image.prgRAM.resize(prgRAMSize, 0);
    
    // Load trainer into PRG RAM at offset 0x1000 ($7000-$71FF in $6000-$7FFF range)
    if (image.hasTrainer && image.prgRAM.size() >= 0x2000 && image.trainer.size() > 0) {
        std::copy(image.trainer.begin(), image.trainer.end(), image.prgRAM.begin() + 0x1000);
    }
    
    return true;
}

} // namespace nes
