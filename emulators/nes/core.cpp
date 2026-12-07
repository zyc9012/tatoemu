#include "core.h"
#include "../components/buffer.h"
#include <SDL3/SDL.h>

namespace nes {

Core::Core()
    : m_cyclesThisFrame(0) {
}

bool Core::initialize() {
    // Create core components
    m_cartridge = std::make_unique<Cartridge>();
    m_cpu = std::make_unique<CPU>();
    m_ppu = std::make_unique<PPU>();
    m_apu = std::make_unique<APU>();
    m_memory = std::make_unique<Memory>();
    m_cheatMem.mem = m_memory.get();
    m_controller = std::make_unique<Controller>();

    // Wire up components
    m_cpu->setMemory(m_memory.get());
    m_cpu->setBusCycleCallback([](void* context, bool isWrite) {
        static_cast<Core*>(context)->runBusCycle(isWrite);
    }, this);
    
    m_ppu->setCPU(m_cpu.get());
    m_ppu->setCartridge(m_cartridge.get());
    
    m_apu->setCPU(m_cpu.get());
    m_apu->setMemory(m_memory.get());
    m_apu->setCartridge(m_cartridge.get());
    
    m_memory->setCPU(m_cpu.get());
    m_memory->setPPU(m_ppu.get());
    m_memory->setAPU(m_apu.get());
    m_memory->setCartridge(m_cartridge.get());
    m_memory->setController(m_controller.get());
    
    m_cartridge->setCPU(m_cpu.get());
    m_cartridge->setPPU(m_ppu.get());

    return true;
}

void Core::setVideoDevice(VideoDevice* videoDevice) {
    m_ppu->setVideoDevice(videoDevice);
}

void Core::setAudioDevice(AudioDevice* audioDevice) {
    m_apu->setAudioDevice(audioDevice);
}

bool Core::loadROM(const fs::path& filename) {
    if (!m_cartridge->load(filename)) {
        return false;
    }

    // Reset all components
    m_cpu->reset();
    m_ppu->reset();
    m_apu->reset();
    m_memory->reset();
    m_controller->reset();
    m_cartridge->reset();

    return true;
}

void Core::update() {
    while (m_cyclesThisFrame < CPU_CYCLES_PER_FRAME) {
        // Track cycles before instruction
        u32 cyclesBefore = m_cpu->getCycles();

        // Execute one CPU instruction. The PPU and APU advance with each of its
        // bus accesses via runBusCycle().
        m_cyclesRun = 0;
        m_cpu->step(1);

        // Calculate how many CPU cycles the instruction took
        u32 cpuCycles = m_cpu->getCycles() - cyclesBefore;
        m_cyclesThisFrame += cpuCycles;

        // Cycles without a bus access (interrupt entry, DMA stalls) still clock
        // everything once per CPU cycle; then finish the last cycle's dots.
        while (m_cyclesRun < cpuCycles) {
            runBusCycle(false);
        }
        stepPPU(m_pendingPPUDots);
        m_pendingPPUDots = 0;
    }

    m_cyclesThisFrame -= CPU_CYCLES_PER_FRAME;
}

void Core::runBusCycle(bool isWrite) {
    stepPPU(m_pendingPPUDots);

    // Raster effects depend on which PPU dot a register access lands on. Reads
    // sample the bus about one dot into the CPU cycle and writes about two.
    u32 dots = isWrite ? 2 : 1;
    stepPPU(dots);
    m_pendingPPUDots = PPU_CYCLES_PER_CPU - dots;

    clockCPUCycle();
    m_cyclesRun++;
}

void Core::clockCPUCycle() {
    // The mapper goes first so its expansion audio is current when the APU
    // mixes this cycle's sample
    m_cartridge->clockCPU();
    m_apu->step();
}

void Core::stepPPU(u32 dots) {
    for (u32 i = 0; i < dots; i++) {
        m_ppu->step();
    }
}

bool Core::saveState(const fs::path& filename) {
    Buffer buf = {};
    
    // Save all component states
    StateWriter{&buf}(m_cyclesThisFrame);
    m_cpu->saveState(&buf);
    m_ppu->saveState(&buf);
    m_apu->saveState(&buf);
    m_memory->saveState(&buf);
    m_cartridge->saveState(&buf);
    m_controller->saveState(&buf);
    
    return buffer_save_to_file(&buf, filename);
}

bool Core::loadState(const fs::path& filename) {
    Buffer buf = {};
    if (!buffer_load_from_file(&buf, filename)) {
        return false;
    }
    
    // Load all component states
    StateReader{&buf}(m_cyclesThisFrame);
    m_cpu->loadState(&buf);
    m_ppu->loadState(&buf);
    m_apu->loadState(&buf);
    m_memory->loadState(&buf);
    m_cartridge->loadState(&buf);
    m_controller->loadState(&buf);
    
    return true;
}

void Core::updateGameSpeed(double gameSpeed) {
    m_apu->setGameSpeed(gameSpeed);
}

} // namespace nes
