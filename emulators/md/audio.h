#pragma once

#include "consts.h"
#include "../types.h"
#include "../components/buffer.h"
#include "../components/sound/fm/fm.h"
#include "../components/sound/sn76496/sn76496.h"
#include <array>

namespace md {

class CPU;

// Worst case is PAL at 48 kHz plus headroom for slow-motion playback.
constexpr u32 AUDIO_BUFFER_SIZE = 2048;

// ---------------------------------------------------------------------------
// Mega Drive audio: YM2612 (OPN2) FM synthesiser plus the SN76489 PSG that
// lives inside the VDP.
// ---------------------------------------------------------------------------
class Audio {
public:
    Audio();
    ~Audio();

    void initialize(u32 sampleRate);
    void reset();

    void setCPU(CPU* cpu) { m_cpu = cpu; }
    void setAudioDevice(::AudioDevice* device) { m_audioDevice = device; }

    void setSampleRate(u32 sampleRate);
    void setVolume(float volume) { m_volume = volume; }

    // --- chip access ---
    void writeFM(u8 port, u8 value);
    u8   readFM(u8 port);
    void writePSG(u8 value);

    // Advances the YM2612 timers; called once per scanline by Core.
    void updateTimers(u32 m68kCycles);
    void setTimer(int timer, s32 cycles);

    // Sets how many samples the frame of frameCycles 68000 cycles produces.
    void beginFrame(u32 frameCycles);
    // Renders everything generated so far.
    void renderUpTo();
    // Renders the rest of the frame, then flushes it to the device.
    void endFrame(double gameSpeed);

    void saveState(Buffer* buf);
    void loadState(Buffer* buf);

private:
    template <typename Visit> void visitState(Visit visit);

    u32  samplesAt(u32 cycles) const;
    u32  computeSamplesNeeded() const;
    void renderSamples(u32 samplesNeeded);

    CPU* m_cpu = nullptr;
    ::AudioDevice* m_audioDevice = nullptr;

    u32 m_sampleRate = 44100;
    float m_volume = 1.0f;

    Ym2612 m_ym2612;
    SN76496 m_psg;

    // YM2612 timers, counted in 68000 cycles (-1 when disabled).
    s32 m_timerA = -1;
    s32 m_timerB = -1;

    std::array<s16, AUDIO_BUFFER_SIZE> m_fmLeft{};
    std::array<s16, AUDIO_BUFFER_SIZE> m_fmRight{};
    std::array<s16, AUDIO_BUFFER_SIZE> m_psgOut{};

    u32 m_fmPosition = 0;
    u32 m_psgPosition = 0;

    // Fraction of a sample, in units of 1/CPU_FREQUENCY, carried between
    // frames so the sample count per frame averages out exactly.
    u64 m_sampleCarry = 0;
    u64 m_nextSampleCarry = 0;
    u32 m_frameSamples = 0;

    std::array<float, AUDIO_BUFFER_SIZE * 2> m_mixBuffer{};
};

} // namespace md
