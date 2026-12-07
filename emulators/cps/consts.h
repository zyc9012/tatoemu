#pragma once

#include "../types.h"

namespace cps {

// Screen dimensions (shared between CPS1 and CPS2)
constexpr u16 SCREEN_WIDTH = 384;
constexpr u16 SCREEN_HEIGHT = 224;

// Frame rate (CPS systems run at ~59.63 Hz)
constexpr double TARGET_FPS = 59.6294;

// Memory sizes (shared)
constexpr u32 VRAM_SIZE = 192 * 1024;  // 192 KB VRAM

// The three boards differ in memory map, sound hardware and timing. CPS1
// QSound games run CPS1 video with the CPS2 sound system.
enum class Board : u8 {
    CPS1,
    CPS1QSound,
    CPS2,
};

struct BoardTiming {
    u32 cpuFrequency;
    u32 soundCPUFrequency;
    u32 cpuCyclesPerFrame;
    u32 soundCPUCyclesPerFrame;
};

constexpr BoardTiming makeBoardTiming(u32 cpuFrequency, u32 soundCPUFrequency) {
    return { cpuFrequency, soundCPUFrequency,
             static_cast<u32>(cpuFrequency / TARGET_FPS),
             static_cast<u32>(soundCPUFrequency / TARGET_FPS) };
}

constexpr BoardTiming getBoardTiming(Board board) {
    switch (board) {
        case Board::CPS1:       return makeBoardTiming(10000000, 4000000);
        case Board::CPS1QSound: return makeBoardTiming(10000000, 8000000);
        case Board::CPS2:       return makeBoardTiming(16000000, 8000000);
    }
    return makeBoardTiming(10000000, 4000000);
}

} // namespace cps
