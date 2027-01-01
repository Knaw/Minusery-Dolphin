// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Common/CommonTypes.h"
#include "Common/IOFile.h"

// Replay files for Brawl Minus, modelled on Slippi's .slp files:
// https://github.com/project-slippi/slippi-wiki/blob/master/SPEC.md
//
// The container is the same as Slippi's: a UBJSON object with a "raw" array, holding a stream of
// big endian events that starts with an Event Payloads event, and a "metadata" object. Events that
// mean the same as in Slippi have the same command byte. The payloads are different, because Brawl
// is a different game, so the files have their own extension to keep Slippi's tools away from them.
//
// As in Slippi, new fields are only ever added to the end of a payload, and readers use the sizes
// in the Event Payloads event.
namespace MinusReplay
{
constexpr std::string_view FILE_EXTENSION = ".bmslp";

constexpr std::array<u8, 3> FORMAT_VERSION{1, 3, 0};
// Since this version, the match settings are saved after the game has completed them.
constexpr std::array<u8, 3> FORMAT_VERSION_FINAL_SETTINGS{1, 1, 0};

constexpr size_t PORT_COUNT = 4;
constexpr size_t PLAYER_COUNT = 7;

enum class Command : u8
{
  EventPayloads = 0x35,
  GameStart = 0x36,
  PreFrame = 0x37,
  PostFrame = 0x38,
  GameEnd = 0x39,
  FrameStart = 0x3A,
  FrameBookend = 0x3C,
  // These don't exist in Slippi.
  GameMemory = 0x50,
  SyncCommand = 0x51,
  FrameMemory = 0x52,
};

enum class EndMethod : u8
{
  // The file has no Game End event, because Dolphin was closed abruptly.
  Unresolved = 0,
  Game = 2,
  NoContest = 7,
  // Emulation was stopped or a save state was loaded during the match.
  Interrupted = 8,
};

// What a player does, after the game has applied the player's button settings. This is everything
// the game's simulation knows about the controllers.
struct GameInput
{
  u16 buttons = 0;
  s8 stick_x = 0;
  s8 stick_y = 0;

  bool operator==(const GameInput&) const = default;
};

// What the controller itself says. Not used for playback.
struct ControllerInput
{
  u16 buttons = 0;
  s8 stick_x = 0;
  s8 stick_y = 0;
  s8 c_stick_x = 0;
  s8 c_stick_y = 0;
  u8 trigger_l = 0;
  u8 trigger_r = 0;

  bool operator==(const ControllerInput&) const = default;
};

// What hit a fighter last. The first ones are the game's own numbers.
enum class HitSource : u8
{
  // A part of the other fighter, for instance a fist or a sword.
  Fighter = 0,
  Enemy = 1,
  Projectile = 2,
  Stage = 3,
  Item = 4,
  // Nothing so far, or it was a while ago.
  None = 0xFE,
  // Files from before version 1.3.0 don't have it.
  Unknown = 0xFF,
};

constexpr u8 NO_PLAYER = 0xFF;
constexpr u16 NO_ANIMATION = 0xFFFF;

struct FighterState
{
  u8 player = 0;
  bool is_follower = false;
  u8 fighter_kind = 0;
  u8 stocks = 0;
  u16 action = 0;
  float x = 0;
  float y = 0;
  float facing = 0;
  float damage = 0;
  // Since version 1.3.0. These only describe what happens, so playback doesn't compare them.
  // The animation says more than the action, for instance which aerial or throw it is.
  u16 animation = NO_ANIMATION;
  float animation_frame = 0;
  // Stays the same until something else hits, or until the game forgets about it.
  HitSource hit_source = HitSource::Unknown;
  // Who's behind it, also if it was a projectile or item. NO_PLAYER if nobody is.
  u8 hit_by = NO_PLAYER;
  bool is_hit_by_follower = false;

  bool operator==(const FighterState&) const = default;
};

// A message from the game to its own replay player, for instance "this file finished loading".
struct SyncCommand
{
  u8 command = 0;
  u16 argument = 0;

  bool operator==(const SyncCommand&) const = default;
};

// A piece of the game's memory that has to be put back.
struct MemoryBlock
{
  enum class Kind : u8
  {
    // address is an address in the game's memory.
    Absolute = 0,
    // A stage made in the stage builder. address is an offset in the stage.
    BuilderStage = 1,
    // The character, costume and team color of all players, 3 bytes each. address is 1 if the game
    // noticed the change while the debug mode was ending its pause, so before this frame.
    Characters = 2,
    // The game's frame counters.
    FrameCounters = 3,
    // The handicaps of all players on the character select screen, 2 bytes each.
    Handicaps = 4,
  };

