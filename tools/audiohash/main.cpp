// Headless audio regression harness.
//
// Runs a ROM for a fixed number of frames, with no input beyond the key
// presses given by --press, and hashes every byte the core pushes to the
// AudioDevice. A refactor that is meant to preserve behaviour, in a sound core
// or anywhere upstream of it, must leave the hash unchanged.
//
// With --state it also writes a save state after the last frame and hashes the
// resulting file, which pins down the exact save-state byte layout. That is
// the invariant a save-state refactor has to preserve. It then checks that
// the state restores the machine: loading it and saving again must give the
// same bytes, and the next few frames must sound the same whether they run on
// from the live machine or from the loaded state.
//
//   cmake --build build --target audiohash
//   ./build/audiohash roms/CPS1/sf2.zip --frames 600

#include "headless.h"
#include "types.h"
#include "config.h"

#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace {

class HashAudioDevice : public AudioDevice {
public:
    explicit HashAudioDevice(FILE* pcmOut) : m_pcmOut(pcmOut) {}

    void writeSamples(void* stream, u32 length) override {
        m_hash = tools::fnv1a(stream, length, m_hash);
        m_bytes += length;
        if (m_pcmOut) {
            fwrite(stream, 1, length, m_pcmOut);
        }
    }

    u64 hash() const { return m_hash; }
    u64 bytes() const { return m_bytes; }

    // Starts a new hash, for the frames after the save state. The PCM dump
    // has been closed by then.
    void restart() {
        m_hash = tools::FNV_OFFSET_BASIS;
        m_bytes = 0;
        m_pcmOut = nullptr;
    }

private:
    FILE* m_pcmOut;
    u64 m_hash = tools::FNV_OFFSET_BASIS;
    u64 m_bytes = 0;
};

} // namespace

int main(int argc, char* argv[]) {
    if (argc < 2) {
        log_info("Usage: %s <rom_file> [options]", argv[0]);
        log_info("Options:");
        log_info("  --frames <n>          Frames to run (default: 600)");
        log_info("  --sample-rate <hz>    Audio sample rate (default: %u)", Config::Audio::SampleRate);
        log_info("  --bios <path>         Bootrom/BIOS file (Game Boy and GBA)");
        log_info("  --press <key>@<frame> Press an SDL key, e.g. Return@300, for %u frames;",
                 tools::InputScript::PRESS_FRAMES);
        log_info("                        repeatable");
        log_info("  --pcm <path>          Also dump raw float32 stereo PCM here");
        log_info("  --state <path>        Also save a state here, hash it and check that it");
        log_info("                        restores the machine");
        return 1;
    }

    fs::path romFile;
    fs::path biosFile;
    fs::path pcmFile;
    fs::path stateFile;
    u32 frames = 600;

    tools::InputScript input;

    for (int i = 1; i < argc; i++) {
        std::string arg = argv[i];
        if (arg == "--frames" && i + 1 < argc) {
            if (!tools::parseNumber(argv[++i], frames)) {
                return 1;
            }
        } else if (arg == "--sample-rate" && i + 1 < argc) {
            if (!tools::parseNumber(argv[++i], Config::Audio::SampleRate)) {
                return 1;
            }
        } else if (arg == "--press" && i + 1 < argc) {
            if (!input.add(argv[++i])) {
                return 1;
            }
        } else if ((arg == "--bios" || arg == "--bootrom") && i + 1 < argc) {
            biosFile = fs::path(argv[++i]);
        } else if (arg == "--pcm" && i + 1 < argc) {
            pcmFile = fs::path(argv[++i]);
        } else if (arg == "--state" && i + 1 < argc) {
            stateFile = fs::path(argv[++i]);
        } else if (arg[0] != '-') {
            romFile = fs::path(argv[i]);
        } else {
            log_error("Unknown option: %s", arg.c_str());
            return 1;
        }
    }

    if (romFile.empty()) {
        log_error("No ROM file given");
        return 1;
    }

    std::unique_ptr<Core> core = tools::loadCore(romFile, biosFile);
    if (!core) {
        return 1;
    }

    FILE* pcmOut = nullptr;
    if (!pcmFile.empty()) {
        pcmOut = fopen(pcmFile.string().c_str(), "wb");
        if (!pcmOut) {
            log_error("Failed to open %s for writing", pcmFile.string().c_str());
            return 1;
        }
    }

    tools::NullVideoDevice video;
    HashAudioDevice audio(pcmOut);
    tools::attachDevices(*core, &video, &audio);

    for (u32 frame = 0; frame < frames; frame++) {
        input.apply(*core, frame);
        core->update();
    }

    if (pcmOut) {
        fclose(pcmOut);
    }

    log_info("%s  frames=%u  rate=%u  bytes=%llu  hash=%016llx",
             romFile.filename().string().c_str(), frames, Config::Audio::SampleRate,
             static_cast<unsigned long long>(audio.bytes()),
             static_cast<unsigned long long>(audio.hash()));

    if (!stateFile.empty()) {
        std::error_code ec;
        fs::remove(stateFile, ec);
        if (!core->saveState(stateFile)) {
            log_error("Failed to save state to %s", stateFile.string().c_str());
            return 1;
        }
        std::vector<u8> blob = tools::readFile(stateFile);

        // The frames that follow, as the live machine plays them
        constexpr u32 resumeFrames = 120;
        audio.restart();
        for (u32 frame = 0; frame < resumeFrames; frame++) {
            core->update();
        }
        u64 liveHash = audio.hash();

        // Round trip: loading the state back and saving it again has to
        // reproduce the same bytes.  That is what catches a save walk and a
        // load walk drifting out of step.
        core->loadState(stateFile);
        fs::remove(stateFile, ec);
        core->saveState(stateFile);
        std::vector<u8> again = tools::readFile(stateFile);

        // Resume: the loaded state has to play the same frames. That catches
        // state that is saved but not restored, or not saved at all.
        audio.restart();
        for (u32 frame = 0; frame < resumeFrames; frame++) {
            core->update();
        }

        log_info("%s  statebytes=%llu  state=%016llx  roundtrip=%s  resume=%s",
                 romFile.filename().string().c_str(),
                 static_cast<unsigned long long>(blob.size()),
                 static_cast<unsigned long long>(tools::fnv1a(blob.data(), blob.size())),
                 blob == again ? "ok" : "MISMATCH",
                 audio.hash() == liveHash ? "ok" : "MISMATCH");
    }

    return 0;
}
