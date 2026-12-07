#include "core.h"
#include "controller.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include "../components/buffer.h"

namespace neogeo {

Core::Core() {
}

bool Core::initialize() {
    // Create core components
    m_cartridge = std::make_unique<Cartridge>();
    m_cpu = std::make_unique<CPU>();
    m_soundCPU = std::make_unique<SoundCPU>();
    m_audio = std::make_unique<Audio>();
    m_video = std::make_unique<Video>();
    m_memory = std::make_unique<Memory>();
    m_cheatMem.mem = m_memory.get();
    m_controller = std::make_unique<Controller>();
    m_upd4990a = std::make_unique<UPD4990A>();

    // Wire up components
    m_cpu->setMemory(m_memory.get());
    m_soundCPU->setMemory(m_memory.get());
    m_soundCPU->setAudio(m_audio.get());
    
    m_audio->setSoundCPU(m_soundCPU.get());
    m_audio->setCPU(m_cpu.get());
    m_audio->setMemory(m_memory.get());
    m_audio->setCartridge(m_cartridge.get());
    
    m_video->setCPU(m_cpu.get());
    m_video->setCartridge(m_cartridge.get());
    m_video->setMemory(m_memory.get());
    
    m_memory->setCPU(m_cpu.get());
    m_memory->setSoundCPU(m_soundCPU.get());
    m_memory->setVideo(m_video.get());
    m_memory->setCartridge(m_cartridge.get());
    m_memory->setController(m_controller.get());
    m_memory->setAudio(m_audio.get());
    m_memory->setUPD4990A(m_upd4990a.get());
    m_memory->setCore(this);
    
    m_cartridge->setCPU(m_cpu.get());
    m_cartridge->setVideo(m_video.get());

    m_controller->setCartridge(m_cartridge.get());

    return true;
}

void Core::setVideoDevice(::VideoDevice* videoDevice) {
    m_video->setVideoDevice(videoDevice);
}

void Core::setAudioDevice(::AudioDevice* audioDevice) {
    m_audio->setAudioDevice(audioDevice);
}

bool Core::loadROM(const fs::path& filename) {
    if (!m_cartridge->load(filename, Config::BIOSIndex)) {
        return false;
    }
    
    reset();

    return true;
}

void Core::reset() {
    m_cartridge->reset();
    m_cpu->reset();
    m_soundCPU->reset();
    m_audio->reset();
    m_video->reset();
    m_memory->reset();
    m_controller->reset();
    m_upd4990a->initialize(CPU_FREQUENCY, [this]() { return m_cpu->getFrameCycles(); });

    m_watchdogTimer = 0;
}

void Core::update() {
    // Run until we complete a frame
    m_video->newFrame();

    // Run the CPU up to each video event: a scanline, the timer interrupt or
    // the end of the frame
    while (m_cpu->getFrameCycles() < CPU_CYCLES_PER_FRAME) {
        u32 oldCycles = m_cpu->getFrameCycles();
        m_cpu->step(cyclesToNextEvent(oldCycles));
        m_video->step(oldCycles, m_cpu->getFrameCycles());
    }

    // Update watchdog timer
    m_watchdogTimer += m_cpu->getFrameCycles();

    // Check if watchdog has expired (should trigger every ~8 frames)
    if (m_watchdogTimer > static_cast<s32>(WATCHDOG_TIMEOUT_CYCLES)) {
        log_info("Watchdog timer expired, resetting system...");
        reset();
        return;
    }

    m_upd4990a->update();
    m_audio->endFrame(m_gameSpeed);
    m_cpu->endFrame();
    m_soundCPU->endFrame();
    m_video->endFrame();
    m_upd4990a->endFrame(m_cpu->getFrameCycles());
}

bool Core::saveState(const fs::path& filename) {
    Buffer buf = {};
    
    // Save all component states
    StateWriter{&buf}(m_watchdogTimer);
    m_cpu->saveState(&buf);
    m_soundCPU->saveState(&buf);
    m_audio->saveState(&buf);
    m_video->saveState(&buf);
    m_memory->saveState(&buf);
    m_cartridge->saveState(&buf);
    m_controller->saveState(&buf);
    m_upd4990a->saveState(&buf);
    
    return buffer_save_to_file(&buf, filename);
}

bool Core::loadState(const fs::path& filename) {
    Buffer buf = {};
    if (!buffer_load_from_file(&buf, filename)) {
        return false;
    }
    
    // Load all component states
    StateReader{&buf}(m_watchdogTimer);
    m_cpu->loadState(&buf);
    m_soundCPU->loadState(&buf);
    m_audio->loadState(&buf);
    m_video->loadState(&buf);
    m_memory->loadState(&buf);
    m_cartridge->loadState(&buf);
    m_controller->loadState(&buf);
    m_upd4990a->loadState(&buf);
    // States are saved between frames, where the clock's cycle reference is
    // the CPU's overshoot into the next frame
    m_upd4990a->endFrame(m_cpu->getFrameCycles());
    
    return true;
}

void Core::updateGameSpeed(double gameSpeed) {
    m_gameSpeed = gameSpeed;
}

void Core::setAudioSampleRate(u32 sampleRate) {
    m_audio->setSampleRate(sampleRate);
}

void Core::setAudioVolume(float volume) {
    m_audio->setVolume(volume);
}

u32 Core::cyclesToNextEvent(u32 currentCycles) const {
    u32 next = std::min(CPU_CYCLES_PER_FRAME - currentCycles,
                        m_video->cyclesToNextEvent(currentCycles));
    // Ensure we always step at least 1 cycle
    return next > 0 ? next : 1;
}

} // namespace neogeo
