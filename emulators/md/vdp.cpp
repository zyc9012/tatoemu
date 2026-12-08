#include "vdp.h"
#include "cpu.h"
#include "memory.h"
#include <algorithm>
#include <cstring>

namespace md {

namespace {

// 3-bit colour component to 8-bit, at the three intensity levels the VDP can
// output when shadow/highlight is enabled.
constexpr u8 SHADE_NORMAL[8]    = {   0,  36,  73, 109, 146, 182, 219, 255 };
constexpr u8 SHADE_SHADOW[8]    = {   0,  18,  36,  54,  73,  91, 109, 127 };
constexpr u8 SHADE_HIGHLIGHT[8] = { 146, 164, 182, 200, 219, 237, 255, 255 };

// Plane dimensions selected by register 16.  Entry 2 is undefined on hardware
// and behaves as 32 cells.
constexpr u32 PLANE_CELLS[4] = { 32, 64, 32, 128 };

constexpr u8 PIXEL_PRIORITY = 0x40;
constexpr u8 PIXEL_COLOR    = 0x3F;

// Sprite operator colours in palette 3.
constexpr u8 OP_HIGHLIGHT = 0x3E;
constexpr u8 OP_SHADOW    = 0x3F;

} // namespace

VDP::VDP() {
    reset();
}

void VDP::reset() {
    m_vram.fill(0);
    m_cram.fill(0);
    m_vsram.fill(0);
    m_regs.fill(0);

    // Power-on defaults that let a ROM run before it programs the VDP.
    m_regs[1]  = 0x04;  // Mode 5
    m_regs[10] = 0xFF;
    m_regs[15] = 0x02;

    m_addr = 0;
    m_code = 0;
    m_pending = false;
    m_readBuffer = 0;
    m_dmaFillPending = false;

    // Bit 9 is the FIFO-empty flag: writes complete instantly here, so the
    // FIFO is always reported empty and never full.  Bits 10-13 read high.
    m_status = 0x3600;
    m_line = 0;
    m_hintCounter = 0;
    m_vintPending = false;
    m_hintPending = false;
    m_oddFrame = false;

    m_framebuffer.fill(0xFF000000);

    for (u32 i = 0; i < CRAM_ENTRIES; i++) updatePaletteEntry(i);
}

void VDP::setPAL(bool pal) {
    m_pal = pal;
    if (pal) m_status |= 0x0001;
    else     m_status &= ~0x0001;
}

// ---------------------------------------------------------------------------
// Palette
// ---------------------------------------------------------------------------

void VDP::updatePaletteEntry(u32 index) {
    u16 value = m_cram[index];
    u32 b = (value >> 9) & 7;
    u32 g = (value >> 5) & 7;
    u32 r = (value >> 1) & 7;

    m_paletteNormal[index] = 0xFF000000u |
        (static_cast<u32>(SHADE_NORMAL[r]) << 16) |
        (static_cast<u32>(SHADE_NORMAL[g]) << 8)  |
         static_cast<u32>(SHADE_NORMAL[b]);

    m_paletteShadow[index] = 0xFF000000u |
        (static_cast<u32>(SHADE_SHADOW[r]) << 16) |
        (static_cast<u32>(SHADE_SHADOW[g]) << 8)  |
         static_cast<u32>(SHADE_SHADOW[b]);

    m_paletteHighlight[index] = 0xFF000000u |
        (static_cast<u32>(SHADE_HIGHLIGHT[r]) << 16) |
        (static_cast<u32>(SHADE_HIGHLIGHT[g]) << 8)  |
         static_cast<u32>(SHADE_HIGHLIGHT[b]);
}

// ---------------------------------------------------------------------------
// Control / data ports
// ---------------------------------------------------------------------------

void VDP::bumpAddress() {
    m_addr = (m_addr + m_regs[15]) & 0xFFFF;
}

u32 VDP::dmaLength() const {
    u32 length = (static_cast<u32>(m_regs[20]) << 8) | m_regs[19];
    return length ? length : 0x10000;
}

void VDP::writeRegister(u8 index, u8 value) {
    if (index >= 24) return;

    u8 previous = m_regs[index];
    m_regs[index] = value;

    if (index == 0 && ((previous ^ value) & 0x10)) {
        // Masking the horizontal interrupt releases the line immediately;
        // unmasking it while a request is latched asserts it.
        updateIRQ();
    }

    // Enabling the vertical interrupt while one is already pending fires it
    // immediately, which some games rely on.
    if (index == 1 && ((previous ^ value) & 0x20)) {
        updateIRQ();
    }
}

// The VDP holds both interrupt lines itself: it asserts the highest enabled
// pending level and releases the line once nothing is left to service.
void VDP::updateIRQ() {
    if (!m_cpu) return;

    if ((m_regs[1] & 0x20) && m_vintPending)      m_cpu->setIRQLevel(IRQ_VBLANK);
    else if ((m_regs[0] & 0x10) && m_hintPending) m_cpu->setIRQLevel(IRQ_HBLANK);
    else                                          m_cpu->setIRQLevel(0);
}

void VDP::writeControl(u16 value) {
    if (!m_pending) {
        if ((value & 0xC000) == 0x8000) {
            writeRegister((value >> 8) & 0x1F, static_cast<u8>(value & 0xFF));
            // A register write also clears the pending CD5 DMA trigger.
            m_code &= 0x03;
            return;
        }

        m_addr = (m_addr & 0xC000) | (value & 0x3FFF);
        m_code = static_cast<u8>((m_code & 0x3C) | ((value >> 14) & 0x03));
        m_pending = true;
        return;
    }

    m_addr = (m_addr & 0x3FFF) | ((static_cast<u32>(value) & 0x03) << 14);
    m_code = static_cast<u8>((m_code & 0x03) | ((value >> 2) & 0x3C));
    m_pending = false;

    // CD5 set and DMA enabled in register 1 starts a transfer.
    if ((m_code & 0x20) && (m_regs[1] & 0x10)) {
        startDMA();
    }
}

u16 VDP::readControl() {
    m_pending = false;

    u16 status = m_status;

    // While the display is disabled the VDP reports a permanent vertical
    // blank, because it never leaves blanking.
    if (!(m_regs[1] & 0x40)) status |= 0x0008;

    // Only the sticky sprite flags are cleared by a status read.  The vertical
    // interrupt is *not* acknowledged here: the flag and the interrupt line
    // survive until the 68000 runs its acknowledge cycle.
    m_status &= ~0x0060;

    return status;
}

void VDP::acknowledgeIRQ(u8 level) {
    // The vertical interrupt has priority when both are asserted; the other
    // request stays latched and is re-asserted by updateIRQ().
    if (level == IRQ_VBLANK && (m_regs[1] & 0x20) && m_vintPending) {
        m_vintPending = false;
        m_status &= ~0x0080;
    } else {
        m_hintPending = false;
    }

    updateIRQ();
}

void VDP::writeData(u16 value) {
    m_pending = false;

    if (m_dmaFillPending) {
        m_dmaFillPending = false;
        writeDataInternal(value);
        dmaVRAMFill(value);
        return;
    }

    writeDataInternal(value);
}

void VDP::writeDataInternal(u16 value) {
    switch (m_code & 0x0F) {
        case 0x01: {  // VRAM
            // An odd address swaps the two bytes on the way in.
            u16 data = (m_addr & 1) ? static_cast<u16>((value >> 8) | (value << 8)) : value;
            u32 a = m_addr & 0xFFFE;
            m_vram[a]     = static_cast<u8>(data >> 8);
            m_vram[a + 1] = static_cast<u8>(data & 0xFF);
            break;
        }
        case 0x03: {  // CRAM
            u32 index = (m_addr >> 1) & 0x3F;
            m_cram[index] = value & 0x0EEE;
            updatePaletteEntry(index);
            break;
        }
        case 0x05: {  // VSRAM
            u32 index = (m_addr >> 1) & 0x3F;
            if (index < VSRAM_ENTRIES) m_vsram[index] = value & 0x07FF;
            break;
        }
        default:
            break;
    }

    bumpAddress();
}

u16 VDP::readData() {
    m_pending = false;

    u16 result = m_readBuffer;

    switch (m_code & 0x0F) {
        case 0x00: {  // VRAM
            u32 a = m_addr & 0xFFFE;
            result = static_cast<u16>((m_vram[a] << 8) | m_vram[a + 1]);
            break;
        }
        case 0x08: {  // CRAM
            result = m_cram[(m_addr >> 1) & 0x3F];
            break;
        }
        case 0x04: {  // VSRAM
            u32 index = (m_addr >> 1) & 0x3F;
            result = (index < VSRAM_ENTRIES) ? m_vsram[index] : 0;
            break;
        }
        default:
            break;
    }

    m_readBuffer = result;
    bumpAddress();
    return result;
}

u16 VDP::readHVCounter() const {
    // Vertical counter, including the mid-frame jump.
    u32 line = m_line;
    u32 v;
    if (m_pal) {
        v = (line <= 0x102) ? line : (line + 0x1CA - 0x103);
    } else {
        v = (line <= 0x0EA) ? line : (line + 0x1E5 - 0x0EB);
    }

    // Horizontal counter.  It ticks once per two pixels and is derived from
    // how far the 68000 has advanced into the current scanline, so busy-wait
    // loops on a given value actually terminate.
    u32 elapsed = 0;
    if (m_cpu) {
        const u32 now = m_cpu->getFrameCycles();
        if (now > m_lineStartCycle) elapsed = now - m_lineStartCycle;
        if (elapsed > m_cyclesPerScanline) elapsed = m_cyclesPerScanline;
    }

    // Counting is not contiguous: the hardware skips a block of values partway
    // through horizontal blanking.
    const u32 total = isH40() ? 211u : 171u;
    const u32 lastBeforeJump = isH40() ? 0xB6u : 0x93u;
    const u32 firstAfterJump = isH40() ? 0xE4u : 0xE9u;

    u32 index = (elapsed * total) / m_cyclesPerScanline;
    if (index >= total) index = total - 1;

    const u32 h = (index <= lastBeforeJump) ? index
                                            : (firstAfterJump + (index - lastBeforeJump - 1));

    if (m_regs[12] & 0x02) {
        // Interlaced: bit 0 reports bit 8, after the doubling of mode 2.
        if (isInterlaceMode2()) v <<= 1;
        v = (v & ~1u) | ((v >> 8) & 1);
    }

    return static_cast<u16>(((v & 0xFF) << 8) | (h & 0xFF));
}

// ---------------------------------------------------------------------------
// DMA
// ---------------------------------------------------------------------------

void VDP::startDMA() {
    u32 mode = (m_regs[23] >> 6) & 0x03;

    m_status |= 0x0002;  // DMA busy

    switch (mode) {
        case 0:
        case 1:
            dmaMemoryToVDP();
            break;
        case 2:
            // VRAM fill waits for the next data port write to supply the value.
            m_dmaFillPending = true;
            return;
        case 3:
            dmaVRAMCopy();
            break;
    }

    m_status &= ~0x0002;
}

void VDP::dmaMemoryToVDP() {
    u32 length = dmaLength();
    u32 source = ((static_cast<u32>(m_regs[23]) & 0x7F) << 17) |
                 (static_cast<u32>(m_regs[22]) << 9) |
                 (static_cast<u32>(m_regs[21]) << 1);

    for (u32 i = 0; i < length; i++) {
        u16 data = m_memory ? m_memory->readDMA16(source) : 0;
        writeDataInternal(data);
        // The source address wraps inside its 128 KB bank.
        source = (source & 0xFE0000) | ((source + 2) & 0x01FFFF);
    }

    m_regs[19] = 0;
    m_regs[20] = 0;
    m_regs[21] = static_cast<u8>((source >> 1) & 0xFF);
    m_regs[22] = static_cast<u8>((source >> 9) & 0xFF);

    // Approximate the bus time the transfer steals from the 68000.
    if (m_cpu) m_cpu->stall((length * 12) / 5);
}

void VDP::dmaVRAMFill(u16 value) {
    u32 length = dmaLength();
    u8 fill = static_cast<u8>(value >> 8);

    for (u32 i = 0; i < length; i++) {
        m_vram[(m_addr ^ 1) & 0xFFFF] = fill;
        bumpAddress();
    }

    m_regs[19] = 0;
    m_regs[20] = 0;
    m_status &= ~0x0002;

    if (m_cpu) m_cpu->stall(length);
}

void VDP::dmaVRAMCopy() {
    u32 length = dmaLength();
    u32 source = (static_cast<u32>(m_regs[22]) << 8) | m_regs[21];

    for (u32 i = 0; i < length; i++) {
        m_vram[m_addr & 0xFFFF] = m_vram[source & 0xFFFF];
        source = (source + 1) & 0xFFFF;
        bumpAddress();
    }

    m_regs[19] = 0;
    m_regs[20] = 0;
    m_regs[21] = static_cast<u8>(source & 0xFF);
    m_regs[22] = static_cast<u8>((source >> 8) & 0xFF);

    if (m_cpu) m_cpu->stall(length * 2);
}

// ---------------------------------------------------------------------------
// Frame sequencing
// ---------------------------------------------------------------------------

void VDP::beginFrame() {
    m_hintCounter = m_regs[10];
    m_oddFrame = !m_oddFrame;
    if (m_oddFrame) m_status |= 0x0010;
    else            m_status &= ~0x0010;
    m_status &= ~0x0008;
}

void VDP::beginLine(u32 line) {
    m_line = line;
    m_status &= ~0x0004;

    // The horizontal interrupt request is *not* released here: the VDP holds
    // the level on the interrupt lines until the 68000 acknowledges it.  Games
    // that spend more than a scanline inside an interrupt handler rely on a
    // request raised meanwhile still being serviced afterwards.
}

void VDP::endActiveDisplay(u32 line) {
    const u32 active = getActiveScanlines();

    if (line < active && line < SCREEN_HEIGHT) {
        renderLine(line);
    }

    m_status |= 0x0004;  // horizontal blanking

    // The H interrupt counter runs across the active display plus the first
    // blanking line, and is reloaded continuously outside that window.
    if (line <= active) {
        if (--m_hintCounter < 0) {
            m_hintCounter = m_regs[10];
            m_hintPending = true;
            updateIRQ();
        }
    } else {
        m_hintCounter = m_regs[10];
    }

    if (line == active) {
        m_status |= 0x0008;  // vertical blanking
        m_status |= 0x0080;  // vertical interrupt pending
        m_vintPending = true;
        m_vintEvent = true;
        updateIRQ();
    }
}

void VDP::endFrame() {
    if (m_videoDevice) {
        m_videoDevice->render(m_framebuffer.data());
    }
}

// ---------------------------------------------------------------------------
// Rendering
// ---------------------------------------------------------------------------

void VDP::renderLine(u32 line) {
    const u32 width = isH40() ? H40_WIDTH : H32_WIDTH;

    if (!(m_regs[1] & 0x40)) {
        // Display disabled: the whole line shows the backdrop colour.
        std::fill(m_planeA.begin(), m_planeA.begin() + width, 0);
        std::fill(m_planeB.begin(), m_planeB.begin() + width, 0);
        std::fill(m_sprites.begin(), m_sprites.begin() + width, 0);
        composite(line);
        return;
    }

    // Work out which part of the line the window plane covers.
    u32 winStart = 0;
    u32 winEnd = 0;
    const u32 windowRow = static_cast<u32>(m_regs[18] & 0x1F) * 8;
    const bool rowInWindow = (m_regs[18] & 0x80) ? (line >= windowRow) : (line < windowRow);

    if (rowInWindow) {
        winStart = 0;
        winEnd = width;
    } else {
        u32 windowCol = static_cast<u32>(m_regs[17] & 0x1F) * 16;
        if (windowCol > width) windowCol = width;
        if (m_regs[17] & 0x80) {
            winStart = windowCol;
            winEnd = width;
        } else {
            winStart = 0;
            winEnd = windowCol;
        }
    }

    // Plane A occupies whatever the window does not.
    if (winStart > 0)     renderPlane(false, line, m_planeA.data(), 0, winStart);
    if (winEnd < width)   renderPlane(false, line, m_planeA.data(), winEnd, width);
    if (winStart < winEnd) renderWindow(line, m_planeA.data(), winStart, winEnd);

    renderPlane(true, line, m_planeB.data(), 0, width);
    renderSprites(line);
    composite(line);
}

void VDP::renderPlane(bool planeB, u32 line, u8* dest, u32 xStart, u32 xEnd) {
    if (xStart >= xEnd) return;

    const u32 nameBase = planeB ? ((static_cast<u32>(m_regs[4]) & 0x07) << 13)
                                : ((static_cast<u32>(m_regs[2]) & 0x38) << 10);

    const bool im2 = isInterlaceMode2();
    const u32 cellShift = im2 ? 4 : 3;
    const u32 hCells = PLANE_CELLS[m_regs[16] & 0x03];
    const u32 vCells = PLANE_CELLS[(m_regs[16] >> 4) & 0x03];
    const u32 hMask = hCells * 8 - 1;
    const u32 vMask = (vCells << cellShift) - 1;
    const u32 y = fieldLine(line);

    // Horizontal scroll table lookup depends on the scroll mode in register 11.
    const u32 hsBase = (static_cast<u32>(m_regs[13]) & 0x3F) << 10;
    u32 hsOffset;
    switch (m_regs[11] & 0x03) {
        case 0:  hsOffset = 0; break;
        case 1:  hsOffset = (line & 7) * 4; break;
        case 2:  hsOffset = (line & ~7u) * 4; break;
        default: hsOffset = line * 4; break;
    }
    const u32 hScroll = readVRAM16(hsBase + hsOffset + (planeB ? 2 : 0)) & 0x03FF;

    const bool twoCellVScroll = (m_regs[11] & 0x04) != 0;
    const u32 vsBase = planeB ? 1u : 0u;
    const u32 fullVScroll = m_vsram[vsBase];

    u32 x = xStart;
    while (x < xEnd) {
        u32 vScroll = fullVScroll;
        u32 spanEnd = xEnd;
        if (twoCellVScroll) {
            // Each 16-pixel column has its own vertical scroll value.
            const u32 index = ((x >> 4) << 1) + vsBase;
            vScroll = (index < VSRAM_ENTRIES) ? m_vsram[index] : 0;
            spanEnd = std::min(spanEnd, (x | 15) + 1);
        }

        const u32 yy = (y + vScroll) & vMask;
        const u32 xx = (x - hScroll) & hMask;
        const u32 col = xx & 7;
        spanEnd = std::min(spanEnd, x + 8 - col);

        const u16 entry = readVRAM16(nameBase + (((yy >> cellShift) * hCells + (xx >> 3)) << 1));
        drawTileSpan(dest, x, spanEnd, col, entry, yy, im2);
        x = spanEnd;
    }
}

void VDP::renderWindow(u32 line, u8* dest, u32 xStart, u32 xEnd) {
    if (xStart >= xEnd) return;

    const bool h40 = isH40();
    // In H40 mode the low bit of the window base address is ignored.
    const u32 nameBase = (static_cast<u32>(m_regs[3]) & (h40 ? 0x3Cu : 0x3Eu)) << 10;
    const u32 windowCells = h40 ? 64u : 32u;
    const bool im2 = isInterlaceMode2();
    const u32 y = fieldLine(line);
    const u32 rowBase = nameBase + (((y >> (im2 ? 4 : 3)) * windowCells) << 1);

    u32 x = xStart;
    while (x < xEnd) {
        const u32 spanEnd = std::min(xEnd, (x | 7) + 1);
        const u16 entry = readVRAM16(rowBase + ((x >> 3) << 1));
        drawTileSpan(dest, x, spanEnd, x & 7, entry, y, im2);
        x = spanEnd;
    }
}

void VDP::drawTileSpan(u8* dest, u32 x, u32 xEnd, u32 col, u16 entry, u32 y, bool im2) const {
    // Interlace mode 2 patterns are 8x16: two consecutive 8x8 patterns.
    const u32 rowMask = im2 ? 15 : 7;
    const u32 row = (entry & 0x1000) ? rowMask - (y & rowMask) : (y & rowMask);
    const u32 tile = im2 ? (entry & 0x03FF) << 1 : (entry & 0x07FF);
    u32 pixels = readPatternRow(tile, row);
    if (entry & 0x0800) {
        // Horizontal flip: reverse the nibble order.
        pixels = ((pixels >> 4) & 0x0F0F0F0F) | ((pixels & 0x0F0F0F0F) << 4);
        pixels = ((pixels >> 8) & 0x00FF00FF) | ((pixels & 0x00FF00FF) << 8);
        pixels = (pixels >> 16) | (pixels << 16);
    }
    const u8 attrBits = static_cast<u8>((((entry >> 13) & 3) << 4) |
                                        ((entry & 0x8000) ? PIXEL_PRIORITY : 0));

    pixels <<= col * 4;
    for (; x < xEnd; x++, pixels <<= 4) {
        const u8 idx = static_cast<u8>(pixels >> 28);
        dest[x] = idx ? static_cast<u8>(attrBits | idx) : 0;
    }
}

void VDP::renderSprites(u32 line) {
    const bool h40 = isH40();
    const u32 width = h40 ? H40_WIDTH : H32_WIDTH;

    std::fill(m_sprites.begin(), m_sprites.begin() + width, 0);

    const u32 maxSprites = h40 ? 80u : 64u;
    const u32 maxPerLine = h40 ? 20u : 16u;
    const u32 maxPixels  = width;

    const u32 satBase = (static_cast<u32>(m_regs[5]) & (h40 ? 0x7Eu : 0x7Fu)) << 9;

    // Interlace mode 2 doubles the vertical resolution: sprite Y positions
    // gain a bit, and cells are 16 lines tall.
    const bool im2 = isInterlaceMode2();
    const u32 cellShift = im2 ? 4 : 3;
    const u32 yMask = im2 ? 0x03FF : 0x01FF;
    const s32 yOffset = im2 ? 256 : 128;
    const s32 currentLine = static_cast<s32>(fieldLine(line));

    u32 index = 0;
    u32 onLine = 0;
    u32 pixels = 0;
    bool anyDrawn = false;

    for (u32 i = 0; i < maxSprites; i++) {
        const u32 addr = (satBase + index * 8) & 0xFFFF;

        const s32 spriteY = static_cast<s32>(readVRAM16(addr) & yMask) - yOffset;
        const u8 sizeByte = m_vram[(addr + 2) & 0xFFFF];
        const u32 vCells = static_cast<u32>(sizeByte & 0x03) + 1;
        const u32 hCells = static_cast<u32>((sizeByte >> 2) & 0x03) + 1;
        const u32 link = m_vram[(addr + 3) & 0xFFFF] & 0x7F;
        const u16 attr = readVRAM16(addr + 4);
        const s32 spriteX = static_cast<s32>(readVRAM16(addr + 6) & 0x01FF) - 128;

        const s32 height = static_cast<s32>(vCells << cellShift);

        if (currentLine >= spriteY && currentLine < spriteY + height) {
            if (++onLine > maxPerLine) {
                m_status |= 0x0040;  // sprite overflow
                break;
            }

            // A sprite positioned at raw X = 0 masks every lower-priority
            // sprite on the line, provided something was already drawn.
            if (spriteX == -128) {
                if (anyDrawn) break;
            } else {
                const u32 tileBase = attr & (im2 ? 0x03FF : 0x07FF);
                const bool hflip = (attr & 0x0800) != 0;
                const bool vflip = (attr & 0x1000) != 0;
                const u8 attrBits = static_cast<u8>((((attr >> 13) & 3) << 4) |
                                                    ((attr & 0x8000) ? PIXEL_PRIORITY : 0));

                u32 row = static_cast<u32>(currentLine - spriteY);
                if (vflip) row = static_cast<u32>(height) - 1 - row;

                for (u32 cell = 0; cell < hCells; cell++) {
                    const u32 cellX = hflip ? (hCells - 1 - cell) : cell;
                    // Sprite tiles are laid out column by column.
                    u32 tile = tileBase + cellX * vCells + (row >> cellShift);
                    if (im2) tile = (tile & 0x03FF) << 1;
                    const s32 left = spriteX + static_cast<s32>(cell * 8);
                    if (left <= -8 || left >= static_cast<s32>(width)) continue;
                    const u32 pxStart = left < 0 ? static_cast<u32>(-left) : 0;
                    const u32 pxEnd = std::min(8u, static_cast<u32>(static_cast<s32>(width) - left));

                    const u32 pixels = readPatternRow(tile, row & ((1u << cellShift) - 1));
                    if (!pixels) continue;

                    u8* dest = &m_sprites[static_cast<u32>(left + static_cast<s32>(pxStart))];
                    for (u32 px = pxStart; px < pxEnd; px++, dest++) {
                        const u32 fx = hflip ? (7 - px) : px;
                        const u8 idx = static_cast<u8>((pixels >> (28 - fx * 4)) & 0x0F);
                        if (!idx) continue;

                        if (*dest) {
                            m_status |= 0x0020;  // sprite collision
                            continue;
                        }
                        *dest = static_cast<u8>(attrBits | idx);
                    }
                }

                anyDrawn = true;
            }

            pixels += hCells * 8;
            if (pixels >= maxPixels) {
                m_status |= 0x0040;
                break;
            }
        }

        index = link;
        if (index == 0 || index >= maxSprites) break;
    }
}

namespace {

// Picks the visible one of two layer pixels: the upper layer wins unless it is
// transparent or the lower layer has priority and it does not.
inline u8 mergeLayers(u8 upper, u8 lower) {
    return (upper && ((upper | ~lower) & PIXEL_PRIORITY)) ? upper : lower;
}

} // namespace

void VDP::composite(u32 line) {
    const u32 width = isH40() ? H40_WIDTH : H32_WIDTH;
    const u8 backdrop = static_cast<u8>(m_regs[7] & 0x3F);

    if (m_regs[0] & 0x20) {
        // Left column blanking: the first 8 pixels show only the backdrop.
        std::fill_n(m_planeA.begin(), 8, 0);
        std::fill_n(m_planeB.begin(), 8, 0);
        std::fill_n(m_sprites.begin(), 8, 0);
    }

    u32* out = &m_framebuffer[line * SCREEN_WIDTH];
    u32* dest = (width == SCREEN_WIDTH) ? out : m_lineBuffer.data();

    if (m_regs[12] & 0x08) {
        compositeShadowHighlight(dest, width, backdrop);
    } else {
        const u32* palette = m_paletteNormal.data();
        for (u32 x = 0; x < width; x++) {
            const u8 pixel = mergeLayers(m_sprites[x], mergeLayers(m_planeA[x], m_planeB[x]));
            dest[x] = palette[pixel ? (pixel & PIXEL_COLOR) : backdrop];
        }
    }

    if (dest != out) {
        // H32 lines are stretched to the H40 framebuffer width, matching how
        // both modes filled the same area of a CRT: every 4 pixels become 5.
        for (u32 x = 0; x < H32_WIDTH; x += 4, out += 5) {
            out[0] = dest[x];
            out[1] = dest[x];
            out[2] = dest[x + 1];
            out[3] = dest[x + 2];
            out[4] = dest[x + 3];
        }
    }
}

void VDP::compositeShadowHighlight(u32* dest, u32 width, u8 backdrop) {
    for (u32 x = 0; x < width; x++) {
        const u8 a = m_planeA[x];
        const u8 b = m_planeB[x];
        const u8 s = m_sprites[x];
        const u8 planes = mergeLayers(a, b);
        // Pixels where neither plane has priority are shadowed.
        const bool areaShadow = !((a | b) & PIXEL_PRIORITY);
        const u8 sCol = s & PIXEL_COLOR;

        u8 pixel;
        const u32* palette;
        if (sCol == OP_SHADOW || sCol == OP_HIGHLIGHT) {
            // Operator sprites are invisible and only change the intensity.
            pixel = planes;
            if (sCol == OP_SHADOW) palette = m_paletteShadow.data();
            else palette = areaShadow ? m_paletteNormal.data() : m_paletteHighlight.data();
        } else {
            const bool fromSprite = s && ((s | ~planes) & PIXEL_PRIORITY);
            pixel = fromSprite ? s : planes;
            palette = (areaShadow && !fromSprite) ? m_paletteShadow.data()
                                                  : m_paletteNormal.data();
        }

        dest[x] = palette[pixel ? (pixel & PIXEL_COLOR) : backdrop];
    }
}

// ---------------------------------------------------------------------------
// Save states
// ---------------------------------------------------------------------------

template <typename Visit>
void VDP::visitState(Visit visit) {
    visit(m_vram);
    visit(m_cram);
    visit(m_vsram);
    visit(m_regs);

    visit(m_addr);
    visit(m_code);
    visit(m_pending);
    visit(m_readBuffer);
    visit(m_dmaFillPending);
    visit(m_status);
    visit(m_line);
    visit(m_hintCounter);
    visit(m_vintPending);
    visit(m_hintPending);
    visit(m_oddFrame);
}

void VDP::saveState(Buffer* buf) {
    visitState(StateWriter{buf});
}

void VDP::loadState(Buffer* buf) {
    visitState(StateReader{buf});

    for (u32 i = 0; i < CRAM_ENTRIES; i++) updatePaletteEntry(i);
}

} // namespace md
