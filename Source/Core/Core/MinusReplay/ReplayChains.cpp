// Copyright 2027 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "Core/MinusReplay/ReplayChains.h"

#include <algorithm>
#include <cmath>
#include <tuple>
#include <utility>

#include "Common/Assert.h"
#include "Common/StringUtil.h"

namespace MinusReplay
{
namespace
{
constexpr u32 FRAMES_PER_SECOND = 60;

// A hit belongs to the same combo if the player couldn't act since the last one, give or take this.
constexpr u32 COMBO_LENIENCY = 6;
// For a "~", it has to come within this time after that.
constexpr u32 READ_TIME = 1 * FRAMES_PER_SECOND;
// Projectiles can hit some time after the move.
constexpr u32 MAX_MOVE_AGE = 90;
// How long before an aerial or throw starts its input can be, because of the input buffer.
constexpr u32 MAX_BUFFER = 10;
// In the game's units. A full tilt is about 100.
constexpr int AIM_THRESHOLD = 32;
// The attack button, or the C-stick. The game turns the latter into this and the normal stick.
constexpr u16 BUTTON_ATTACK = 0x0001;

// What a fighter is doing. Seen in real matches, except for the footstools, which are from
// https://smashboards.com/threads/more-complete-action-id-list.239768/.
constexpr u16 ACTION_JAB = 0x24;
constexpr u16 ACTION_RAPID_JAB = 0x25;
constexpr u16 ACTION_DASH_ATTACK = 0x26;
constexpr u16 ACTION_FORWARD_TILT = 0x27;
constexpr u16 ACTION_UP_TILT = 0x28;
constexpr u16 ACTION_DOWN_TILT = 0x29;
// From here on, smash attacks have one number each for starting, charging and attacking.
constexpr u16 ACTION_FORWARD_SMASH = 0x2A;
constexpr u16 ACTION_DOWN_SMASH = 0x2D;
constexpr u16 ACTION_UP_SMASH = 0x30;
constexpr u16 ACTION_AERIAL = 0x33;
constexpr u16 ACTION_FIRST_GRAB = 0x34;
constexpr u16 ACTION_THROW = 0x3C;
// From being grabbed to tumbling after a hit. The player can't attack in any of these.
constexpr u16 ACTION_FIRST_HELPLESS = 0x3D;
constexpr u16 ACTION_LAST_HELPLESS = 0x49;
// Having someone jump off one's head, on the ground or in the air.
constexpr u16 ACTION_FIRST_FOOTSTOOLED = 0x6E;
constexpr u16 ACTION_LAST_FOOTSTOOLED = 0x71;
// Held by Ganondorf's Flame Choke. The damage only comes at the end, or never if both fall.
constexpr u16 ACTION_CHOKED = 0xEA;
constexpr u16 ACTION_NEUTRAL_SPECIAL = 0x112;
constexpr u16 ACTION_SIDE_SPECIAL = 0x113;
constexpr u16 ACTION_UP_SPECIAL = 0x114;
constexpr u16 ACTION_DOWN_SPECIAL = 0x115;
// Mostly later parts of specials. Every fighter has different ones.
constexpr u16 ACTION_FIRST_OWN = 0x116;

bool IsFootstooled(u16 action)
{
  return action >= ACTION_FIRST_FOOTSTOOLED && action <= ACTION_LAST_FOOTSTOOLED;
}

bool IsHelpless(u16 action)
{
  return (action >= ACTION_FIRST_HELPLESS && action <= ACTION_LAST_HELPLESS) ||
         IsFootstooled(action) || action == ACTION_CHOKED;
}

bool IsLying(u16 action)
{
  return action == 0x4A || action == 0x4D || action == 0x4F || action == 0x54 || action == 0x55;
}

// Lying, getting up, rolling away, or teching.
bool IsGrounded(u16 action)
{
  return action == 0x4A || (action >= 0x4D && action <= 0x55) || action == 0x60 || action == 0x61;
}

// Which way the player aimed the aerial or throw that starts on this frame. {0, 0} for neither.
std::optional<std::pair<int, int>> GetAim(const Replay& replay, u32 frame, u8 player, bool is_throw)
{
  if (player >= PORT_COUNT || ((replay.frames[frame].port_mask >> player) & 1) == 0)
    return std::nullopt;

  const auto get_input = [&](u32 age) { return replay.frames[frame - age].inputs[player]; };
  const auto get_stick = [&](u32 age) -> std::pair<int, int> {
    const GameInput input = get_input(age);
    if (std::max(std::abs(input.stick_x), std::abs(input.stick_y)) < AIM_THRESHOLD)
      return {0, 0};
    return {input.stick_x, input.stick_y};
  };

  for (u32 age = 0; age < std::min(MAX_BUFFER, frame); ++age)
  {
    const auto stick = get_stick(age);
    if (is_throw)
    {
      if (stick != std::pair{0, 0})
        return stick;
      continue;
    }
    if ((get_input(age).buttons & BUTTON_ATTACK) != 0 &&
        (get_input(age + 1).buttons & BUTTON_ATTACK) == 0)
    {
      return stick;
    }
  }
  // Without a direction, there's no telling if this was a neutral air.
  const auto stick = get_stick(0);
  return stick != std::pair{0, 0} ? std::optional{stick} : std::nullopt;
}

u32 GetAimedMove(const Replay& replay, u32 frame, const FighterState& state, bool is_throw)
{
  const auto aim = GetAim(replay, frame, state.player, is_throw);
  if (!aim)
    return is_throw ? AnyThrow : AnyAerial;
  const auto [x, y] = *aim;
  if (x == 0 && y == 0)
    return NeutralAir;
  if (std::abs(y) >= std::abs(x))
  {
    if (is_throw)
      return y > 0 ? UpThrow : DownThrow;
    return y > 0 ? UpAir : DownAir;
  }
  const bool is_forward = x * state.facing > 0;
  if (is_throw)
    return is_forward ? ForwardThrow : BackThrow;
  return is_forward ? ForwardAir : BackAir;
}

// The last move that a player used.
class MoveReader
{
public:
  struct Use
  {
    u32 moves = AnyMove;
    bool is_pummel = false;
    u32 first_frame = 0;
    u32 last_frame = 0;
  };

