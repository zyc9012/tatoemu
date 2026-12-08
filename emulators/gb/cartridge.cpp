#include "cartridge.h"
#include "../config.h"
#include "../../utilities/zip_reader.h"
#include <cmath>
#include <filesystem>
#include <set>

namespace gb {

Cartridge::Cartridge()
    : m_cartridgeType(0)
    , m_romSize(0)
    , m_ramSize(0)
    , m_loaded(false)
    , m_mbcType(MBCType::ROM_ONLY)
    , m_isGBC(false)
    , m_isGBCOnly(false)
    , m_currentROMBank(1)
    , m_currentRAMBank(0)
    , m_ramEnabled(false)
    , m_bankingMode(0)
    , m_romBankHigh(0)
    , m_rtcRegister(0)
    , m_rtcLatched(false)
    , m_romBankHighBits(0)
    , m_accelX(0)
    , m_accelY(0)
    , m_accelZ(0)
    , m_accelRegister(0)
    , m_accelEnabled(false) {
}

Cartridge::~Cartridge() {
    if (m_loaded && hasBattery()) {
        saveBattery();
    }
}

template <typename Visit>
void Cartridge::visitState(Visit visit) {
    // Cartridge RAM.  A state whose RAM size does not match the loaded
    // cartridge is left alone rather than read back.
    size_t ramSize = m_ram.size();
    visit(ramSize);
    if (ramSize > 0 && ramSize == m_ram.size()) {
        visit.bytes(m_ram.data(), ramSize);
    }

    // MBC state
    visit(m_currentROMBank);
    visit(m_currentRAMBank);
    visit(m_ramEnabled);
    visit(m_bankingMode);

    // MBC-specific state
    visit(m_romBankHigh);
    visit(m_rtcRegister);
    visit(m_rtcLatched);
    visit(m_romBankHighBits);
    visit(m_accelX);
    visit(m_accelY);
    visit(m_accelZ);
    visit(m_accelRegister);
    visit(m_accelEnabled);

    visit(m_rtc);
}

void Cartridge::saveState(Buffer* buf) {
    visitState(StateWriter{buf});
}

void Cartridge::loadState(Buffer* buf) {
    visitState(StateReader{buf});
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

        // Find and extract GB/GBC ROM file from ZIP
        std::string romFilename;
        std::set<std::string> extensions = {".gb", ".gbc"};

        if (!zip.findAndExtractFile(extensions, romData, romFilename, true)) {
            zip.close();
            return false;
        }

        zip.close();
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

    // Copy ROM data to member variable
    m_rom = std::move(romData);

    m_romFilename = filename;
    parseHeader();
    m_loaded = true;

    log_info("Loaded ROM: %s", m_title.c_str());
    log_info("  Cartridge Type: 0x%x", static_cast<int>(m_cartridgeType));
    log_info("  ROM Size: %d KB (0x%x)", static_cast<int>(m_rom.size() / 1024.0), static_cast<int>(m_romSize));
    log_info("  RAM Size: %d KB (0x%x)", static_cast<int>(m_ram.size() / 1024.0), static_cast<int>(m_ramSize));
    log_info("  Mode: %s", (m_isGBCOnly ? "GBC Only" : (m_isGBC ? "GBC Compatible" : "DMG")));
    
    // Load battery save if available
    if (hasBattery()) {
        loadBattery();
    }
    
    return true;
}

void Cartridge::parseHeader() {
    // Check GBC flag at 0x0143
    u8 gbcFlag = m_rom[0x0143];
    m_isGBC = (gbcFlag == 0x80 || gbcFlag == 0xC0);
    m_isGBCOnly = (gbcFlag == 0xC0);

    // Title is at 0x0134-0x0143 (or 0x0134-0x013E for GBC games)
    m_title.clear();
    for (int i = 0x0134; i <= (m_isGBC ? 0x013E : 0x0143) && m_rom[i] != 0; i++) {
        m_title += static_cast<char>(m_rom[i]);
    }

    m_cartridgeType = m_rom[0x0147];
    m_romSize = m_rom[0x0148];
    m_ramSize = m_rom[0x0149];

    // Determine MBC type
    m_mbcType = static_cast<MBCType>(m_cartridgeType);

    // Allocate RAM if needed
    if (m_ramSize > 0) {
        u32 ramBytes = 0;
        switch (m_ramSize) {
            case 0x01: ramBytes = 2048; break;      // 2KB
            case 0x02: ramBytes = 8192; break;      // 8KB
            case 0x03: ramBytes = 32768; break;     // 32KB (4 banks)
            case 0x04: ramBytes = 131072; break;    // 128KB (16 banks)
            case 0x05: ramBytes = 65536; break;     // 64KB (8 banks)
        }
        if (ramBytes > 0) {
            m_ram.resize(ramBytes, 0);
        }
    }
    
    // Special case for MBC2 - 512x4 bits RAM
    if (m_mbcType == MBCType::MBC2 || m_mbcType == MBCType::MBC2_BATTERY) {
        m_ram.resize(512, 0);
    }
    
    // Special case for MBC7 - 256KB RAM
    if (m_mbcType == MBCType::MBC7_SENSOR_RUMBLE_RAM_BATTERY) {
        m_ram.resize(262144, 0); // 256KB
    }
}

u8 Cartridge::read(u16 address) const {
    switch (m_mbcType) {
        case MBCType::ROM_ONLY:
        case MBCType::ROM_RAM:
        case MBCType::ROM_RAM_BATTERY:
            if (address < 0x8000) {
                return m_rom[address];
            } else if (address >= 0xA000 && address < 0xC000 && !m_ram.empty()) {
                return m_ram[address - 0xA000];
            }
            return 0xFF;
            
        case MBCType::MBC1:
        case MBCType::MBC1_RAM:
        case MBCType::MBC1_RAM_BATTERY:
            return readMBC1(address);
            
        case MBCType::MBC2:
        case MBCType::MBC2_BATTERY:
            return readMBC2(address);
            
        case MBCType::MBC3:
        case MBCType::MBC3_RAM:
        case MBCType::MBC3_RAM_BATTERY:
        case MBCType::MBC3_TIMER_BATTERY:
        case MBCType::MBC3_TIMER_RAM_BATTERY:
            return readMBC3(address);
            
        case MBCType::MBC5:
        case MBCType::MBC5_RAM:
        case MBCType::MBC5_RAM_BATTERY:
        case MBCType::MBC5_RUMBLE:
        case MBCType::MBC5_RUMBLE_RAM:
        case MBCType::MBC5_RUMBLE_RAM_BATTERY:
            return readMBC5(address);
            
        case MBCType::MBC7_SENSOR_RUMBLE_RAM_BATTERY:
            return readMBC7(address);
            
        default:
            // Fallback to MBC1 for unknown types
            return readMBC1(address);
    }
}

void Cartridge::write(u16 address, u8 value) {
    switch (m_mbcType) {
        case MBCType::ROM_ONLY:
        case MBCType::ROM_RAM:
        case MBCType::ROM_RAM_BATTERY:
            if (address >= 0xA000 && address < 0xC000 && !m_ram.empty()) {
                m_ram[address - 0xA000] = value;
            }
            break;
            
        case MBCType::MBC1:
        case MBCType::MBC1_RAM:
        case MBCType::MBC1_RAM_BATTERY:
            writeMBC1(address, value);
            break;
            
        case MBCType::MBC2:
        case MBCType::MBC2_BATTERY:
            writeMBC2(address, value);
            break;
            
        case MBCType::MBC3:
        case MBCType::MBC3_RAM:
        case MBCType::MBC3_RAM_BATTERY:
        case MBCType::MBC3_TIMER_BATTERY:
        case MBCType::MBC3_TIMER_RAM_BATTERY:
            writeMBC3(address, value);
            break;
            
        case MBCType::MBC5:
        case MBCType::MBC5_RAM:
        case MBCType::MBC5_RAM_BATTERY:
        case MBCType::MBC5_RUMBLE:
        case MBCType::MBC5_RUMBLE_RAM:
        case MBCType::MBC5_RUMBLE_RAM_BATTERY:
            writeMBC5(address, value);
            break;
            
        case MBCType::MBC7_SENSOR_RUMBLE_RAM_BATTERY:
            writeMBC7(address, value);
            break;
            
        default:
            // Fallback to MBC1 for unknown types
            writeMBC1(address, value);
            break;
    }
}

// MBC1 Implementation
u8 Cartridge::readMBC1(u16 address) const {
    if (address < 0x4000) {
        // ROM Bank 0
        return m_rom[address];
    } else if (address < 0x8000) {
        // Switchable ROM Bank
        u32 romAddress = (m_currentROMBank * 0x4000) + (address - 0x4000);
        if (romAddress < m_rom.size()) {
            return m_rom[romAddress];
        }
        return 0xFF;
    } else if (address >= 0xA000 && address < 0xC000) {
        // External RAM
        if (m_ramEnabled && !m_ram.empty()) {
            u32 ramAddress = (m_currentRAMBank * 0x2000) + (address - 0xA000);
            if (ramAddress < m_ram.size()) {
                return m_ram[ramAddress];
            }
        }
        return 0xFF;
    }
    
    return 0xFF;
}

void Cartridge::writeMBC1(u16 address, u8 value) {
    if (address < 0x2000) {
        // RAM Enable
        m_ramEnabled = (value & 0x0F) == 0x0A;
    } else if (address < 0x4000) {
        // ROM Bank Number (lower 5 bits)
        u8 bank = value & 0x1F;
        if (bank == 0) bank = 1; // Bank 0 maps to bank 1
        m_currentROMBank = (m_currentROMBank & 0xE0) | bank;
    } else if (address < 0x6000) {
        // RAM Bank Number or Upper bits of ROM Bank Number
        if (m_bankingMode == 0) {
            // ROM Banking Mode
            m_currentROMBank = (m_currentROMBank & 0x1F) | ((value & 0x03) << 5);
        } else {
            // RAM Banking Mode
            u8 bank = value & 0x03;
            // Validate RAM bank
            if (!m_ram.empty() && (bank * 0x2000) >= m_ram.size()) {
                log_error("Invalid RAM bank requested: 0x%x", bank);
                bank = (m_ram.size() / 0x2000) - 1;
            }
            m_currentRAMBank = bank;
        }
    } else if (address < 0x8000) {
        // Banking Mode Select
        m_bankingMode = value & 0x01;
    } else if (address >= 0xA000 && address < 0xC000) {
        // External RAM
        if (m_ramEnabled && !m_ram.empty()) {
            u32 ramAddress = (m_currentRAMBank * 0x2000) + (address - 0xA000);
            if (ramAddress < m_ram.size()) {
                m_ram[ramAddress] = value;
            }
        }
    }
}

// MBC1M Implementation (MBC1 with multi-ROM support)
u8 Cartridge::readMBC1M(u16 address) const {
    if (address < 0x4000) {
        // ROM Bank 0 - can be switched in MBC1M
        u8 bank = m_bankingMode ? m_romBankHigh : 0;
        u32 romAddress = (bank * 0x4000) + address;
        if (romAddress < m_rom.size()) {
            return m_rom[romAddress];
        }
        return 0xFF;
    } else if (address < 0x8000) {
        // Switchable ROM Bank
        u32 romAddress = (m_currentROMBank * 0x4000) + (address - 0x4000);
        if (romAddress < m_rom.size()) {
            return m_rom[romAddress];
        }
        return 0xFF;
    } else if (address >= 0xA000 && address < 0xC000) {
        // External RAM
        if (m_ramEnabled && !m_ram.empty()) {
            u32 ramAddress = (m_currentRAMBank * 0x2000) + (address - 0xA000);
            if (ramAddress < m_ram.size()) {
                return m_ram[ramAddress];
            }
        }
        return 0xFF;
    }
    
    return 0xFF;
}

void Cartridge::writeMBC1M(u16 address, u8 value) {
    if (address < 0x2000) {
        // RAM Enable
        m_ramEnabled = (value & 0x0F) == 0x0A;
    } else if (address < 0x4000) {
        // ROM Bank Number (lower 5 bits)
        u8 bank = value & 0x1F;
        if (bank == 0) bank = 1; // Bank 0 maps to bank 1
        m_currentROMBank = (m_currentROMBank & 0xE0) | bank;
    } else if (address < 0x6000) {
        // RAM Bank Number or Upper bits of ROM Bank Number
        if (m_bankingMode == 0) {
            // ROM Banking Mode
            m_currentROMBank = (m_currentROMBank & 0x1F) | ((value & 0x03) << 5);
        } else {
            // RAM Banking Mode
            u8 bank = value & 0x03;
            // Validate RAM bank
            if (!m_ram.empty() && (bank * 0x2000) >= m_ram.size()) {
                log_error("Invalid RAM bank requested: 0x%x", bank);
                bank = (m_ram.size() / 0x2000) - 1;
            }
            m_currentRAMBank = bank;
            m_romBankHigh = value & 0x03; // Also affects ROM bank 0
        }
    } else if (address < 0x8000) {
        // Banking Mode Select
        m_bankingMode = value & 0x01;
    } else if (address >= 0xA000 && address < 0xC000) {
        // External RAM
        if (m_ramEnabled && !m_ram.empty()) {
            u32 ramAddress = (m_currentRAMBank * 0x2000) + (address - 0xA000);
            if (ramAddress < m_ram.size()) {
                m_ram[ramAddress] = value;
            }
        }
    }
}

// MBC2 Implementation (512x4 bits RAM)
u8 Cartridge::readMBC2(u16 address) const {
    if (address < 0x4000) {
        // ROM Bank 0
        return m_rom[address];
    } else if (address < 0x8000) {
        // Switchable ROM Bank
        u32 romAddress = (m_currentROMBank * 0x4000) + (address - 0x4000);
        if (romAddress < m_rom.size()) {
            return m_rom[romAddress];
        }
        return 0xFF;
    } else if (address >= 0xA000 && address < 0xC000) {
        // MBC2 RAM (512x4 bits)
        if (m_ramEnabled && !m_ram.empty()) {
            u16 ramAddress = (address - 0xA000) & 0x1FF; // 512 bytes
            u8 value = m_ram[ramAddress] & 0x0F; // Only lower 4 bits
            return value | 0xF0; // Upper 4 bits are 1
        }
        return 0xFF;
    }
    
    return 0xFF;
}

void Cartridge::writeMBC2(u16 address, u8 value) {
    if (address < 0x2000) {
        // RAM Enable (only if address bit 8 is clear)
        if ((address & 0x0100) == 0) {
            m_ramEnabled = (value & 0x0F) == 0x0A;
        }
    } else if (address < 0x4000) {
        // ROM Bank Number (only if address bit 8 is set)
        if (address & 0x0100) {
            u8 bank = value & 0x0F;
            if (bank == 0) bank = 1; // Bank 0 maps to bank 1
            m_currentROMBank = bank;
        }
    } else if (address >= 0xA000 && address < 0xC000) {
        // MBC2 RAM (512x4 bits)
        if (m_ramEnabled && !m_ram.empty()) {
            u16 ramAddress = (address - 0xA000) & 0x1FF; // 512 bytes
            m_ram[ramAddress] = value & 0x0F; // Only lower 4 bits
        }
    }
}

// MBC3 Implementation (with RTC support)
u8 Cartridge::readMBC3(u16 address) const {
    if (address < 0x4000) {
        // ROM Bank 0
        return m_rom[address];
    } else if (address < 0x8000) {
        // Switchable ROM Bank
        u32 romAddress = (m_currentROMBank * 0x4000) + (address - 0x4000);
        if (romAddress < m_rom.size()) {
            return m_rom[romAddress];
        }
        return 0xFF;
    } else if (address >= 0xA000 && address < 0xC000) {
        // External RAM or RTC
        if (m_ramEnabled) {
            if (m_currentRAMBank <= 0x03 && !m_ram.empty()) {
                // RAM banks 0-3
                u32 ramAddress = (m_currentRAMBank * 0x2000) + (address - 0xA000);
                if (ramAddress < m_ram.size()) {
                    return m_ram[ramAddress];
                }
            } else if (m_currentRAMBank >= 0x08 && m_currentRAMBank <= 0x0C) {
                // RTC registers, held while latched
                if (!m_rtcLatched) {
                    updateRTC();
                }
                switch (m_currentRAMBank) {
                    case 0x08: return m_rtc.seconds;
                    case 0x09: return m_rtc.minutes;
                    case 0x0A: return m_rtc.hours;
                    case 0x0B: return m_rtc.days_low;
                    case 0x0C: return static_cast<u8>((m_rtc.days_high & 0x01) |
                                                      (m_rtc.halt ? 0x40 : 0) |
                                                      (m_rtc.carry ? 0x80 : 0));
                }
            }
        }
        return 0xFF;
    }
    
    return 0xFF;
}

void Cartridge::writeMBC3(u16 address, u8 value) {
    if (address < 0x2000) {
        // RAM Enable
        m_ramEnabled = (value & 0x0F) == 0x0A;
    } else if (address < 0x4000) {
        // ROM Bank Number
        u8 bank = value & 0x7F;
        if (bank == 0) bank = 1; // Bank 0 maps to bank 1
        m_currentROMBank = bank;
    } else if (address < 0x6000) {
        // RAM Bank Number or RTC Register Select
        u8 bank = value;
        // Validate RAM bank (only for RAM banks 0-3, RTC registers 0x08-0x0C are always valid)
        if (bank <= 0x03 && !m_ram.empty() && (bank * 0x2000) >= m_ram.size()) {
            log_error("Invalid RAM bank requested: 0x%x", bank);
            bank = (m_ram.size() / 0x2000) - 1;
        }
        m_currentRAMBank = bank;
    } else if (address < 0x8000) {
        // RTC Latch
        if (value == 0x00) {
            m_rtcLatched = false;
        } else if (value == 0x01) {
            latchRTC();
        }
    } else if (address >= 0xA000 && address < 0xC000) {
        // External RAM or RTC
        if (m_ramEnabled) {
            if (m_currentRAMBank <= 0x03 && !m_ram.empty()) {
                // RAM banks 0-3
                u32 ramAddress = (m_currentRAMBank * 0x2000) + (address - 0xA000);
                if (ramAddress < m_ram.size()) {
                    m_ram[ramAddress] = value;
                }
            } else if (m_currentRAMBank >= 0x08 && m_currentRAMBank <= 0x0C) {
                // RTC registers
                updateRTC();
                switch (m_currentRAMBank) {
                    case 0x08: m_rtc.seconds = value; break;
                    case 0x09: m_rtc.minutes = value; break;
                    case 0x0A: m_rtc.hours = value; break;
                    case 0x0B: m_rtc.days_low = value; break;
                    case 0x0C:
                        // Day bit 8, halt and day counter carry
                        m_rtc.days_high = value & 0x01;
                        m_rtc.halt = (value >> 6) & 1;
                        m_rtc.carry = (value >> 7) & 1;
                        break;
                }
            }
        }
    }
}

// MBC30 Implementation (MBC3 variant with larger ROM/RAM)
u8 Cartridge::readMBC30(u16 address) const {
    return readMBC3(address); // Same as MBC3
}

void Cartridge::writeMBC30(u16 address, u8 value) {
    writeMBC3(address, value); // Same as MBC3
}

// MBC5 Implementation (up to 8MB ROM and 128KB RAM)
u8 Cartridge::readMBC5(u16 address) const {
    if (address < 0x4000) {
        // ROM Bank 0
        return m_rom[address];
    } else if (address < 0x8000) {
        // Switchable ROM Bank
        u16 bank = m_currentROMBank | (m_romBankHighBits << 8);
        u32 romAddress = (bank * 0x4000) + (address - 0x4000);
        if (romAddress < m_rom.size()) {
            return m_rom[romAddress];
        }
        return 0xFF;
    } else if (address >= 0xA000 && address < 0xC000) {
        // External RAM
        if (m_ramEnabled && !m_ram.empty()) {
            u32 ramAddress = (m_currentRAMBank * 0x2000) + (address - 0xA000);
            if (ramAddress < m_ram.size()) {
                return m_ram[ramAddress];
            }
        }
        return 0xFF;
    }
    
    return 0xFF;
}

void Cartridge::writeMBC5(u16 address, u8 value) {
    if (address < 0x2000) {
        // RAM Enable
        m_ramEnabled = (value & 0x0F) == 0x0A;
    } else if (address < 0x4000) {
        if (address < 0x3000) {
            // ROM Bank Number (lower 8 bits)
            m_currentROMBank = value;
        } else {
            // ROM Bank Number (upper bit)
            m_romBankHighBits = value & 0x01;
        }
        // Check if bank exceeds ROM size
        u16 bank = m_currentROMBank | (m_romBankHighBits << 8);
        u16 maxBank = (m_rom.size() / 0x4000) - 1;
        if (bank > maxBank) {
            log_error("Invalid ROM bank requested: 0x%x", bank);
            bank = maxBank;
            m_currentROMBank = bank & 0xFF;
            m_romBankHighBits = (bank >> 8) & 0x01;
        }
    } else if (address < 0x6000) {
        // RAM Bank Number
        u8 bank = value & 0x0F;
        // Validate RAM bank
        if (!m_ram.empty() && (bank * 0x2000) >= m_ram.size()) {
            log_error("Invalid RAM bank requested: 0x%x", bank);
            bank = (m_ram.size() / 0x2000) - 1;
        }
        m_currentRAMBank = bank;
    } else if (address >= 0xA000 && address < 0xC000) {
        // External RAM
        if (m_ramEnabled && !m_ram.empty()) {
            u32 ramAddress = (m_currentRAMBank * 0x2000) + (address - 0xA000);
            if (ramAddress < m_ram.size()) {
                m_ram[ramAddress] = value;
            }
        }
    }
}

// MBC7 Implementation (with accelerometer and 256KB RAM)
u8 Cartridge::readMBC7(u16 address) const {
    if (address < 0x4000) {
        // ROM Bank 0
        return m_rom[address];
    } else if (address < 0x8000) {
        // Switchable ROM Bank
        u32 romAddress = (m_currentROMBank * 0x4000) + (address - 0x4000);
        if (romAddress < m_rom.size()) {
            return m_rom[romAddress];
        }
        return 0xFF;
    } else if (address >= 0xA000 && address < 0xC000) {
        // External RAM or Accelerometer
        if (m_ramEnabled) {
            if (m_currentRAMBank <= 0x0F && !m_ram.empty()) {
                // RAM banks 0-15
                u32 ramAddress = (m_currentRAMBank * 0x2000) + (address - 0xA000);
                if (ramAddress < m_ram.size()) {
                    return m_ram[ramAddress];
                }
            } else if (m_currentRAMBank == 0x10) {
                // Accelerometer register
                switch (m_accelRegister) {
                    case 0x00: return (m_accelX >> 8) & 0xFF;
                    case 0x01: return m_accelX & 0xFF;
                    case 0x02: return (m_accelY >> 8) & 0xFF;
                    case 0x03: return m_accelY & 0xFF;
                    case 0x04: return (m_accelZ >> 8) & 0xFF;
                    case 0x05: return m_accelZ & 0xFF;
                    default: return 0xFF;
                }
            }
        }
        return 0xFF;
    }
    
    return 0xFF;
}

void Cartridge::writeMBC7(u16 address, u8 value) {
    if (address < 0x2000) {
        // RAM Enable
        m_ramEnabled = (value & 0x0F) == 0x0A;
    } else if (address < 0x4000) {
        // ROM Bank Number
        u8 bank = value & 0x7F;
        if (bank == 0) bank = 1; // Bank 0 maps to bank 1
        m_currentROMBank = bank;
    } else if (address < 0x6000) {
        // RAM Bank Number or Accelerometer Register Select
        u8 bank = value;
        // Validate RAM bank (only for RAM banks 0-15, accelerometer register 0x10 is always valid)
        if (bank <= 0x0F && !m_ram.empty() && (bank * 0x2000) >= m_ram.size()) {
            log_error("Invalid RAM bank requested: 0x%x", bank);
            bank = (m_ram.size() / 0x2000) - 1;
        }
        m_currentRAMBank = bank;
        if (value <= 0x05) {
            m_accelRegister = value;
        }
    } else if (address >= 0xA000 && address < 0xC000) {
        // External RAM or Accelerometer
        if (m_ramEnabled) {
            if (m_currentRAMBank <= 0x0F && !m_ram.empty()) {
                // RAM banks 0-15
                u32 ramAddress = (m_currentRAMBank * 0x2000) + (address - 0xA000);
                if (ramAddress < m_ram.size()) {
                    m_ram[ramAddress] = value;
                }
            } else if (m_currentRAMBank == 0x10) {
                // Accelerometer control
                if (address == 0xA000) {
                    m_accelEnabled = (value & 0x01) != 0;
                }
            }
        }
    }
}

// RTC Helper Functions
void Cartridge::updateRTC() const {
    std::time_t now = Config::currentTime();
    if (m_rtc.halt) {
        // A halted clock doesn't count the time
        m_rtc.lastUpdate = now;
        return;
    }

    std::time_t elapsed = now - m_rtc.lastUpdate;
    if (elapsed <= 0) {
        return;
    }
    m_rtc.lastUpdate = now;

    const u64 seconds = m_rtc.seconds + static_cast<u64>(elapsed);
    const u64 minutes = m_rtc.minutes + seconds / 60;
    const u64 hours = m_rtc.hours + minutes / 60;
    u64 days = ((static_cast<u64>(m_rtc.days_high & 0x01) << 8) | m_rtc.days_low) + hours / 24;
    if (days >= 512) {
        m_rtc.carry = 1;
        days %= 512;
    }

    m_rtc.seconds = static_cast<u8>(seconds % 60);
    m_rtc.minutes = static_cast<u8>(minutes % 60);
    m_rtc.hours = static_cast<u8>(hours % 24);
    m_rtc.days_low = static_cast<u8>(days & 0xFF);
    m_rtc.days_high = static_cast<u8>(days >> 8);
}

void Cartridge::latchRTC() const {
    updateRTC();
    m_rtcLatched = true;
}

// Battery Save/Load Functions
bool Cartridge::hasBattery() const {
    return m_mbcType == MBCType::MBC1_RAM_BATTERY ||
           m_mbcType == MBCType::MBC2_BATTERY ||
           m_mbcType == MBCType::ROM_RAM_BATTERY ||
           m_mbcType == MBCType::MMM01_RAM_BATTERY ||
           m_mbcType == MBCType::MBC3_TIMER_BATTERY ||
           m_mbcType == MBCType::MBC3_TIMER_RAM_BATTERY ||
           m_mbcType == MBCType::MBC3_RAM_BATTERY ||
           m_mbcType == MBCType::MBC5_RAM_BATTERY ||
           m_mbcType == MBCType::MBC5_RUMBLE_RAM_BATTERY ||
           m_mbcType == MBCType::MBC7_SENSOR_RUMBLE_RAM_BATTERY;
}

bool Cartridge::hasRTC() const {
    return m_mbcType == MBCType::MBC3_TIMER_BATTERY ||
           m_mbcType == MBCType::MBC3_TIMER_RAM_BATTERY;
}

namespace {

// The clock follows the RAM in the .sav file, laid out the way VBA-M and BGB
// write it: the five clock registers, their latched copies, each as a
// little-endian u32, then the Unix time they were taken at as a u64.
constexpr size_t RTC_FOOTER_SIZE = 48;

void putLE(u8* out, u64 value, u32 bytes) {
    for (u32 i = 0; i < bytes; i++) {
        out[i] = static_cast<u8>(value >> (i * 8));
    }
}

u64 getLE(const u8* in, u32 bytes) {
    u64 value = 0;
    for (u32 i = 0; i < bytes; i++) {
        value |= static_cast<u64>(in[i]) << (i * 8);
    }
    return value;
}

} // namespace

void Cartridge::saveBattery() const {
    if (!::Config::SaveFiles) {
        return;
    }

    if ((m_ram.empty() && !hasRTC()) || m_romFilename.empty()) {
        return; // Nothing to save or ROM filename unavailable
    }
    
    fs::path savPath = m_romFilename;
    savPath.replace_extension(".sav");
    
    FILE* file = fopen(savPath.string().c_str(), "wb");
    if (!file) {
        log_error("Failed to create save file: %s", savPath.string().c_str());
        return;
    }
    
    // Write RAM data
    fwrite(m_ram.data(), 1, m_ram.size(), file);

    if (hasRTC()) {
        updateRTC();
        const u8 registers[5] = {
            m_rtc.seconds, m_rtc.minutes, m_rtc.hours, m_rtc.days_low,
            static_cast<u8>((m_rtc.days_high & 0x01) | (m_rtc.halt ? 0x40 : 0) |
                            (m_rtc.carry ? 0x80 : 0)),
        };
        u8 footer[RTC_FOOTER_SIZE];
        for (u32 i = 0; i < 5; i++) {
            putLE(&footer[i * 4], registers[i], 4);
            putLE(&footer[20 + i * 4], registers[i], 4);
        }
        putLE(&footer[40], static_cast<u64>(m_rtc.lastUpdate), 8);
        fwrite(footer, 1, sizeof(footer), file);
    }
    
    fclose(file);
    log_info("Battery data saved to: %s", savPath.string().c_str());
}

void Cartridge::loadBattery() {
    if (!::Config::SaveFiles) {
        return;
    }

    if ((m_ram.empty() && !hasRTC()) || m_romFilename.empty()) {
        return; // No RAM to load into or ROM filename unavailable
    }
    
    fs::path savPath = m_romFilename;
    savPath.replace_extension(".sav");
    
    FILE* file = fopen(savPath.string().c_str(), "rb");
    if (!file) {
        log_error("No save file found: %s", savPath.string().c_str());
        return;
    }
    
    fseek(file, 0, SEEK_END);
    long fileSize = ftell(file);
    fseek(file, 0, SEEK_SET);
    
    // Read RAM data
    size_t ramSize = m_ram.size();
    if (fileSize >= (long)ramSize) {
        fread(m_ram.data(), 1, ramSize, file);
        log_info("Battery data loaded from: %s", savPath.string().c_str());
    } else {
        log_error("Save file size mismatch (expected %zu bytes, got %ld bytes)", ramSize, fileSize);
    }

    // Some tools write a 44-byte footer with a 32-bit time
    u8 footer[RTC_FOOTER_SIZE];
    const long footerSize = fileSize - static_cast<long>(ramSize);
    if (hasRTC() && (footerSize == 44 || footerSize == 48) &&
        fread(footer, 1, static_cast<size_t>(footerSize), file) == static_cast<size_t>(footerSize)) {
        m_rtc.seconds = static_cast<u8>(getLE(&footer[0], 4));
        m_rtc.minutes = static_cast<u8>(getLE(&footer[4], 4));
        m_rtc.hours = static_cast<u8>(getLE(&footer[8], 4));
        m_rtc.days_low = static_cast<u8>(getLE(&footer[12], 4));
        const u8 daysHigh = static_cast<u8>(getLE(&footer[16], 4));
        m_rtc.days_high = daysHigh & 0x01;
        m_rtc.halt = (daysHigh >> 6) & 1;
        m_rtc.carry = (daysHigh >> 7) & 1;
        // The clock catches up on the time since the save when next read
        m_rtc.lastUpdate = static_cast<std::time_t>(getLE(&footer[40], footerSize == 48 ? 8 : 4));
    }
    
    fclose(file);
}

} // namespace gb
