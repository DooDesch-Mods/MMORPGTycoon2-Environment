// What the mouse of the game (mmoCursor) holds and points at.
#pragma once
#include "game.h"
#include <optional>

namespace environment::mouse {
constexpr uintptr_t cursor_slot = 0x13eb9d0, cursor_vtable = 0x178d170, demolish_vtable = 0x173f6f0;
constexpr size_t over_interface = 0x180, over_ground = 0x189, tool = 0x190, point = 0x1e4, in_world = 0x257;

inline void* cursor() {
    void* const c = *reinterpret_cast<void**>(game::image + cursor_slot);
    return c && game::at<uintptr_t>(c, 0) == game::image + cursor_vtable ? c : nullptr;
}
inline bool demolishing() {
    void* const c = cursor();
    void* const t = c ? game::at<void*>(c, tool) : nullptr;
    return t && game::at<uintptr_t>(t, 0) == game::image + demolish_vtable;
}
// The ground under the mouse. Nothing while the mouse is over the interface or the sky.
inline std::optional<game::Vec3> aim() {
    void* const c = cursor();
    if (!c || !game::at<uint8_t>(c, in_world) || game::at<void*>(c, over_interface) || !game::at<uint8_t>(c, over_ground)) return {};
    return game::at<game::Vec3>(c, point);
}
}
