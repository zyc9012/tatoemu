#pragma once

#include "../types.h"
#include "db.h"
#include "consts.h"
#include "../components/buffer.h"
#include <filesystem>
#include <string>
#include <vector>
#include <map>

namespace cps {

class CPU;
class Video;

// Forward declarations - Video is now unified

// Unified CPS ROM/Cartridge loader supporting both CPS1 and CPS2
class Cartridge {
public:
    Cartridge();
    ~Cartridge() = default;

    bool load(const fs::path& filename);
    void reset();
    
    const std::string& getTitle() const { return m_title; }
    
    // ROM access (for 68000 CPU - program ROMs)
    u8 readROM8(u32 address);
    u16 readROM16(u32 address);
    u32 getProgramROMSize() const { return m_programROMSize; }
    const u8* getProgramROMData() const { return m_programROM.data(); }
    // The ROM as data reads see it: still encrypted on CPS2
    const std::vector<u8>& getDataROM() const {
        return m_cpsVer == 2 && !m_programROMEncrypted.empty() ? m_programROMEncrypted : m_programROM;
    }
    
    // Encrypted ROM access (for data reads in CPS2 - exception vectors should use this)
    u8 readEncryptedROM8(u32 address);
    u16 readEncryptedROM16(u32 address);
    
    // Graphics ROM access (for Video)
    u8 readGraphicsROM8(u32 address) const;
    u32 getGraphicsROMSize() const { return static_cast<u32>(m_graphicsROM.size()); }
    
    // Decoded graphics ROM access (for Video)
    const u8* getDecodedGraphicsROM() const { return m_decodedGraphicsROM.data(); }
    u32 getDecodedGraphicsROMSize() const { return static_cast<u32>(m_decodedGraphicsROM.size()); }
    
    // Sound ROM access (for Z80 sound CPU)
    u8 readSoundROM8(u32 address) const;
    u8 readEncryptedSoundROM8(u32 address) const;
    u32 getSoundROMSize() const { return static_cast<u32>(m_soundProgramROM.size()); }
    const u8* getSoundROMData() const { return m_soundProgramROM.data(); }
    
    // Sound sample data access
    const u8* getSoundSample() const { return m_soundSampleROM.data(); }
    u32 getSoundSampleSize() const { return static_cast<u32>(m_soundSampleROM.size()); }
    
    // Component connections
    void setCPU(CPU* cpu) { m_cpu = cpu; }
    void setVideo(Video* video);
    
    // CPS version
    u8 getCPSVersion() const { return m_cpsVer; }

    // QSound detection
    bool isCPS1QSound() const { return m_gameInfo && (m_gameInfo->flags & GAME_FLAG_CPS1_QSOUND); }
    Board getBoard() const {
        return m_cpsVer == 2 ? Board::CPS2 : isCPS1QSound() ? Board::CPS1QSound : Board::CPS1;
    }
    
    // Game info access
    const GameInfo* getGameInfo() const { return m_gameInfo; }
    const std::string& getROMSetName() const { return m_romSetName; }
    
    // CPS1-specific board configuration access
    BoardConfig getBoardConfig() const;
    CPSBoard getBoardType() const;
    CPSMapper getMapper() const;

    // Save/Load state
    void saveState(Buffer* buf);
    void loadState(Buffer* buf);

private:
    template <typename Visit> void visitState(Visit visit);

    CPU* m_cpu;
    Video* m_video;
    
    u8 m_cpsVer = 1;  // CPS version: 1 for CPS1, 2 for CPS2
    
    std::string m_title;
    std::string m_romSetName;  // MAME ROM set name (from ZIP filename)
    const GameInfo* m_gameInfo;  // Game database entry
    
    // ROM banks organized by type
    std::vector<u8> m_programROM;      // 68000 program ROMs
    std::vector<u8> m_programROMEncrypted;  // Encrypted ROMs (CPS2 only, before decryption)
    std::vector<u8> m_graphicsROM;     // Graphics/tile ROMs
    std::vector<u8> m_decodedGraphicsROM;  // Decoded graphics ROM
    std::vector<u8> m_soundProgramROM; // Z80 sound program ROM
    std::vector<u8> m_soundProgramROMEncrypted; // Encrypted Z80 sound program ROM (CPS1 QSound only)
    std::vector<u8> m_soundSampleROM;  // ADPCM sample ROMs (CPS1) or QSound samples (CPS2)
    
    u32 m_programROMSize;
    u32 m_graphicsROMSize;
    u32 m_soundProgramROMSize;
    u32 m_soundSampleROMSize;
    
    // CPS2 decryption key (64-bit key for CPS2 encryption, stored as 4x32-bit)
    // m_decryptKey[0-1] = first 64-bit key, m_decryptKey[2-3] = second 64-bit key
    u32 m_decryptKey[4];  // Two 64-bit keys stored as 4x32-bit values
    u32 m_decryptStart;   // Start address for decryption
    u32 m_decryptEnd;     // End address for decryption
    
    // Separation table for graphics decoding
    // Converts a byte to spread-out bits: ABCDEFGH -> A00B00C00D00E00F00G00H00
    u32 m_sepTable[256];
    
    void initSepTable();
    bool loadROMsFromDatabase(const std::map<std::string, std::vector<u8>>& romFiles);
    void decryptCPS1SoundProgramROM();
    void decryptCPS2ProgramROM();
    void byteswap(std::vector<u8>& rom);
    void interleavedCopy(u8* dest, const u8* src, u32 size);
    u32 calcGraphicsROMSizeFix(const GameInfo* gameInfo);
    void decodeGraphicsROM(const std::vector<u32>& graphicsROMSizes = {});
    void decodeGraphicsROMCPS1(const std::vector<u32>& graphicsROMSizes);
    void decodeGraphicsROMCPS2(const std::vector<u32>& graphicsROMSizes);
};

} // namespace cps
