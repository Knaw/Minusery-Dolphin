// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <vector>

#include "Common/CommonTypes.h"

// Decides where in a replay to make save points, and which one to use. The game can only run
// forward, so going to a frame means loading a save point from before it and running from there.
namespace MinusReplay
{
struct Replay;

// Each one takes about 40 MB of memory.
constexpr size_t MAX_SAVE_POINTS = 20;

// The frames to make save points at, in order: the start of the match, and the start of each
// moment. Moments that start soon after another one, or too many of them, share one.
std::vector<u32> ChooseSavePoints(const Replay& replay);
std::vector<u32> ChooseSavePoints(std::vector<u32> frames);

// Which of the save points (their frames, in order) to load to get to the target soonest. Nothing
// if it's best to keep running from the current frame.
std::optional<size_t> FindSavePoint(std::span<const u32> save_points,
                                    std::optional<u32> current_frame, u32 target_frame);
}  // namespace MinusReplay
