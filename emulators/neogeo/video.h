#pragma once

#include "../types.h"
#include "../components/buffer.h"
#include "consts.h"
#include "memory.h"
#include <array>
#include <vector>

namespace neogeo {

class CPU;
class Cartridge;

// Text layer bank switching cache (calculated once at init)
enum class TextBankMode {
    NONE,              // No bank switching (text ROM <= 256KB)
    STANDARD,          // Standard mode
    ALTERNATE          // Alternate mode (KOF2000, KOF2003, SVC Chaos)
};

// Video - Handles all video rendering for Neo Geo: sprites and text layer
class Video {
public:
    Video();
    ~Video() = default;

    void reset();
    void step(u32 cycles);
    void newFrame();

    // Component connections
    void setCPU(CPU* cpu) { m_cpu = cpu; }
    void setCartridge(Cartridge* cartridge) { m_cartridge = cartridge; }
    void setMemory(Memory* memory) { m_memory = memory; }
    void setVideoDevice(::VideoDevice* videoDevice) { m_videoDevice = videoDevice; }
    
    // Graphics RAM access (0x00000-0x1FFFF) - 128KB total
    // Bank 0 (0x00000-0x0FFFF):
    // 0x00000-0x06FFF: Sprite tile data (SCB1: 64 bytes per sprite, 448 sprites)
    // 0x08000-0x08FFF: SCB1 mirrors
    // 0x0E000-0x0FFFF: Text layer (fix layer, 40x32 tiles)
    // Bank 1 (0x10000-0x1FFFF):
    // 0x10000-0x107FF: Sprite size/Y position (SCB2)
    // 0x10800-0x10FFF: Sprite X position (SCB3)
    // 0x1C000-0x1C7FF: Sprite list even / Sprite number & palette (SCB4)
    // 0x1D000-0x1D7FF: Sprite list odd
    u8 readGraphicsRAM8(u32 address);
    u16 readGraphicsRAM16(u32 address);
    void writeGraphicsRAM8(u32 address, u8 value);
    void writeGraphicsRAM16(u32 address, u16 value);
    
    // Get Graphics RAM base for direct access by Memory class
    u8* getGraphicsRAM() { return m_graphicsRAM.data(); }
    
    // The video controller registers at 0x3C0000-0x3C000F
    u16 readRegister(u32 address);
    void writeRegister(u32 address, u16 value);

    // Runs the video controller over the CPU cycles from oldFrameCycles to
    // newFrameCycles, counted from the start of the frame: it advances the
    // scanline, raises vblank and fires the timer interrupt.
    void step(u32 oldFrameCycles, u32 newFrameCycles);
    // CPU cycles from frameCycles to the next scanline or timer interrupt
    u32 cyclesToNextEvent(u32 frameCycles) const;
    // The CPU's frame cycle count goes back by a frame; so does the timer
    void endFrame() { m_timerIRQCycle -= CPU_CYCLES_PER_FRAME; }
    
    // Rendering control
    void setEnableGraphics(bool enable) { m_enableGraphics = enable; }
    void setEnableSprites(bool enable) { m_enableSprites = enable; }
    void setEnableText(bool enable) { m_enableText = enable; }
    
    // Save/Load state
    void saveState(Buffer* buf);
    void loadState(Buffer* buf);

private:
    template <typename Visit> void visitState(Visit visit);

    CPU* m_cpu;
    Cartridge* m_cartridge;
    Memory* m_memory;
    VideoDevice* m_videoDevice;
    
    // Frame buffer (ARGB8888 format)
    std::vector<u32> m_frameBuffer;
    
    // Graphics RAM (128KB - two 64KB banks)
    // Contains sprite control blocks and text layer
    std::array<u8, GRAPHICS_RAM_SIZE> m_graphicsRAM;
    
    // Decoded text tiles (up to 4096 8x8 tiles, 32 bytes each decoded)
    std::vector<u8> m_decodedText;
    std::vector<u8> m_decodedTextBIOS;
    
    // 1 for each text tile that is fully transparent
    std::vector<u8> m_textTileTransparent;
    std::vector<u8> m_textTileTransparentBIOS;
    
    // 1 for each sprite tile that is fully transparent
    std::vector<u8> m_spriteTileTransparent;
    
    // 32-bit palette (converted from 16-bit palette in Memory's palette RAM)
    std::array<u32, 4096> m_palette;
    
