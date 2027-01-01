// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "Core/MinusReplay/ReplayMoments.h"

#include <algorithm>
#include <array>
#include <span>
#include <utility>

#include "Core/MinusReplay/ReplayChains.h"
#include "Core/MinusReplay/ReplayFile.h"

namespace MinusReplay
{
namespace
{
constexpr u32 FRAMES_PER_SECOND = 60;

// What to show around a moment.
constexpr u32 LEAD_IN = 2 * FRAMES_PER_SECOND;
constexpr u32 LEAD_OUT = 2 * FRAMES_PER_SECOND;

// A KO is because of the last hit if that's not longer ago than this. Getting back takes a while.
constexpr u32 KO_HIT_TIME = 5 * FRAMES_PER_SECOND;
constexpr u32 DOUBLE_KO_TIME = 1 * FRAMES_PER_SECOND;
// A stock can't be lost twice within this time. It's used up some time after the KO itself.
constexpr u32 RESPAWN_TIME = 3 * FRAMES_PER_SECOND;

constexpr float MIN_COMBO_DAMAGE = 25;
constexpr float WOMBO_COMBO_DAMAGE = 75;
constexpr float CLUTCH_DAMAGE = 120;
// How far behind the winner has to have been. A stock counts for 100%.
constexpr float MIN_COMEBACK = 150;
// How far from where the players stood during the match.
constexpr float CLOSE_CALL_DISTANCE = 60;

// Standing, walking, dashing, running, and so on.
constexpr u16 ACTION_LAST_STANDING = 0x09;
constexpr u16 ACTION_FIRST_LEDGE = 0x73;
constexpr u16 ACTION_LAST_LEDGE = 0x75;

bool IsSafe(u16 action)
{
  return action <= ACTION_LAST_STANDING ||
         (action >= ACTION_FIRST_LEDGE && action <= ACTION_LAST_LEDGE);
}

// Indices of the first and last hit.
struct Combo
{
  size_t first = 0;
  size_t last = 0;
};

struct KO
{
  u32 frame = 0;
  float damage = 0;
  Side side = Side::Unknown;
  bool is_last_stock = false;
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

// Marks the last hit before each KO of a player.
void AssignKOs(std::vector<MoveHit>* hits, const std::vector<std::vector<KO>>& all_kos,
               size_t player)
{
  const std::vector<KO>& kos = all_kos[player];
  for (size_t i = 0; i < hits->size(); ++i)
  {
    MoveHit& hit = (*hits)[i];
    for (const KO& ko : kos)
    {
      const bool is_last = i + 1 == hits->size() || (*hits)[i + 1].first_frame > ko.frame;
      if (!is_last || hit.last_frame > ko.frame || ko.frame - hit.last_frame > KO_HIT_TIME)
        continue;
      hit.is_ko = true;
      hit.ko_side = ko.side;
      hit.is_double_ko =
          hit.attacker && std::ranges::any_of(all_kos[*hit.attacker], [&ko](const KO& other) {
            return std::max(ko.frame, other.frame) - std::min(ko.frame, other.frame) <=
                   DOUBLE_KO_TIME;
          });
      break;
    }
  }
}

// Hits in a row without a chance to act in between, as indices.
std::vector<Combo> FindCombos(std::span<const MoveHit> hits)
{
  std::vector<Combo> combos;
  for (size_t i = 0; i < hits.size(); ++i)
  {
    if (combos.empty() || hits[i].link != MoveHit::Link::Combo)
      combos.push_back({i, i});
    combos.back().last = i;
  }
  return combos;
}

// Includes everything that's in between.
void SetCombo(Moment* moment, std::span<const MoveHit> hits)
{
  moment->first_frame = hits.front().first_frame;
  moment->combo_hits = 0;
  moment->combo_damage = 0;
  for (const MoveHit& hit : hits)
  {
    moment->combo_hits += hit.count;
    moment->combo_damage += hit.damage;
  }
}

// A chain and who did it. The indices are for all hits that the opponent took.
struct AttackerChain : ChainMatch
{
  size_t attacker = 0;
};

// last is the last hit of the moment, which can be after the chain.
void SetChain(Moment* moment, const AttackerChain& match, std::span<const MoveHit> hits,
              size_t last)
{
  const std::span<const MoveHit> chain = hits.subspan(match.first, match.last - match.first + 1);
  moment->chain = match.chain->name;
  moment->chain_moves = GetMovesText(
      GetHitsBy(hits.subspan(match.first, last - match.first + 1), match.attacker).first);
  moment->score += match.chain->character != FamousChain::ANY_FIGHTER ? 15 : 10;
  if (match.chain->condition == FamousChain::Condition::FromZero)
    moment->score += 10;
  moment->score += std::min((match.length - 1) * 2.0f, 10.0f);
  moment->score += std::max(0.0f, 50 - chain.front().damage_before) * 0.1f;
  if (chain.back().is_off_stage)
    moment->score += 5;
}

// Who someone plays, as in the match settings. Some fighters can turn into another one.
u8 GetCharacter(const std::vector<PlayerInfo>& players, const FighterState& state)
{
  // The game has other numbers for fighters than for characters.
  switch (state.fighter_kind)
  {
  case 0x03:
    return 0x03;  // Samus
  case 0x18:
    return 0x04;  // Zero Suit Samus
  case 0x0D:
    return 0x0E;  // Zelda
  case 0x0E:
    return 0x0F;  // Sheik
  default:
    break;
  }
  const auto it = std::ranges::find(players, state.player, &PlayerInfo::index);
  return it != players.end() ? it->character : FamousChain::ANY_FIGHTER;
}

// Without teams, everyone has a different team number.
bool IsSameTeam(const std::vector<PlayerInfo>& players, u8 a, u8 b)
{
  const auto it_a = std::ranges::find(players, a, &PlayerInfo::index);
  const auto it_b = std::ranges::find(players, b, &PlayerInfo::index);
  return it_a != players.end() && it_b != players.end() && it_a->team == it_b->team &&
         // There has to be someone to fight against.
         std::ranges::count(players, it_a->team, &PlayerInfo::team) < std::ssize(players);
}

bool HasOpposingTeam(const std::vector<PlayerInfo>& players, u8 player)
{
  const auto it = std::ranges::find(players, player, &PlayerInfo::index);
  return it != players.end() && std::ranges::any_of(players, [&](const PlayerInfo& other) {
           return other.team != it->team &&
                  std::ranges::count(players, other.team, &PlayerInfo::team) > 1;
         });
}

// The stage's edges aren't in the replay, but the places where people stood come close.
Bounds FindBounds(std::span<const PlayerTracks> tracks)
{
  Bounds bounds;
  for (const PlayerTracks& player : tracks)
  {
    for (const auto& state : player.track)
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

// Who did all of the hits, apart from those by nobody. Empty if it was several players.
std::optional<size_t> GetOnlyAttacker(std::span<const MoveHit> hits)
{
  std::optional<size_t> attacker;
  for (const MoveHit& hit : hits)
  {
    if (!hit.attacker)
      continue;
    if (attacker && attacker != hit.attacker)
      return std::nullopt;
    attacker = hit.attacker;
  }
  return attacker;
}

// If this was the last stock of everyone who wasn't on the winner's side: the most that the winners
// were behind the player before that. A stock counts for 100%.
float GetComeback(const std::vector<PlayerInfo>& infos, std::span<const PlayerTracks> tracks,
                  size_t winner, size_t loser, u32 end)
{
  enum class Group
  {
    Winners,
    Losers,
    Out,
  };
  std::vector<Group> groups;
  for (size_t i = 0; i < tracks.size(); ++i)
  {
    if (i == winner || IsSameTeam(infos, tracks[i].player, tracks[winner].player))
      groups.push_back(Group::Winners);
    else if (i == loser || IsSameTeam(infos, tracks[i].player, tracks[loser].player))
      groups.push_back(Group::Losers);
    else
      groups.push_back(Group::Out);
    const auto& state = tracks[i].track[end];
    if (i != loser && groups.back() != Group::Winners && state && state->stocks != 0)
      return 0;
  }
  if (groups[loser] != Group::Losers)
    return 0;

  float deficit = 0;
  for (u32 i = 0; i < end; ++i)
  {
    if (!tracks[winner].track[i] || !tracks[loser].track[i])
      continue;
    std::array<float, 2> health{};
    for (size_t j = 0; j < tracks.size(); ++j)
    {
      const auto& state = tracks[j].track[i];
      if (state && state->stocks != 0 && groups[j] != Group::Out)
      {
        health[groups[j] == Group::Winners ? 0 : 1] +=
            state->stocks * 100.0f - std::min(state->damage, 100.0f);
      }
    }
    deficit = std::max(deficit, health[1] - health[0]);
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

  std::vector<PlayerTracks> tracks;
  for (u32 i = 0; i < replay.frames.size(); ++i)
  {
    for (const FighterState& state : replay.frames[i].after)
    {
      auto it = std::ranges::find(tracks, state.player, &PlayerTracks::player);
      if (it == tracks.end())
        it = tracks.insert(tracks.end(), {state.player, Track(replay.frames.size()), {}});
      if (state.is_follower && it->follower.empty())
        it->follower.resize(replay.frames.size());
      (state.is_follower ? it->follower : it->track)[i] = state;
    }
  }
  const Bounds bounds = FindBounds(tracks);

  std::vector<Moment> moments;
  std::vector<std::vector<KO>> all_kos;
  for (const PlayerTracks& player : tracks)
    all_kos.push_back(FindKOs(player.track, bounds));
  const std::vector<PlayerInfo> players = replay.start.GetPlayers();

  for (size_t index = 0; index < tracks.size(); ++index)
  {
    const u8 player = tracks[index].player;
    const Track& track = tracks[index].track;

    const std::vector<KO>& kos = all_kos[index];
    std::vector<MoveHit> all_hits = FindHits(replay, tracks, index, bounds);
    AssignKOs(&all_hits, all_kos, index);
    const std::span<const MoveHit> hits = all_hits;
    std::vector<Combo> combos = FindCombos(hits);

    std::vector<AttackerChain> chains;
    for (size_t attacker = 0; attacker < tracks.size(); ++attacker)
    {
      if (IsSameTeam(players, tracks[attacker].player, player))
        continue;
      const Track& attacker_track = tracks[attacker].track;
      const auto hits_by_attacker = GetHitsBy(hits, attacker);
      // Fighters can change during a match, but hardly ever during a chain.
      std::vector<u8> characters;
      const auto get_character = [&](const ChainMatch& match) {
        const auto& state = attacker_track[hits_by_attacker.first[match.first].first_frame];
        return state ? GetCharacter(players, *state) : FamousChain::ANY_FIGHTER;
      };
      for (const MoveHit& hit : hits_by_attacker.first)
      {
        const auto& state = attacker_track[hit.first_frame];
        const u8 character = state ? GetCharacter(players, *state) : FamousChain::ANY_FIGHTER;
        if (std::ranges::find(characters, character) == characters.end())
          characters.push_back(character);
      }
      for (const u8 character : characters)
      {
        for (const ChainMatch& match : FindChains(hits_by_attacker.first, character))
        {
          if (get_character(match) != character)
            continue;
          AttackerChain& chain = chains.emplace_back(AttackerChain{match, attacker});
          chain.first = hits_by_attacker.second[match.first];
          chain.last = hits_by_attacker.second[match.last];
        }
      }
    }
    std::ranges::stable_sort(
        chains, [](const ChainMatch& a, const ChainMatch& b) { return a.IsBetterThan(b); });

    // Whatever is part of a moment can't be part of another one.
    const auto use_hits = [&](size_t first, size_t last) {
      std::erase_if(combos, [&](const Combo& c) { return c.last >= first && c.first <= last; });
      std::erase_if(chains,
                    [&](const ChainMatch& c) { return c.last >= first && c.first <= last; });
    };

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

      // The one that ends last. None of those that are left belong to an earlier KO.
      const auto combo = std::ranges::find_if(combos.rbegin(), combos.rend(), [&](const Combo& c) {
        return hits[c.first].first_frame <= ko.frame;
      });
      if (combo == combos.rend() || !hits[combo->last].is_ko ||
          ko.frame - hits[combo->last].last_frame > KO_HIT_TIME)
      {
        moment.kind = MomentKind::SelfDestruct;
        moment.score = ko.is_last_stock ? 45 : 25;
        moments.push_back(moment);
        continue;
      }

      // The chain can start before the combo, and doesn't have to go on until the KO.
      const Combo ko_combo = *combo;
      // If the stage did the rest, it's still the fault of whoever hit last.
      std::optional<size_t> attacker;
      for (size_t i = ko_combo.first; i <= ko_combo.last; ++i)
      {
        if (hits[i].attacker)
          attacker = hits[i].attacker;
      }
      const auto chain = std::ranges::find_if(chains, [&](const AttackerChain& c) {
        return c.attacker == attacker && c.last >= ko_combo.first && c.last <= ko_combo.last;
      });
      const size_t first =
          chain != chains.end() ? std::min(chain->first, ko_combo.first) : ko_combo.first;
      SetCombo(&moment, hits.subspan(first, ko_combo.last - first + 1));
      moment.score = 40 + std::min(moment.combo_damage * 0.5f, 30.0f);
      // Early KOs are more surprising than ones at high damage.
      moment.score += std::max(0.0f, 100 - ko.damage) * 0.2f;
      if (ko.is_last_stock)
        moment.score += 20;
      if (chain != chains.end())
        SetChain(&moment, *chain, hits, ko_combo.last);

      if (attacker)
      {
        moment.other_player = tracks[*attacker].player;
        const auto& state = tracks[*attacker].track[hits[ko_combo.last].last_frame];
        const float deficit =
            ko.is_last_stock ? GetComeback(players, tracks, *attacker, index, ko.frame) : 0.0f;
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
      // If the replay says who it was, it takes teamwork.
      const bool is_solo =
          attacker && GetOnlyAttacker(hits.subspan(first, ko_combo.last - first + 1)).has_value();
      if (HasOpposingTeam(players, player) && moment.combo_damage >= WOMBO_COMBO_DAMAGE && !is_solo)
      {
        moment.chain = "Wombo Combo";
        moment.score += 25;
      }
      moments.push_back(moment);
      // They're part of the KO now.
      use_hits(first, ko_combo.last);
    }

    const auto add_combo = [&](const Combo& combo, const AttackerChain* chain) {
      const std::span<const MoveHit> combo_hits =
          hits.subspan(combo.first, combo.last - combo.first + 1);
      Moment moment;
      moment.kind = MomentKind::Combo;
      moment.player = player;
      const auto attacker = chain ? std::optional{chain->attacker} : GetOnlyAttacker(combo_hits);
      if (attacker)
        moment.other_player = tracks[*attacker].player;
      SetCombo(&moment, combo_hits);
      const MoveHit& last_hit = hits[combo.last];
      moment.last_frame = last_hit.last_frame;
      moment.frame = last_hit.last_frame;
      moment.damage = track[last_hit.last_frame]->damage;
      moment.score = std::min(moment.combo_damage * 0.9f, 75.0f);
      if (chain)
        SetChain(&moment, *chain, hits, combo.last);
      else if (moment.combo_hits < 2 || moment.combo_damage < MIN_COMBO_DAMAGE)
        return;
      moments.push_back(moment);
    };
    while (!chains.empty())
    {
      const AttackerChain chain = chains.front();
      // With everything else in the same combos.
      Combo combo{chain.first, chain.last};
      for (const Combo& c : combos)
      {
        if (c.last < chain.first || c.first > chain.last)
          continue;
        combo.first = std::min(combo.first, c.first);
        combo.last = std::max(combo.last, c.last);
      }
      add_combo(combo, &chain);
      use_hits(combo.first, combo.last);
    }
    for (const Combo& combo : combos)
      add_combo(combo, nullptr);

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
      if (first.chain.empty())
      {
        first.chain = second.chain;
        first.chain_moves = second.chain_moves;
      }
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
