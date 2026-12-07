#pragma once

#include "mapper.h"
#include "../apu.h"
#include <array>

namespace nes {

// Forward declaration
class MMC5Audio;

// ============================================================
// MMC5 Square Channel - Wrapper around APU PulseChannel
// MMC5 square channels are identical to APU pulse channels
// except they have no sweep
// ============================================================
class MMC5Square {
    friend class MMC5Audio;  // Allow MMC5Audio to access private members
    
public:
    void reset();
    void writeRegister(u8 addr, u8 value);
    void clock() { m_channel.clockTimer(); }
    void clockLengthCounter() { m_channel.clockLength(); }
    void clockEnvelope() { m_channel.clockEnvelope(); }
    u8 getOutput() const;
    bool isEnabled() const { return !m_channel.lengthCounter.isZero(); }
    
    // State save/load
    template <typename Visit> void visitState(Visit visit);
    void saveState(Buffer* buf);
    void loadState(Buffer* buf);
    
private:
    // Reuse APU PulseChannel (sweep will be disabled/ignored)
    APU::PulseChannel m_channel;
};

// ============================================================
// MMC5 Audio Controller
// ============================================================
class MMC5Audio {
public:
    void reset();
    void writeRegister(u16 addr, u8 value);
    u8 readRegister(u16 addr);
    void clock();  // Called every CPU cycle
    float getOutput() const;
    
    // State save/load
    template <typename Visit> void visitState(Visit visit);
    void saveState(Buffer* buf);
    void loadState(Buffer* buf);
    
private:
    MMC5Square m_square1;
    MMC5Square m_square2;
    
    // PCM channel
    bool m_pcmReadMode;
    bool m_pcmIRQEnabled;
    u8 m_pcmOutput;
    
    // Frame counter for envelope/length counter (~240 Hz)
    s32 m_frameCounter;  // Countdown to next envelope/length clock
    static constexpr s32 FRAME_COUNTER_PERIOD = 1789773 / 240;  // ~7457 CPU cycles

    // Cycle counter for timer
    bool m_oddCycle;
};

// Mapper 5: MMC5 (ExROM) - Most complex NES mapper
class Mapper005 : public Mapper {
public:
    Mapper005(Cartridge* cartridge);
    void reset() override;
    
    u8 cpuRead(u16 address) override;
    void cpuWrite(u16 address, u8 value) override;
    u8 readCHR(u16 address) override;
    void writeCHR(u16 address, u8 value) override;

    bool readNametable(u16 address, u8& value) override;
    bool writeNametable(u16 address, u8 value) override;
    
    void scanlineCounter() override;
    void clockCPU() override;
    
    // Expansion audio
    float getAudioOutput() const override;
    bool hasExpansionAudio() const override { return true; }
    
    void saveState(Buffer* buf) override;
    void loadState(Buffer* buf) override;
    
private:
    template <typename Visit> void visitState(Visit visit);

    using CHRPages = std::array<u8*, 8>;
    // The CHR byte at address for the PPU's current fetch; background and
    // sprite fetches can see different banks
    u8& getCHRByte(u16 address);
    void updatePRGBanks();
    // Maps a $8000-$DFFF window to ROM or, with bit 7 of the register clear, RAM
    void mapPRGWindow(u16 address, u32 sizeKB, u8 bankReg);
    u8* getPRGRAMBank(u8 bankReg);
    void updateCHRBanks();
    void mapCHRBank(CHRPages& pages, u32 first, u32 sizeKB, u16 bank);
    u8 readExRAM(u16 address);
    void writeExRAM(u16 address, u8 value);
    bool isInSplitRegion() const;   // Check if nametable address is in split screen region
    
    // PRG mode and banks
    u8 m_prgMode;           // PRG banking mode (0-3)
    u8 m_prgBankRegs[5];    // PRG bank registers
    std::array<u8*, 4> m_prgRAMPages{};  // RAM mapped at each $8000 page, or null for ROM
    bool m_prgRAMProtect1;
    bool m_prgRAMProtect2;
    
    // CHR mode and banks
    u8 m_chrMode;           // CHR banking mode (0-3)
    u8 m_chrUpperBits;      // CHR upper bits from $5130 (bits 8-9 of 10-bit banks)
    u16 m_chrBankRegs[12];  // CHR bank registers (extended to 10 bits)
    CHRPages m_spriteCHRPages{};  // Pages from $5120-$5127
    CHRPages m_bgCHRPages{};      // Pages from $5128-$512B, for background fetches
    u16 m_lastCHRReg;       // Last written CHR register (0x5120-0x5127 for sprite, 0x5128-0x512B for BG)
    
    // Nametable mapping
    u8 m_nametableMapping;
    u8 m_fillModeTile;
    u8 m_fillModeAttr;
    
    // Extended RAM (1KB)
    std::array<u8, 1024> m_exRAM;
    u8 m_exRAMMode;
    
    // IRQ
    u8 m_irqScanline;
    u8 m_irqStatus;
    bool m_irqEnable;
    bool m_inFrame;
    u8 m_scanlineCounter;
    
    // Multiplier
    u8 m_multiplicand;
    u8 m_multiplier;
    
    // Additional RAM (up to 64KB)
    std::array<u8, 0x10000> m_prgRAMExt;

    // PPU Fetch State
    u8 m_capturedExRAM;
    
    // Split screen registers ($5200-$5202)
    u8 m_splitMode;
    u8 m_splitScroll;
    u8 m_splitBank;
    bool m_inSplitRegion;  // Track if current tile is from split region
    
    // Scanline the PPU last prefetched for, as seen at the end of the line before
    u16 m_prefetchScanline;
    
    // MMC5 expansion audio
    MMC5Audio m_audio;
};

} // namespace nes

