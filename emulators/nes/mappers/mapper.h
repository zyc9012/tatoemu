#pragma once

#include "../cartridge.h"

namespace nes {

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