  void Update(const Replay& replay, u32 frame, const FighterState& state)
  {
    const u16 action = state.action;
    const u16 previous = std::exchange(m_action, action);
    if (action != previous)
    {
      const std::optional<Use> use = GetUse(replay, frame, state, previous);
      m_is_using = use.has_value();
      // Later parts of the same move have the same start.
      if (use && use->first_frame == frame)
        m_use = use;
    }
    if (m_is_using && m_use)
      m_use->last_frame = frame;
  }

  // The move that hits on this frame.
  std::optional<Use> Get(u32 frame) const
  {
    return m_use && frame - m_use->last_frame <= MAX_MOVE_AGE ? m_use : std::nullopt;
  }

private:
  std::optional<Use> GetUse(const Replay& replay, u32 frame, const FighterState& state,
                            u16 previous) const
  {
    const auto start = [frame](u32 moves) { return Use{moves, false, frame, frame}; };
    // For moves with several actions.
    const auto start_unless_after = [&](u32 moves, u16 first, u16 last) {
      const bool is_same = m_use && previous >= first && previous <= last;
      return is_same ? *m_use : start(moves);
    };

    const u16 action = state.action;
    switch (action)
    {
    case ACTION_JAB:
    case ACTION_RAPID_JAB:
      return start_unless_after(Jab, ACTION_JAB, ACTION_RAPID_JAB);
    case ACTION_DASH_ATTACK:
      return start(DashAttack);
    case ACTION_FORWARD_TILT:
      return start(ForwardTilt);
    case ACTION_UP_TILT:
      return start(UpTilt);
    case ACTION_DOWN_TILT:
      return start(DownTilt);
    case ACTION_AERIAL:
      return start(GetAimedMove(replay, frame, state, false));
    case ACTION_THROW:
      return start(GetAimedMove(replay, frame, state, true));
    case ACTION_NEUTRAL_SPECIAL:
      return start(NeutralSpecial);
    case ACTION_SIDE_SPECIAL:
      return start(SideSpecial);
    case ACTION_UP_SPECIAL:
      return start(UpSpecial);
    case ACTION_DOWN_SPECIAL:
      return start(DownSpecial);
    default:
      break;
    }
    if (action >= ACTION_FORWARD_SMASH && action < ACTION_DOWN_SMASH)
      return start_unless_after(ForwardSmash, ACTION_FORWARD_SMASH, action - 1);
    if (action >= ACTION_DOWN_SMASH && action < ACTION_UP_SMASH)
      return start_unless_after(DownSmash, ACTION_DOWN_SMASH, action - 1);
    if (action >= ACTION_UP_SMASH && action < ACTION_AERIAL)
      return start_unless_after(UpSmash, ACTION_UP_SMASH, action - 1);
    if (action >= ACTION_FIRST_GRAB && action < ACTION_THROW)
    {
      Use use = start_unless_after(AnyMove, ACTION_FIRST_GRAB, ACTION_THROW - 1);
      use.is_pummel = true;
      return use;
    }
    if (action >= ACTION_FIRST_OWN)
      return start_unless_after(AnyMove, ACTION_NEUTRAL_SPECIAL, 0xFFFF);
    return std::nullopt;
  }

