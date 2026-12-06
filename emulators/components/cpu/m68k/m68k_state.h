#pragma once

#include "m68k.h"
#include "../../../types.h"
#include <vector>

// Musashi's context ends in host pointers (callbacks and cycle tables) that must
// not be saved, so only the leading m68k_context_size_no_pointers() bytes are
// stored. They are size-prefixed so a state saved with a different layout is
// rejected instead of misread. Returns false on a mismatch.
template <typename Visit>
bool visitM68kContext(Visit visit) {
    u32 size = m68k_context_size_no_pointers();
    visit(size);
    if (size != m68k_context_size_no_pointers()) return false;

    // Loading overlays the saved bytes onto the live context, keeping its pointers.
    std::vector<char> context(m68k_context_size());
    m68k_get_context(context.data());
    visit.bytes(context.data(), size);
    if constexpr (Visit::loading) {
        m68k_set_context(context.data());
    }
    return true;
}
