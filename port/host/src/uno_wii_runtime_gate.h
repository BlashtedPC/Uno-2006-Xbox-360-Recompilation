#pragma once
#include <SDL3/SDL_gamepad.h>
#include <atomic>
namespace uno::wii::runtime {
inline std::atomic<SDL_JoystickID> neutralized_remote{};
inline bool IsNeutralized(SDL_Gamepad* pad) noexcept {
    const auto held=neutralized_remote.load(std::memory_order_acquire);
    return held && pad && SDL_GetGamepadID(pad)==held;
}
}