  u16 m_action = 0;
  bool m_is_using = false;
  std::optional<Use> m_use;
};

using Condition = FamousChain::Condition;
constexpr u8 ANY = FamousChain::ANY_FIGHTER;
constexpr u8 MARIO = 0x00;
constexpr u8 DONKEY_KONG = 0x01;
constexpr u8 ZERO_SUIT_SAMUS = 0x04;
constexpr u8 KIRBY = 0x06;
constexpr u8 FOX = 0x07;
constexpr u8 PIKACHU = 0x08;
constexpr u8 LUIGI = 0x09;
constexpr u8 CAPTAIN_FALCON = 0x0A;
constexpr u8 NESS = 0x0B;
constexpr u8 BOWSER = 0x0C;
constexpr u8 SHEIK = 0x0F;
constexpr u8 MARTH = 0x13;
constexpr u8 GAME_AND_WATCH = 0x14;
constexpr u8 FALCO = 0x15;
constexpr u8 GANONDORF = 0x16;
constexpr u8 WARIO = 0x17;
constexpr u8 META_KNIGHT = 0x18;
constexpr u8 DIDDY_KONG = 0x1C;
constexpr u8 ROB = 0x26;
constexpr u8 JIGGLYPUFF = 0x27;
constexpr u8 SNAKE = 0x2A;

// The same as in Tools/moment-events.md.
constexpr FamousChain FAMOUS_CHAINS[] = {
    {"Zero to death", ANY, "any x3+ > KO", Condition::FromZero},
    {"Chain grab", ANY, "throw x3+"},
    {"Ladder", ANY, "uair x2+ > uair / up B / B > KO top"},
    {"Wall of Pain", ANY, "bair / fair x3+ > KO side", Condition::OffStage},
    {"Spike finish", ANY, "aerial > dair > KO bottom"},
    {"Kill throw combo", ANY, "throw > any > KO"},
    {"Tech chase", ANY, "any ~ any ~ any", Condition::Grounded},
    {"Jab lock", ANY, "jab / B / down B x2+ > any", Condition::Lying},
    {"Footstool combo", ANY, "any > footstool > any"},

    {"Stairway to Heaven", CAPTAIN_FALCON, "uair x2+ > up B > KO top"},
    {"Falcon spike", CAPTAIN_FALCON, "uair > dair > KO bottom"},
    {"Thunderspike", PIKACHU, "usmash / utilt > down B > KO top"},
    {"Greenhouse", PIKACHU, "utilt x2+ > bthrow > bair > usmash > down B > KO"},
    {"Kirby's up tilts", KIRBY, "utilt x3+ > aerial / fsmash / usmash"},
    {"Double jump drills", NESS, "dair x2+ > any"},

    {"Ken Combo", MARTH, "fair x1+ > dair > KO bottom"},
    {"European Ken Combo", MARTH, "fair x1+ > up B > KO"},
    {"Marth's chain grab", MARTH, "uthrow x2+ > any > KO"},
    {"Pillar", FALCO, "dair > down B > dair > down B x0-1"},
    {"Waveshine", FOX, "down B x1+ > usmash / throw"},
    {"Drillshine", FOX, "dair > down B > any"},
    {"Shine spike", FOX, "down B > KO side / KO bottom", Condition::EarlyOffStage},
    {"Up throw, up air", FOX, "uthrow > uair > KO top"},
    {"Space Animal Slayer", JIGGLYPUFF, "uthrow > uair x0-1 > down B > KO"},
    {"Rest combo", JIGGLYPUFF, "aerial / B > down B > KO"},
    {"Sacred Combo", CAPTAIN_FALCON, "fair > B > KO"},
    {"Stomp to Knee", CAPTAIN_FALCON, "dair > fair > KO"},
    {"Sheik's down throw", SHEIK, "dthrow > fair > KO"},

    {"Rufio", META_KNIGHT, "uair x3+ > up B / B"},
    {"Gonzo combo", KIRBY, "fthrow > uair > utilt > bair"},
    {"Falco's chain grab", FALCO, "dthrow x2+ > dash attack / usmash / dair"},
    {"Tilt lock", SHEIK, "ftilt x3+ > any"},
    {"Snake's mind games", SNAKE, "dthrow ~ dthrow / utilt"},
    {"Double stun", ZERO_SUIT_SAMUS, "dsmash x1+ > bair / down B > KO"},
    {"Choke chain", GANONDORF, "side B ~ side B"},
    {"Ganoncide", GANONDORF, "side B > KO bottom", Condition::BothFall},

    {"Hoo-Hah", DIDDY_KONG, "dthrow > uair x1+ > KO"},
    {"Ding-Dong", DONKEY_KONG, "uthrow > uair > KO"},
    {"Koo-pa", BOWSER, "uthrow > uair > KO"},
    {"Beep-Boop", ROB, "dthrow > uair > KO"},
    {"Boost Kick ladder", ZERO_SUIT_SAMUS, "dthrow x0-1 > uair x1+ > up B > KO top"},
    {"Ally Combo", MARIO, "uthrow > dair > fair / uair / up B"},
    {"Mario ladder", MARIO, "utilt / dthrow > uair x2+ > up B > KO top"},
    {"Luigi's zero to death", LUIGI, "dthrow > aerial x2+ > up B > KO"},
    {"Falcon's full course", CAPTAIN_FALCON, "dthrow > nair x1+ > uair > fair"},
    {"Judgement day", GAME_AND_WATCH, "dthrow > side B > KO"},
    {"Waft combo", WARIO, "any > down B > KO"},
};

constexpr std::pair<std::string_view, u32> MOVE_NAMES[] = {
    {"jab", Jab},           {"dash attack", DashAttack},
    {"ftilt", ForwardTilt}, {"utilt", UpTilt},
    {"dtilt", DownTilt},    {"fsmash", ForwardSmash},
    {"usmash", UpSmash},    {"dsmash", DownSmash},
    {"nair", NeutralAir},   {"fair", ForwardAir},
    {"bair", BackAir},      {"uair", UpAir},
    {"dair", DownAir},      {"fthrow", ForwardThrow},
    {"bthrow", BackThrow},  {"uthrow", UpThrow},
    {"dthrow", DownThrow},  {"footstool", Footstool},
    {"B", NeutralSpecial},  {"side B", SideSpecial},
    {"up B", UpSpecial},    {"down B", DownSpecial},
    {"aerial", AnyAerial},  {"throw", AnyThrow},
    {"any", AnyMove},
};

struct Step
{
  // Whether the opponent may have been able to act before this.
  bool is_read = false;
  u32 moves = 0;
  u32 min_count = 1;
  u32 max_count = 1;
};

struct ParsedChain
{
  const FamousChain* chain = nullptr;
  std::vector<Step> steps;
  bool needs_ko = false;
  // Empty if it doesn't matter.
  std::vector<Side> ko_sides;
};

constexpr u32 NO_LIMIT = 99;

ParsedChain Parse(const FamousChain& chain)
{
  ParsedChain result{&chain, {}, false, {}};
  bool is_read = false;
  std::string_view rest = chain.moves;
  while (!rest.empty())
  {
    const size_t end = std::min(rest.find_first_of(">~"), rest.size());
    std::string_view text = StripWhitespace(rest.substr(0, end));
    Step step{.is_read = is_read};
    is_read = end != rest.size() && rest[end] == '~';
    rest.remove_prefix(std::min(end + 1, rest.size()));

    if (text.starts_with("KO"))
    {
      result.needs_ko = true;
      if (text.find("top") != text.npos)
        result.ko_sides.push_back(Side::Top);
      if (text.find("bottom") != text.npos)
        result.ko_sides.push_back(Side::Bottom);
      if (text.find("side") != text.npos)
        result.ko_sides.insert(result.ko_sides.end(), {Side::Left, Side::Right});
      continue;
    }

    // "x2+" or "x0-1".
    const size_t count = text.rfind(" x");
    if (count != text.npos && count + 3 < text.size())
    {
      step.min_count = text[count + 2] - '0';
      step.max_count = text[count + 3] == '+' ? NO_LIMIT : text.back() - '0';
      text = text.substr(0, count);
    }
    for (const std::string& name : SplitString(std::string{text}, '/'))
    {
      const auto it = std::ranges::find(MOVE_NAMES, StripWhitespace(name),
                                        &std::pair<std::string_view, u32>::first);
      ASSERT_MSG(CORE, it != std::end(MOVE_NAMES), "Unknown move in {}", chain.name);
      if (it != std::end(MOVE_NAMES))
        step.moves |= it->second;
    }
    result.steps.push_back(step);
  }
  return result;
}

const std::vector<ParsedChain>& GetParsedChains()
{
  static const std::vector<ParsedChain> s_chains = [] {
    std::vector<ParsedChain> chains;
    for (const FamousChain& chain : FAMOUS_CHAINS)
      chains.push_back(Parse(chain));
    return chains;
  }();
  return s_chains;
}

// The hits that can be part of a chain, and their indices. If the first hit after someone is
// grabbed is a pummel, it's the throw that counts as the next hit.
std::pair<std::vector<MoveHit>, std::vector<size_t>> WithoutPummels(std::span<const MoveHit> hits)
{
  std::pair<std::vector<MoveHit>, std::vector<size_t>> result;
  const MoveHit* grab = nullptr;
  for (size_t i = 0; i < hits.size(); ++i)
  {
    MoveHit hit = hits[i];
    if (grab && hit.link == MoveHit::Link::Combo)
    {
      hit.link = grab->link;
      hit.was_grounded = grab->was_grounded;
      hit.damage_before = grab->damage_before;
    }
    else
    {
      grab = nullptr;
    }
    if (hit.is_pummel)
    {
      if (!grab)
        grab = &hits[i];
      continue;
    }
    grab = nullptr;
    result.first.push_back(hit);
    result.second.push_back(i);
  }
  return result;
}

// The longest way in which the chain fits if its first hit is this one.
std::optional<ChainMatch> Match(const ParsedChain& parsed, std::span<const MoveHit> hits,
                                size_t first)
{
  // How far the chain is.
  struct State
  {
    size_t step = 0;
    u32 count = 0;
    // The last hit isn't part of the chain.
    bool is_stray = false;
    u32 length = 0;
  };

  const std::vector<Step>& steps = parsed.steps;
  const Condition condition = parsed.chain->condition;
  if (condition == Condition::FromZero && hits[first].damage_before >= 10)
    return std::nullopt;
  if (condition == Condition::Lying && !hits[first].was_lying)
    return std::nullopt;

  const auto can_end = [&](const State& state) {
    return state.count >= steps[state.step].min_count &&
           std::all_of(steps.begin() + state.step + 1, steps.end(),
                       [](const Step& step) { return step.min_count == 0; });
  };
  const auto fits_ko = [&](const MoveHit& hit) {
    if (parsed.needs_ko &&
        (!hit.is_ko || (!parsed.ko_sides.empty() &&
                        std::ranges::find(parsed.ko_sides, hit.ko_side) == parsed.ko_sides.end())))
    {
      return false;
    }
    switch (condition)
    {
    case Condition::OffStage:
      return hit.is_off_stage;
    case Condition::EarlyOffStage:
      return hit.is_off_stage && hit.damage_before < 60;
    case Condition::BothFall:
      return hit.is_double_ko;
    default:
      return true;
    }
  };

  std::optional<ChainMatch> best;
  std::vector<State> states{{}};
  for (size_t i = first; i < hits.size() && !states.empty(); ++i)
  {
    const MoveHit& hit = hits[i];
    if (i != first && hit.link == MoveHit::Link::None)
      break;
    std::vector<State> next;
    const auto add = [&next](const State& state) {
      const auto it = std::ranges::find_if(next, [&state](const State& other) {
        return other.step == state.step && other.count == state.count &&
               other.is_stray == state.is_stray;
      });
      if (it == next.end())
        next.push_back(state);
      else if (it->length < state.length)
        *it = state;
    };
    for (const State& state : states)
    {
      // Either the same step again, or one of the next.
      for (size_t step = state.step; step < steps.size(); ++step)
      {
        const bool is_same = step == state.step;
        const u32 count = is_same ? state.count : 0;
        // A move that isn't known only counts if the step allows any that it could be.
        const bool fits = (hit.moves & ~steps[step].moves) == 0 && count < steps[step].max_count;
        // The first hit has nothing before it.
        const bool may_read = i == first || (count == 0 && steps[step].is_read);
        const bool is_linked = may_read || hit.link == MoveHit::Link::Combo;
        const bool is_allowed = i == first || condition != Condition::Grounded || hit.was_grounded;
        if (fits && is_linked && is_allowed)
        {
          const State new_state{step, std::min(count + 1, NO_LIMIT - 1), false, state.length + 1};
          add(new_state);
          if (can_end(new_state) && fits_ko(hit) && (!best || new_state.length >= best->length))
            best = ChainMatch{parsed.chain, first, i, new_state.length};
        }
        // Go on only if this step is complete.
        if (count < steps[step].min_count)
          break;
      }
      // One other hit in between is fine.
      if (i != first && !state.is_stray && hit.link == MoveHit::Link::Combo)
      {
        State stray = state;
        stray.is_stray = true;
        add(stray);
      }
    }
    states = std::move(next);
  }
  return best;
}
}  // namespace

std::vector<MoveHit> FindHits(const Replay& replay, const Track& track, const Track* attacker,
                              const Bounds& bounds)
{
  std::vector<MoveHit> hits;
  MoveReader reader;
  const FighterState* previous = nullptr;
  u32 last_helpless_frame = 0;
  // Which use of a move the last hit belongs to.
  std::optional<u32> last_use;
  MoveHit::Link link = MoveHit::Link::None;
  bool was_grounded = false;
  for (u32 i = 0; i < track.size(); ++i)
  {
    if (attacker && (*attacker)[i])
      reader.Update(replay, i, *(*attacker)[i]);
    if (!track[i])
      continue;
    const FighterState& state = *track[i];
    if (state.action == ACTION_KO || state.action == ACTION_RESPAWN)
      link = MoveHit::Link::None;
    // Hits often change the damage a frame before the action.
    else if (link != MoveHit::Link::None && i > last_helpless_frame + COMBO_LENIENCY)
    {
      link = i > last_helpless_frame + COMBO_LENIENCY + READ_TIME ? MoveHit::Link::None :
                                                                    MoveHit::Link::Read;
    }

    if (previous && state.stocks == previous->stocks)
    {
      const bool is_damaged = state.damage > previous->damage;
      const bool is_choked = state.action == ACTION_CHOKED && previous->action != ACTION_CHOKED;
      const bool is_footstooled =
          IsFootstooled(state.action) && !IsFootstooled(previous->action) && !is_damaged;
      if (is_damaged || is_choked || is_footstooled)
      {
        const auto use = is_footstooled ? std::nullopt : reader.Get(i);
        const bool was_lying = IsLying(previous->action);
        if (link != MoveHit::Link::Combo || !use || use->first_frame != last_use || was_lying)
        {
          MoveHit hit;
          hit.link = link;
          hit.first_frame = i;
          hit.damage_before = previous->damage;
          hit.was_lying = was_lying;
          hit.was_grounded = was_grounded;
          if (is_footstooled)
            hit.moves = Footstool;
          else if (use)
            hit.moves = use->moves;
          hit.is_pummel = use && use->is_pummel;
          hits.push_back(hit);
        }
        MoveHit& hit = hits.back();
        hit.last_frame = i;
        if (is_damaged)
        {
          ++hit.count;
          hit.damage += state.damage - previous->damage;
        }
        hit.is_off_stage =
            state.x < bounds.left || state.x > bounds.right || state.y < bounds.bottom;
        last_use = use ? std::optional{use->first_frame} : std::nullopt;
        link = MoveHit::Link::Combo;
        last_helpless_frame = i;
        was_grounded = false;
      }
    }
    if (IsHelpless(state.action))
      last_helpless_frame = i;
    was_grounded |= IsGrounded(state.action);
    previous = &state;
  }
  return hits;
}

std::span<const FamousChain> GetFamousChains()
{
  return FAMOUS_CHAINS;
}

bool ChainMatch::IsBetterThan(const ChainMatch& other) const
{
  const auto get_rank = [](const ChainMatch& match) {
    return std::tuple{match.chain->character != ANY, match.length,
                      match.chain->moves.find("KO") != std::string_view::npos,
                      // The order of the list.
                      -(match.chain - FAMOUS_CHAINS)};
  };
  return get_rank(*this) > get_rank(other);
}

std::vector<ChainMatch> FindChains(std::span<const MoveHit> all_hits, u8 character)
{
  const auto [hits, indices] = WithoutPummels(all_hits);
  std::vector<ChainMatch> matches;
  for (const ParsedChain& parsed : GetParsedChains())
  {
    if (parsed.chain->character != ANY && parsed.chain->character != character)
      continue;
    for (size_t i = 0; i < hits.size(); ++i)
    {
      if (auto match = Match(parsed, hits, i))
      {
        match->first = indices[match->first];
        match->last = indices[match->last];
        matches.push_back(*match);
      }
    }
  }
  return matches;
}

std::string GetMovesText(std::span<const MoveHit> hits)
{
  std::string text;
  for (const MoveHit& hit : WithoutPummels(hits).first)
  {
    if (!text.empty())
      text += hit.link == MoveHit::Link::Combo ? " > " : " ~ ";
    const auto it =
        std::ranges::find(MOVE_NAMES, hit.moves, &std::pair<std::string_view, u32>::second);
    // "any" isn't a good name for something that happened.
    text += it != std::end(MOVE_NAMES) && hit.moves != AnyMove ? it->first : "?";
  }
  return text;
}
}  // namespace MinusReplay
