// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "Common/MathUtil.h"

namespace VideoCommon
{
// While a Brawl Minus replay is being played, shows what the players pressed on small pictures of
// a GameCube controller. The rectangle is the game's picture on the screen. Must be called while
// ImGui windows can be made.
void DrawMinusReplayInputs(const MathUtil::Rectangle<int>& picture);
}  // namespace VideoCommon
