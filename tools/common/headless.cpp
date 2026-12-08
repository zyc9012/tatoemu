#include "headless.h"
#include "config.h"
#include "emulator.h"
#include <charconv>
#include <cstdio>
#include <cstring>
#include <string>

namespace tools {

u64 fnv1a(const void* data, size_t length, u64 hash) {
    const u8* bytes = static_cast<const u8*>(data);
    for (size_t i = 0; i < length; i++) {
        hash ^= bytes[i];
        hash *= 0x00000100000001B3ull;
    }
    return hash;
}

u64 hashBuffer(const void* data, size_t length, u64 hash) {
    const u8* bytes = static_cast<const u8*>(data);
    size_t i = 0;
    for (; i + 8 <= length; i += 8) {
        u64 word;
        std::memcpy(&word, bytes + i, sizeof(word));
        hash = (hash ^ word) * 0x00000100000001B3ull;
        // The multiply only carries upwards; fold the high half back down
        hash ^= hash >> 32;
    }
    return fnv1a(bytes + i, length - i, hash);
}

std::vector<u8> readFile(const fs::path& path) {
    std::vector<u8> blob;
    FILE* in = fopen(path.string().c_str(), "rb");
    if (!in) {
        return blob;
    }
    u8 chunk[65536];
    size_t got;
    while ((got = fread(chunk, 1, sizeof(chunk), in)) > 0) {
        blob.insert(blob.end(), chunk, chunk + got);
    }
    fclose(in);
    return blob;
}

bool parseNumber(const char* text, u32& value) {
    const char* end = text + strlen(text);
    auto [ptr, ec] = std::from_chars(text, end, value);
    if (ec != std::errc() || ptr != end || ptr == text) {
        log_error("Not a number: %s", text);
        return false;
    }
    return true;
}

std::unique_ptr<Core> loadCore(const fs::path& romFile, const fs::path& biosFile) {
    Config::SaveFiles = false;
    // 2000-01-01 00:00:00 UTC
    Config::FixedTime = 946684800;

    std::unique_ptr<Core> core = Emulator::createCore(Emulator::determineCoreType(romFile));
    if (!core) {
        log_error("Unsupported ROM file or unknown game: %s", romFile.string().c_str());
        return nullptr;
    }
    if (!core->initialize()) {
        log_error("Failed to initialize core");
        return nullptr;
    }
    if (!biosFile.empty()) {
        core->loadBootrom(biosFile);
    }
    if (!core->loadROM(romFile)) {
        return nullptr;
    }
    return core;
}

bool InputScript::add(const char* spec) {
    const char* at = strrchr(spec, '@');
    if (!at || at == spec) {
        log_error("Expected <key>@<frame>: %s", spec);
        return false;
    }
    const std::string name(spec, at);
    const SDL_Keycode key = SDL_GetKeyFromName(name.c_str());
    if (key == SDLK_UNKNOWN) {
        log_error("Unknown key: %s", name.c_str());
        return false;
    }
    u32 frame;
    if (!parseNumber(at + 1, frame)) {
        return false;
    }
    m_presses.push_back({key, frame});
    return true;
}

void InputScript::apply(Core& core, u32 frame) const {
    for (const Press& press : m_presses) {
        const bool down = frame == press.frame;
        if (!down && frame != press.frame + PRESS_FRAMES) {
            continue;
        }
        SDL_Event event{};
        event.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
        event.key.key = press.key;
        event.key.down = down;
        core.handleInput(event);
    }
}

void attachDevices(Core& core, VideoDevice* video, AudioDevice* audio) {
    core.setVideoDevice(video);
    core.setAudioDevice(audio);
    core.setAudioSampleRate(Config::Audio::SampleRate);
    core.setAudioVolume(1.0f);
    core.updateGameSpeed(1.0);
}

} // namespace tools
