#pragma once

#include "../types.h"
#include "consts.h"
#include <vector>

namespace nes {

// The contents of an iNES or NES 2.0 file
struct ROMImage {
    bool isNES20 = false;
    u16 mapperNumber = 0;          // Up to 4095 for NES 2.0
    u8 subMapper = 0;              // NES 2.0 only
    MirrorMode mirrorMode = MirrorMode::HORIZONTAL;
    bool hasBattery = false;
    bool hasTrainer = false;
    u8 prgBanks = 0;               // 16KB PRG ROM banks, capped at 255 (for display)
    u8 chrBanks = 0;               // 8KB CHR ROM banks, capped at 255; 0 means CHR RAM

    std::vector<u8> prgROM;
    std::vector<u8> chrROM;        // CHR RAM when there is no CHR ROM
    std::vector<u8> prgRAM;        // Also loaded with the trainer, if any
    std::vector<u8> trainer;       // 512 bytes, mapped at $7000-$71FF
};

// Parses an iNES or NES 2.0 file. Logs the reason and returns false if the
// data is malformed.
bool parseINES(const std::vector<u8>& data, ROMImage& image);

} // namespace nes
