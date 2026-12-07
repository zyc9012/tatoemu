#pragma once

#include "../cartridge.h"
#include <array>

namespace nes {

// Base class for cartridge mappers. Most mappers only decode their registers
// and switch banks with mapPRG()/mapCHR(); the default bus accessors then read
// and write through the resulting page tables.
class Mapper {
public:
    explicit Mapper(Cartridge* cartridge);
    virtual ~Mapper() = default;

    // The mapper for an iNES mapper number, or null if it isn't supported
    static std::unique_ptr<Mapper> create(u16 number, Cartridge* cartridge);
    
    virtual void reset() {
        m_mirrorMode = m_baseMirrorMode;
    }
    
    // $6000-$FFFF reads go through the PRG pages; anything below reads 0.
    virtual u8 cpuRead(u16 address);
    virtual void cpuWrite(u16 address, u8 value) = 0;
    
    virtual u8 readCHR(u16 address) {
        return m_chrPages[address >> 10][address & 0x03FF];
    }
    virtual void writeCHR(u16 address, u8 value) {
        if (m_chrPageWritable[address >> 10]) {
            m_chrPages[address >> 10][address & 0x03FF] = value;
        }
    }

    // Nametable access
    virtual bool readNametable(u16 /*address*/, u8& /*value*/) { return false; }
    virtual bool writeNametable(u16 /*address*/, u8 /*value*/) { return false; }
    
    virtual MirrorMode getMirrorMode() const { return m_mirrorMode; }
    void setBaseMirrorMode(MirrorMode mode) { m_baseMirrorMode = mode; }
    
    // Called on the attribute fetch at dot 3 of each rendering scanline (MMC5)
    virtual void scanlineCounter() {}

    // Called once per CPU cycle, after the PPU has caught up to it. Clocks
    // cycle-based IRQ counters and expansion audio.
    virtual void clockCPU() {}

    // Called whenever the PPU puts a new address on its bus
    virtual void notifyPPUAddress(u16 /*address*/) {}
    
    // Expansion audio (for VRC6, VRC7, etc.)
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
    // PRG ROM is mapped at $8000-$FFFF in 8 KB pages and CHR in 1 KB pages.
    // A bank larger than a page fills consecutive pages, starting at address.
    // Bank numbers wrap at the end of the ROM. CHR pages take writes only when
    // the cartridge has CHR RAM.
    void mapPRG(u16 address, u32 sizeKB, u32 bank);
    void mapCHR(u16 address, u32 sizeKB, u32 bank);
    // Maps one 1 KB CHR page to memory of the mapper's own, such as CIRAM
    void mapCHRPage(u16 address, u8* page, bool writable);
    // Maps one 8 KB PRG page at $8000-$FFFF to memory of the mapper's own, for
    // reads only; a null page reads 0
    void mapPRGPage(u16 address, u8* page);
    // The 1 KB page at index page of a CHR bank, wrapped as mapCHR() does. It
    // reads 0 if the cartridge has no CHR.
    u8* getCHRPage(u32 sizeKB, u32 bank, u32 page) const;
    u32 getPRGBankCount(u32 sizeKB) const;

    // The 8 KB window at $6000-$7FFF. The no-argument form maps the
    // cartridge's PRG RAM; a null page leaves the window reading 0.
    void mapPRGRAM();
    void mapPRGRAM(u8* page, bool writable);
    void writePRGRAM(u16 address, u8 value);

    Cartridge* m_cartridge;
    MirrorMode m_baseMirrorMode;
    MirrorMode m_mirrorMode;

private:
    std::array<u8*, 4> m_prgPages;
    u8* m_prgRAMPage;
    bool m_prgRAMWritable = false;
    std::array<u8*, 8> m_chrPages;
    std::array<bool, 8> m_chrPageWritable{};

    // Backs every page that maps nothing, so reads return 0. Unmapped pages
    // are never writable, so it stays zero.
    static std::array<u8, 0x2000> s_unmappedPage;
};

} // namespace nes
