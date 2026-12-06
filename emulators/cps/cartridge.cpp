#include "cartridge.h"
#include "cpu.h"
#include "video.h"
#include "db.h"
#include "decrypt.h"
#include "zip_reader.h"
#include <cstring>
#include <iomanip>
#include <algorithm>
#include <map>
#include <cstring>

namespace cps {

Cartridge::Cartridge()
    : m_cpu(nullptr)
    , m_video(nullptr)
    , m_cpsVer(1)
    , m_title("Unknown CPS Game")
    , m_romSetName("")
    , m_gameInfo(nullptr)
    , m_programROMSize(0)
    , m_graphicsROMSize(0)
    , m_soundProgramROMSize(0)
    , m_soundSampleROMSize(0)
    , m_decryptKey{0, 0, 0, 0}
    , m_decryptStart(0)
    , m_decryptEnd(0) {
    initSepTable();
}

void Cartridge::initSepTable() {
    // Lambda to separate bits: ABCDEFGH -> A00B00C00D00E00F00G00H00
    auto separate = [](u32 b) -> u32 {
        u32 a = b;                                       // 00000000 00000000 00000000 ABCDEFGH
        a = ((a & 0x000000F0) << 12) | (a & 0x0000000F); // 00000000 0000ABCD 00000000 0000EFGH
        a = ((a & 0x000C000C) <<  6) | (a & 0x00030003); // 00000AB0 00000CD0 00000EF0 00000GH0
        a = ((a & 0x02020202) <<  3) | (a & 0x01010101); // 000A000B 000C000D 000E000F 000G000H
        return a;
    };
    
    for (int i = 0; i < 256; i++) {
        m_sepTable[i] = separate(255 - i);  // Inverted for CPS palette indexing
    }
}

void Cartridge::setVideo(Video* video) {
    m_video = video;
}

BoardConfig Cartridge::getBoardConfig() const {
    return GameDatabase::getBoardConfig(m_gameInfo->board);
}

CPSBoard Cartridge::getBoardType() const {
    return m_gameInfo->board;
}

CPSMapper Cartridge::getMapper() const {
    return m_gameInfo->mapper;
}

bool Cartridge::load(const fs::path& filename) {
    // Check if it's a ZIP file
    const std::string ext = toLower(filename.extension().string());
    if (ext != ".zip") {
        log_error("CPS ROMs must be in ZIP format");
        return false;
    }
    
    // Extract ROM set name from filename (without .zip extension)
    m_romSetName = filename.stem().string();
    
    // Look up game in unified database
    const GameInfo* gameInfo = GameDatabase::findGame(m_romSetName);
    if (!gameInfo) {
        log_error("Unsupported CPS game: %s", m_romSetName.c_str());
        log_error("Only games in the database are supported.");
        return false;
    }
    
    m_gameInfo = gameInfo;
    m_title = m_gameInfo->name;
    m_cpsVer = m_gameInfo->cpsVer;  // Set CPS version from database
    
    // Open and extract ZIP file
    util::ZipReader zip;
    if (!zip.open(filename)) {
        log_error("Failed to open ZIP file: %s", filename.string().c_str());
        return false;
    }
    
    // Extract all ROM files from ZIP
    std::map<std::string, std::vector<u8>> romFiles;
    if (!zip.extractAll(romFiles)) {
        log_error("Failed to extract files from ZIP");
        return false;
    }
    
    // Load ROMs using game database
    if (!loadROMsFromDatabase(romFiles)) {
        return false;
    }
    
    log_info("%s: %s", (m_cpsVer == 2 ? "Loaded CPS2 ROM: " : "Loaded CPS1 ROM: "), m_title.c_str());
    log_info("  ROM Set: %s", m_romSetName.c_str());
    log_info("  Program ROM: %d KB", (m_programROMSize / 1024));
    log_info("  Graphics ROM: %d KB", (m_graphicsROMSize / 1024));
    log_info("  Sound Program ROM: %d KB", (m_soundProgramROMSize / 1024));
    log_info("  Sound Sample ROM: %d KB", (m_soundSampleROMSize / 1024));
    if (m_cpsVer == 1) {
        log_info("  Board Type: %d", static_cast<int>(m_gameInfo->board));
        log_info("  Graphics Mapper: %d", static_cast<int>(m_gameInfo->mapper));
    }
    
    return true;
}

bool Cartridge::loadROMsFromDatabase(const std::map<std::string, std::vector<u8>>& romFiles) {
    if (!m_gameInfo) {
        return false;
    }
    
    // Clear existing ROMs
    m_programROM.clear();
    m_programROMEncrypted.clear();
    m_graphicsROM.clear();
    m_decodedGraphicsROM.clear();
    m_soundProgramROM.clear();
    m_soundProgramROMEncrypted.clear();
    m_soundSampleROM.clear();
    
    // Track which ROMs we've found
    std::vector<bool> foundROMs(m_gameInfo->romCount, false);
    std::vector<std::string> missingROMs;
    std::vector<std::string> invalidROMs;
    
    // Track graphics ROM sizes for decoding
    std::vector<u32> graphicsROMSizes;
    u8 graphicsROMGroupSize = 1;
    u32 graphicsROMSizeFix = calcGraphicsROMSizeFix(m_gameInfo);
    
    // Load ROMs in database order
    bool interleaveInProgress = false;
    for (u32 i = 0; i < m_gameInfo->romCount; i++) {
        const ROMEntry& entry = m_gameInfo->roms[i];
        
        // CPS2-specific: Handle encryption keys separately
        if (m_cpsVer == 2 && entry.type == ROMType::ENCRYPTION_KEY) {
            // Find and load encryption key from ROM file
            for (const auto& pair : romFiles) {
                if (GameDatabase::validateROM(pair.first, pair.second, entry)) {
                    log_info("Loading encryption key: %s", entry.filename);
                    // CPS2 encryption keys are 20 bytes (0x14) with bit-scrambling
                    if (pair.second.size() >= 20) {
                        // The key file contains 160 bits (20 bytes) that need to be unscrambled
                        u16 decoded[10];
                        std::memset(decoded, 0, sizeof(decoded));
                        
                        // Scramble bits: for each output bit b (0-159), find source bit
                        for (s32 b = 0; b < 10 * 16; b++) {
                            s32 bit = (317 - b) % 160;  // Source bit position in scrambled data
                            // Read bit from scrambled data
                            u8 byte_idx = static_cast<u8>(bit / 8);
                            u8 bit_pos = static_cast<u8>((bit ^ 7) % 8);
                            if ((pair.second[byte_idx] >> bit_pos) & 1) {
                                decoded[b / 16] |= (0x8000 >> (b % 16));
                            }
                        }
                        
                        // Extract 64-bit key from decoded words
                        m_decryptKey[0] = (static_cast<u32>(decoded[0]) << 16) | decoded[1];
                        m_decryptKey[1] = (static_cast<u32>(decoded[2]) << 16) | decoded[3];
                        
                        // Store second 64-bit key (not used for decryption but stored)
                        m_decryptKey[2] = (static_cast<u32>(decoded[4]) << 16) | decoded[5];
                        m_decryptKey[3] = (static_cast<u32>(decoded[6]) << 16) | decoded[7];
                        
                        // Extract decrypt range from decoded[9]
                        if (decoded[9] == 0xffff) {
                            m_decryptStart = 0xff0000;
                            m_decryptEnd = 0xffffff;
                        } else {
                            m_decryptStart = 0;
                            m_decryptEnd = (((~decoded[9] & 0x3ff) << 14) | 0x3fff) + 1;
                        }
                    }
                    foundROMs[i] = true;
                    break;
                }
            }
            continue;
        }
        
        if (entry.type == ROMType::PLD && (entry.flags & ROM_FLAG_OPTIONAL)) {
            continue;
        }
        
        // Find the ROM file (case-insensitive)
        bool found = false;
        for (const auto& pair : romFiles) {
            if (GameDatabase::validateROM(pair.first, pair.second, entry)) {
                found = true;
                foundROMs[i] = true;
                
                // Add to appropriate ROM bank
                switch (entry.type) {
                    case ROMType::PROGRAM:
                        log_info("Loading program: %s", entry.filename);
                        if (m_cpsVer == 1) {
                            if (entry.flags & ROM_FLAG_INTERLEAVE) {
                                if (!interleaveInProgress) {
                                    // Even ROM second
                                    m_programROM.resize(m_programROM.size() + pair.second.size() * 2);
                                    interleavedCopy(m_programROM.end().base() - pair.second.size() * 2 + 1, pair.second.data(), pair.second.size());
                                } else {
                                    // Odd ROM first
                                    interleavedCopy(m_programROM.end().base() - pair.second.size() * 2, pair.second.data(), pair.second.size());
                                }
                                interleaveInProgress = !interleaveInProgress;
                            } else {
                                m_programROM.insert(m_programROM.end(), pair.second.begin(), pair.second.end());
                            }
                        } else {
                            // CPS2: Store encrypted program ROMs directly
                            m_programROMEncrypted.insert(m_programROMEncrypted.end(), pair.second.begin(), pair.second.end());
                        }
                        break;
                    case ROMType::GRAPHICS_SPLIT4:
                        graphicsROMGroupSize = 4;
                        // fall through
                    case ROMType::GRAPHICS:
                        log_info("Loading graphics: %s", entry.filename);
                        if (entry.flags & ROM_FLAG_INTERLEAVE) {
                            if (!interleaveInProgress) {
                                m_graphicsROM.resize(m_graphicsROM.size() + pair.second.size() * 2);
                                interleavedCopy(m_graphicsROM.end().base() - pair.second.size() * 2, pair.second.data(), pair.second.size());
                            } else {
                                interleavedCopy(m_graphicsROM.end().base() - pair.second.size() * 2 + 1, pair.second.data(), pair.second.size());
                                graphicsROMSizes.push_back(entry.size * 2);
                            }
                            interleaveInProgress = !interleaveInProgress;
                        } else {
                            m_graphicsROM.insert(m_graphicsROM.end(), pair.second.begin(), pair.second.end());
                            if (graphicsROMSizeFix > 0 && entry.size < graphicsROMSizeFix) {
                                m_graphicsROM.resize(m_graphicsROM.size() + graphicsROMSizeFix - entry.size);
                                graphicsROMSizes.push_back(graphicsROMSizeFix);
                            } else {
                                graphicsROMSizes.push_back(entry.size);
                            }
                        }
                        break;
                    case ROMType::SOUND_PROGRAM:
                        log_info("Loading sound program: %s", entry.filename);
                        m_soundProgramROM.insert(m_soundProgramROM.end(), pair.second.begin(), pair.second.end());
                        break;
                    case ROMType::SOUND_SAMPLE:
                        log_info("Loading sound sample: %s", entry.filename);
                        if (entry.flags & ROM_FLAG_INTERLEAVE) {
                            if (!interleaveInProgress) {
                                m_soundSampleROM.resize(m_soundSampleROM.size() + pair.second.size() * 2);
                                interleavedCopy(m_soundSampleROM.end().base() - pair.second.size() * 2, pair.second.data(), pair.second.size());
                            } else {
                                interleavedCopy(m_soundSampleROM.end().base() - pair.second.size() * 2 + 1, pair.second.data(), pair.second.size());
                            }
                            interleaveInProgress = !interleaveInProgress;
                        } else {
                            m_soundSampleROM.insert(m_soundSampleROM.end(), pair.second.begin(), pair.second.end());
                        }
                        break;
                    case ROMType::PLD:
                        // Skip PLD files
                        break;
                    default:
                        break;
                }
                break;
            }
        }
        
        if (!found) {
            if (entry.flags & ROM_FLAG_OPTIONAL) {
                // Optional ROM missing - just warn
                log_error("Warning: Optional ROM missing: %s", entry.filename);
            } else {
                missingROMs.push_back(entry.filename);
            }
        }
    }
    
    // Check for missing required ROMs
    if (!missingROMs.empty()) {
        log_error("Error: Missing required ROM files:");
        for (const auto& filename : missingROMs) {
            log_error("  - %s", filename.c_str());
        }
        return false;
    }
    
    // Update sizes
    if (m_cpsVer == 1) {
        m_programROMSize = static_cast<u32>(m_programROM.size());
    } else {
        m_programROMSize = static_cast<u32>(m_programROMEncrypted.size());
    }
    m_graphicsROMSize = static_cast<u32>(m_graphicsROM.size());
    m_soundProgramROMSize = static_cast<u32>(m_soundProgramROM.size());
    m_soundSampleROMSize = static_cast<u32>(m_soundSampleROM.size());
    
    if (m_cpsVer == 1) {
        if (isCPS1QSound()) {
            // Save the original encrypted sound program ROM
            m_soundProgramROMEncrypted.resize(m_soundProgramROM.size());
            std::memcpy(m_soundProgramROMEncrypted.data(), m_soundProgramROM.data(), m_soundProgramROM.size());
            // Double the size of the sound program ROM for decryption
            m_soundProgramROM.resize(m_soundProgramROM.size() * 2);
            m_soundProgramROMSize = static_cast<u32>(m_soundProgramROM.size());
            // Decrypt CPS1 sound program ROM
            log_info("Decrypting sound program ROM...");
            decryptCPS1SoundProgramROM();
        }
    } else {
        // Decrypt CPS2 program ROM (must be done before byteswap)
        decryptCPS2ProgramROM();
    }
    
    // Byteswap program ROM (both CPS1 and CPS2 use big-endian for 68000)
    byteswap(m_programROM);
    byteswap(m_programROMEncrypted);
    
    // Byteswap sound sample ROM for CPS2
    if (m_cpsVer == 2) {
        byteswap(m_soundSampleROM);
    }
    
    // Update graphics ROM sizes by group size
    if (graphicsROMGroupSize > 1) {
        std::vector<u32> newGraphicsROMSizes(graphicsROMSizes.size() / graphicsROMGroupSize);
        for (u32 i = 0; i < graphicsROMSizes.size(); i += graphicsROMGroupSize) {
            for (u8 j = 0; j < graphicsROMGroupSize; j++) {
                newGraphicsROMSizes[i / graphicsROMGroupSize] += graphicsROMSizes[i + j];
            }
        }
        graphicsROMSizes = newGraphicsROMSizes;
    }
    // Decode graphics ROM (CPS1 and CPS2 use different decoding methods)
    decodeGraphicsROM(graphicsROMSizes);
    if (m_video) {
        m_video->setDecodedGraphics(m_decodedGraphicsROM);
    }
    
    return true;
}

void Cartridge::decryptCPS1SoundProgramROM() {
    if (m_cpsVer != 1 || !m_gameInfo) {
        return;
    }

    const CPS1DecryptKeys* k = m_gameInfo->cps1DecKeys;
    if (!k) {
        return;
    }

    decryptCPS1(k->swapKey1, k->swapKey2, k->addrKey, k->xorKey,
                    m_soundProgramROM.data(), m_soundProgramROM.size());
}

void Cartridge::decryptCPS2ProgramROM() {
    // Only for CPS2
    if (m_cpsVer != 2) {
        return;
    }
    
    // Allocate output buffer for decrypted ROM
    m_programROM.resize(m_programROMEncrypted.size());
    
    // Check if we have valid decryption keys
    if (m_decryptKey[0] == 0 && m_decryptKey[1] == 0 && m_decryptKey[2] == 0 && m_decryptKey[3] == 0) {
        log_error("Warning: No decryption keys found. ROM may not work correctly.");
        // Copy encrypted ROM as-is
        m_programROM = m_programROMEncrypted;
        return;
    }
    
    // Use first 64-bit key (m_decryptKey[0-1]) as master key for decryption
    // CPS2 uses a single 64-bit master key (stored as 2x32-bit values)
    // Note: m_decryptKey[2-3] (second 64-bit key) is stored but NOT used for decryption
    u32 master_key[2];
    master_key[0] = m_decryptKey[0];
    master_key[1] = m_decryptKey[1];
    
    // Print decryption key for verification
    log_info("Decrypting CPS2 ROM...");
    
    // Convert address limits from bytes to 16-bit words
    u32 lower_limit = m_decryptStart / 2;
    u32 upper_limit = m_decryptEnd / 2;
    
    // If decrypt range not set, use default (entire ROM)
    if (m_decryptStart == 0 && m_decryptEnd == 0) {
        lower_limit = 0;
        upper_limit = static_cast<u32>(m_programROMEncrypted.size() / 2);
    }
    
    // Perform decryption
    decryptCPS2(master_key, lower_limit, upper_limit,
                      m_programROMEncrypted.data(), m_programROM.data(),
                      static_cast<u32>(m_programROMEncrypted.size()));
}

void Cartridge::byteswap(std::vector<u8>& rom) {
    if (rom.empty()) {
        return;
    }
    for (size_t i = 0; i < rom.size() - 1; i += 2) {
        std::swap(rom[i], rom[i + 1]);
    }
}

void Cartridge::interleavedCopy(u8* dest, const u8* src, u32 size) {
    for (u32 i = 0; i < size; i++) {
        dest[i * 2] = src[i];
    }
}

void Cartridge::reset() {
    // ROM data doesn't change, so no reset needed
}

u8 Cartridge::readROM8(u32 address) {
    if (address < m_programROMSize) {
        return m_programROM[address];
    }
    return 0;
}

u16 Cartridge::readROM16(u32 address) {
    // CPS ROMs are big-endian
    u16 high = readROM8(address);
    u16 low = readROM8(address + 1);
    return (high << 8) | low;
}

u8 Cartridge::readEncryptedROM8(u32 address) {
    // For CPS2, read from encrypted ROM (for data reads like exception vectors)
    // For CPS1, encrypted ROM doesn't exist, so use decrypted ROM
    if (m_cpsVer == 2 && address < m_programROMEncrypted.size()) {
        return m_programROMEncrypted[address];
    }
    return readROM8(address);
}

u16 Cartridge::readEncryptedROM16(u32 address) {
    // CPS ROMs are big-endian
    u16 high = readEncryptedROM8(address);
    u16 low = readEncryptedROM8(address + 1);
    return (high << 8) | low;
}

u8 Cartridge::readGraphicsROM8(u32 address) const {
    if (address < m_graphicsROMSize) {
        return m_graphicsROM[address];
    }
    return 0;
}

u8 Cartridge::readSoundROM8(u32 address) const {
    if (address < m_soundProgramROM.size()) {
        return m_soundProgramROM[address];
    }
    return 0;
}

u8 Cartridge::readEncryptedSoundROM8(u32 address) const {
    if (address < m_soundProgramROMEncrypted.size()) {
        return m_soundProgramROMEncrypted[address];
    }
    return 0;
}

template <typename Visit>
void Cartridge::visitState(Visit visit) {
    visit(m_cpsVer);

    // The names are recorded so that a state can be matched against the ROM.
    u32 titleLen = static_cast<u32>(m_title.length());
    visit(titleLen);
    if constexpr (Visit::loading) {
        m_title.resize(titleLen);
    }
    visit.bytes(m_title.data(), titleLen);

    u32 romSetNameLen = static_cast<u32>(m_romSetName.length());
    visit(romSetNameLen);
    if constexpr (Visit::loading) {
        m_romSetName.resize(romSetNameLen);
    }
    visit.bytes(m_romSetName.data(), romSetNameLen);

    // Decryption keys.  Only CPS2 uses them, but both boards record them.
    visit(m_decryptKey);
    visit(m_decryptStart);
    visit(m_decryptEnd);
}

void Cartridge::saveState(Buffer* buf) {
    visitState(StateWriter{buf});
}

void Cartridge::loadState(Buffer* buf) {
    visitState(StateReader{buf});
}



u32 Cartridge::calcGraphicsROMSizeFix(const GameInfo* gameInfo) {
    if (gameInfo->cpsVer == 1) {
        return 0;
    }
    u32 maxSize = 0;
    // If graphics ROM size increases, use the largest ROM size
    // Example game: 19xx
    for (u32 i = 0; i < m_gameInfo->romCount; i++) {
        const ROMEntry& entry = m_gameInfo->roms[i];
        if (entry.type == ROMType::GRAPHICS) {
            if (entry.size > maxSize) {
                maxSize = entry.size;
            } else if (entry.size < maxSize) {
                maxSize = 0;
            }
        }
    }
    return maxSize;
}

void Cartridge::decodeGraphicsROM(const std::vector<u32>& graphicsROMSizes) {
    if (m_graphicsROM.empty()) {
        log_error("Cartridge: No graphics ROM data to decode");
        return;
    }

    log_info("Decoding graphics ROM...");
    
    if (m_cpsVer == 1) {
        decodeGraphicsROMCPS1(graphicsROMSizes);
    } else {
        decodeGraphicsROMCPS2(graphicsROMSizes);
    }
}

void Cartridge::decodeGraphicsROMCPS1(const std::vector<u32>& graphicsROMSizes) {
    u32 srcSize = static_cast<u32>(m_graphicsROM.size());
    
    // Output size: same as input (1:1 ratio)
    u32 dstSize = srcSize;
    m_decodedGraphicsROM.resize(dstSize, 0);
    
    // Helper lambda: Process a single ROM in byte mode (for small ROMs < 512KB)
    auto processByteModeROM = [this, srcSize](u32 romOffset, u32 romSize, u32 outputBase, u32 bitShift, u32 halfOffset) {
        for (u32 i = 0; i < romSize && (romOffset + i) < srcSize; i++) {
            u32 outputOffset = outputBase + (i * 8) + halfOffset;
            u8 byteValue = m_graphicsROM[romOffset + i];
            u32 pixelData = m_sepTable[byteValue];
            pixelData <<= bitShift;
            if (outputOffset < m_decodedGraphicsROM.size()) {
                *reinterpret_cast<u32*>(m_decodedGraphicsROM.data() + outputOffset) |= pixelData;
            }
        }
    };
    
    // Helper lambda: Process a byte pair from a ROM in word mode (for standard ROMs >= 512KB)
    auto processWordModeBytePair = [this, srcSize](u32 romOffset, u32 byteIndex, u32 outputOffset, u32 bitShift) {
        if (romOffset + byteIndex + 1 < srcSize) {
            u8 byte0 = m_graphicsROM[romOffset + byteIndex];
            u8 byte1 = m_graphicsROM[romOffset + byteIndex + 1];
            u32 pixelData = m_sepTable[byte0] | (m_sepTable[byte1] << 1);
            pixelData <<= bitShift;
            if (outputOffset < m_decodedGraphicsROM.size()) {
                *reinterpret_cast<u32*>(m_decodedGraphicsROM.data() + outputOffset) |= pixelData;
            }
        }
    };
    
    // Process graphics ROMs in groups, checking size of first ROM in each group
    u32 offset = 0;
    u32 romIndex = 0;
    
    while (offset < srcSize && romIndex < graphicsROMSizes.size()) {
        u32 outputBase = offset;
        u32 firstROMSize = graphicsROMSizes[romIndex];
        
        // Check size of first ROM in this group to determine decoding method
        if (firstROMSize < 0x80000) {
            // Small ROMs (< 512KB): Each ROM provides 1 bit per pixel, requiring 8 ROMs instead of 4
            if (romIndex + 7 < graphicsROMSizes.size()) {
                // Left half: ROM 0-3 (shifts 0, 1, 2, 3)
                for (u32 shift = 0; shift < 4; shift++) {
                    u32 romSize = graphicsROMSizes[romIndex];
                    processByteModeROM(offset, romSize, outputBase, shift, 0);
                    offset += romSize;
                    romIndex++;
                }
                
                // Right half: ROM 4-7 (shifts 0, 1, 2, 3)
                for (u32 shift = 0; shift < 4; shift++) {
                    u32 romSize = graphicsROMSizes[romIndex];
                    processByteModeROM(offset, romSize, outputBase, shift, 4);
                    offset += romSize;
                    romIndex++;
                }
            } else {
                // Not enough ROMs for byte mode, break
                break;
            }
        } else {
            // Standard ROMs (>= 512KB): Process 4 ROMs for word mode
            if (romIndex + 3 < graphicsROMSizes.size()) {
                u32 rom0Size = graphicsROMSizes[romIndex];
                u32 rom1Size = graphicsROMSizes[romIndex + 1];
                u32 rom2Size = graphicsROMSizes[romIndex + 2];
                u32 rom3Size = graphicsROMSizes[romIndex + 3];
                
                // Use the minimum size to ensure we don't overrun
                u32 romChipSize = std::min({rom0Size, rom1Size, rom2Size, rom3Size});
                
                u32 rom0Offset = offset;
                u32 rom1Offset = offset + rom0Size;
                u32 rom2Offset = offset + rom0Size + rom1Size;
                u32 rom3Offset = offset + rom0Size + rom1Size + rom2Size;
                
                // Process each byte pair
                for (u32 i = 0; i < romChipSize && (rom0Offset + i + 1) < srcSize; i += 2) {
                    u32 outputOffset = outputBase + (i / 2) * 8;  // 8-byte stride
                    
                    // Left half (offset 0): Process ROM 0 then OR ROM 1
                    processWordModeBytePair(rom0Offset, i, outputOffset, 0);
                    processWordModeBytePair(rom1Offset, i, outputOffset, 2);
                    
                    // Right half (offset 4): Process ROM 2 then OR ROM 3
                    processWordModeBytePair(rom2Offset, i, outputOffset + 4, 0);
                    processWordModeBytePair(rom3Offset, i, outputOffset + 4, 2);
                }
                
                // Advance offset and romIndex for the 4 ROMs processed
                offset += rom0Size + rom1Size + rom2Size + rom3Size;
                romIndex += 4;
            } else {
                // Not enough ROMs for word mode, break
                break;
            }
        }
    }
}

void Cartridge::decodeGraphicsROMCPS2(const std::vector<u32>& graphicsROMSizes) {
    // Output size calculation:
    // For standard 0x80000 ROMs: 1 section → 0x200000 bytes = 4x input
    u32 dstSize = 0;
    for (u32 i = 0; i < graphicsROMSizes.size(); i += 4) {
        u32 maxROMSize = 0;
        for (u32 j = 0; j < 4 && (i + j) < graphicsROMSizes.size(); j++) {
            if (graphicsROMSizes[i + j] > maxROMSize) {
                maxROMSize = graphicsROMSizes[i + j];
            }
        }
        // Each section (0x80000) produces 0x200000 bytes
        u32 numSections = maxROMSize >> 19;
        if (numSections == 0 && maxROMSize > 0) numSections = 1;
        dstSize += numSections * 0x200000;
    }
    
    m_decodedGraphicsROM.resize(dstSize, 0);
    
    // Process graphics in groups of 4 ROMs
    if (graphicsROMSizes.size() < 4) {
        log_error("Error: CPS2 requires at least 4 graphics ROMs");
        return;
    }
    
    // Process a single CPS2 ROM section
    auto processCPS2Section100000 = [this](u8* tileOutput, const u8* romSource, u32 bitShift) {
        u8* tileEnd = tileOutput + 0x100000;
        
        do {
            u32 pixelData = m_sepTable[romSource[0]] | (m_sepTable[romSource[1]] << 1);
            pixelData <<= bitShift;
            *reinterpret_cast<u32*>(tileOutput) |= pixelData;
            
            tileOutput += 8;
            romSource += 4;
        } while (tileOutput < tileEnd);
    };
    
    // Process a single CPS2 ROM
    auto processCPS2ROM = [processCPS2Section100000](u8* tileOutput, const u8* romData, u32 romLength, u32 bitShift) {
        u8* currentTileOutput = tileOutput;
        const u8* currentROMData = romData;
        
        // Process in sections: for each 0x80000 section of ROM, create two 0x100000 sections of output
        u32 numSections = romLength >> 19;
        for (u32 sectionIndex = 0; sectionIndex < numSections; sectionIndex++) {
            // First 0x100000 section: read from current ROM position
            processCPS2Section100000(currentTileOutput, currentROMData, bitShift);
            currentTileOutput += 0x100000;
            
            // Second 0x100000 section: read from current ROM position + 2 bytes
            processCPS2Section100000(currentTileOutput, currentROMData + 2, bitShift);
            currentTileOutput += 0x100000;
            
            // Advance to next 512KB section of ROM
            currentROMData += 0x80000;
        }
    };
    
    // Process each group of 4 ROMs
    u32 romIndex = 0;
    u32 outOffset = 0;
    
    while (romIndex + 3 < graphicsROMSizes.size()) {
        u32 rom0Size = graphicsROMSizes[romIndex];
        u32 rom1Size = graphicsROMSizes[romIndex + 1];
        u32 rom2Size = graphicsROMSizes[romIndex + 2];
        u32 rom3Size = graphicsROMSizes[romIndex + 3];
        
        // Calculate ROM offsets in m_graphicsROM
        u32 rom0Offset = 0;
        for (u32 i = 0; i < romIndex; i++) {
            rom0Offset += graphicsROMSizes[i];
        }
        u32 rom1Offset = rom0Offset + rom0Size;
        u32 rom2Offset = rom1Offset + rom1Size;
        u32 rom3Offset = rom2Offset + rom2Size;
        
        // Process ROM 0: left half, shift 0
        processCPS2ROM(m_decodedGraphicsROM.data() + outOffset, 
                      m_graphicsROM.data() + rom0Offset, rom0Size, 0);
        
        // Process ROM 1: left half, shift 2
        processCPS2ROM(m_decodedGraphicsROM.data() + outOffset, 
                      m_graphicsROM.data() + rom1Offset, rom1Size, 2);
        
        // Process ROM 2: right half, shift 0
        processCPS2ROM(m_decodedGraphicsROM.data() + outOffset + 4, 
                      m_graphicsROM.data() + rom2Offset, rom2Size, 0);
        
        // Process ROM 3: right half, shift 2
        processCPS2ROM(m_decodedGraphicsROM.data() + outOffset + 4, 
                      m_graphicsROM.data() + rom3Offset, rom3Size, 2);
        
        // Advance output offset: each 0x80000 ROM produces 0x200000 bytes of output
        u32 maxROMSize = std::max({rom0Size, rom1Size, rom2Size, rom3Size});
        u32 numSections = maxROMSize >> 19;
        if (numSections == 0 && maxROMSize > 0) numSections = 1;
        outOffset += numSections * 0x200000;
        romIndex += 4;
    }
}

} // namespace cps
