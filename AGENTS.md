# AGENTS.md

Guidance for AI coding agents working in this repository.

TatoEmu is a multi-system retro emulator written in C++20. It builds as a native
SDL3 application and as a WebAssembly module driven by a Preact front-end.
`README.md` covers user-facing documentation (controls, CLI options, supported
cartridge types); this file covers what you need to change the code.

## Build and verify

Both build trees are already configured. Prefer incremental builds.

```sh
# Native — produces build/tatoemu
cmake --build build -j8

# WebAssembly — produces build-wasm/emulator/tatoemu.js and build-wasm/dist/
cmake --build build-wasm -j8

# Web front-end type check only (much faster than a full wasm build)
cd platforms/wasm/web && npx tsc --noEmit
```

The emsdk lives outside the workspace, so the WASM
build needs unsandboxed execution.

Configuring from scratch, if a build tree is missing:

```sh
cmake -S . -B build -DPLATFORM=native -DCMAKE_BUILD_TYPE=Release
emcmake cmake -S . -B build-wasm -DPLATFORM=wasm -DCMAKE_BUILD_TYPE=Release
```

The WASM target runs `npm run build` in `platforms/wasm/web` as part of the
CMake build and copies the result into `build-wasm/dist/`.

Requirements: CMake 3.20+, a C++20 compiler, SDL3 (`find_package(SDL3 CONFIG)`),
and Emscripten + npm for the web target.

### Testing

There is no test suite, no CTest setup, and no test target. Verification is
ROM-driven:

1. Native: `./build/tatoemu <rom>` and watch the game.
2. Browser: serve the built front-end and drive it with a real ROM, e.g.
   `python3 -m http.server 8232 --directory build-wasm/dist`.
3. Compare against the reference emulators in `ref/` when behaviour is in doubt.

Always regression-check a couple of unrelated games on the same core after a
timing or interrupt change — these are easy to break silently.

#### Headless regression tools

Two tools under `tools/` run a ROM with no window and hash the output. There
is no input unless `--press` scripts some. A change meant to preserve behaviour, such as a refactor, should leave
every hash unchanged. They are not part of the default build:

```sh
cmake --build build -j8 --target audiohash framehash

# Hash of every rendered frame, one "<frame> <hash>" line each
./build/framehash <rom> --frames 3600 --list new.txt
# Write chosen frames as PNG to look at a difference
./build/framehash <rom> --frames 1830 --png /tmp/frames --png-frames 1825-1829
# Press keys (SDL key names, default bindings) at given frames to reach
# a mode no attract sequence shows, e.g. Sonic 2's two-player game
./build/framehash <rom> --frames 1700 --press Down@920 --press Return@950 --press Return@1100

# Hash of all audio output; --state adds the save-state hash, a save/load/save
# round-trip check and a check that the loaded state plays on identically
./build/audiohash <rom> --frames 600 --state /tmp/check.state
```

To compare with a baseline, build the same tool at the base commit in a
separate worktree and diff the lists. The first differing line is the first
frame that changed:

```sh
git worktree add /tmp/tatoemu-base HEAD
cmake -S /tmp/tatoemu-base -B /tmp/tatoemu-base/build -DPLATFORM=native -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/tatoemu-base/build -j8 --target framehash
/tmp/tatoemu-base/build/framehash <rom> --frames 3600 --list old.txt
diff old.txt new.txt
```

Both tools set `Config::SaveFiles` to false, so a `.sav` next to the ROM
neither affects the result nor gets overwritten, and pin `Config::FixedTime`,
so emulated real-time clocks start at the same date on every run. Known state
failures: NES games with expansion audio (VRC6, MMC5) fail the resume check.

## Layout

