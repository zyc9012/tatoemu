#pragma once

#include "../types.h"
#include "consts.h"
#include "cpu.h"
#include <filesystem>
#include <string>
#include <vector>
#include <memory>
#include "../components/buffer.h"

namespace nes {

class CPU;
class PPU;

// Forward declarations for mappers
class Mapper;
class Mapper000;
class Mapper001;
class Mapper002;
class Mapper003;
class Mapper004;
class Mapper005;
class Mapper009;
class Mapper010;
class Mapper019;
class Mapper023;
class Mapper024;
class Mapper025;
class Mapper026;
class Mapper069;
class Mapper073;
class Mapper074;
class Mapper162;
class Mapper163;
class Mapper164;
class Mapper178;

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
    void clockAudio();
    float getExpansionAudio() const;
    bool hasExpansionAudio() const;
    
    // ROM info
    bool isLoaded() const { return m_loaded; }
    const std::string& getTitle() const { return m_title; }
    u16 getMapperNumber() const { return m_mapperNumber; }
    u8 getSubMapper() const { return m_subMapper; }
    bool isNES20() const { return m_isNES20; }
    
    // Raw ROM access (for mappers)
    std::vector<u8>& getPRG() { return m_prgROM; }
    std::vector<u8>& getCHR() { return m_chrROM; }
    std::vector<u8>& getPRGRAM() { return m_prgRAM; }
    const std::vector<u8>& getPRG() const { return m_prgROM; }
    const std::vector<u8>& getCHR() const { return m_chrROM; }
    const std::vector<u8>& getPRGRAM() const { return m_prgRAM; }
    
    // CPU cycle access (for mapper timing)
    u32 getCPUCycles() const;
    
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
    bool hasBattery() const { return m_hasBattery; }
    bool hasTrainer() const { return m_hasTrainer; }

private:
    template <typename Visit> void visitState(Visit visit);

    bool parseINES(const std::vector<u8>& data);
    void createMapper();
    
    CPU* m_cpu;
    PPU* m_ppu;
    
    std::unique_ptr<Mapper> m_mapper;
    
    std::vector<u8> m_prgROM;    // PRG ROM
    std::vector<u8> m_chrROM;    // CHR ROM (or RAM)
    std::vector<u8> m_prgRAM;    // PRG RAM (battery-backed SRAM)
    std::vector<u8> m_trainer;   // Trainer data (512 bytes, mapped at $7000-$71FF)
    
    std::string m_title;
    fs::path m_romFilename;
    
    u16 m_mapperNumber;          // Mapper number (up to 4095 for NES 2.0)
    u8 m_subMapper;              // Sub-mapper number (NES 2.0 only)
    u8 m_prgBanks;               // Number of 16KB PRG ROM banks (legacy, for display)
    u8 m_chrBanks;               // Number of 8KB CHR ROM banks (legacy, for display)
    MirrorMode m_mirrorMode;
    bool m_hasBattery;
    bool m_hasTrainer;
    bool m_isNES20;              // NES 2.0 format flag
    bool m_loaded;
};

// Base mapper class
class Mapper {
public:
    Mapper(Cartridge* cartridge) : m_cartridge(cartridge) {}
    virtual ~Mapper() = default;
    
    virtual void reset() {
        m_mirrorMode = m_baseMirrorMode;
    }
    
    virtual u8 cpuRead(u16 address) = 0;
    virtual void cpuWrite(u16 address, u8 value) = 0;
    
    virtual u8 readCHR(u16 address) = 0;
    virtual void writeCHR(u16 address, u8 value) = 0;

    // Nametable access
    virtual bool readNametable(u16 /*address*/, u8& /*value*/) { return false; }
    virtual bool writeNametable(u16 /*address*/, u8 /*value*/) { return false; }
    
    virtual MirrorMode getMirrorMode() const { return m_mirrorMode; }
    void setBaseMirrorMode(MirrorMode mode) { m_baseMirrorMode = mode; }
    
    // Called on the attribute fetch at dot 3 of each rendering scanline (MMC5)
    virtual void scanlineCounter() {}

    // Called once per CPU cycle, after the PPU has caught up to it
    virtual void clockCPU() {}

    // Called whenever the PPU puts a new address on its bus
    virtual void notifyPPUAddress(u16 /*address*/) {}
    
    // Expansion audio (for VRC6, VRC7, etc.)
    virtual void clockAudio() {}
    virtual float getAudioOutput() const { return 0.0f; }
    virtual bool hasExpansionAudio() const { return false; }
    
    // Save/Load state.  The walk every mapper shares; a mapper with state of
    // its own calls Mapper::visitState() first from its own visitState().
    template <typename Visit> void visitState(Visit visit) {
        visit(m_baseMirrorMode);
        visit(m_mirrorMode);
    }
    virtual void saveState(Buffer* buf) { visitState(StateWriter{buf}); }
    virtual void loadState(Buffer* buf) { visitState(StateReader{buf}); }
    
protected:
    Cartridge* m_cartridge;
    MirrorMode m_baseMirrorMode;
    MirrorMode m_mirrorMode;
};


} // namespace nes
