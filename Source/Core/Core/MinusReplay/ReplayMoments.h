// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "Common/CommonTypes.h"

namespace MinusReplay
{
struct Replay;

enum class MomentKind : u8
{
  KO,
  // Several hits in a row that the other player couldn't do anything about, without a KO.
  Combo,
  // The last KO of a match whose winner was far behind.
  Comeback,
  // A KO by someone with so much damage that anything could have been the end.
  Clutch,
  // Someone made it back from far off the stage.
  CloseCall,
  DoubleKO,
  // Nobody hit this player for a while.
  SelfDestruct,
};

enum class Side : u8
{
  Unknown,
  Left,
  Right,
  Top,
  Bottom,
};

// Something in a match that's worth watching again.
struct Moment
{
  MomentKind kind = MomentKind::KO;
  // What to show: from a bit before it starts until a bit after it ends.
  u32 first_frame = 0;
  u32 last_frame = 0;
  // The frame that it's all about, for instance the KO.
  u32 frame = 0;
  // The player it happened to. For Comeback and Clutch, the one who lost the stock. For CloseCall,
  // the one who made it back.
  u8 player = 0;
  // Who did it. For a KO, the last one who hit the player. Empty if several players did a combo, or
  // if it isn't known: replays from before version 1.3.0 only tell with two players. For DoubleKO,
  // the other player who lost a stock.
  std::optional<u8> other_player;
  // The player's damage at the KO, or at the end of a combo or close call.
  float damage = 0;
  // The hits that led to this, without a chance to act in between.
  u32 combo_hits = 0;
  float combo_damage = 0;
  // Clutch: the damage of the player who took the stock.
  float other_damage = 0;
  Side side = Side::Unknown;
  // This KO put the player out of the match.
  bool is_last_stock = false;
  // The famous combo that this is, for instance "Ken Combo". Empty if it's none of them.
  std::string_view chain;
  // The moves that it consisted of, for instance "fair > fair > dair".
  std::string chain_moves;
  // How exciting it probably is. Higher is better, and 100 is a lot.
  float score = 0;

  // 1 to 5.
  int GetStars() const;
};

// In the order in which they happened.
std::vector<Moment> FindMoments(const Replay& replay);
}  // namespace MinusReplay