| Path | Contents |
| --- | --- |
| `emulators/` | All emulation code. One directory and one namespace per system. |
| `emulators/components/` | Shared CPU cores (`m68k`, `z80`, `sm83`, `arm7tdmi`, `m6502`), sound cores (`ym2151`, `fm`, `qsound`, `msm6295`, `ay8910`, `sn76496`), serial EEPROM, save-state `Buffer`. |
| `platforms/native/` | SDL3 entry point, `tatoemu.ini` parsing, CLI options. Builds the cores once as the `tatoemu_core` object library shared with `tools/`. |
| `platforms/wasm/` | Emscripten entry point (`main.cpp`) and the Preact web app under `web/`. |
| `platforms/CMakeLists.common.txt` | Shared source list and `apply_common_target_settings()`. |
| `tools/` | Headless regression tools `audiohash` and `framehash`, sharing `common/headless.{h,cpp}`. Native only. |
| `utilities/` | `zip_reader` (miniz wrapper), `inih`. |
| `vendor/` | Vendored SDL source. Untracked. |
| `ref/` | Read-only upstream emulator sources for cross-checking. Untracked. |
| `roms/` | Local test ROMs. Untracked. |

Cores: `gb`, `gba`, `nes`, `md`, `cps` (CPS1 + CPS2), `neogeo`.

Each core follows the same file layout: `core.{h,cpp}` implementing the abstract
interface, then `cpu`, `memory`, `cartridge`, and system-specific parts
(`ppu`/`video`, `apu`/`audio`, `mmu`, `timer`, `joypad`/`controller`,
`sound_cpu`), plus `config.h` and `consts.h`.

`ref/` is a reference, not a dependency. Read it to confirm hardware behaviour,
but never copy code from it and never add it to the build.

## Architecture

**Core interface.** Every system implements `::Core` from `emulators/core.h`:
`initialize`, `setVideoDevice`, `setAudioDevice`, `loadROM`, `handleInput`,
`update` (runs exactly one frame), `updateGameSpeed`, `setAudioSampleRate`,
`setAudioVolume`, `getTargetFPS`, `getScreenWidth`, `getScreenHeight`,
`saveState`, `loadState`, `getGameTitle`. Optional overrides:
`loadBootrom`, `getDisplayAspectRatio` (MD, CPS and NeoGeo override this),
`getCheatMemory`.

**ROM detection.** `Emulator::determineCoreType()` in `emulators/emulator.cpp`
dispatches on the file extension, case-insensitively; a `.bin` file must carry a
Mega Drive header. Inside a `.zip` it looks for a cartridge image, then the CPS
and NeoGeo game databases, then a `.bin` entry with a Mega Drive header.

**Save states.** Each component lists its persistent fields once, in a private
`template <typename Visit> void visitState(Visit visit)`: `visit(field)` for
plain objects and arrays, `visit.bytes(ptr, size)` for the contents of a vector.
`saveState(Buffer*)` calls it with `StateWriter{buf}` and `loadState(Buffer*)`
with `StateReader{buf}`, so the two directions cannot drift apart. Put
direction-specific work under `if constexpr (Visit::loading)`. Child components
are walked by calling their own `saveState`/`loadState` after `visitState`, down
from `Core::saveState`/`loadState`. CPU contexts go through the shared
`visitM68kContext()` and `Z80::visitContext()` helpers. The order and size of
the visited fields is the file format, so adding a field breaks existing states.

**Cheats.** Each core nests an `ICheatMemory` adapter struct in its `Core` class
exposing `peek8/16/32`, `poke8/16/32`, and `getSearchRegions()` (RAM only, never
ROM or MMIO).

**NES mappers.** Mappers derive from `Mapper` in
`emulators/nes/mappers/mapper.h`, are registered in `Mapper::create()`, and
switch banks with `mapPRG()`, `mapCHR()`, `mapCHRPage()` and `mapPRGRAM()`;
the default `cpuRead`/`readCHR`/`writeCHR` then go through those page tables.
Override the accessors only for side effects, such as the MMC2 latches. A
mapper's `updateBanks()` must also run from `loadState()`, because the page
tables are not saved. Timing hooks: `clockCPU()` runs every CPU cycle
(cycle-based IRQ counters and expansion audio), `notifyPPUAddress()` sees every
PPU bus address (MMC3 counts A12 rises), and `scanlineCounter()` fires at dot 3
of each rendering scanline (MMC5).

