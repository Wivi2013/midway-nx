/**
 * @file    gpu/guest/widescreen.h
 * @brief   The game's screen size: 1280x720, and no other.
 */
#pragma once

#include <cstdint>

namespace renut::gpu {

constexpr uint32_t GuestScreenWidth() { return 1280; }

} // namespace renut::gpu
