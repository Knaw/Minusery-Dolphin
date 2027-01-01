// Copyright 2027 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Common/CommonTypes.h"
#include "Core/MinusReplay/ReplayFile.h"
#include "Core/MinusReplay/ReplayMoments.h"

// Reads which moves hit a player, and finds famous combos in them. Only for ReplayMoments.
namespace MinusReplay
{
// The game's numbers for what a fighter is doing.
constexpr u16 ACTION_KO = 0xBD;
constexpr u16 ACTION_RESPAWN = 0xBE;

// One fighter's states on every frame.
using Track = std::vector<std::optional<FighterState>>;

struct PlayerTracks
{
  u8 player = 0;
  Track track;
  // The player's second fighter, for instance the other Ice Climber. Only as an attacker.
  Track follower;
};

// Where people stood during the match.
struct Bounds
{
  float left = std::numeric_limits<float>::max();
  float right = std::numeric_limits<float>::lowest();
  float bottom = std::numeric_limits<float>::max();
  float top = std::numeric_limits<float>::lowest();
};

// One or more of these bits. Replays from before version 1.3.0 don't say which aerial or throw
// someone used. If the controller doesn't tell either, all of those that are possible are set.
enum Move : u32
{
  Jab = 1 << 0,
  DashAttack = 1 << 1,
  ForwardTilt = 1 << 2,
  UpTilt = 1 << 3,
  DownTilt = 1 << 4,
  ForwardSmash = 1 << 5,
  UpSmash = 1 << 6,
  DownSmash = 1 << 7,
  NeutralAir = 1 << 8,
  ForwardAir = 1 << 9,
  BackAir = 1 << 10,
  UpAir = 1 << 11,
  DownAir = 1 << 12,
  ForwardThrow = 1 << 13,
  BackThrow = 1 << 14,
  UpThrow = 1 << 15,
  DownThrow = 1 << 16,
  Footstool = 1 << 17,
  NeutralSpecial = 1 << 18,
  SideSpecial = 1 << 19,
  UpSpecial = 1 << 20,
  DownSpecial = 1 << 21,

  AnyAerial = NeutralAir | ForwardAir | BackAir | UpAir | DownAir,
  AnyThrow = ForwardThrow | BackThrow | UpThrow | DownThrow,
  AnyMove = (1 << 22) - 1,
};

// A move that hit someone, once or several times.
struct MoveHit
{
  enum class Link : u8
  {
    // The first one in a while.
    None,
    // The player could do something since the last hit, but not for long.
    Read,
    // The player couldn't do anything since the last hit.
    Combo,
  };

  Link link = Link::None;
  // Who did it, as an index in the list of players. Empty if nobody did, for instance because it
  // was the stage, or if the replay doesn't say.
  std::optional<size_t> attacker;
  u32 first_frame = 0;
  u32 last_frame = 0;
  u32 moves = AnyMove;
  // Pummels are part of a combo, but not of a chain.
  bool is_pummel = false;
  // How often the damage went up.
  u32 count = 0;
  float damage = 0;
  float damage_before = 0;
  // What the player was doing just before it.
  bool was_lying = false;
  // The player was on the ground after a fall at some point since the last hit.
  bool was_grounded = false;
  bool is_off_stage = false;
  // The KO that this was the last hit of.
  bool is_ko = false;
  Side ko_side = Side::Unknown;
  // The attacker was KO'd at about the same time.
  bool is_double_ko = false;
};

// The moves that hit one of the players, from an index in the list.
std::vector<MoveHit> FindHits(const Replay& replay, std::span<const PlayerTracks> players,
                              size_t victim, const Bounds& bounds);

// Only what one attacker did, and the indices of these hits.
std::pair<std::vector<MoveHit>, std::vector<size_t>> GetHitsBy(std::span<const MoveHit> hits,
                                                               size_t attacker);

struct FamousChain
{
  enum class Condition : u8
  {
    None,
    // The opponent had less than 10% before the first hit.
    FromZero,
    // The opponent was past the edge of the stage at the last hit.
    OffStage,
    // The same, and had less than 60% before it.
    EarlyOffStage,
    // The opponent was on the ground, teching or rolling before every "~".
    Grounded,
    // The opponent was lying on the ground at the first hit.
    Lying,
    // The attacker is KO'd too.
    BothFall,
  };

  static constexpr u8 ANY_FIGHTER = 0xFF;

  std::string_view name;
  // As in the match settings.
  u8 character = ANY_FIGHTER;
  // Tools/moment-events.md explains how to read this.
  std::string_view moves;
  Condition condition = Condition::None;
};

// Combos that are famous from competitive Smash. Tools/moment-events.md says where each one comes
// from. The one for matches with teams isn't here, because it isn't about moves.
std::span<const FamousChain> GetFamousChains();

struct ChainMatch
{
  const FamousChain* chain = nullptr;
  // Indices of hits.
  size_t first = 0;
  size_t last = 0;
  // How many hits belong to the chain. Others can be in between.
  u32 length = 0;

  // Whether this is the better name if both fit.
  bool IsBetterThan(const ChainMatch& other) const;
};

// Every chain at every hit that it can start with. character is who attacks, and hits are only the
// attacker's.
std::vector<ChainMatch> FindChains(std::span<const MoveHit> hits, u8 character);

// For instance "fair > dair ~ up B".
std::string GetMovesText(std::span<const MoveHit> hits);
}  // namespace MinusReplay
