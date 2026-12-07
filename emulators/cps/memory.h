#pragma once

#include "../types.h"
#include "db.h"
#include "consts.h"
#include "../components/eeprom/eeprom.h"
#include <array>
#include "../components/buffer.h"

namespace cps {

class CPU;
class SoundCPU;
class Video;
class Audio;
class Cartridge;
class Controller;

// Unified Memory Map (CPS1 and CPS2):
// 0x000000-0x3FFFFF: Program ROM (max 4MB, encrypted for CPS2)
// 0x400000-0x40000F: CPS2 Registers (Frg registers, CPS2 only)
// 0x660000-0x663FFF: Extra RAM (16KB, CPS2 only)
// 0x664001: Frame toggle register (CPS2 only)
// 0x618000-0x619FFF: QSound shared RAM (4KB, CPS2 only)
// 0x708000-0x717FFF: Object RAM (64KB, CPS2 only)
// 0x800000-0x8001FF: I/O Ports and CPS Registers
// 0x900000-0x92FFFF: Video RAM (VRAM) - 192KB
// 0xFF0000-0xFFFFFF: Work RAM - 64KB

class Memory {
public:
    Memory();
    ~Memory() = default;

    void reset();
    
    // 68000 memory access
    u8 read8(u32 address);
    u16 read16(u32 address);
    u32 read32(u32 address);
    u8 read8Data(u32 address);
    u16 read16Data(u32 address);
    u32 read32Data(u32 address);
    void write8(u32 address, u8 value);
    void write16(u32 address, u16 value);
    void write32(u32 address, u32 value);
    
    // Z80 memory access
    u8 readZ80(u32 address);
    void writeZ80(u32 address, u8 value);
    u8 readZ80Opcode(u32 address);
    u8 readZ80OpcodeArg(u32 address);
    
    // Component connections
    void setCPU(CPU* cpu) { m_cpu = cpu; }
    void setSoundCPU(SoundCPU* soundCPU) { m_soundCPU = soundCPU; }
    void setVideo(Video* video) { m_video = video; }
    void setAudio(Audio* audio) { m_audio = audio; }
    void setCartridge(Cartridge* cartridge) { m_cartridge = cartridge; }
    void setController(Controller* controller) { m_controller = controller; }

    // The 32 KB bank of CPS2 object RAM visible at 0x708000
    const u8* getObjectRAM() const { return m_objRAM.data() + (m_objectBank ? 0x8000 : 0); }
    
    // Save/Load state
    void saveState(Buffer* buf);
    void loadState(Buffer* buf);

private:
    template <typename Visit> void visitState(Visit visit);

    // Component pointers
    CPU* m_cpu;
    SoundCPU* m_soundCPU;
    Video* m_video;
    Audio* m_audio;
    Cartridge* m_cartridge;
    Controller* m_controller;
    Board m_board = Board::CPS1;
    
    // RAM banks (common)
    std::array<u8, 64 * 1024> m_workRAM;      // 0xFF0000-0xFFFFFF (64KB)
    std::array<u8, 8 * 1024> m_soundRAM;      // Z80/QSound RAM (8KB) - CPS1 non-QSound: 0xD000-0xD7FF (2KB), CPS1 QSound & CPS2: 0xC000-0xCFFF (4KB) and 0xF000-0xFFFF (4KB)

    // CPS2-specific RAM banks
    std::array<u8, 16 * 1024> m_extraRAM;     // 0x660000-0x663FFF (16KB, CPS2 only)
    std::array<u8, 64 * 1024> m_objRAM;       // 0x708000-0x717FFF (64KB, CPS2 only)
    
    // CPS2 registers (0x400000-0x40000F, CPS2 only)
    std::array<u8, 16> m_frgRegs;
    
    // Z80 ROM banking
    u8 m_z80Bank;                              // Current ROM bank (0-15)

    // CPS2 object RAM banking
    u8 m_objectBank;                           // Current object RAM bank (0-1)
    
    // Plain memory the 68000 reaches directly, per 64 KB page; null pages go
    // through the slow paths. Instruction fetches see the decrypted CPS2 ROM
    // and data reads the encrypted one, hence two read tables.
    std::array<const u8*, 256> m_fetchPages{};
    std::array<const u8*, 256> m_dataPages{};
    std::array<u8*, 256> m_writePages{};
    void mapPages();
    u8 readSlow8(u32 address);
    u16 readSlow16(u32 address);
    void writeSlow8(u32 address, u8 value);
    void writeSlow16(u32 address, u16 value);

    // The same for the Z80, per 2 KB page. CPS1 QSound games keep decrypted
    // opcodes in the second half of the sound ROM, and CPS2 fetches code from
    // the QSound register range, so opcode and argument fetches have their
    // own tables.
    std::array<const u8*, 32> m_z80DataPages{};
    std::array<const u8*, 32> m_z80OpcodePages{};
    std::array<const u8*, 32> m_z80ArgPages{};
    std::array<u8*, 32> m_z80WritePages{};
    void mapZ80Pages();
    u8 readZ80Slow(u32 address);
    u8 readZ80OpcodeSlow(u32 address);
    u8 readZ80OpcodeArgSlow(u32 address);
    void writeZ80Slow(u32 address, u8 value);

    // Input port reading
    u8 readPort(u16 port);
    void writePort(u16 port, u8 value);
    
    // Helper methods (now use virtual Video methods)
    u8 readVRAM8(u32 address);
    u16 readVRAM16(u32 address);
    u32 readVRAM32(u32 address);
    void writeVRAM8(u32 address, u8 value);
    void writeVRAM16(u32 address, u16 value);
    void writeVRAM32(u32 address, u32 value);
    
    // CPS1-specific: Protection calculation
    u16 m_protCalc[2];
    
    // CPS1-specific: Memory protection offsets
    // [0] = write operand 1, [1] = write operand 2
    // [2] = read low word, [3] = read high word
    u8 m_memProt[4];
    
    // CPS1-specific: Board ID (each CPS1 game has a specific board identifier)
    u8 m_boardId[3];  // {offset, ID byte 1, ID byte 2}
    
    // Sound communication (from 68000 to Z80)
    u8 m_soundCommand;  // Sound command latch
    u8 m_soundFade;     // Sound fade value
    
    // CPS2 QSound registers
    u8 m_qscCmd[2];     // QSound command bytes [0] and [1] (written to 0xD000 and 0xD001)
    
    // CPS2-specific: Frame toggle register (0x664001)
    u8 m_n664001;
    
    // EEPROM
    EEPROM m_eeprom;
};

} // namespace cps