  Kind kind = Kind::Absolute;
  u32 address = 0;
  std::vector<u8> data;

  bool operator==(const MemoryBlock&) const = default;
};

struct Frame
{
  // The state of the random number generator just before the frame is simulated.
  u32 seed = 0;
  u32 scene_frame = 0;
  // Which of the four controller ports are used by humans.
  u8 port_mask = 0;
  std::array<GameInput, PORT_COUNT> inputs{};
  std::array<ControllerInput, PORT_COUNT> controllers{};
  std::vector<SyncCommand> commands;
  // What Brawl Minus's debug mode changed since the last frame, other than through the inputs. Has
  // to be put back just before the frame is simulated. At most MAX_FRAME_MEMORY_SIZE per block.
  std::vector<MemoryBlock> memory;
  // Before the simulation of this frame. Only for other programs that read the file: ReadReplay
  // leaves this empty.
  std::vector<FighterState> before;
  // After the simulation of this frame.
  std::vector<FighterState> after;
};

constexpr size_t MAX_FRAME_MEMORY_SIZE = 32;

// Memory layouts of the game.
constexpr size_t MATCH_SETTINGS_SIZE = 0x320;
constexpr size_t RULES_SIZE = 0x88;

struct PlayerInfo
{
  u8 index = 0;
  u8 character = 0;
  bool is_cpu = false;
  u8 color = 0;
  u8 stocks = 0;
  u8 team = 0;
  std::string tag;
};

struct GameStart
{
  std::array<u8, 3> version = FORMAT_VERSION;
  // The game's gmGlobalModeMelee: characters, stage, stocks, items, random seed...
  std::array<u8, MATCH_SETTINGS_SIZE> match_settings{};
  // The game's gmSetRule: the rules menu, including Brawl Minus's own modes.
  std::array<u8, RULES_SIZE> rules{};
  // Which version of the stage Brawl Minus loaded.
  u16 alternate_stage = 0;
  // How many frames the game took from loading the match to starting it.
  u16 initial_process_count = 0;
  std::string stage_name;

  u32 GetSeed() const;
  u16 GetStage() const;
  std::vector<PlayerInfo> GetPlayers() const;
};

struct Metadata
{
  // Start of the match, as ISO 8601 in UTC.
  std::string start_at;
  s32 last_frame = -1;
  // Brawl Minus's debug mode was on during the match.
  bool used_debug_mode = false;
};

// What the list of replays shows. Reading it doesn't require reading the whole file.
struct Summary
{
  std::string path;
  GameStart start;
  Metadata metadata;
};

struct Replay
{
  GameStart start;
  // Has to be put back before the match starts.
  std::vector<MemoryBlock> memory;
  std::vector<Frame> frames;
  EndMethod end_method = EndMethod::Unresolved;
};

// Writes events to the file as they happen, so that a replay survives a crash.
class Writer
{
public:
  Writer(std::string path, const GameStart& start, const std::vector<MemoryBlock>& memory,
         std::string start_at);
  ~Writer();

  Writer(const Writer&) = delete;
  Writer& operator=(const Writer&) = delete;

  bool IsGood() const { return m_file.IsGood(); }
  const std::string& GetPath() const { return m_path; }
  size_t GetFrameCount() const { return m_frame_count; }

  void WriteFrame(const Frame& frame);
  void SetUsedDebugMode() { m_used_debug_mode = true; }
  bool Finish(EndMethod end_method);

private:
  void Flush();

  std::string m_path;
  std::string m_start_at;
  std::vector<PlayerInfo> m_players;
  File::IOFile m_file;
  std::vector<u8> m_buffer;
  u64 m_raw_size = 0;
  s32 m_frame_count = 0;
  bool m_used_debug_mode = false;
};

enum class ReadError
{
  CantOpen,
  NotAReplay,
  // Made by a newer version of Dolphin.
  UnsupportedVersion,
  Empty,
};

std::pair<std::optional<Replay>, ReadError> ReadReplay(const std::string& path);
std::optional<Summary> ReadSummary(const std::string& path);

// Names for the IDs in the match settings. Never empty.
std::string GetCharacterName(u8 character);
std::string GetStageName(const GameStart& start);
}  // namespace MinusReplay
