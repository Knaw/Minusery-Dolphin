// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "Core/MinusReplay/ReplayMoments.h"

#include <algorithm>
#include <array>
#include <limits>
#include <utility>

#include "Core/MinusReplay/ReplayFile.h"

namespace MinusReplay
{
namespace
{
constexpr u32 FRAMES_PER_SECOND = 60;

// What to show around a moment.
constexpr u32 LEAD_IN = 2 * FRAMES_PER_SECOND;
constexpr u32 LEAD_OUT = 2 * FRAMES_PER_SECOND;

// A hit belongs to the same combo if the player couldn't act since the last one, give or take this.
constexpr u32 COMBO_LENIENCY = 6;
// A KO is because of the last hit if that's not longer ago than this. Getting back takes a while.
constexpr u32 KO_HIT_TIME = 5 * FRAMES_PER_SECOND;
constexpr u32 DOUBLE_KO_TIME = 1 * FRAMES_PER_SECOND;
// A stock can't be lost twice within this time. It's used up some time after the KO itself.
constexpr u32 RESPAWN_TIME = 3 * FRAMES_PER_SECOND;

constexpr float MIN_COMBO_DAMAGE = 25;
constexpr float CLUTCH_DAMAGE = 120;
// How far behind the winner has to have been. A stock counts for 100%.
constexpr float MIN_COMEBACK = 150;
// How far from where the players stood during the match.
constexpr float CLOSE_CALL_DISTANCE = 60;

// The game's numbers for what a fighter is doing. The range from being grabbed to tumbling after a
// hit, in all of which the player can't attack.
constexpr u16 ACTION_FIRST_HELPLESS = 0x3D;
constexpr u16 ACTION_LAST_HELPLESS = 0x49;
// Standing, walking, dashing, running, and so on.
constexpr u16 ACTION_LAST_STANDING = 0x09;
constexpr u16 ACTION_FIRST_LEDGE = 0x73;
constexpr u16 ACTION_LAST_LEDGE = 0x75;
constexpr u16 ACTION_KO = 0xBD;
constexpr u16 ACTION_RESPAWN = 0xBE;

bool IsHelpless(u16 action)
{
  return action >= ACTION_FIRST_HELPLESS && action <= ACTION_LAST_HELPLESS;
}

bool IsSafe(u16 action)
{
  return action <= ACTION_LAST_STANDING ||
         (action >= ACTION_FIRST_LEDGE && action <= ACTION_LAST_LEDGE);
}

struct Combo
{
  u32 first_frame = 0;
  u32 last_frame = 0;
  u32 hits = 0;
  float damage = 0;
  float end_damage = 0;
};

struct KO
{
  u32 frame = 0;
  float damage = 0;
  Side side = Side::Unknown;
  bool is_last_stock = false;
};

// One player's states on every frame. Followers, such as the second Ice Climber, are left out.
using Track = std::vector<std::optional<FighterState>>;

struct Bounds
{
  float left = std::numeric_limits<float>::max();
  float right = std::numeric_limits<float>::lowest();
  float bottom = std::numeric_limits<float>::max();
  float top = std::numeric_limits<float>::lowest();
};

// The fighter's speed isn't enough: someone who's hit to the side is often already falling when
// they get to the edge of the screen.
Side GetSide(const FighterState& state, const Bounds& bounds)
{
  const std::array<std::pair<float, Side>, 4> distances{{
      {bounds.left - state.x, Side::Left},
      {state.x - bounds.right, Side::Right},
      {state.y - bounds.top, Side::Top},
      {bounds.bottom - state.y, Side::Bottom},
  }};
  const auto [distance, side] = *std::ranges::max_element(distances);
  return distance > 0 ? side : Side::Unknown;
}

std::vector<KO> FindKOs(const Track& track, const Bounds& bounds)
{
  std::vector<KO> kos;
  const FighterState* previous = nullptr;
  for (u32 i = 0; i < track.size(); ++i)
  {
    if (!track[i])
      continue;
    const FighterState& state = *track[i];
    if (previous)
    {
      const bool is_known = !kos.empty() && i - kos.back().frame < RESPAWN_TIME;
      const bool lost_stock = state.stocks < previous->stocks;
      const bool is_ko = state.action == ACTION_KO && previous->action != ACTION_KO;
      // Some KOs skip the usual action, so look at the others too.
      const bool is_respawn = state.action == ACTION_RESPAWN && previous->action != ACTION_RESPAWN;
      if (!is_known && (lost_stock || is_ko || is_respawn))
        kos.push_back({i, previous->damage, GetSide(*previous, bounds), false});
      if (lost_stock && state.stocks == 0 && !kos.empty())
        kos.back().is_last_stock = true;
    }
    previous = &state;
  }
  return kos;
}

std::vector<Combo> FindCombos(const Track& track)
{
  std::vector<Combo> combos;
  const FighterState* previous = nullptr;
  u32 last_helpless_frame = 0;
  bool is_open = false;
  for (u32 i = 0; i < track.size(); ++i)
  {
    if (!track[i])
      continue;
    const FighterState& state = *track[i];
    if (state.action == ACTION_KO || state.action == ACTION_RESPAWN)
      is_open = false;
    // Hits often change the damage a frame before the action.
    else if (is_open && i > last_helpless_frame + COMBO_LENIENCY)
      is_open = false;
    if (previous && state.damage > previous->damage && state.stocks == previous->stocks)
    {
      if (!is_open)
        combos.push_back({i, i, 0, 0, 0});
      Combo& combo = combos.back();
      combo.last_frame = i;
      ++combo.hits;
      combo.damage += state.damage - previous->damage;
      combo.end_damage = state.damage;
      is_open = true;
      last_helpless_frame = i;
    }
    if (IsHelpless(state.action))
      last_helpless_frame = i;
    previous = &state;
  }
  return combos;
}

// The stage's edges aren't in the replay, but the places where people stood come close.
Bounds FindBounds(const std::vector<std::pair<u8, Track>>& tracks)
{
  Bounds bounds;
  for (const auto& [player, track] : tracks)
  {
    for (const auto& state : track)
    {
      if (!state || !IsSafe(state->action))
        continue;
      bounds.left = std::min(bounds.left, state->x);
      bounds.right = std::max(bounds.right, state->x);
      bounds.bottom = std::min(bounds.bottom, state->y);
      bounds.top = std::max(bounds.top, state->y);
    }
  }
  return bounds;
}

std::vector<Moment> FindCloseCalls(u8 player, const Track& track, const std::vector<KO>& kos,
                                   const Bounds& bounds)
{
  std::vector<Moment> moments;
  std::optional<Moment> trip;
  float farthest = 0;
  for (u32 i = 0; i < track.size(); ++i)
  {
    if (!track[i])
      continue;
    const FighterState& state = *track[i];
    const bool is_ko = std::ranges::any_of(
        kos, [i](const KO& ko) { return i >= ko.frame && i < ko.frame + RESPAWN_TIME; });
    if (is_ko)
    {
      trip.reset();
      continue;
    }
    if (IsSafe(state.action))
    {
      if (trip && farthest >= CLOSE_CALL_DISTANCE)
      {
        trip->last_frame = i;
        trip->damage = state.damage;
        trip->score = std::min(15 + (farthest - CLOSE_CALL_DISTANCE) * 0.4f, 45.0f) +
                      std::min(state.damage, 150.0f) * 0.1f;
        moments.push_back(*trip);
      }
      trip.reset();
      continue;
    }
    const float left = bounds.left - state.x;
    const float right = state.x - bounds.right;
    const float below = bounds.bottom - state.y;
    // Falling is worse than flying to the side.
    const float distance = std::max({left, right, below * 1.5f});
    if (distance <= 0)
      continue;
    if (!trip)
    {
      trip.emplace();
      trip->kind = MomentKind::CloseCall;
      trip->player = player;
      trip->first_frame = i;
      farthest = 0;
    }
    if (distance > farthest)
    {
      farthest = distance;
      trip->frame = i;
      trip->side = below * 1.5f >= std::max(left, right) ? Side::Bottom :
                   left > right                          ? Side::Left :
                                                           Side::Right;
    }
  }
  return moments;
}

// The most that a player was behind the other one before this frame. A stock counts for 100%.
float GetDeficit(const Track& track, const Track& other, u32 end)
{
  float deficit = 0;
  for (u32 i = 0; i < end; ++i)
  {
    if (!track[i] || !other[i])
      continue;
    const auto get_health = [](const FighterState& state) {
      return state.stocks * 100.0f - std::min(state.damage, 100.0f);
    };
    deficit = std::max(deficit, get_health(*other[i]) - get_health(*track[i]));
  }
  return deficit;
}
}  // namespace

int Moment::GetStars() const
{
  return std::clamp(1 + static_cast<int>(score / 20), 1, 5);
}

std::vector<Moment> FindMoments(const Replay& replay)
{
  if (replay.frames.empty())
    return {};

  std::vector<std::pair<u8, Track>> tracks;
  for (u32 i = 0; i < replay.frames.size(); ++i)
  {
    for (const FighterState& state : replay.frames[i].after)
    {
      if (state.is_follower)
        continue;
      auto it = std::ranges::find(tracks, state.player, &std::pair<u8, Track>::first);
      if (it == tracks.end())
        it = tracks.insert(tracks.end(), {state.player, Track(replay.frames.size())});
      it->second[i] = state;
    }
  }
  const Bounds bounds = FindBounds(tracks);

  std::vector<Moment> moments;
  for (const auto& [player, track] : tracks)
  {
    // The only other player, if there's just one.
    const auto* const other =
        tracks.size() == 2 ? &tracks[tracks[0].first == player ? 1 : 0] : nullptr;

    const std::vector<KO> kos = FindKOs(track, bounds);
    std::vector<Combo> combos = FindCombos(track);

    for (const KO& ko : kos)
    {
      Moment moment;
      moment.player = player;
      moment.frame = ko.frame;
      moment.first_frame = ko.frame;
      moment.last_frame = ko.frame;
      moment.damage = ko.damage;
      moment.side = ko.side;
      moment.is_last_stock = ko.is_last_stock;

      const auto combo = std::ranges::find_if(combos, [&ko](const Combo& c) {
        return c.last_frame <= ko.frame && ko.frame - c.last_frame <= KO_HIT_TIME;
      });
      auto last_combo = combo;
      for (auto it = combo; it != combos.end() && it->last_frame <= ko.frame; ++it)
        last_combo = it;

      if (last_combo == combos.end())
      {
        moment.kind = MomentKind::SelfDestruct;
        moment.score = ko.is_last_stock ? 45 : 25;
        moments.push_back(moment);
        continue;
      }

      moment.first_frame = last_combo->first_frame;
      moment.combo_hits = last_combo->hits;
      moment.combo_damage = last_combo->damage;
      moment.score = 40 + std::min(last_combo->damage * 0.5f, 30.0f);
      // Early KOs are more surprising than ones at high damage.
      moment.score += std::max(0.0f, 100 - ko.damage) * 0.2f;
      if (ko.is_last_stock)
        moment.score += 20;

      if (other)
      {
        moment.other_player = other->first;
        const auto& state = other->second[last_combo->last_frame];
        const float deficit = ko.is_last_stock ? GetDeficit(other->second, track, ko.frame) : 0.0f;
        if (state && state->damage >= CLUTCH_DAMAGE)
        {
          moment.kind = MomentKind::Clutch;
          moment.other_damage = state->damage;
          moment.score += 15;
        }
        if (deficit >= MIN_COMEBACK)
        {
          moment.kind = MomentKind::Comeback;
          moment.score += 15 + std::min((deficit - MIN_COMEBACK) * 0.1f, 15.0f);
        }
      }
      moments.push_back(moment);
      // It's part of the KO now.
      combos.erase(last_combo);
    }

    for (const Combo& combo : combos)
    {
      if (combo.hits < 2 || combo.damage < MIN_COMBO_DAMAGE)
        continue;
      Moment moment;
      moment.kind = MomentKind::Combo;
      moment.player = player;
      if (other)
        moment.other_player = other->first;
      moment.first_frame = combo.first_frame;
      moment.last_frame = combo.last_frame;
      moment.frame = combo.last_frame;
      moment.damage = combo.end_damage;
      moment.combo_hits = combo.hits;
      moment.combo_damage = combo.damage;
      moment.score = std::min(combo.damage * 0.9f, 75.0f);
      moments.push_back(moment);
    }

    std::ranges::move(FindCloseCalls(player, track, kos, bounds), std::back_inserter(moments));
  }

  std::ranges::stable_sort(moments, {}, &Moment::frame);

  // Two KOs at once are one moment.
  const auto is_ko = [](const Moment& moment) {
    return moment.kind != MomentKind::Combo && moment.kind != MomentKind::CloseCall &&
           moment.kind != MomentKind::DoubleKO;
  };
  for (size_t i = 0; i < moments.size(); ++i)
  {
    if (!is_ko(moments[i]))
      continue;
    for (size_t j = i + 1;
         j < moments.size() && moments[j].frame - moments[i].frame <= DOUBLE_KO_TIME; ++j)
    {
      if (!is_ko(moments[j]) || moments[j].player == moments[i].player)
        continue;
      Moment& first = moments[i];
      const Moment& second = moments[j];
      first.kind = MomentKind::DoubleKO;
      first.other_player = second.player;
      first.other_damage = second.damage;
      first.first_frame = std::min(first.first_frame, second.first_frame);
      first.last_frame = second.last_frame;
      first.is_last_stock |= second.is_last_stock;
      first.score = std::max(first.score, second.score) + 20;
      moments.erase(moments.begin() + j);
      break;
    }
  }

  const u32 last_frame = static_cast<u32>(replay.frames.size()) - 1;
  for (Moment& moment : moments)
  {
    moment.first_frame -= std::min(moment.first_frame, LEAD_IN);
    moment.last_frame = std::min(moment.last_frame + LEAD_OUT, last_frame);
  }
  return moments;
}
}  // namespace MinusReplay
