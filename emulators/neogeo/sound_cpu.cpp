#include "sound_cpu.h"
#include "memory.h"
#include "audio.h"
#include <cstring>
#include <vector>

namespace neogeo {

SoundCPU::SoundCPU()
    : m_memory(nullptr)
    , m_audio(nullptr)
    , m_cycles(0) {
    Z80::MemoryInterface mem{};
    auto readProg = [](u32 addr, void* ctx) -> u8 {
        Memory* m = static_cast<SoundCPU*>(ctx)->getMemory();
        return m ? m->readZ80(addr) : 0xFF;
    };
    mem.progRead  = readProg;
    mem.opRead    = readProg;
    mem.opArgRead = readProg;
    mem.progWrite = [](u32 addr, u8 val, void* ctx) {
        Memory* m = static_cast<SoundCPU*>(ctx)->getMemory();
        if (m) m->writeZ80(addr, val);
    };
    mem.ioRead = [](u32 port, void* ctx) -> u8 {
        Memory* m = static_cast<SoundCPU*>(ctx)->getMemory();
        return m ? m->readZ80IO(static_cast<u16>(port)) : 0xFF;
    };
    mem.ioWrite = [](u32 port, u8 val, void* ctx) {
        Memory* m = static_cast<SoundCPU*>(ctx)->getMemory();
        if (m) m->writeZ80IO(static_cast<u16>(port), val);
    };
    mem.userData = this;
    m_z80.setMemory(mem);
}

SoundCPU::~SoundCPU() = default;

void SoundCPU::reset() {
    m_z80.reset();
    m_cycles = 0;
}

u32 SoundCPU::step(u32 cycles) {
    u32 totalExecuted = 0;

    while (cycles > 0) {
        // Sub-step to the nearest timer expiry so timers fire on time
        u32 chunk = cycles;
        u32 toTimer = m_audio->cyclesToNextTimer();
        if (toTimer < chunk) {
            chunk = toTimer > 0 ? toTimer : 1;
        }

        s32 executed = m_z80.execute(static_cast<s32>(chunk));
        u32 actualCycles = static_cast<u32>(executed);
        m_cycles += actualCycles;
        totalExecuted += actualCycles;

        // Update YM2610 timers - triggers IRQs when timers expire
        m_audio->updateTimers(actualCycles);

        if (actualCycles >= cycles) break;
        cycles -= actualCycles;
    }

    return totalExecuted;
}

void SoundCPU::irq(bool state) {
    m_z80.setIRQLine(0, state ? Z80::ASSERT_LINE : Z80::CLEAR_LINE);
}

void SoundCPU::nmi() {
    m_z80.setIRQLine(Z80::INPUT_LINE_NMI, Z80::ASSERT_LINE);
    m_z80.setIRQLine(Z80::INPUT_LINE_NMI, Z80::CLEAR_LINE);
}

template <typename Visit>
void SoundCPU::visitState(Visit visit) {
    if (!m_z80.visitContext(visit)) {
        log_error("Error: Saved Z80 context size mismatch");
        return;
    }
    visit(m_cycles);
}

void SoundCPU::saveState(Buffer* buf) {
    visitState(StateWriter{buf});
}

void SoundCPU::loadState(Buffer* buf) {
    visitState(StateReader{buf});
}

} // namespace neogeo
