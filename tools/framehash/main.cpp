// Headless video regression harness.
//
// Runs a ROM for a fixed number of frames, with no input beyond the key
// presses given by --press, and hashes every frame the core renders. A
// refactor that is meant to preserve behaviour must leave every frame hash
// unchanged; --list writes them one per line, so two builds can be compared
// with diff and the first differing line names the frame to look at. --png
// writes chosen frames as images for that.
//
//   cmake --build build --target framehash
//   ./build/framehash roms/NES/game.nes --frames 3600 --list new.txt
//   ./build/framehash roms/NES/game.nes --frames 1830 --png /tmp/frames --png-frames 1825-1829

#include "headless.h"
#include "types.h"
#include "config.h"
#include "miniz/miniz.h"

#include <algorithm>
#include <cstdio>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

void appendBE32(std::vector<u8>& out, u32 value) {
    out.push_back(static_cast<u8>(value >> 24));
    out.push_back(static_cast<u8>(value >> 16));
    out.push_back(static_cast<u8>(value >> 8));
    out.push_back(static_cast<u8>(value));
}

void appendChunk(std::vector<u8>& png, const char* type, const std::vector<u8>& data) {
    appendBE32(png, static_cast<u32>(data.size()));
    size_t typeStart = png.size();
    png.insert(png.end(), type, type + 4);
    png.insert(png.end(), data.begin(), data.end());
    u32 crc = static_cast<u32>(mz_crc32(MZ_CRC32_INIT, png.data() + typeStart, png.size() - typeStart));
    appendBE32(png, crc);
}

// Writes an RGB PNG. The build leaves out miniz's deflate, so the image data
// goes into stored (uncompressed) deflate blocks.
bool writePNG(const fs::path& path, const u32* pixels, u32 width, u32 height) {
    std::vector<u8> raw;
    raw.reserve(height * (1 + width * 3));
    for (u32 y = 0; y < height; y++) {
        raw.push_back(0);  // Filter: none
        for (u32 x = 0; x < width; x++) {
            u32 pixel = pixels[y * width + x];
            raw.push_back(static_cast<u8>(pixel >> 16));
            raw.push_back(static_cast<u8>(pixel >> 8));
            raw.push_back(static_cast<u8>(pixel));
        }
    }

    std::vector<u8> zlib = {0x78, 0x01};
    size_t pos = 0;
    do {
        size_t length = std::min<size_t>(0xFFFF, raw.size() - pos);
        bool last = pos + length == raw.size();
        zlib.push_back(last ? 1 : 0);
        zlib.push_back(static_cast<u8>(length));
        zlib.push_back(static_cast<u8>(length >> 8));
        zlib.push_back(static_cast<u8>(~length));
        zlib.push_back(static_cast<u8>(~length >> 8));
        zlib.insert(zlib.end(), raw.begin() + pos, raw.begin() + pos + length);
        pos += length;
    } while (pos < raw.size());
    appendBE32(zlib, static_cast<u32>(mz_adler32(MZ_ADLER32_INIT, raw.data(), raw.size())));

    std::vector<u8> header;
    appendBE32(header, width);
    appendBE32(header, height);
    header.insert(header.end(), {8, 2, 0, 0, 0});  // 8-bit RGB, no interlace

    std::vector<u8> png = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    appendChunk(png, "IHDR", header);
    appendChunk(png, "IDAT", zlib);
    appendChunk(png, "IEND", {});

    FILE* out = fopen(path.string().c_str(), "wb");
    if (!out) {
        log_error("Failed to open %s for writing", path.string().c_str());
        return false;
    }
    fwrite(png.data(), 1, png.size(), out);
    fclose(out);
    return true;
}

// Parses "10,20,30-35" into a set of frame numbers.
bool parseFrameList(std::string_view text, std::set<u32>& frames) {
    while (!text.empty()) {
        size_t comma = text.find(',');
        std::string item(text.substr(0, comma));
        text = comma == std::string_view::npos ? std::string_view() : text.substr(comma + 1);

        size_t dash = item.find('-');
        u32 first = 0;
        u32 last = 0;
        if (!tools::parseNumber(item.substr(0, dash).c_str(), first)) {
            return false;
        }
        last = first;
        if (dash != std::string::npos && !tools::parseNumber(item.substr(dash + 1).c_str(), last)) {
            return false;
        }
        for (u32 frame = first; frame <= last; frame++) {
            frames.insert(frame);
        }
    }
    return true;
}

