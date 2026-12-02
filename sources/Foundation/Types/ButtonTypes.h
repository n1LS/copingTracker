/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

 #include <cstdint>

#pragma once

enum ButtonMask : uint16_t {
  BM_LEFT = 1 << 0,  // LEFT button.
  BM_DOWN = 1 << 1,  // DOWN button.
  BM_RIGHT = 1 << 2, // RIGHT button.
  BM_UP = 1 << 3,    // UP button.
  BM_ALT = 1 << 4,   // ALT button.
  BM_EDIT = 1 << 5,  // EDIT button.
  BM_ENTER = 1 << 6, // ENTER button.
  BM_NAV = 1 << 7,   // NAV button.
  BM_PLAY = 1 << 8,  // PLAY button.
};

constexpr ButtonMask BM_DIRECTIONAL = static_cast<ButtonMask>(BM_LEFT | BM_RIGHT | BM_UP | BM_DOWN);
constexpr ButtonMask BM_EMPTY = static_cast<ButtonMask>(0);
constexpr ButtonMask DirectionalButtons[4] = {BM_LEFT, BM_RIGHT, BM_UP, BM_DOWN};
