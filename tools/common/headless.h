#pragma once

// Shared plumbing for the headless regression tools: load a ROM into its core
// with no window, no audio output and no save files, and hash what comes out.

#include "core.h"
#include "types.h"
#include <memory>
#include <vector>

namespace tools {

constexpr u64 FNV_OFFSET_BASIS = 0xCBF29CE484222325ull;

// FNV-1a 64. Pass a previous result as `hash` to continue it.
u64 fnv1a(const void* data, size_t length, u64 hash = FNV_OFFSET_BASIS);

// An FNV-style hash that takes 8 bytes per step, for whole buffers such as
// frames. Unlike fnv1a(), splitting the data across calls changes the result.
u64 hashBuffer(const void* data, size_t length, u64 hash = FNV_OFFSET_BASIS);

std::vector<u8> readFile(const fs::path& path);

// Parses a whole decimal string into value. Logs and returns false otherwise.
bool parseNumber(const char* text, u32& value);

// Creates, initializes and loads the core for romFile. Save files are turned
// off and real-time clocks pinned to a fixed date first, so neither a leftover
// .sav nor the time of day can change the results, and the run can't overwrite
// the user's saves. Logs the reason and returns null on failure.
std::unique_ptr<Core> loadCore(const fs::path& romFile, const fs::path& biosFile);

// Attaches the devices and sets full volume at normal speed, at the sample
// rate in Config::Audio::SampleRate.
void attachDevices(Core& core, VideoDevice* video, AudioDevice* audio);

// Key presses fed to the core at chosen frames, given as "<key>@<frame>" with
// an SDL key name, e.g. "Return@300". Each key is held for PRESS_FRAMES frames.
class InputScript {
public:
    static constexpr u32 PRESS_FRAMES = 8;

    // Logs and returns false if spec is malformed or names an unknown key.
    bool add(const char* spec);
    // Sends the key events due before the given frame runs.
    void apply(Core& core, u32 frame) const;

private:
    struct Press {
        SDL_Keycode key;
        u32 frame;
    };
    std::vector<Press> m_presses;
};

class NullVideoDevice : public VideoDevice {
public:
    void render(u32*) override {}
};

class NullAudioDevice : public AudioDevice {
public:
    void writeSamples(void*, u32) override {}
};

} // namespace tools
