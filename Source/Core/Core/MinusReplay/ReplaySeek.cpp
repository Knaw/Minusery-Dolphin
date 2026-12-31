// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "Core/MinusReplay/ReplaySeek.h"

#include <algorithm>
#include <utility>

#include "Core/MinusReplay/ReplayFile.h"
#include "Core/MinusReplay/ReplayMoments.h"

namespace MinusReplay
{
namespace
{
constexpr u32 MIN_DISTANCE = 3 * 60;
// Dolphin runs on for a few frames before it makes a save point. Starting that much later than
// asked for makes no difference, because moments start well before anything happens.
constexpr u32 MAX_DELAY = 30;
}  // namespace

std::vector<u32> ChooseSavePoints(const Replay& replay)
{
  std::vector<u32> frames;
  for (const Moment& moment : FindMoments(replay))
    frames.push_back(moment.first_frame);
  return ChooseSavePoints(std::move(frames));
}

std::vector<u32> ChooseSavePoints(std::vector<u32> frames)
{
  frames.push_back(0);
  std::ranges::sort(frames);
  for (u32 distance = MIN_DISTANCE;; distance += MIN_DISTANCE)
  {
    std::vector<u32> result;
    for (const u32 frame : frames)
    {
      if (result.empty() || frame - result.back() >= distance)
        result.push_back(frame);
    }
    if (result.size() <= MAX_SAVE_POINTS)
      return result;
  }
}

std::optional<size_t> FindSavePoint(std::span<const u32> save_points,
                                    std::optional<u32> current_frame, u32 target_frame)
{
  // The last one that isn't too late.
  const auto end = std::ranges::upper_bound(save_points, target_frame + MAX_DELAY);
  if (current_frame && *current_frame <= target_frame &&
      (end == save_points.begin() || *std::prev(end) <= *current_frame))
  {
    return std::nullopt;
  }
  if (save_points.empty())
    return std::nullopt;
  return end == save_points.begin() ? 0 : std::distance(save_points.begin(), end) - 1;
}
}  // namespace MinusReplay
