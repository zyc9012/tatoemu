#pragma once

#include "../types.h"
#include "consts.h"
#include "ines.h"
#include "cpu.h"
#include <filesystem>
#include <string>
#include <vector>
#include <memory>
#include "../components/buffer.h"

namespace nes {

class CPU;
class PPU;
class Mapper;

class Cartridge {
public:
    Cartridge();
    ~Cartridge();

    void setCPU(CPU* cpu) { m_cpu = cpu; }
    void setPPU(PPU* ppu) { m_ppu = ppu; }
    
    bool load(const fs::path& filename);
    void reset();
    
    // CPU bus access ($4020-$FFFF)
    u8 cpuRead(u16 address);
    void cpuWrite(u16 address, u8 value);
    
    // PPU bus access (CHR)
    u8 readCHR(u16 address);
    void writeCHR(u16 address, u8 value);

    // Internal VRAM access (from PPU)
    u8 readCIRAM(u16 address) const;
    void writeCIRAM(u16 address, u8 value);
    u8* getCIRAM();

    // Nametable access (for mappers that override VRAM)
    bool readNametable(u16 address, u8& value);
    bool writeNametable(u16 address, u8 value);
    
    // Mirroring
    MirrorMode getMirrorMode() const;
    
    // Mapper IRQ (for MMC3 etc.)
    void scanlineCounter();
    void clockCPU();
    void notifyPPUAddress(u16 address);
    
    // Expansion audio (for VRC6, VRC7, etc.)
    float getExpansionAudio() const;
    bool hasExpansionAudio() const;
    
    // ROM info
    bool isLoaded() const { return m_loaded; }
    const std::string& getTitle() const { return m_title; }
    u16 getMapperNumber() const { return m_rom.mapperNumber; }
    u8 getSubMapper() const { return m_rom.subMapper; }
    bool isNES20() const { return m_rom.isNES20; }
    
    // Raw ROM access (for mappers)
    std::vector<u8>& getPRG() { return m_rom.prgROM; }
    std::vector<u8>& getCHR() { return m_rom.chrROM; }
    std::vector<u8>& getPRGRAM() { return m_rom.prgRAM; }
    const std::vector<u8>& getPRG() const { return m_rom.prgROM; }
    const std::vector<u8>& getCHR() const { return m_rom.chrROM; }
    const std::vector<u8>& getPRGRAM() const { return m_rom.prgRAM; }
    
    // CPU cycle access (for mapper timing)
    u32 getCPUCycles() const;
    // CPU cycles clocked so far. Unlike getCPUCycles(), which advances once per
    // instruction, this counts every cycle, so it can time events within one.
    // It isn't saved: mappers store differences from it.
    u64 getCPUClock() const { return m_cpuClock; }
    
    // PPU access (for mappers that need scanline/cycle info)
    PPU* getPPU() const { return m_ppu; }
    // CPU access (for mappers that need to trigger IRQ)
    CPU* getCPU() const { return m_cpu; }
    
    // Save/Load state
    void saveState(Buffer* buf);
    void loadState(Buffer* buf);
    
    // Battery save/load
    void saveBattery() const;
    void loadBattery();
    bool hasBattery() const { return m_rom.hasBattery; }
    bool hasTrainer() const { return m_rom.hasTrainer; }
    bool hasCHRRAM() const { return m_rom.chrBanks == 0; }

private:
    template <typename Visit> void visitState(Visit visit);

    void logROMInfo() const;
    
    CPU* m_cpu;
    PPU* m_ppu;
    
    std::unique_ptr<Mapper> m_mapper;
    
    ROMImage m_rom;
    
    std::string m_title;
    fs::path m_romFilename;
    
    bool m_loaded;
    u64 m_cpuClock = 0;
};

} // namespace nes