**Configuration.** Per-core `config.h` files declare `inline` globals inside
`namespace <core>::Config`, with key bindings under a nested `Key` namespace.
`emulators/config.h` holds the shared window/audio/hotkey settings. Both
platforms write into these globals: `platforms/native/configfile.cpp` parses
`tatoemu.ini`, and `platforms/wasm/main.cpp` exposes `setKeyBinding()` and
per-core setters to JavaScript.

### Adding a setting to the web app

1. Add the `extern "C"` setter in `platforms/wasm/main.cpp`.
2. Add its symbol to `EXPORTED_FUNCTIONS` in `platforms/wasm/CMakeLists.txt`
   (with a leading underscore).
3. Extend `EmulatorConfig` / `CONFIG_DEFAULTS` or `KEY_BINDING_SCHEMAS` in
   `platforms/wasm/web/src/configuration.ts`.
4. Call it from `applySettings()` in
   `platforms/wasm/web/src/emulator/runtime.ts`.
5. Add UI in `platforms/wasm/web/src/components/ConfigDialog.tsx`, and a touch
   layout in `VirtualControls.tsx` if the core needs one.

Key-binding sections come from `KEY_BINDING_SCHEMAS` automatically — the section
name must match the string the C++ `setKeyBinding()` switch expects.

## Style

- C++20. `#pragma once`, never include guards.
- 4-space indent, opening brace on the same line, roughly 100-column lines.
- `PascalCase` types, `camelCase` functions, `m_` prefix on member variables,
  `s_` on static members, `g_` on file-scope globals, lowercase namespaces.
- Acronyms are written in capitals inside identifiers (`setCPU`,
  `m_programROM`, `getPRGRAM`, `holdIRQ`) unless they start a camelCase name
  (`romSize`, `irqPending`).
- Constants are `UPPER_SNAKE_CASE`. The exceptions are function-local
  constants, which are `camelCase`, and the `Config` globals, which are
  `PascalCase`. Timing constants share names across cores: `CPU_FREQUENCY`,
  `SOUND_CPU_FREQUENCY`, `TOTAL_SCANLINES`, `VISIBLE_SCANLINES`,
  `CYCLES_PER_SCANLINE`, `CYCLES_PER_FRAME`.
- Accessors take a `get`/`is`/`has` prefix. One-time setup is `initialize()`,
  and a core's main bus is `read8/16/32` / `write8/16/32`.
- Musashi and the MAME-derived chips under `components/sound/` keep their
  upstream names.
- Use the `u8`/`u16`/`u32`/`u64`/`s8`/`s16`/`s32` aliases from
  `emulators/types.h`, not raw `int`/`unsigned`.
- Log with `log_info` / `log_error` from `emulators/types.h`, not `printf`.
- Comments explain *why* — typically which hardware behaviour or which game
  motivated the code. Skip comments that restate the code.
- There is no `.clang-format` or `.editorconfig`; match the surrounding file.
- Builds are warning-clean under `-Wall -Wextra -Wpedantic`. Keep them that way.

Shared code under `emulators/components/` is used by several cores. When you
change a CPU or sound core, check every core that includes it — for example the
68000 is shared by `md`, `cps`, and `neogeo`, and global CPU state such as
Musashi callbacks must be reset per core rather than left to leak.

## Git

Commit subjects are prefixed with the affected area in square brackets and
written in the imperative mood:

```
[MD] Emulate VDP interrupt acknowledge
[Web] Implement virtual controls for touch device
[CPS1] Fix compiler warnings
```

Prefixes in use: `[GB]`, `[GBA]`, `[NES]`, `[MD]`, `[CPS]`, `[CPS1]`, `[CPS2]`,
`[NeoGeo]`, `[Web]`. Cross-cutting changes (README, tooling) go without a
prefix.

Commit messages are a single subject line by default. Add a body only when the
subject can't carry what a reader needs, typically the hardware behaviour and
the games affected by a fix that isn't self-evident.

`build/`, `build-wasm/`, `node_modules/`, saves and states are gitignored.
`ref/`, `roms/` and `vendor/` are untracked — do not add them.
Never commit ROM files.
