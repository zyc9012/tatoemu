#include "cpu.h"
#include "mmu.h"
#include <cstring>

namespace gb {

CPU::CPU()
    : m_mmu(nullptr)
    , m_gbcMode(false) {
    SM83::MemoryInterface mem{};
    mem.read = [](u16 addr, void* ctx) -> u8 {
        MMU* mmu = static_cast<CPU*>(ctx)->getMMU();
        return mmu ? mmu->read8(addr) : 0xFF;
    };
    mem.write = [](u16 addr, u8 val, void* ctx) {
        MMU* mmu = static_cast<CPU*>(ctx)->getMMU();
        if (mmu) mmu->write8(addr, val);
    };
    mem.stop = [](void* ctx) {
        auto* cpu = static_cast<CPU*>(ctx);
        if (cpu->isGBCMode()) {
            MMU* mmu = cpu->getMMU();
            if (mmu) mmu->performSpeedSwitch();
        }
    };
    mem.userData = this;
    m_sm83.setMemory(mem);
}

CPU::~CPU() = default;

void CPU::setMMU(MMU* mmu) {
    m_mmu = mmu;
    SM83::MemoryInterface mem = m_sm83.getMemory();
    mem.interruptEnable = mmu->getInterruptEnable();
    mem.interruptFlag = mmu->getInterruptFlag();
    m_sm83.setMemory(mem);
}

void CPU::reset(bool useBootrom) {
    m_sm83.reset();

    if (useBootrom) {
        m_sm83.setAF(0x0000);
        m_sm83.setBC(0x0000);
        m_sm83.setDE(0x0000);
        m_sm83.setHL(0x0000);
        m_sm83.setSP(0x0000);
        m_sm83.setPC(0x0000);
    } else {
        if (m_gbcMode) {
            m_sm83.setAF(0x1180);
            m_sm83.setBC(0x0000);
            m_sm83.setDE(0xFF56);
            m_sm83.setHL(0x000D);
        } else {
            m_sm83.setAF(0x01B0);
            m_sm83.setBC(0x0013);
            m_sm83.setDE(0x00D8);
            m_sm83.setHL(0x014D);
        }
        m_sm83.setSP(0xFFFE);
        m_sm83.setPC(0x0100);
    }
}

u32 CPU::step(u32 cycles) {
    // Execute exactly one instruction's worth of cycles via the SM83 core.
    // We ask for 1 cycle; execute() will run at least one instruction and
    // return the actual number of T-cycles consumed.
    return static_cast<u32>(m_sm83.execute(cycles));
}

void CPU::requestInterrupt(u8 interrupt) {
    m_mmu->requestInterrupt(interrupt);
}

template <typename Visit>
void CPU::visitState(Visit visit) {
    SM83::State state;
    if constexpr (!Visit::loading) {
        m_sm83.getContext(&state);
    }
    visit(state);
    if constexpr (Visit::loading) {
        m_sm83.setContext(&state);
    }
    visit(m_gbcMode);
}

void CPU::saveState(Buffer* buf) {
    visitState(StateWriter{buf});
}

void CPU::loadState(Buffer* buf) {
    visitState(StateReader{buf});
}

} // namespace gb