class HashVideoDevice : public VideoDevice {
public:
    HashVideoDevice(u32 width, u32 height, FILE* list, fs::path pngDir, std::set<u32> pngFrames)
        : m_width(width), m_height(height), m_list(list),
          m_pngDir(std::move(pngDir)), m_pngFrames(std::move(pngFrames)) {}

    void render(u32* buffer) override {
        u64 hash = tools::hashBuffer(buffer, size_t{m_width} * m_height * sizeof(u32));
        m_hash = tools::fnv1a(&hash, sizeof(hash), m_hash);
        if (m_list) {
            fprintf(m_list, "%u %016llx\n", m_frames, static_cast<unsigned long long>(hash));
        }
        if (m_pngFrames.count(m_frames)) {
            char name[32];
            snprintf(name, sizeof(name), "%06u.png", m_frames);
            writePNG(m_pngDir / name, buffer, m_width, m_height);
        }
        m_frames++;
    }

    u64 hash() const { return m_hash; }
    u32 frames() const { return m_frames; }

private:
    u32 m_width;
    u32 m_height;
    FILE* m_list;
    fs::path m_pngDir;
    std::set<u32> m_pngFrames;
    u64 m_hash = tools::FNV_OFFSET_BASIS;
    u32 m_frames = 0;
};

} // namespace

int main(int argc, char* argv[]) {
    if (argc < 2) {
        log_info("Usage: %s <rom_file> [options]", argv[0]);
        log_info("Options:");
        log_info("  --frames <n>          Frames to run (default: 600)");
        log_info("  --bios <path>         Bootrom/BIOS file (Game Boy and GBA)");
        log_info("  --press <key>@<frame> Press an SDL key, e.g. Return@300, for %u frames;",
                 tools::InputScript::PRESS_FRAMES);
        log_info("                        repeatable");
        log_info("  --list <path>         Write \"<frame> <hash>\" for every rendered frame");
        log_info("  --png <dir>           Write the frames given by --png-frames as PNG");
        log_info("  --png-frames <list>   Frames to write, e.g. 100,200,300-310");
        return 1;
    }

    fs::path romFile;
    fs::path biosFile;
    fs::path listFile;
    fs::path pngDir;
    std::set<u32> pngFrames;
    u32 frames = 600;

    tools::InputScript input;

    for (int i = 1; i < argc; i++) {
        std::string arg = argv[i];
        if (arg == "--frames" && i + 1 < argc) {
            if (!tools::parseNumber(argv[++i], frames)) {
                return 1;
            }
        } else if (arg == "--press" && i + 1 < argc) {
            if (!input.add(argv[++i])) {
                return 1;
            }
        } else if ((arg == "--bios" || arg == "--bootrom") && i + 1 < argc) {
            biosFile = fs::path(argv[++i]);
        } else if (arg == "--list" && i + 1 < argc) {
            listFile = fs::path(argv[++i]);
        } else if (arg == "--png" && i + 1 < argc) {
            pngDir = fs::path(argv[++i]);
        } else if (arg == "--png-frames" && i + 1 < argc) {
            if (!parseFrameList(argv[++i], pngFrames)) {
                return 1;
            }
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
    if (pngDir.empty() != pngFrames.empty()) {
        log_error("--png and --png-frames go together");
        return 1;
    }

    std::unique_ptr<Core> core = tools::loadCore(romFile, biosFile);
    if (!core) {
        return 1;
    }

    FILE* list = nullptr;
    if (!listFile.empty()) {
        list = fopen(listFile.string().c_str(), "w");
        if (!list) {
            log_error("Failed to open %s for writing", listFile.string().c_str());
            return 1;
        }
    }
    if (!pngDir.empty()) {
        std::error_code ec;
        fs::create_directories(pngDir, ec);
    }

    HashVideoDevice video(core->getScreenWidth(), core->getScreenHeight(), list, pngDir, pngFrames);
    tools::NullAudioDevice audio;
    tools::attachDevices(*core, &video, &audio);

    for (u32 frame = 0; frame < frames; frame++) {
        input.apply(*core, frame);
        core->update();
    }

    if (list) {
        fclose(list);
    }

    log_info("%s  frames=%u  rendered=%u  hash=%016llx",
             romFile.filename().string().c_str(), frames, video.frames(),
             static_cast<unsigned long long>(video.hash()));
    return 0;
}
