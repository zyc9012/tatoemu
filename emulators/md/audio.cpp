#include "audio.h"
#include "cpu.h"
#include <algorithm>
#include <cstring>

#include "../components/sound/fm/fm.h"

namespace md {

namespace {

// The YM2612 is clocked at the 68000 frequency; the PSG at the Z80 frequency.
constexpr u32 YM2612_CLOCK = CPU_FREQUENCY;
constexpr u32 PSG_CLOCK    = SOUND_CPU_FREQUENCY;

// Relative levels; the PSG is noticeably quieter than the FM chip on hardware.
constexpr float FM_GAIN  = 1.0f;
constexpr float PSG_GAIN = 0.5f;

} // namespace

Audio::Audio() {
    m_fmLeft.fill(0);
    m_fmRight.fill(0);
    m_psgOut.fill(0);
}

Audio::~Audio() = default;

void Audio::initialize(u32 sampleRate) {
    m_sampleRate = sampleRate ? sampleRate : 44100;

    m_ym2612.init(
        static_cast<int>(YM2612_CLOCK), static_cast<int>(m_sampleRate),
        // Called whenever a timer is started or stopped.
        [this](int timer, int count, double stepTime) {
            if (count == 0) {
                setTimer(timer, -1);
                return;
            }
            const double periodSeconds = count * stepTime;
            setTimer(timer, static_cast<s32>(periodSeconds * CPU_FREQUENCY));
        },
        // The YM2612 interrupt line is not connected on the Mega Drive.
        [](bool) {});

    m_psg.init(PSG_CLOCK, m_sampleRate);
}

void Audio::reset() {
    m_timerA = -1;
    m_timerB = -1;
    m_fmPosition = 0;
    m_psgPosition = 0;
    m_sampleCarry = 0;

    initialize(m_sampleRate);
}

void Audio::setSampleRate(u32 sampleRate) {
    if (sampleRate == m_sampleRate) return;
    initialize(sampleRate);
}

void Audio::setTimer(int timer, s32 cycles) {
    if (timer == 0) m_timerA = cycles;
    else            m_timerB = cycles;
}

void Audio::updateTimers(u32 m68kCycles) {
    if (m_timerA >= 0) {
        m_timerA -= static_cast<s32>(m68kCycles);
        if (m_timerA <= 0) m_ym2612.timerOver(0);
    }
    if (m_timerB >= 0) {
        m_timerB -= static_cast<s32>(m68kCycles);
        if (m_timerB <= 0) m_ym2612.timerOver(1);
    }
}

void Audio::writeFM(u8 port, u8 value) {
    renderUpTo();
    m_ym2612.write(port & 3, value);
}

u8 Audio::readFM(u8 port) {
    return m_ym2612.read(port & 3);
}

void Audio::writePSG(u8 value) {
    renderUpTo();
    m_psg.write(value);
}

u32 Audio::samplesAt(u32 cycles) const {
    return static_cast<u32>(
        (static_cast<u64>(cycles) * m_sampleRate + m_sampleCarry) / CPU_FREQUENCY);
}

u32 Audio::computeSamplesNeeded() const {
    // Writes made after the frame's last sample, while the CPUs finish their
    // final instructions, land on that sample instead of the next frame's.
    const u32 cycles = m_cpu ? m_cpu->getFrameCycles() : 0;
    return std::min(samplesAt(cycles), m_frameSamples);
}

void Audio::beginFrame(u32 frameCycles) {
    m_frameSamples = std::min(samplesAt(frameCycles), AUDIO_BUFFER_SIZE);
    // The fraction of a sample left over is carried into the next frame.
    m_nextSampleCarry = static_cast<u64>(frameCycles) * m_sampleRate + m_sampleCarry -
                        static_cast<u64>(m_frameSamples) * CPU_FREQUENCY;
}

void Audio::renderSamples(u32 samplesNeeded) {
    if (samplesNeeded > AUDIO_BUFFER_SIZE) samplesNeeded = AUDIO_BUFFER_SIZE;

    if (samplesNeeded > m_fmPosition) {
        const u32 count = samplesNeeded - m_fmPosition;
        m_ym2612.update(m_fmLeft.data() + m_fmPosition,
                        m_fmRight.data() + m_fmPosition,
                        static_cast<int>(count));
        m_fmPosition = samplesNeeded;
    }

    if (samplesNeeded > m_psgPosition) {
        const u32 count = samplesNeeded - m_psgPosition;
        m_psg.update(m_psgOut.data() + m_psgPosition, count);
        m_psgPosition = samplesNeeded;
    }
}

void Audio::renderUpTo() {
    renderSamples(computeSamplesNeeded());
}

void Audio::endFrame(double gameSpeed) {
    const u32 totalSamples = m_frameSamples;
    renderSamples(totalSamples);
    m_sampleCarry = m_nextSampleCarry;

    if (!m_audioDevice || totalSamples == 0) {
        m_fmPosition = 0;
        m_psgPosition = 0;
        return;
    }

    const u32 outputSamples = (gameSpeed > 0.0)
        ? static_cast<u32>(totalSamples / gameSpeed)
        : totalSamples;

    u32 mixPos = 0;
    for (u32 i = 0; i < outputSamples; i++) {
        u32 src = (gameSpeed > 0.0 && gameSpeed != 1.0)
            ? static_cast<u32>(i * gameSpeed)
            : i;
        if (src >= totalSamples) src = totalSamples - 1;

        const float psg = m_psgOut[src] * PSG_GAIN;
        float left  = m_fmLeft[src]  * FM_GAIN + psg;
        float right = m_fmRight[src] * FM_GAIN + psg;

        left  = std::clamp(left,  -32768.0f, 32767.0f);
        right = std::clamp(right, -32768.0f, 32767.0f);

        m_mixBuffer[mixPos++] = left  / 32768.0f * m_volume;
        m_mixBuffer[mixPos++] = right / 32768.0f * m_volume;

        if (mixPos >= m_mixBuffer.size()) {
            m_audioDevice->writeSamples(m_mixBuffer.data(), mixPos * sizeof(float));
            mixPos = 0;
        }
    }

    if (mixPos > 0) {
        m_audioDevice->writeSamples(m_mixBuffer.data(), mixPos * sizeof(float));
    }

    m_fmPosition = 0;
    m_psgPosition = 0;
}

template <typename Visit>
void Audio::visitState(Visit visit) {
    visit(m_timerA);
    visit(m_timerB);
    visit(m_sampleCarry);
}

void Audio::saveState(Buffer* buf) {
    visitState(StateWriter{buf});
    m_psg.saveState(buf);
    m_ym2612.saveState(buf);
}

void Audio::loadState(Buffer* buf) {
    visitState(StateReader{buf});
    m_psg.loadState(buf);
    m_ym2612.loadState(buf);

    m_fmPosition = 0;
    m_psgPosition = 0;
}

} // namespace md
