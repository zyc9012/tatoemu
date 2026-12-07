#pragma once

#include "../types.h"
#include <string>
#include <vector>

namespace cps {

// Graphics types for ROM bank mapping (CPS1 only)
enum GraphicsType {
    GFXTYPE_SPRITES = (1 << 0),
    GFXTYPE_SCROLL1 = (1 << 1),
    GFXTYPE_SCROLL2 = (1 << 2),
    GFXTYPE_SCROLL3 = (1 << 3),
    GFXTYPE_STARS   = (1 << 4),
};

// ROM entry types (merged from CPS1 and CPS2)
enum class ROMType {
    PROGRAM,        // 68000 program ROM
    GRAPHICS,       // Graphics/tile ROM
    GRAPHICS_SPLIT4,  // Graphics/tile ROM (SPLIT4)
    SOUND_PROGRAM,  // Z80 sound program ROM
    SOUND_SAMPLE,   // ADPCM sample ROMs (CPS1) or QSound samples (CPS2)
    PLD,            // PLD files (optional, CPS1 only)
    ENCRYPTION_KEY, // Decryption key (CPS2 only)
    UNKNOWN
};

// ROM entry flags (merged from CPS1 and CPS2)
enum ROMFlags {
    ROM_FLAG_INTERLEAVE = 0x01,  // Program ROM needs interleaving (CPS1 only)
    ROM_FLAG_OPTIONAL = 0x02,    // Optional ROM
};

// ROM file entry
struct ROMEntry {
    const char* filename;
    u32 size;
    u32 crc32;
    ROMType type;
    u8 flags;
};

// CPS1 Board types (B-board revisions)
enum class CPSBoard {
    CPS_B_01 = 0,
    CPS_B_02 = 1,
    CPS_B_03 = 2,
    CPS_B_04 = 3,
    CPS_B_05 = 4,
    CPS_B_11 = 5,
    CPS_B_12 = 6,
    CPS_B_13 = 7,
    CPS_B_14 = 8,
    CPS_B_15 = 9,
    CPS_B_16 = 10,
    CPS_B_17 = 11,
    CPS_B_18 = 12,
    CPS_B_21_DEF = 13,
    CPS_B_21_BT1 = 14,
    CPS_B_21_BT2 = 15,
    CPS_B_21_BT3 = 16,
    CPS_B_21_BT4 = 17,
    CPS_B_21_BT5 = 18,
    CPS_B_21_BT6 = 19,
    CPS_B_21_BT7 = 20,
    CPS_B_21_QS1 = 21,
    CPS_B_21_QS2 = 22,
    CPS_B_21_QS3 = 23,
    CPS_B_21_QS4 = 24,
    CPS_B_21_QS5 = 25,
};

// Graphics bank range entry (for ROM bank mapping, CPS1 only)
struct GraphicsRange {
    u32 type;
    u32 start;
    u32 end;
    u32 bank;
};

// Graphics ROM mappers (CPS1 only)
enum class CPSMapper {
    MAPPER_LWCHR = 0,
    MAPPER_LW621 = 1,
    MAPPER_DM620 = 2,
    MAPPER_ST24M1 = 3,
    MAPPER_TK22B = 7,
    MAPPER_WL24B = 8,
    MAPPER_S224B = 9,
    MAPPER_YI24B = 10,
    MAPPER_AR24B = 11,
    MAPPER_AR22B = 12,
    MAPPER_O224B = 13,
    MAPPER_MS24B = 14,
    MAPPER_CK24B = 15,
    MAPPER_NM24B = 16,
    MAPPER_CA24B = 17,
    MAPPER_STF29 = 19,
    MAPPER_RT24B = 20,
    MAPPER_KD29B = 22,
    MAPPER_CC63B = 23,
    MAPPER_KR63B = 24,
    MAPPER_S9263B = 25,
    MAPPER_VA63B = 26,
    MAPPER_Q522B = 28,
    MAPPER_TK263B = 29,
    MAPPER_CD63B = 30,
    MAPPER_PS63B = 31,
    MAPPER_MB63B = 32,
    MAPPER_QD22B = 33,
    MAPPER_TN2292 = 35,
    MAPPER_RCM63B = 36,
    MAPPER_SFZ63B = 36,
    MAPPER_PKB10B = 37,
    MAPPER_SFZCH = 39,
    MAPPER_POKONYAN = 42,
    MAPPER_GULUN = 44,
    MAPPER_CP1B1F = 45,
    MAPPER_NONE = 255,
};

enum GameFlags {
    GAME_FLAG_VERTICAL_SCREEN = 0x01,
    GAME_FLAG_CPS1_QSOUND = 0x02,
    // CPS2 scroll 3 tiles that live elsewhere in the graphics ROM than usual
    GAME_FLAG_SCROLL3_AT_ROM_START = 0x04,      // From the ROM's start, not 8 MB in
    GAME_FLAG_SCROLL3_HIGH_TILES_DOWN = 0x08,   // Tiles 0x5800 and up come from 0x4000 lower
    GAME_FLAG_SCROLL3_LOW_TILES_UP = 0x10,      // Tiles below 0x5600 come from 0x4000 higher
};

// Board configuration (CPS1 only)
struct BoardConfig {
    u8 boardIdOffset;      // Offset where board ID is stored (from 0x800100)
    u8 boardIdValue1;      // First byte of board ID
    u8 boardIdValue2;      // Second byte of board ID
    u8 layerControlReg;    // Layer control register offset
    u8 paletteControlReg;  // Palette control register offset
    u8 maskAddr[4];        // Priority mask addresses
    u16 layerEnable[6];    // Layer enable bits (layers 1-3 scroll, 4-5 star field)
    u8 memProt[4];         // Memory protection offsets for multiplication registers
};

struct CPS1DecryptKeys {
    u32 swapKey1;
    u32 swapKey2;
    u32 addrKey;
    u32 xorKey;
};

// Game database entry (unified for CPS1 and CPS2)
struct GameInfo {
    const char* romSetName;        // MAME ROM set name
    const char* name;              // Game name
    u8 cpsVer;                     // CPS version: 1 for CPS1, 2 for CPS2
    const ROMEntry* roms;          // Array of ROM entries
    u32 romCount;                  // Number of ROM entries
    u8 flags;                      // Game flags

    // CPS1-specific fields
    CPSBoard board;                // B-board type
    CPSMapper mapper;              // Graphics ROM mapper
    const CPS1DecryptKeys* cps1DecKeys;  // CPS1 decryption keys
};

// Game database
class GameDatabase {
public:
    static const GameInfo* findGame(const std::string& romSetName);
    static bool validateROM(const std::string& filename, const std::vector<u8>& data, const ROMEntry& entry);
    static u32 calculateCRC32(const std::vector<u8>& data);
    
    // CPS1-specific functions
    static BoardConfig getBoardConfig(CPSBoard board);
    static void getGraphicsMapper(CPSMapper mapper, u32 sizes[4], const GraphicsRange*& mapperTable);
    
private:
    static const GameInfo s_cps1_games[];
    static const GameInfo s_cps2_games[];
    static const u32 s_cps1_gameCount;
    static const u32 s_cps2_gameCount;
};

} // namespace cps
