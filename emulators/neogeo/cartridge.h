#pragma once

#include "../types.h"
#include "db.h"
#include <filesystem>
#include <string>
#include <vector>
#include <map>
#include "../components/buffer.h"

namespace neogeo {

class CPU;
class Video;

// System types
enum class SystemType {
    AES,  // Advanced Entertainment System (home console)
    MVS   // Multi Video System (arcade)
};

// NeoGeo Cartridge loader
// Loads ROMs from ZIP files (MAME format)
// For now, skips decryption as requested
class Cartridge {
public:
    Cartridge();
    ~Cartridge() = default;

    bool load(const fs::path& filename, u32 bios68kIndex = 0);
    void reset();
    
    const std::string& getTitle() const { return m_title; }
    const fs::path& getROMFilename() const { return m_romFilename; }

    // Game info access
    const GameInfo* getGameInfo() const { return m_gameInfo; }
    
    // ROM access (for 68000 CPU - program ROMs)
    u8 readROM8(u32 address);
    u16 readROM16(u32 address);
    u32 getProgramROMSize() const { return static_cast<u32>(m_programROM.size()); }
    const u8* getProgramROMData() const { return m_programROM.data(); }
    
    // Graphics ROM access (for Video - sprite ROMs)
    u8 readSpriteROM8(u32 address) const;
    const u8* getSpriteROMData() const { return m_spriteROM.data(); }
    u32 getSpriteROMSize() const { return static_cast<u32>(m_spriteROM.size()); }
    
    // Text ROM access (for Video)
    u8 readTextROM8(u32 address) const;
    u32 getTextROMSize() const { return static_cast<u32>(m_textROM.size()); }
    
    // BIOS ROM access
    u8 readBIOS68K8(u32 address) const;
    const u8* getBIOS68KData() const { return m_bios68kROM.data(); }
    u32 getBIOS68KSize() const { return static_cast<u32>(m_bios68kROM.size()); }
    u8 readBIOSZ808(u32 address) const;
    const u8* getBIOSZ80Data() const { return m_biosZ80ROM.data(); }
    u32 getBIOSZ80Size() const { return static_cast<u32>(m_biosZ80ROM.size()); }
    u8 readBIOSText8(u32 address) const;
    u8 readZoomROM8(u32 address) const;
    
    // Vector table access
    u8 readVectorTable8(u32 address) const;  // 0x000000-0x0003FF
    void writeVectorTable8(u32 address, u8 value);
    u8 readBIOSVectorTable8(u32 address) const;  // 0xC00000-0xC003FF
    void setBIOSVectorTableActive(bool active);  // Switch between BIOS/cartridge vector table
    
    // Program ROM access
    u8 readProgramROM8(u32 offset) const;  // Raw ROM access by offset
    
    // Sound ROM access (for Z80 - M ROM)
    u8 readSoundROM8(u32 address) const;
    u32 getSoundROMSize() const { return static_cast<u32>(m_soundROM.size()); }
    const u8* getSoundROMData() const { return m_soundROM.data(); }
    
    // ADPCM ROM access (for YM2610 - V ROMs)
    const u8* getADPCMROM() const { return m_adpcmROM.empty() ? nullptr : m_adpcmROM.data(); }
    u32 getADPCMROMSize() const { return static_cast<u32>(m_adpcmROM.size()); }
    
    // Component connections
    void setCPU(CPU* cpu) { m_cpu = cpu; }
    void setVideo(Video* video) { m_video = video; }

    // Save/Load state
    void saveState(Buffer* buf);
    void loadState(Buffer* buf);

    // Game ID
    u16 getGameId() const { return m_gameId; }

private:
    template <typename Visit> void visitState(Visit visit);

    CPU* m_cpu;
    Video* m_video;
    
    std::string m_title;
    std::string m_romSetName;  // MAME ROM set name (from ZIP filename)
    fs::path m_romFilename;     // Full path to ROM file
    const GameInfo* m_gameInfo;  // Game database entry
    
    // ROM banks organized by type
    std::vector<u8> m_programROM;      // 68000 program ROMs (P ROMs)
    std::vector<u8> m_spriteROM;        // Sprite/graphics ROMs (C ROMs)
    std::vector<u8> m_textROM;         // Text layer ROM (S ROM)
    std::vector<u8> m_soundROM;        // Z80 sound program ROM (M ROM)
    std::vector<u8> m_adpcmROM;        // ADPCM sample ROMs (V ROMs)
    
    // BIOS ROMs
    std::vector<u8> m_bios68kROM;      // 68000 BIOS ROM (0x80000 bytes)
    std::vector<u8> m_biosZ80ROM;      // Z80 BIOS ROM (0x20000 bytes)
    std::vector<u8> m_biosTextROM;     // Text BIOS ROM (0x20000 bytes)
    std::vector<u8> m_zoomROM;         // Zoom table ROM (0x20000 bytes)
    
    // Vector tables (0x400 bytes each)
    std::vector<u8> m_hybridBIOSVectors;   // BIOS[0x00-0x7F] + Cart[0x80-0x3FF] - used at 0x000000 when BIOS vectors active
    std::vector<u8> m_hybridCartVectors;   // Cart[0x00-0x7F] + BIOS[0x80-0x3FF] - used at 0xC00000 when BIOS vectors active
    bool m_biosVectorTableActive;          // true = BIOS vectors at 0x000000, false = cartridge vectors
    
    u32 m_programROMSize;
    u32 m_spriteROMSize;
    u32 m_textROMSize;
    u32 m_soundROMSize;

    // Game ID
    u16 m_gameId;
    
    // Helper to load ROMs from database
    bool loadROMsFromDatabase(const std::map<std::string, std::vector<u8>>& romFiles);
    bool loadBIOSROMs(const std::map<std::string, std::vector<u8>>& romFiles, const fs::path& gameROMPath, u32 bios68kIndex);
    
    // ROM decoding functions
    void calcSpriteROMSizeFix(const GameInfo* gameInfo, u32& spriteROMsCount, u32& spriteROMSizeFix);
    void decodeTextROM();
    void decodeSpriteROM();
    void byteswap(std::vector<u8>& rom);
    void interleavedCopy(u8* dest, const u8* src, u32 size);
    void decodeBIOSTextROM();
    void processSWAPCRom();  // SWAPC: swap sprite ROM regions
    void buildVectorTables();  // Build vector table copies
    void extractTextFromSprites(u32 textROMSize);  // Extract text data from sprite ROMs

    // Text tile decoding helper (decodes one 32-byte tile)
    static void decodeTextTile(const u8* src, u8* dst);
};

} // namespace neogeo