    // Frame state
    u32 m_scanline;
    u32 m_cycles;

    // Sprite frame timing
    u8 m_spriteFrameSpeed;     // Sprite frame animation speed
    u8 m_spriteFrameTimer;     // Timer for sprite frame advancement
    u8 m_spriteFrame;          // Current sprite animation frame (0-7)
    
    // Video controller state (for auto-increment VRAM access)
    u16 m_graphicsRAMPointer;  // Current VRAM byte address (0x00000-0xFFFF)
    u32 m_graphicsRAMBank;     // Current VRAM bank (0x00000 or 0x10000)
    s32 m_graphicsRAMModulo;   // VRAM modulo in bytes (added to pointer after each access)
    
    // Interrupts and the timer
    u16 m_irqControl;          // REG_LSPCMODE: timer mode and sprite frame speed
    u32 m_irqOffset;           // Timer reload value, in 6 MHz pixel clocks
    u32 m_timerIRQCycle;       // Frame CPU cycle the timer interrupt fires on
    u8 m_irqAcknowledge;       // Interrupts acknowledged and not raised since
    
    // Rendering enable flags
    bool m_enableGraphics;
    bool m_enableSprites;
    bool m_enableText;
    
    // The sprite strip being drawn. Chained strips continue from the one
    // before, so it carries over from one strip to the next.
    struct SpriteStrip {
        s32 x = 0;
        s32 y = 0;
        s32 xZoom = 0;
        s32 yZoom = 0;
        s32 size = 0;    // In tiles; 0x20 and up fills the whole height
    };
    SpriteStrip m_strip;
    
    // Tile mask for sprite ROMs
    u32 m_spriteTileMask;
    u32 m_maxSpriteTile;
    
    // Zoom ROM (256 bytes * 256 zoom levels)
    std::vector<u8> m_zoomROM;
    
    // Screen dimensions
    u32 m_screenWidth;
    u32 m_screenHeight;
    // Pixels cropped from the left of the full picture
    s32 getLeftCrop() const { return static_cast<s32>(FULL_SCREEN_WIDTH - m_screenWidth) / 2; }
    
    // Slice rendering (for partial screen updates)
    u32 m_sliceStart;
    u32 m_sliceEnd;
    bool m_displayStarted;     // Palette latched and backdrop cleared for this frame
    
    TextBankMode m_textBankMode;
    std::array<u32, 40> m_bankLookupAddress;  // Column to address offset mapping
    std::array<u32, 40> m_bankLookupShift;    // Column to bit shift mapping

    // Sprite strips the hardware draws, out of the 448 in sprite RAM
    static constexpr u32 MAX_SPRITE_BANKS = 0x17D;

    // Sprite bank limit for optimization
    u32 m_maxSpriteBank;
    
    // VRAM access through the video controller. The pointer is a word
    // address with the bank in bit 15; only writes advance it, by the modulo.
    u16 readVRAM();
    void writeVRAM(u16 value);
    void setVRAMPointer(u16 pointer) {
        m_graphicsRAMPointer = pointer << 1;
        m_graphicsRAMBank = (pointer & 0x8000) ? 0x10000 : 0x00000;
    }

    // Interrupts
    void vblankIRQ();
    void timerIRQ();
    void reloadIRQTimer(u8 bit);
    bool isTimerIRQEnabled() const;
    void updateSpriteFrame();

    void renderSprites();

    // Helper functions
    void startDisplay();
    void clearScreen();
    void initTextBankSwitching();  // Initialize text bank switching tables
    
    // Palette handling
    void updatePalette();
    u32 convertPaletteEntry(u16 entry, bool darken);
    
    // Render text
    void renderText();
    
    // Sprite rendering helpers
    void renderSpriteBank(u32 bankIndex, const SpriteStrip& strip);
    void renderSpriteLine(const u32* palette, s32 xPos, s32 yPos, u32 tileNumber, u32 line,
                          bool flipX, u32 xZoom);
    
    // Text rendering helpers  
    void renderTextTile(s32 x, s32 y, u32 tileNum, u32 paletteOffset, const u8* textROM);
    
    // Initialize decoded text and sprite attributes
    void initTextROM();
    void initSpriteROM();
    void updateTextTileAttrib(u32 offset, u32 size);
    void updateSpriteTileAttrib(u32 offset, u32 size);
    
    // Calculate sprite bank limit for optimization
    void calcSpriteBankLimit();
};

} // namespace neogeo
