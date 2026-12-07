#pragma once

#include "types.h"
#include "consts.h"
#include "../components/buffer.h"

namespace gba {

class Memory;
class APU;

struct TimerChannel {
    u16 reload;
    u16 counter;
    u16 control;
    int prescaler;
    int prescalerShift;
    int prescalerCount;
    bool enabled;
    bool overflow;
    bool countUp;
};

class Timer {
public:
    Timer();
    ~Timer();

    void setMemory(Memory* memory) { m_memory = memory; }
    void setAPU(APU* apu) { m_apu = apu; }
    
    void reset();
    void step(int cycles);
    // CPU cycles until the next prescaled timer overflows
    u32 cyclesToNextOverflow() const;
    
    void writeRegister(u32 offset, u16 value);
    u16 readCounter(int channel) const;
    // TMxCNT_H: prescaler, count-up, IRQ and enable; the other bits read 0
    u16 readControl(int channel) const { return m_timers[channel & 3].control & 0x00C7; }
    
    // Save/Load state
    void saveState(Buffer* buf);
    void loadState(Buffer* buf);

private:
    template <typename Visit> void visitState(Visit visit);

    void reload(int channel);
    void checkOverflow(int channel);
    
    Memory* m_memory = nullptr;
    APU* m_apu = nullptr;
    TimerChannel m_timers[4];
};

} // namespace gba
