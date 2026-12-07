#pragma once

#include <SDL3/SDL.h>
#include <ctime>
#include <optional>
#include <string_view>
#include "types.h"

namespace Config {

// Battery saves and NVRAM are loaded from and written to a .sav next to the
// ROM. The headless tools turn this off, so an existing save can't change
// their results and a run can't overwrite it.
inline bool SaveFiles = true;

// Emulated real-time clocks read the host's time. The headless tools pin it
// instead, so a run doesn't depend on when it happens.
inline std::optional<std::time_t> FixedTime;

inline std::time_t currentTime() {
    return FixedTime ? *FixedTime : std::time(nullptr);
}

// Broken down in local time, or in UTC for a fixed time so that the result
// doesn't depend on the host's time zone either
inline std::tm currentLocalTime() {
    std::time_t now = currentTime();
    return FixedTime ? *std::gmtime(&now) : *std::localtime(&now);
}

namespace Window {
    inline u32 Scale = 0; // Auto
    inline SDL_ScaleMode ScaleMode = SDL_SCALEMODE_LINEAR;

    // Accepts "nearest" or "linear" in any case; leaves `out` untouched otherwise.
    inline bool parseScaleMode(std::string_view s, SDL_ScaleMode& out) {
        const std::string mode = toLower(s);
        if (mode == "nearest") {
            out = SDL_SCALEMODE_NEAREST;
        } else if (mode == "linear") {
            out = SDL_SCALEMODE_LINEAR;
        } else {
            return false;
        }
        return true;
    }
}

namespace Audio {
    inline u32 SampleRate = 44100;
    inline u32 Volume = 60;
}

namespace Key {
    inline SDL_Keycode Quit = SDLK_ESCAPE;
    inline SDL_Keycode SaveState = SDLK_F5;
    inline SDL_Keycode LoadState = SDLK_F9;
    inline SDL_Keycode LoadState_Backup1 = SDLK_F10;
    inline SDL_Keycode LoadState_Backup2 = SDLK_F11;
    inline SDL_Keycode LoadState_Backup3 = SDLK_F12;
    inline SDL_Keycode Pause = SDLK_P;
    inline SDL_Keycode GameSpeedUp = SDLK_EQUALS;
    inline SDL_Keycode GameSpeedDown = SDLK_MINUS;
    inline SDL_Keycode CheatConsole = SDLK_GRAVE;
}

} // namespace Config
