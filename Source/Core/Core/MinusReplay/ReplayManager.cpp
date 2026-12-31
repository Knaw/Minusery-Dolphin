// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "Core/MinusReplay/ReplayManager.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <ctime>
#include <memory>
#include <mutex>
#include <utility>

#include <fmt/chrono.h>
#include <fmt/format.h>

#include "Common/CommonPaths.h"
#include "Common/FileSearch.h"
#include "Common/FileUtil.h"
#include "Common/IOFile.h"
#include "Common/Logging/Log.h"
#include "Common/StringUtil.h"
#include "Common/Swap.h"
#include "Common/TimeUtil.h"

#include "Core/Core.h"
#include "Core/HW/Memmap.h"
#include "Core/MinusReplay/ReplaySeek.h"
#include "Core/NetPlayProto.h"
#include "Core/PowerPC/PowerPC.h"
#include "Core/State.h"
#include "Core/System.h"

#include "VideoCommon/OnScreenDisplay.h"

namespace MinusReplay
{
const Config::Info<bool> RECORD_REPLAYS{{Config::System::Main, "MinusHax", "RecordReplays"}, true};
// For finding out why a replay goes out of sync. See ReplayDebug.
const Config::Info<int> REPLAY_DEBUG{{Config::System::Main, "MinusHax", "ReplayDebug"}, 0};
// For testing. A list of frames to go to one after the other, for instance "600,1200,600".
const Config::Info<std::string> REPLAY_DEBUG_JUMPS{
    {Config::System::Main, "MinusHax", "ReplayDebugJumps"}, ""};

const std::array<HookAddress, 12> HOOK_ADDRESSES{{
    {0x806CAC24, "MinusReplay::StartupScreen"},
    {0x806DD610, "MinusReplay::BootSequence"},
    {0x806F1EE4, "MinusReplay::ReplaySequence"},
    {0x806CF140, "MinusReplay::MatchStart"},
    {0x806CF17C, "MinusReplay::MatchSettings"},
    {0x8004B328, "MinusReplay::RecordingStart"},
    {0x8004AB58, "MinusReplay::PlaybackInput"},
    {0x8004AC0C, "MinusReplay::Input"},
    {0x8004B8BC, "MinusReplay::SyncCommand"},
    {0x8002320C, "MinusReplay::FileLoaded"},
    {0x80960038, "MinusReplay::RecordingStop"},
    {0x806D483C, "MinusReplay::MatchExit"},
}};

namespace
{
constexpr u32 GAME_ID_ADDRESS = 0x80000000;
constexpr u32 GAME_ID = 0x52534245;  // "RSBE"

// Pointers to the game's singletons.
constexpr u32 GAME_GLOBAL = 0x805A00E0;
constexpr u32 IP_SWITCH = 0x805A00D0;
constexpr u32 PAD_SYSTEM = 0x805A0040;
constexpr u32 APPLICATION = 0x8059FFAC;
constexpr u32 FIGHTER_MANAGER = 0x80B87C28;
constexpr u32 AI_MANAGER = 0x80B8A2D8;

constexpr u32 RANDOM_SEED = 0x805A00BC;
constexpr u32 REPLAY_SEQUENCE_NAME = 0x807039D8;  // "sqReplay"

// gfApplication
constexpr u32 APPLICATION_SCHEDULER = 0xD8;
constexpr u32 APPLICATION_FRAME = 0x100;

// Brawl Minus's debug mode (modifiedDebug.asm)
constexpr u32 DEBUG_MODE = 0x80583FFE;
constexpr u16 DEBUG_MODE_ENABLED = 1;
// Its pause is part of gfTaskScheduler, so the game itself knows nothing about it.
constexpr u32 SCHEDULER_FRAME_ADVANCE = 0xA;
constexpr u32 SCHEDULER_PAUSE = 0xB;
constexpr u8 DEBUG_PAUSE = 2;
constexpr u8 DEBUG_UNPAUSE = 4;

// GameGlobal
constexpr u32 GLOBAL_FRAME_COUNTERS = 0x0;
constexpr u32 GLOBAL_MATCH_SETTINGS = 0x8;
constexpr u32 GLOBAL_CHARACTER_SELECT = 0x10;
constexpr u32 GLOBAL_RULES = 0x1C;
constexpr u32 GLOBAL_BUILDER_STAGE = 0x40;
constexpr u32 BUILDER_STAGE_SIZE = 0x470;
constexpr u16 BUILDER_STAGE_ID = 0x35;

// ipSwitch, which decides where the inputs of the players come from
constexpr u32 SWITCH_INPUTS = 0x8;
constexpr u32 SWITCH_RECORDER = 0x18;
constexpr u32 SWITCH_FLAGS = 0x24;
constexpr u8 SWITCH_FLAG_PLAY_REPLAY = 0x80;

// ipKeyRecorder, the game's own replay recorder and player
constexpr u32 RECORDER_STATE = 0x0;
constexpr u32 RECORDER_BUFFER = 0x24;
constexpr u32 RECORDER_POSITION = 0x28;
constexpr u32 RECORDER_FRAME = 0x30;
constexpr u32 RECORDER_BUFFER_FULL = 0x3B;
constexpr u32 RECORDER_SUSPEND = 0x3C;
constexpr u32 RECORDER_PORT_MASK = 0x5C;
constexpr u32 RECORDER_IDLE = 0;
constexpr u32 RECORDER_RECORDING = 2;

// The header of the recorder's buffer
constexpr u32 BUFFER_HEADER_SIZE = 0x388;
constexpr u32 BUFFER_MAGIC = 0x50523035;  // "PR05"
constexpr u32 BUFFER_SEGMENT_COUNT = 0x4;
constexpr u32 BUFFER_FRAME_COUNT = 0x6;
constexpr u32 BUFFER_MATCH_SETTINGS = 0x18;
constexpr u32 BUFFER_BUILDER_STAGE_OFFSET = 0x33C;
constexpr u32 BUFFER_BUILDER_STAGE_SIZE = 0x33E;
constexpr u32 BUFFER_SEGMENT_OFFSET = 0x340;
constexpr u32 BUFFER_SEGMENT_SIZE = 0x344;
constexpr u32 BUFFER_SEGMENT_FRAMES = 0x348;
constexpr u32 BUFFER_ALTERNATE_STAGE = 0x34A;
constexpr u32 BUFFER_INITIAL_PROCESS_COUNT = 0x370;
// We don't use the rest of the buffer in the way the game does. The number of the next frame is
// kept here, so that it's part of save states.
constexpr u32 BUFFER_NEXT_FRAME = 0xFF0;
constexpr u32 BUFFER_RECORDS = 0x1000;

constexpr size_t MAX_COMMANDS_PER_FRAME = 7;
enum : u32
{
  COMMAND_FILE_LOADED = 0,
  COMMAND_PORT_MASK = 1,
  COMMAND_SUSPEND = 3,
  COMMAND_SUSPEND_FULLY = 4,
  COMMAND_BLANK_INPUT = 5,
  COMMAND_NO_CONTEST = 6,
};
enum : u32
{
  SUSPEND_NONE = 0,
  SUSPEND_ALL = 1,
  SUSPEND_INPUT = 2,
};

// gmGlobalModeMelee
constexpr u32 MATCH_GAME_MODE = 0x8;
constexpr u32 MATCH_FLAGS = 0xC;
constexpr u8 MATCH_FLAG_REPLAY = 0x80;
constexpr u32 MATCH_PLAYERS = 0x98;
constexpr u32 PLAYER_SIZE = 0x5C;
constexpr u32 PLAYER_RESULT_INDEX = 0x3;
constexpr u32 PLAYER_TAG_INDEX = 0x18;
// What the debug mode changes when it switches a player to another character
constexpr std::array<u32, 3> PLAYER_CHARACTER{0x0, 0x5, 0x6};
constexpr u32 PLAYER_HANDICAP = 0x1E;
constexpr u8 NO_TAG = 0x78;
constexpr u32 GAME_MODE_VERSUS = 0;
constexpr u32 GAME_MODE_TOURNAMENT = 1;

// The data of the character select screen. Brawl Minus uses the handicap to decide how long the game
// remembers a button that was pressed too early.
constexpr u32 CHARACTER_SELECT_HANDICAPS = 0xDE;

// Whether Start has to be held to pause. The debug mode only works if it does. The game sets this
// when it applies the rules, but it doesn't do that for replays.
constexpr u32 PAUSE_MODE = 0x80584084;
constexpr u32 PAUSE_MODE_HOOK = 0x800505C8;
constexpr u32 PAUSE_MODE_HOLD = 2;
constexpr u32 RULES_PAUSE_MODE = 0xA;

// Brawl Minus's All-Star mode keeps the players' queues of characters in its Gecko codes' memory.
constexpr u32 RULES_ALL_STAR = 0x1F;
constexpr u8 ALL_STAR_ENABLED = 2;
constexpr std::array<std::pair<u32, u32>, 2> ALL_STAR_MEMORY{{
    {0x80588000, 0x280},
    {0x8057FD40, 0xC0},
}};

// Brawl Minus's stage loader (StageFiles.asm)
constexpr u32 STAGE_LOADER = 0x8053E000;
constexpr u32 STAGE_LOADER_INSTRUCTION = 0xA00C0FB8;
constexpr u32 STAGE_LOADER_REPLAY_CHECK = 0x8053E0EC;
constexpr u32 STAGE_LOADER_REPLAY_INSTRUCTION = 0xA2101F4A;
constexpr u32 STAGE_LOADER_FLAG = 0x8053F003;
constexpr u8 STAGE_LOADER_FLAG_REPLAY = 'R';
constexpr u32 STAGE_FILE = 0x8053F000;
constexpr u32 STAGE_FILE_MAGIC = 0x53544558;  // "STEX"
constexpr u32 ALTERNATE_STAGE = 0x800B9EA2;

// scStrap, the scene with the logo that's shown while the game loads its common files
constexpr u32 STARTUP_LANGUAGE = 0x2C;
constexpr u32 STARTUP_STATE = 0x28;
constexpr u32 STARTUP_STATE_LOGO = 5;
constexpr u32 STARTUP_STATE_LOGO_DONE = 0xF;
constexpr u32 COMMON_FILE_LOADER = 0x80708C60;
constexpr u32 LOADER_DONE_FLAGS = 0xF;

// The game's frame counters, which keep running in the debug mode's pause. Slow motion depends on
// them.
constexpr size_t FRAME_COUNTERS_SIZE = 0x19;
constexpr std::array<u32, 2> FRAME_COUNTER_TOTALS{0x4, 0x14};
constexpr std::array<std::pair<u32, u32>, 2> FRAME_COUNTER_SLOW_MOTION{{{0x8, 0x8}, {0x18, 0x1}}};

// The instruction that the debug mode replaces with a branch.
constexpr u32 DEBUG_PAUSE_HOOK = 0x8002E5AC;

// How long to keep going after the last frame of a replay.
constexpr int FRAMES_AFTER_END = 60;

// REPLAY_DEBUG
enum : int
{
  // Every frame's random seed, inputs, camera and fighters
  REPLAY_DEBUG_TRACE = 1,
  // The game's memory on some frames
  REPLAY_DEBUG_MEMORY = 2,
  // Don't play the replay back, but start a normal match with the same settings and inputs
  REPLAY_DEBUG_LIVE = 4,
};
constexpr std::array<u32, 3> DEBUG_MEMORY_FRAMES{1, 200, 300};

class Memory
{
public:
  explicit Memory(const Core::CPUThreadGuard& guard) : m_memory(guard.GetSystem().GetMemory()) {}

  // The game's pointers are always to cached MEM1 or MEM2.
  bool IsValid(u32 address, u32 size) const
  {
    const auto is_in = [address, size](u32 start, u32 region_size) {
      return address >= start && size <= region_size && address - start <= region_size - size;
    };
    return is_in(0x80000000, 0x01800000) || is_in(0x90000000, 0x04000000);
  }

  // These return 0 for invalid addresses, so there's no need to check every pointer.
  u8 Read8(u32 address) const { return IsValid(address, 1) ? m_memory.Read_U8(address) : 0; }
  u16 Read16(u32 address) const { return IsValid(address, 2) ? m_memory.Read_U16(address) : 0; }
  u32 Read32(u32 address) const { return IsValid(address, 4) ? m_memory.Read_U32(address) : 0; }
  float ReadFloat(u32 address) const { return std::bit_cast<float>(Read32(address)); }
  template <typename T>
  void ReadBytes(u32 address, T* out) const
  {
    if (IsValid(address, static_cast<u32>(out->size())))
      m_memory.CopyFromEmu(out->data(), address, out->size());
  }

  void Write8(u32 address, u8 value)
  {
    if (IsValid(address, 1))
      m_memory.Write_U8(value, address);
  }
  void Write16(u32 address, u16 value)
  {
    if (IsValid(address, 2))
      m_memory.Write_U16(value, address);
  }
  void Write32(u32 address, u32 value)
  {
    if (IsValid(address, 4))
      m_memory.Write_U32(value, address);
  }
  template <typename T>
  void WriteBytes(u32 address, const T& data)
  {
    if (IsValid(address, static_cast<u32>(data.size())))
      m_memory.CopyToEmu(address, data.data(), data.size());
  }
  void Fill(u32 address, u32 size, u8 value)
  {
    if (IsValid(address, size))
      m_memory.Memset(address, value, size);
  }

private:
  ::Memory::MemoryManager& m_memory;
};

// The hooks are installed in every game, because Brawl Minus is started by a launcher. So make sure
// that this is the game, and that no Gecko code has replaced the hooked instruction.
bool IsHookValid(const Memory& memory, u32 address, u32 instruction)
{
  if (memory.Read32(GAME_ID_ADDRESS) != GAME_ID)
    return false;
  if (memory.Read32(address) == instruction)
    return true;
  static u32 s_last_warning = 0;
  if (std::exchange(s_last_warning, address) != address)
    WARN_LOG_FMT(CORE, "Replays: unexpected code at {:08x}", address);
  return false;
}

u32 GetRecorder(const Memory& memory)
{
  return memory.Read32(memory.Read32(IP_SWITCH) + SWITCH_RECORDER);
}

u32 GetSceneFrame(const Memory& memory)
{
  return memory.Read32(memory.Read32(APPLICATION) + APPLICATION_FRAME);
}

// Of all players
std::vector<u8> ReadCharacters(const Memory& memory)
{
  const u32 match = memory.Read32(memory.Read32(GAME_GLOBAL) + GLOBAL_MATCH_SETTINGS);
  std::vector<u8> characters;
  for (u32 i = 0; i < PLAYER_COUNT; ++i)
  {
    for (const u32 offset : PLAYER_CHARACTER)
      characters.push_back(memory.Read8(match + MATCH_PLAYERS + i * PLAYER_SIZE + offset));
  }
  return characters;
}

u32 GetHandicapAddress(const Memory& memory, u32 player)
{
  return memory.Read32(memory.Read32(GAME_GLOBAL) + GLOBAL_CHARACTER_SELECT) +
         CHARACTER_SELECT_HANDICAPS + player * PLAYER_SIZE;
}

std::vector<u8> ReadFrameCounters(const Memory& memory)
{
  std::vector<u8> counters(FRAME_COUNTERS_SIZE);
  memory.ReadBytes(memory.Read32(memory.Read32(GAME_GLOBAL) + GLOBAL_FRAME_COUNTERS), &counters);
  return counters;
}

bool IsDebugModeOn(const Memory& memory)
{
  return memory.Read32(DEBUG_PAUSE_HOOK) >> 26 == 18 &&
         (memory.Read16(DEBUG_MODE) & DEBUG_MODE_ENABLED) != 0;
}

// On the frame that ends the pause of the debug mode, the match doesn't go on yet, but the tasks that
// also run in the game's own pause do. One of those switches the characters.
bool IsDebugPauseEnding(const Memory& memory)
{
  const u32 scheduler = memory.Read32(memory.Read32(APPLICATION) + APPLICATION_SCHEDULER);
  return memory.Read32(DEBUG_PAUSE_HOOK) >> 26 == 18 &&
         (memory.Read8(scheduler + SCHEDULER_PAUSE) & DEBUG_UNPAUSE) != 0;
}

// Whether the debug mode makes the game skip the simulation of the next frame. Everything else keeps
// running, including the game's recorder and replay player.
bool IsDebugPaused(const Memory& memory)
{
  const u32 scheduler = memory.Read32(memory.Read32(APPLICATION) + APPLICATION_SCHEDULER);
  if (memory.Read32(DEBUG_PAUSE_HOOK) >> 26 != 18)
    return false;
  const u8 pause = memory.Read8(scheduler + SCHEDULER_PAUSE);
  if ((pause & DEBUG_UNPAUSE) != 0)
    return true;
  return (pause & DEBUG_PAUSE) != 0 && memory.Read8(scheduler + SCHEDULER_FRAME_ADVANCE) == 0;
}

std::vector<FighterState> ReadFighters(const Memory& memory)
{
  std::vector<FighterState> fighters;

  const u32 entry_manager = memory.Read32(memory.Read32(FIGHTER_MANAGER) + 0x154);
  const u32 entries = memory.Read32(entry_manager);
  const u32 entry_count = std::min<u32>(memory.Read32(entry_manager + 0x4), 16);
  for (u32 i = 0; i < entry_count; ++i)
  {
    const u32 entry = entries + i * 0x244;
    const u32 entry_id = memory.Read32(entry + 0x4);
    if (entry_id == 0xFFFFFFFF || (entry_id & 0xFF) != i)
      continue;
    // Some entries have several fighters, for instance Zelda and Sheik.
    const u8 instance = memory.Read8(entry + 0xA);
    if (instance >= 4)
      continue;
    const u32 owner_data = memory.Read32(memory.Read32(entry + 0x28));
    const u32 fighter = memory.Read32(entry + 0x34 + instance * 8);
    const u32 player = memory.Read32(entry + 0x58);
    if (owner_data == 0 || fighter == 0 || player >= PLAYER_COUNT)
      continue;
    const u32 modules = memory.Read32(memory.Read32(fighter + 0x60) + 0xD8);
    const u32 posture = memory.Read32(modules + 0xC);
    const u32 status = memory.Read32(modules + 0x70);

    FighterState state;
    state.player = static_cast<u8>(player);
    state.is_follower =
        std::ranges::any_of(fighters, [&](const FighterState& f) { return f.player == player; });
    state.fighter_kind = static_cast<u8>(memory.Read32(entry + 0x30 + instance * 8));
    state.stocks = static_cast<u8>(memory.Read32(owner_data + 0x34));
    state.action = static_cast<u16>(memory.Read32(status + 0x34));
    state.x = memory.ReadFloat(posture + 0xC);
    state.y = memory.ReadFloat(posture + 0x10);
    state.facing = memory.ReadFloat(posture + 0x40);
    state.damage = memory.ReadFloat(owner_data + 0x24);
    fighters.push_back(state);
  }

  return fighters;
}

ControllerInput ReadController(const Memory& memory, size_t port)
{
  const u32 pad = memory.Read32(PAD_SYSTEM) + 0x444 + static_cast<u32>(port) * 0x40;
  ControllerInput input;
  input.buttons = memory.Read16(pad + 0x2);
  input.stick_x = static_cast<s8>(memory.Read8(pad + 0x30));
  input.stick_y = static_cast<s8>(memory.Read8(pad + 0x31));
  input.c_stick_x = static_cast<s8>(memory.Read8(pad + 0x32));
  input.c_stick_y = static_cast<s8>(memory.Read8(pad + 0x33));
  input.trigger_l = memory.Read8(pad + 0x34);
  input.trigger_r = memory.Read8(pad + 0x35);
  return input;
}

std::string ReadStageName(const Memory& memory)
{
  if (memory.Read32(STAGE_FILE) != STAGE_FILE_MAGIC)
    return {};
  const u32 name = STAGE_FILE + memory.Read32(STAGE_FILE + 0x4) + memory.Read32(STAGE_FILE + 0x18);
  std::string result;
  for (u32 i = 0; i < 31; ++i)
  {
    const char c = static_cast<char>(memory.Read8(name + i));
    if (c < ' ' || c > '~')
      break;
    result.push_back(c);
  }
  return result;
}

std::string FormatTime(s32 frame)
{
  return fmt::format("{}:{:02}", frame / 3600, frame / 60 % 60);
}

class Recorder
{
public:
  void OnMatchSettings(const Memory& memory);
  // The number of the frame that's about to be simulated.
  std::optional<u32> GetFrame() const
  {
    return m_writer && GetNextFrame() != 0 ? std::optional(GetNextFrame() - 1) : std::nullopt;
  }
  void OnRecordingStart(const Memory& memory);
  void OnInput(const Memory& memory);
  bool IsRecording(const Memory& memory) const
  {
    return m_writer && memory.Read32(GetRecorder(memory) + RECORDER_STATE) == RECORDER_RECORDING;
  }
  u32 GetNextFrame() const { return m_expected_records - m_paused_records; }
  void OnSyncCommand(const Memory& memory, u32 command, u32 argument);
  void OnFileLoaded(const Memory& memory, u32 argument);
  void Finish(const Memory* memory, EndMethod end_method);

private:
  void FinishFrame(const Memory* memory);

  std::optional<GameStart> m_start;
  std::vector<MemoryBlock> m_memory;

  std::unique_ptr<Writer> m_writer;
  // The frame that's being simulated.
  std::optional<Frame> m_frame;
  std::vector<SyncCommand> m_commands;
  // The number of records that the game's own recorder should have by now.
  u32 m_expected_records = 0;
  // How many of those are from when the debug mode had paused the match. We leave them out.
  u32 m_paused_records = 0;
  bool m_was_paused = false;
  bool m_switched_before_frame = false;
  std::vector<u8> m_characters;
  bool m_game_buffer_full = false;
  u32 m_suspend = SUSPEND_NONE;
  bool m_ignore_file_loads = false;
  u8 m_port_mask = 0;
};

void Recorder::OnMatchSettings(const Memory& memory)
{
  Finish(nullptr, EndMethod::Interrupted);
  m_start.reset();
  m_memory.clear();

  if (!Config::Get(RECORD_REPLAYS))
    return;

  const u32 global = memory.Read32(GAME_GLOBAL);
  const u32 match = memory.Read32(global + GLOBAL_MATCH_SETTINGS);
  const u32 rules = memory.Read32(global + GLOBAL_RULES);

  // Not the solo modes, the online modes or the demo on the title screen.
  const u32 game_mode = memory.Read8(match + MATCH_GAME_MODE) >> 2;
  if (game_mode != GAME_MODE_VERSUS && game_mode != GAME_MODE_TOURNAMENT)
    return;
  // One of the game's own replays.
  if ((memory.Read8(memory.Read32(IP_SWITCH) + SWITCH_FLAGS) & SWITCH_FLAG_PLAY_REPLAY) != 0)
    return;

  m_start.emplace();
  memory.ReadBytes(match, &m_start->match_settings);
  memory.ReadBytes(rules, &m_start->rules);

  MemoryBlock handicaps{MemoryBlock::Kind::Handicaps, 0, {}};
  for (u32 i = 0; i < PLAYER_COUNT; ++i)
  {
    const u16 handicap = memory.Read16(GetHandicapAddress(memory, i));
    handicaps.data.push_back(static_cast<u8>(handicap >> 8));
    handicaps.data.push_back(static_cast<u8>(handicap));
  }
  m_memory.push_back(std::move(handicaps));

  if (m_start->GetStage() == BUILDER_STAGE_ID)
  {
    MemoryBlock block{MemoryBlock::Kind::BuilderStage, 0, std::vector<u8>(BUILDER_STAGE_SIZE)};
    memory.ReadBytes(memory.Read32(global + GLOBAL_BUILDER_STAGE), &block.data);
    m_memory.push_back(std::move(block));
  }
  if (m_start->rules[RULES_ALL_STAR] == ALL_STAR_ENABLED)
  {
    for (const auto& [address, size] : ALL_STAR_MEMORY)
    {
      MemoryBlock block{MemoryBlock::Kind::Absolute, address, std::vector<u8>(size)};
      memory.ReadBytes(address, &block.data);
      m_memory.push_back(std::move(block));
    }
  }
}

void Recorder::OnRecordingStart(const Memory& memory)
{
  // There can be several recordings in one match in the solo modes only.
  if (!m_start || m_writer)
    return;

  // The stage has been loaded by now.
  m_start->alternate_stage = memory.Read32(STAGE_LOADER) == STAGE_LOADER_INSTRUCTION ?
                                 memory.Read16(ALTERNATE_STAGE) :
                                 0;
  m_start->stage_name = ReadStageName(memory);
  const u32 buffer = memory.Read32(GetRecorder(memory) + RECORDER_BUFFER);
  m_start->initial_process_count = memory.Read16(buffer + BUFFER_INITIAL_PROCESS_COUNT);

  const std::time_t now = std::time(nullptr);
  const std::string directory = GetReplayDirectory();
  File::CreateFullPath(directory);
  const std::tm local_time = Common::LocalTime(now).value_or(std::tm{});
  const std::string name = fmt::format("Game_{:%Y%m%dT%H%M%S}", local_time);
  std::string path = fmt::format("{}{}{}", directory, name, FILE_EXTENSION);
  for (int i = 2; File::Exists(path); ++i)
    path = fmt::format("{}{}_{}{}", directory, name, i, FILE_EXTENSION);

  m_writer = std::make_unique<Writer>(std::move(path), *m_start, m_memory,
                                      fmt::format("{:%Y-%m-%dT%H:%M:%SZ}", fmt::gmtime(now)));
  if (!m_writer->IsGood())
  {
    OSD::AddMessage(fmt::format("Could not write the replay {}", m_writer->GetPath()),
                    OSD::Duration::NORMAL, OSD::Color::RED);
    m_writer.reset();
  }

  m_start.reset();
  m_memory.clear();
  m_frame.reset();
  m_commands.clear();
  m_expected_records = 0;
  m_paused_records = 0;
  m_was_paused = false;
  m_switched_before_frame = false;
  m_characters = ReadCharacters(memory);
  m_game_buffer_full = false;
  m_suspend = SUSPEND_NONE;
  m_ignore_file_loads = false;
}

void Recorder::OnInput(const Memory& memory)
{
  if (!m_writer)
    return;

  const u32 recorder = GetRecorder(memory);
  if (!m_game_buffer_full)
  {
    if (memory.Read32(recorder + RECORDER_STATE) == RECORDER_RECORDING)
    {
      m_suspend = memory.Read32(recorder + RECORDER_SUSPEND);
      m_port_mask = memory.Read8(recorder + RECORDER_PORT_MASK);
    }
    else if (memory.Read8(recorder + RECORDER_BUFFER_FULL) != 0)
    {
      // The game gave up on recording this match, but we can go on.
      m_game_buffer_full = true;
    }
    else
    {
      // The end of the match has its own hook, so a save state must have been loaded.
      Finish(nullptr, EndMethod::Interrupted);
      return;
    }
  }

  // The match is paused.
  if (m_suspend == SUSPEND_ALL)
    return;

  if (!m_game_buffer_full &&
      memory.Read16(recorder + RECORDER_FRAME) != static_cast<u16>(m_expected_records))
  {
    // A save state of another moment in a match was loaded.
    Finish(nullptr, EndMethod::Interrupted);
    return;
  }
  ++m_expected_records;

  const bool is_debug_mode_on = IsDebugModeOn(memory);
  if (is_debug_mode_on)
    m_writer->SetUsedDebugMode();
  // The match doesn't go on, so this isn't a frame of the replay.
  if (IsDebugPaused(memory))
  {
    ++m_paused_records;
    m_was_paused = true;
    if (is_debug_mode_on && IsDebugPauseEnding(memory) && ReadCharacters(memory) != m_characters)
      m_switched_before_frame = true;
    return;
  }

  const bool is_first_frame = GetNextFrame() == 1;
  FinishFrame(&memory);

  Frame& frame = m_frame.emplace();
  frame.seed = memory.Read32(RANDOM_SEED);
  frame.scene_frame = GetSceneFrame(memory);
  frame.port_mask = m_port_mask;
  const u32 inputs = memory.Read32(IP_SWITCH) + SWITCH_INPUTS;
  for (u32 port = 0; port < PORT_COUNT; ++port)
  {
    if (m_suspend != SUSPEND_INPUT)
    {
      frame.inputs[port].buttons = memory.Read16(inputs + port * 4);
      frame.inputs[port].stick_x = static_cast<s8>(memory.Read8(inputs + port * 4 + 2));
      frame.inputs[port].stick_y = static_cast<s8>(memory.Read8(inputs + port * 4 + 3));
    }
    frame.controllers[port] = ReadController(memory, port);
  }
  frame.before = ReadFighters(memory);

  // The player of the replay needs the counters of the first frame to know what later ones mean.
  if (std::exchange(m_was_paused, false) || is_first_frame)
    frame.memory.push_back({MemoryBlock::Kind::FrameCounters, 0, ReadFrameCounters(memory)});

  std::vector<u8> characters = ReadCharacters(memory);
  const u32 switched_before_frame = std::exchange(m_switched_before_frame, false) ? 1 : 0;
  if (is_debug_mode_on && characters != m_characters)
    frame.memory.push_back({MemoryBlock::Kind::Characters, switched_before_frame, characters});
  m_characters = std::move(characters);
}

void Recorder::OnSyncCommand(const Memory& memory, u32 command, u32 argument)
{
  if (!m_writer)
    return;

  // This is what the game's recorder does when it receives a command.
  switch (command)
  {
  case COMMAND_SUSPEND_FULLY:
    m_ignore_file_loads = argument != 0;
    [[fallthrough]];
  case COMMAND_SUSPEND:
    m_suspend = argument != 0 ? SUSPEND_ALL : SUSPEND_NONE;
    return;
  case COMMAND_FILE_LOADED:
    if (m_ignore_file_loads)
      return;
    break;
  case COMMAND_PORT_MASK:
    m_port_mask = static_cast<u8>(argument);
    break;
  case COMMAND_BLANK_INPUT:
    m_suspend = argument != 0 ? SUSPEND_INPUT : SUSPEND_NONE;
    break;
  default:
    break;
  }

  if (m_commands.size() < MAX_COMMANDS_PER_FRAME)
    m_commands.push_back({static_cast<u8>(command), static_cast<u16>(argument)});

  // The players quit the match. The game writes the last frame right away in this case.
  if (command == COMMAND_NO_CONTEST)
    Finish(&memory, EndMethod::NoContest);
}

void Recorder::OnFileLoaded(const Memory& memory, u32 argument)
{
  // As long as the game itself is recording, this is followed by a sync command.
  if (memory.Read32(GetRecorder(memory) + RECORDER_STATE) != RECORDER_RECORDING)
    OnSyncCommand(memory, COMMAND_FILE_LOADED, argument);
}

void Recorder::FinishFrame(const Memory* memory)
{
  // The commands from before the first frame become part of the first frame.
  if (!m_frame)
    return;

  m_frame->commands = std::exchange(m_commands, {});
  if (memory)
    m_frame->after = ReadFighters(*memory);
  m_writer->WriteFrame(*m_frame);
  m_frame.reset();
}

void Recorder::Finish(const Memory* memory, EndMethod end_method)
{
  if (!m_writer)
    return;

  FinishFrame(memory);
  const std::string path = m_writer->GetPath();
  const size_t frame_count = m_writer->GetFrameCount();
  const bool success = m_writer->Finish(end_method);
  m_writer.reset();
  m_commands.clear();

  if (!success)
  {
    OSD::AddMessage(fmt::format("Could not write the replay {}", path), OSD::Duration::NORMAL,
                    OSD::Color::RED);
  }
  else if (frame_count == 0)
  {
    File::Delete(path);
  }
  else
  {
    NOTICE_LOG_FMT(CORE, "Saved the replay {} ({} frames)", path, frame_count);
    if (end_method != EndMethod::Interrupted)
      OSD::AddMessage("Replay saved", OSD::Duration::SHORT, OSD::Color::GREEN);
  }
}

// Copies of this are part of save points.
class Player
{
public:
  explicit Player(std::shared_ptr<const Replay> replay)
      : m_replay_data(std::move(replay)), m_replay(*m_replay_data)
  {
  }

  bool IsMatchRunning() const { return m_phase == Phase::Match; }
  bool IsLive() const { return m_is_live; }
  std::optional<u32> GetFrame() const { return m_frame; }
  // Presses the buttons of the replay in a live match.
  void WriteLiveInput(Memory& memory, u32 frame) const;

  void OnStartupScreen(Memory& memory, u32 scene);
  // Returns whether the game should go to its replay mode.
  bool OnBootSequence();
  void OnReplaySequence(Memory& memory, u32 sequence);
  void OnMatchStart(Memory& memory);
  void OnPlaybackInput(Memory& memory);
  // Returns whether the replay is over.
  bool OnInput(Memory& memory);
  bool OnMatchEnd(Memory& memory, bool exited);

private:
  enum class Phase
  {
    Boot,
    ReplaySequence,
    Loading,
    Match,
    End,
  };

  void WriteSettings(Memory& memory);
  void WriteHandicaps(Memory& memory) const;
  void WriteCharacters(Memory& memory, const MemoryBlock& block) const;
  void CheckSync(const Memory& memory, u32 frame);
  void WriteFrameMemory(Memory& memory, const std::vector<MemoryBlock>& blocks);

  std::shared_ptr<const Replay> m_replay_data;
  const Replay& m_replay;
  Phase m_phase = Phase::Boot;
  std::optional<std::pair<u32, std::array<u8, RULES_SIZE>>> m_original_rules;
  bool m_received_input = false;
  u32 m_records_played = 0;
  // The last frame before which we ended a pause to switch characters.
  std::optional<u32> m_switch_frame;
  bool m_is_live = (Config::Get(REPLAY_DEBUG) & REPLAY_DEBUG_LIVE) != 0;
  std::optional<u32> m_frame;
  bool m_in_sync = true;
  bool m_is_exact = true;
  bool m_is_seed_same = true;
  // The frame counters from when someone paused the replay with the debug mode.
  std::optional<std::vector<u8>> m_paused_counters;
  // How much the frame counters differ from the ones in the match that was recorded.
  std::optional<std::array<u32, FRAME_COUNTER_TOTALS.size()>> m_counter_offsets;
  int m_frames_after_end = 0;
};

void Player::OnStartupScreen(Memory& memory, u32 scene)
{
  if (m_phase != Phase::Boot || memory.Read32(scene + STARTUP_STATE) != STARTUP_STATE_LOGO)
    return;

  // The logo stays for 30 seconds, but the game is done loading long before that. This is how the
  // game itself checks that, for languages with one more screen.
  const u32 loader = memory.Read32(COMMON_FILE_LOADER);
  const u32 language = memory.Read8(scene + STARTUP_LANGUAGE);
  if (memory.Read8(loader + language + LOADER_DONE_FLAGS) == 0)
    return;

  NOTICE_LOG_FMT(CORE, "Replay: skipping the startup screen");
  memory.Write32(scene + STARTUP_STATE, STARTUP_STATE_LOGO_DONE);
}

bool Player::OnBootSequence()
{
  if (m_phase != Phase::Boot)
    return false;
  NOTICE_LOG_FMT(CORE, "Replay: going to the replay mode");
  m_phase = Phase::ReplaySequence;
  return true;
}

void Player::OnReplaySequence(Memory& memory, u32 sequence)
{
  if (m_phase != Phase::ReplaySequence)
    return;

  // Go straight to the match, instead of the menu with the game's own replays. This is what the
  // menu does when you pick a replay.
  memory.Write32(sequence + 0x8, 1);
  memory.Write32(sequence + 0xC, 5);
  memory.Write8(sequence + 0x10, 0);
  memory.Write8(sequence + 0x11, 0);
  WriteSettings(memory);
  NOTICE_LOG_FMT(CORE, "Replay: loading a match on stage {:02x}, {} frames",
                 m_replay.start.GetStage(), m_replay.frames.size());
  // The game calls this again after every scene, starting with the one that rearranges its memory
  // for the match. From here on it knows what to do.
  m_phase = Phase::Loading;
}

void Player::OnMatchStart(Memory& memory)
{
  if (m_phase != Phase::Loading)
    return;

  NOTICE_LOG_FMT(CORE, "Replay: setting up the match");
  WriteSettings(memory);
  m_phase = Phase::Match;
}

void Player::WriteSettings(Memory& memory)
{
  const GameStart& start = m_replay.start;
  const u32 global = memory.Read32(GAME_GLOBAL);
  const u32 match = memory.Read32(global + GLOBAL_MATCH_SETTINGS);
  const u32 rules = memory.Read32(global + GLOBAL_RULES);
  const u32 builder_stage = memory.Read32(global + GLOBAL_BUILDER_STAGE);

  std::array<u8, MATCH_SETTINGS_SIZE> match_settings = start.match_settings;
  match_settings[MATCH_FLAGS] |= MATCH_FLAG_REPLAY;
  // Tags have button settings, which have already been applied to the inputs.
  for (u32 i = 0; i < PLAYER_COUNT; ++i)
  {
    match_settings[MATCH_PLAYERS + i * PLAYER_SIZE + PLAYER_TAG_INDEX] = NO_TAG;
    match_settings[MATCH_PLAYERS + i * PLAYER_SIZE + PLAYER_TAG_INDEX + 1] = NO_TAG;
    // The first version saved the settings before the game had given everyone a place in the
    // results. Without those there seems to be only one player, and the match ends immediately.
    // (It also saved them before the game had picked a random seed, so these replays can go out of
    // sync.)
    if (start.version < FORMAT_VERSION_FINAL_SETTINGS)
      match_settings[MATCH_PLAYERS + i * PLAYER_SIZE + PLAYER_RESULT_INDEX] = static_cast<u8>(i);
  }
  memory.WriteBytes(match, match_settings);

  if (!m_original_rules)
  {
    m_original_rules.emplace(rules, std::array<u8, RULES_SIZE>{});
    memory.ReadBytes(rules, &m_original_rules->second);
  }
  memory.WriteBytes(rules, start.rules);
  WriteHandicaps(memory);
  if (m_is_live)
    return;

  if (memory.Read32(PAUSE_MODE_HOOK) >> 26 == 18)
  {
    const u8 pause_mode = start.rules[RULES_PAUSE_MODE];
    memory.Write32(PAUSE_MODE, pause_mode != 0 ? pause_mode : PAUSE_MODE_HOLD);
  }

  // The game's replay player looks at its buffer to see if there is something to play.
  const u32 recorder = GetRecorder(memory);
  const u32 buffer = memory.Read32(recorder + RECORDER_BUFFER);
  memory.Fill(buffer, BUFFER_RECORDS, 0);
  memory.Write32(buffer, BUFFER_MAGIC);
  memory.Write16(buffer + BUFFER_SEGMENT_COUNT, 1);
  memory.Write16(buffer + BUFFER_FRAME_COUNT, 2);
  memory.WriteBytes(buffer + BUFFER_MATCH_SETTINGS, match_settings);
  memory.Write32(buffer + BUFFER_SEGMENT_OFFSET, BUFFER_RECORDS);
  memory.Write32(buffer + BUFFER_SEGMENT_SIZE, 0x100);
  memory.Write16(buffer + BUFFER_SEGMENT_FRAMES, 2);
  memory.Write16(buffer + BUFFER_ALTERNATE_STAGE, start.alternate_stage);
  memory.Write16(buffer + BUFFER_INITIAL_PROCESS_COUNT, start.initial_process_count);
  memory.Write32(recorder + RECORDER_STATE, RECORDER_IDLE);

  for (const MemoryBlock& block : m_replay.memory)
  {
    switch (block.kind)
    {
    case MemoryBlock::Kind::Absolute:
    {
      // A replay is a file from who knows where, so don't let it write anywhere else.
      const bool is_allowed = std::ranges::any_of(ALL_STAR_MEMORY, [&block](const auto& region) {
        return block.address >= region.first && block.data.size() <= region.second &&
               block.address - region.first <= region.second - block.data.size();
      });
      if (is_allowed)
        memory.WriteBytes(block.address, block.data);
      break;
    }
    default:
      break;
    case MemoryBlock::Kind::BuilderStage:
      if (block.address <= BUILDER_STAGE_SIZE &&
          block.data.size() <= BUILDER_STAGE_SIZE - block.address)
      {
        memory.WriteBytes(builder_stage + block.address, block.data);
        memory.WriteBytes(buffer + BUFFER_HEADER_SIZE + block.address, block.data);
        memory.Write16(buffer + BUFFER_BUILDER_STAGE_OFFSET, BUFFER_HEADER_SIZE);
        memory.Write16(buffer + BUFFER_BUILDER_STAGE_SIZE, BUILDER_STAGE_SIZE);
      }
      break;
    }
  }

  // Make Brawl Minus load the same version of the stage, and not the one for the buttons that are
  // held now.
  if (memory.Read32(STAGE_LOADER) == STAGE_LOADER_INSTRUCTION &&
      memory.Read32(STAGE_LOADER_REPLAY_CHECK) == STAGE_LOADER_REPLAY_INSTRUCTION)
  {
    memory.Write8(STAGE_LOADER_FLAG, STAGE_LOADER_FLAG_REPLAY);
  }

  const u32 flags = memory.Read32(IP_SWITCH) + SWITCH_FLAGS;
  memory.Write8(flags, memory.Read8(flags) | SWITCH_FLAG_PLAY_REPLAY);
}

void Player::WriteHandicaps(Memory& memory) const
{
  const auto block = std::ranges::find(m_replay.memory, MemoryBlock::Kind::Handicaps,
                                       &MemoryBlock::kind);
  const bool has_block =
      block != m_replay.memory.end() && block->data.size() == PLAYER_COUNT * sizeof(u16);
  for (u32 i = 0; i < PLAYER_COUNT; ++i)
  {
    // Before version 1.2.0, there's only the copy in the match settings.
    const u8* const handicap =
        has_block ? &block->data[i * sizeof(u16)] :
                    &m_replay.start.match_settings[MATCH_PLAYERS + i * PLAYER_SIZE +
                                                   PLAYER_HANDICAP];
    memory.Write16(GetHandicapAddress(memory, i), Common::swap16(handicap));
  }
}

void Player::WriteLiveInput(Memory& memory, u32 frame) const
{
  if (m_phase != Phase::Match || frame >= m_replay.frames.size())
    return;
  const u32 inputs = memory.Read32(IP_SWITCH) + SWITCH_INPUTS;
  for (u32 port = 0; port < PORT_COUNT; ++port)
  {
    const GameInput& input = m_replay.frames[frame].inputs[port];
    memory.Write16(inputs + port * 4, input.buttons);
    memory.Write8(inputs + port * 4 + 2, static_cast<u8>(input.stick_x));
    memory.Write8(inputs + port * 4 + 3, static_cast<u8>(input.stick_y));
  }
}

void Player::OnPlaybackInput(Memory& memory)
{
  if (m_phase != Phase::Match || m_is_live)
    return;

  const u32 recorder = GetRecorder(memory);
  const u32 buffer = memory.Read32(recorder + RECORDER_BUFFER);
  const u32 number = memory.Read32(buffer + BUFFER_NEXT_FRAME);
  const u32 frame_count = static_cast<u32>(m_replay.frames.size());
  if (number >= frame_count)
    return;

  // Give the game the extra frame in which it switched characters.
  const std::vector<MemoryBlock>& blocks = m_replay.frames[number].memory;
  const auto characters =
      std::ranges::find(blocks, MemoryBlock::Kind::Characters, &MemoryBlock::kind);
  if (characters != blocks.end() && characters->address != 0 && m_switch_frame != number &&
      memory.Read32(DEBUG_PAUSE_HOOK) >> 26 == 18 && !IsDebugPaused(memory))
  {
    m_switch_frame = number;
    WriteCharacters(memory, *characters);
    const u32 scheduler = memory.Read32(memory.Read32(APPLICATION) + APPLICATION_SCHEDULER);
    memory.Write8(scheduler + SCHEDULER_PAUSE,
                  memory.Read8(scheduler + SCHEDULER_PAUSE) | DEBUG_UNPAUSE);
  }

  // If the replay itself is paused with the debug mode, the game's player still wants a frame. It
  // gets the inputs of the next one, and will get those again until the match goes on.
  const bool is_paused = IsDebugPaused(memory);

  // The game's player looks at this frame and the next one. By always putting those at the start
  // of the buffer, the length of a replay isn't limited by the size of the buffer.
  std::vector<u8> records;
  const u32 record_count = std::min<u32>(frame_count - number, 2);
  for (u32 i = 0; i < record_count; ++i)
  {
    const Frame& frame = m_replay.frames[number + i];
    const u8 port_mask = frame.port_mask & 0xF;
    const size_t command_count =
        is_paused ? 0 : std::min(frame.commands.size(), MAX_COMMANDS_PER_FRAME);
    // If the highest bit doesn't change, the game skips drawing the frame.
    records.push_back(static_cast<u8>(port_mask | (command_count << 4) |
                                      ((m_records_played + i) % 2 != 0 ? 0x80 : 0)));
    for (size_t port = 0; port < PORT_COUNT; ++port)
    {
      if ((port_mask & (1 << port)) == 0)
        continue;
      const GameInput& input = frame.inputs[port];
      records.push_back(static_cast<u8>(input.buttons >> 8));
      records.push_back(static_cast<u8>(input.buttons));
      records.push_back(static_cast<u8>(input.stick_x));
      records.push_back(static_cast<u8>(input.stick_y));
    }
    for (size_t j = 0; j < command_count; ++j)
    {
      records.push_back(frame.commands[j].command);
      records.push_back(0);
      records.push_back(static_cast<u8>(frame.commands[j].argument >> 8));
      records.push_back(static_cast<u8>(frame.commands[j].argument));
    }
  }
  memory.WriteBytes(buffer + BUFFER_RECORDS, records);
  memory.Write32(recorder + RECORDER_POSITION, buffer + BUFFER_RECORDS);
  memory.Write16(recorder + RECORDER_FRAME, 0);
  memory.Write16(buffer + BUFFER_SEGMENT_FRAMES, static_cast<u16>(record_count));
  ++m_records_played;
  if (is_paused)
    return;
  memory.Write32(buffer + BUFFER_NEXT_FRAME, number + 1);
  m_received_input = true;
}

void Player::WriteCharacters(Memory& memory, const MemoryBlock& block) const
{
  if (block.data.size() != PLAYER_COUNT * PLAYER_CHARACTER.size())
    return;
  const u32 match = memory.Read32(memory.Read32(GAME_GLOBAL) + GLOBAL_MATCH_SETTINGS);
  for (u32 i = 0; i < block.data.size(); ++i)
  {
    const u32 player = i / PLAYER_CHARACTER.size();
    memory.Write8(match + MATCH_PLAYERS + player * PLAYER_SIZE +
                      PLAYER_CHARACTER[i % PLAYER_CHARACTER.size()],
                  block.data[i]);
  }
}

void Player::WriteFrameMemory(Memory& memory, const std::vector<MemoryBlock>& blocks)
{
  const u32 global = memory.Read32(GAME_GLOBAL);
  const u32 counters = memory.Read32(global + GLOBAL_FRAME_COUNTERS);
  const auto get_total = [](const std::vector<u8>& data, size_t i) {
    return Common::swap32(data.data() + FRAME_COUNTER_TOTALS[i]);
  };

  // The counters don't stop when someone pauses the replay, so put them back.
  const auto write_slow_motion = [&](const std::vector<u8>& data) {
    for (const auto& [offset, size] : FRAME_COUNTER_SLOW_MOTION)
    {
      memory.WriteBytes(counters + offset,
                        std::vector<u8>(data.begin() + offset, data.begin() + offset + size));
    }
  };
  if (const auto paused = std::exchange(m_paused_counters, std::nullopt))
  {
    for (size_t i = 0; i < FRAME_COUNTER_TOTALS.size(); ++i)
      memory.Write32(counters + FRAME_COUNTER_TOTALS[i], get_total(*paused, i));
    write_slow_motion(*paused);
  }

  for (const MemoryBlock& block : blocks)
  {
    if (block.kind == MemoryBlock::Kind::FrameCounters && block.data.size() == FRAME_COUNTERS_SIZE)
    {
      // The totals are from since the game was started, so they were different in the match.
      if (!m_counter_offsets)
      {
        m_counter_offsets.emplace();
        for (size_t i = 0; i < FRAME_COUNTER_TOTALS.size(); ++i)
        {
          (*m_counter_offsets)[i] =
              memory.Read32(counters + FRAME_COUNTER_TOTALS[i]) - get_total(block.data, i);
        }
        continue;
      }
      for (size_t i = 0; i < FRAME_COUNTER_TOTALS.size(); ++i)
      {
        memory.Write32(counters + FRAME_COUNTER_TOTALS[i],
                       get_total(block.data, i) + (*m_counter_offsets)[i]);
      }
      write_slow_motion(block.data);
    }
    else if (block.kind == MemoryBlock::Kind::Characters)
    {
      WriteCharacters(memory, block);
    }
  }
}

bool Player::OnInput(Memory& memory)
{
  if (m_phase == Phase::End)
    return ++m_frames_after_end == FRAMES_AFTER_END;
  if (m_phase != Phase::Match || m_is_live)
    return false;

  const u32 buffer = memory.Read32(GetRecorder(memory) + RECORDER_BUFFER);
  const u32 next_frame = memory.Read32(buffer + BUFFER_NEXT_FRAME);
  if (std::exchange(m_received_input, false))
  {
    if (next_frame % 600 == 1)
    {
      INFO_LOG_FMT(CORE, "Replay: frame {}, random seed {:08x}, recorded {:08x}", next_frame - 1,
                   memory.Read32(RANDOM_SEED), m_replay.frames[next_frame - 1].seed);
    }
    m_frame = next_frame - 1;
    if (m_frame == 0)
      WriteHandicaps(memory);
    CheckSync(memory, next_frame - 1);
    memory.Write32(RANDOM_SEED, m_replay.frames[next_frame - 1].seed);
    WriteFrameMemory(memory, m_replay.frames[next_frame - 1].memory);
  }
  else if (IsDebugPaused(memory))
  {
    if (!m_paused_counters)
      m_paused_counters = ReadFrameCounters(memory);
  }
  else if (next_frame >= m_replay.frames.size())
  {
    // There are no inputs anymore, but the match goes on. The recording was interrupted.
    m_phase = Phase::End;
    NOTICE_LOG_FMT(CORE, "Replay: no more inputs after {} frames, {}", next_frame,
                   m_in_sync ? "in sync" : "out of sync");
  }
  return false;
}

void Player::CheckSync(const Memory& memory, u32 frame)
{
  if (!m_in_sync || frame == 0)
    return;

  const Frame& previous = m_replay.frames[frame - 1];
  const u32 seed = memory.Read32(RANDOM_SEED);
  if (seed != m_replay.frames[frame].seed && std::exchange(m_is_seed_same, false))
  {
    INFO_LOG_FMT(CORE, "Replay: random seed on frame {} is {:08x} instead of {:08x}", frame, seed,
                  m_replay.frames[frame].seed);
  }

  const std::vector<FighterState> fighters = ReadFighters(memory);
  if (fighters == previous.after)
    return;

  // A difference in the last digits usually has no consequences.
  const bool is_close = std::ranges::equal(
      fighters, previous.after, [](FighterState a, const FighterState& b) {
        const bool result = std::abs(a.x - b.x) < 0.01f && std::abs(a.y - b.y) < 0.01f;
        a.x = b.x;
        a.y = b.y;
        return result && a == b;
      });
  if (is_close)
  {
    if (std::exchange(m_is_exact, false))
      INFO_LOG_FMT(CORE, "Replay: small difference in a position on frame {}", frame);
    return;
  }

  m_in_sync = false;
  const auto log_fighters = [](const char* title, const std::vector<FighterState>& list) {
    for (const FighterState& f : list)
    {
      WARN_LOG_FMT(CORE, "{}: player {}{} action {:x} at {}, {} facing {} damage {} stocks {}",
                   title, f.player + 1, f.is_follower ? " (follower)" : "", f.action, f.x, f.y,
                   f.facing, f.damage, f.stocks);
    }
  };
  WARN_LOG_FMT(CORE, "Replay went out of sync on frame {}", frame);
  log_fighters("Recorded", previous.after);
  log_fighters("Now", fighters);
  OSD::AddMessage(fmt::format("This replay went out of sync at {}. What follows may differ from "
                              "the match that was played.",
                              FormatTime(static_cast<s32>(frame))),
                  OSD::Duration::VERY_LONG, OSD::Color::RED);
}

bool Player::OnMatchEnd(Memory& memory, bool exited)
{
  if (m_phase != Phase::Match && m_phase != Phase::End)
    return false;

  if (m_phase == Phase::Match)
  {
    m_phase = Phase::End;
    NOTICE_LOG_FMT(CORE, "Replay: the match ended {}", m_in_sync ? "in sync" : "out of sync");
  }

  // Emulation is about to stop, but don't let the game save the rules of the replay.
  if (exited && m_original_rules)
  {
    memory.WriteBytes(m_original_rules->first, m_original_rules->second);
    m_original_rules.reset();
  }

  if (!exited || m_frames_after_end >= FRAMES_AFTER_END)
    return false;
  m_frames_after_end = FRAMES_AFTER_END;
  return true;
}

// Only used on the CPU thread, or when it isn't running.
// Writes what happens in a match to files in the Logs folder, to compare a match with its replay.
class ReplayDebug
{
public:
  explicit ReplayDebug(const char* name) : m_name(name) {}

  void OnFrame(const Memory& memory, u32 frame, u32 seed)
  {
    const int flags = Config::Get(REPLAY_DEBUG);
    const std::string prefix = File::GetUserPath(D_LOGS_IDX) + "replay_" + m_name;
    if (!m_file.IsOpen())
    {
      File::CreateFullPath(prefix);
      m_file.Open(prefix + ".csv", "wb");
    }
    if (std::exchange(m_last_frame, frame) == frame)
      return;

    if ((flags & REPLAY_DEBUG_TRACE) != 0 && m_file.IsOpen())
    {
      const u32 inputs = memory.Read32(IP_SWITCH) + SWITCH_INPUTS;
      const u32 ai = memory.Read32(AI_MANAGER);
      std::string line = fmt::format("{},{:08x},{:08x},{:x}", frame, seed,
                                     memory.Read32(RANDOM_SEED), GetSceneFrame(memory));
      for (u32 i = 0; i < 4; ++i)
        line += fmt::format(",{:08x}", memory.Read32(inputs + i * 4));
      for (u32 i = 0; i < 9; ++i)
        line += fmt::format(",{:08x}", memory.Read32(ai + 0x360 + i * 4));
      for (const FighterState& f : ReadFighters(memory))
      {
        line += fmt::format(",p{},{:x},{},{},{},{},{}", f.player, f.action, f.x, f.y, f.facing,
                            f.damage, f.stocks);
      }
      m_file.WriteString(line + "\n");
      m_file.Flush();
    }
    if ((flags & REPLAY_DEBUG_MEMORY) != 0 && std::ranges::count(DEBUG_MEMORY_FRAMES, frame) != 0)
    {
      File::IOFile file(fmt::format("{}_{}.ram", prefix, frame), "wb");
      std::vector<u8> data(0x01800000);
      memory.ReadBytes(0x80000000, &data);
      file.WriteBytes(data.data(), data.size());
      data.resize(0x04000000);
      memory.ReadBytes(0x90000000, &data);
      file.WriteBytes(data.data(), data.size());
    }
  }

private:
  std::string m_name;
  File::IOFile m_file;
  std::optional<u32> m_last_frame;
};

Recorder s_recorder;
std::unique_ptr<Player> s_player;
std::unique_ptr<ReplayDebug> s_debug;

// When to stop hiding the game even though the match hasn't started, in ticks of the steady clock.
// If something goes wrong, it should be visible. 0 if no replay is about to start.
std::atomic<std::chrono::steady_clock::rep> s_start_deadline = 0;
constexpr std::chrono::seconds MAX_START_TIME{60};
// The game needs a moment to show the first frame of the match.
constexpr u32 FIRST_VISIBLE_FRAME = 2;

// While a replay runs to the part to show, this is how long to wait for its next frame.
constexpr std::chrono::seconds MAX_FRAME_TIME{10};
// How many frames to wait for a save point. Usually it's only a few.
constexpr u32 MAX_SAVE_TIME = 120;

struct QueuedReplay
{
  std::string path;
  std::shared_ptr<const Replay> replay;
  PlaybackRange range;
};

std::mutex s_mutex;
std::optional<QueuedReplay> s_queued_replay;
std::function<void()> s_playback_ended_callback;
std::function<void()> s_range_ended_callback;
PlaybackStatus s_status;
// For a jump from before the CPU thread was running.
std::optional<PlaybackRange> s_pending_range;
std::atomic<bool> s_loop = false;

SeekFunctions GetSeekFunctions()
{
  SeekFunctions functions;
  functions.queue_job = [](std::function<void(Core::System&)> job) {
    // The CPU thread can't run this by itself, because it's in the middle of a block of code.
    Core::QueueHostJob(
        [job = std::move(job)](Core::System& system) {
          Core::RunOnCPUThread(system, [&system, job] { job(system); });
        },
        false);
  };
  functions.save = [](Core::System& system) { return State::SaveToMemory(system); };
  functions.load = [](Core::System& system, const void* state) {
    return State::LoadFromMemory(system, *static_cast<const State::MemoryState*>(state));
  };
  return functions;
}
SeekFunctions s_seek_functions = GetSeekFunctions();

void RunCallback(const std::function<void()>& callback_to_run)
{
  std::function<void()> callback;
  {
    std::lock_guard lock{s_mutex};
    callback = callback_to_run;
  }
  if (callback)
    callback();
}

void HideGame(std::chrono::seconds max_time)
{
  s_start_deadline = (std::chrono::steady_clock::now() + max_time).time_since_epoch().count();
}

// Makes the save points, and brings the game to the part of the replay to show. Only used on the
// CPU thread, or when it isn't running.
class Seeker
{
public:
  Seeker(const Replay& replay, const PlaybackRange& range)
      : m_frame_count(static_cast<u32>(replay.frames.size())), m_wanted(ChooseSavePoints(replay))
  {
    SetRange(range);
    for (const std::string& frame : SplitString(Config::Get(REPLAY_DEBUG_JUMPS), ','))
    {
      if (u32 value; TryParse(frame, &value))
        m_debug_jumps.push_back(value);
    }
  }

  // Before every frame of the replay.
  void OnFrame(u32 frame);
  void Jump(Core::System& system, const PlaybackRange& range);
  void MakeSavePoint(Core::System& system);

private:
  struct SavePoint
  {
    u32 frame;
    std::shared_ptr<const Player> player;
    std::shared_ptr<const void> state;
  };

  void SetRange(const PlaybackRange& range);
  bool WantsSavePoint(u32 frame);
  void Show(u32 frame);

  u32 m_frame_count;
  PlaybackRange m_range;
  std::optional<u32> m_frame;
  bool m_is_hidden = true;
  bool m_has_ended = false;
  bool m_is_match_over = false;
  std::chrono::steady_clock::time_point m_hide_time;

  // The frames where we still want a save point.
  std::vector<u32> m_wanted;
  // In order.
  std::vector<SavePoint> m_save_points;
  std::optional<u32> m_save_request;

  std::vector<u32> m_debug_jumps;
  u32 m_debug_frames = 0;
};

std::unique_ptr<Seeker> s_seeker;

void JumpFromCPUThread(const PlaybackRange& range)
{
  s_seek_functions.queue_job([range](Core::System& system) {
    if (s_seeker)
      s_seeker->Jump(system, range);
  });
}

void Seeker::SetRange(const PlaybackRange& range)
{
  const u32 last_frame = m_frame_count - 1;
  m_range = range;
  m_range.first_frame = std::min(m_range.first_frame, last_frame);
  if (m_range.last_frame)
    m_range.last_frame = std::clamp(*m_range.last_frame, m_range.first_frame, last_frame);
  m_is_hidden = true;
  m_has_ended = false;
  m_is_match_over = false;
  m_hide_time = std::chrono::steady_clock::now();

  std::lock_guard lock{s_mutex};
  s_status.range = m_range;
  s_status.is_seeking = true;
  s_status.has_ended = false;
  s_status.is_match_over = false;
}

bool Seeker::WantsSavePoint(u32 frame)
{
  const auto wanted = std::ranges::find_if(m_wanted, [frame](u32 wanted_frame) {
    return frame >= wanted_frame && frame - wanted_frame < MAX_SAVE_TIME;
  });
  if (wanted == m_wanted.end())
    return false;
  m_wanted.erase(wanted);
  return true;
}

void Seeker::OnFrame(u32 frame)
{
  std::optional<PlaybackRange> pending_range;
  {
    std::lock_guard lock{s_mutex};
    pending_range = std::exchange(s_pending_range, std::nullopt);
  }
  if (pending_range)
    SetRange(*pending_range);

  m_frame = frame;
  if (m_is_hidden)
  {
    // Making a save point stops the game for a moment, so it's only done while nobody is watching.
    if (!m_save_request && frame >= FIRST_VISIBLE_FRAME && WantsSavePoint(frame))
    {
      m_save_request = frame;
      s_seek_functions.queue_job([](Core::System& system) {
        if (s_seeker)
          s_seeker->MakeSavePoint(system);
      });
    }
    if (m_save_request && frame - *m_save_request >= MAX_SAVE_TIME)
      m_save_request.reset();

    if (frame >= std::max(m_range.first_frame, FIRST_VISIBLE_FRAME) && !m_save_request)
      Show(frame);
    else
      HideGame(MAX_FRAME_TIME);
  }
  else if ((m_range.last_frame && frame >= *m_range.last_frame && !m_has_ended) ||
           (frame + 1 >= m_frame_count && !m_is_match_over))
  {
    // After this frame, the game would go on without inputs, or leave the match.
    m_is_match_over = frame + 1 >= m_frame_count;
    m_has_ended = true;
    if (s_loop && m_range.last_frame)
      JumpFromCPUThread(m_range);
    else
      RunCallback(s_range_ended_callback);
  }
  else if (!m_debug_jumps.empty() && ++m_debug_frames >= 60)
  {
    m_debug_frames = 0;
    JumpFromCPUThread({m_debug_jumps.front(), std::nullopt});
    m_debug_jumps.erase(m_debug_jumps.begin());
  }

  std::lock_guard lock{s_mutex};
  s_status.frame = frame;
  s_status.is_seeking = m_is_hidden;
  s_status.has_ended = m_has_ended;
  s_status.is_match_over = m_is_match_over;
}

void Seeker::Show(u32 frame)
{
  m_is_hidden = false;
  s_start_deadline = 0;
  const std::chrono::duration<double> time = std::chrono::steady_clock::now() - m_hide_time;
  NOTICE_LOG_FMT(CORE, "Replay: showing the match from frame {}, after {:.2f} s", frame,
                 time.count());
}

void Seeker::MakeSavePoint(Core::System& system)
{
  if (!std::exchange(m_save_request, std::nullopt) || !m_frame || !s_player ||
      !s_player->IsMatchRunning())
  {
    return;
  }

  const auto start = std::chrono::steady_clock::now();
  std::shared_ptr<const void> state = s_seek_functions.save(system);
  if (!state)
  {
    WARN_LOG_FMT(CORE, "Replay: could not make a save point on frame {}", *m_frame);
    return;
  }
  const auto position = std::ranges::upper_bound(m_save_points, *m_frame, {}, &SavePoint::frame);
  m_save_points.insert(
      position, SavePoint{*m_frame, std::make_shared<const Player>(*s_player), std::move(state)});
  const std::chrono::duration<double, std::milli> time = std::chrono::steady_clock::now() - start;
  NOTICE_LOG_FMT(CORE, "Replay: save point on frame {}, {:.0f} ms", *m_frame, time.count());
}

void Seeker::Jump(Core::System& system, const PlaybackRange& range)
{
  SetRange(range);
  // The game hasn't got to the match yet.
  if (!m_frame || !s_player)
    return;

  HideGame(MAX_FRAME_TIME);
  if (const auto request = std::exchange(m_save_request, std::nullopt))
    m_wanted.push_back(*request);
  std::vector<u32> frames;
  for (const SavePoint& save_point : m_save_points)
    frames.push_back(save_point.frame);
  // Once the match is over, there's no way but back.
  const auto current_frame = s_player->IsMatchRunning() ? m_frame : std::nullopt;
  const std::optional<size_t> index = FindSavePoint(frames, current_frame, m_range.first_frame);
  NOTICE_LOG_FMT(CORE, "Replay: going from frame {} to {}, {}", *m_frame, m_range.first_frame,
                 index ? fmt::format("with the save point on frame {}", frames[*index]) :
                         "without a save point");
  if (index)
  {
    const SavePoint& save_point = m_save_points[*index];
    if (s_seek_functions.load(system, save_point.state.get()))
    {
      s_player = std::make_unique<Player>(*save_point.player);
      m_frame = save_point.frame;
      return;
    }
  }
  if (index || !current_frame || *current_frame > m_range.first_frame)
  {
    OSD::AddMessage("Could not go to that part of the replay", OSD::Duration::NORMAL,
                    OSD::Color::RED);
  }
}

void EndPlayback()
{
  RunCallback(s_playback_ended_callback);
}
}  // namespace

std::string GetReplayDirectory()
{
  return File::GetUserPath(D_USER_IDX) + "Replays" DIR_SEP;
}

std::string FindLauncher()
{
  const std::vector<std::string> launchers =
      Common::DoFileSearch(File::GetUserPath(D_LAUNCHERS_IDX), ".dol");
  return launchers.empty() ? std::string{} : launchers.front();
}

std::optional<ReadError> QueuePlayback(const std::string& path, const PlaybackRange& range)
{
  auto [replay, error] = ReadReplay(path);
  if (!replay)
    return error;
  std::lock_guard lock{s_mutex};
  s_queued_replay = QueuedReplay{path, std::make_shared<const Replay>(std::move(*replay)), range};
  return std::nullopt;
}

void CancelQueuedPlayback()
{
  std::lock_guard lock{s_mutex};
  s_queued_replay.reset();
}

void SetPlaybackEndedCallback(std::function<void()> callback)
{
  std::lock_guard lock{s_mutex};
  s_playback_ended_callback = std::move(callback);
}

bool JumpTo(Core::System& system, const std::string& path, const PlaybackRange& range)
{
  {
    std::lock_guard lock{s_mutex};
    if (s_status.path.empty() || s_status.path != path)
      return false;
    if (Core::GetState(system) == Core::State::Starting)
    {
      s_pending_range = range;
      return true;
    }
  }
  if (!Core::IsRunning(system) && !Core::IsCPUThread())
    return false;
  Core::RunOnCPUThread(system, [&system, range] {
    if (s_seeker)
      s_seeker->Jump(system, range);
  });
  return true;
}

void SetLoop(bool loop)
{
  s_loop = loop;
}

void SetRangeEndedCallback(std::function<void()> callback)
{
  std::lock_guard lock{s_mutex};
  s_range_ended_callback = std::move(callback);
}

PlaybackStatus GetPlaybackStatus()
{
  std::lock_guard lock{s_mutex};
  return s_status;
}

void SetSeekFunctions(std::optional<SeekFunctions> functions)
{
  s_seek_functions = functions ? std::move(*functions) : GetSeekFunctions();
}

bool IsStartingPlayback()
{
  const auto deadline = s_start_deadline.load(std::memory_order_relaxed);
  return deadline != 0 &&
         std::chrono::steady_clock::now().time_since_epoch().count() < deadline;
}

void Init()
{
  s_seeker.reset();
  s_player.reset();
  s_start_deadline = 0;
  std::optional<QueuedReplay> queued;
  {
    std::lock_guard lock{s_mutex};
    queued = std::exchange(s_queued_replay, std::nullopt);
    s_status = {};
    s_pending_range.reset();
    if (queued && !NetPlay::IsNetPlayRunning())
      s_status.path = queued->path;
    else
      queued.reset();
  }
  if (queued)
  {
    s_player = std::make_unique<Player>(queued->replay);
    if (!s_player->IsLive())
      s_seeker = std::make_unique<Seeker>(*queued->replay, queued->range);
    HideGame(MAX_START_TIME);
  }
  if (Config::Get(REPLAY_DEBUG) != 0)
  {
    s_debug = std::make_unique<ReplayDebug>(!s_player ? "match" :
                                            s_player->IsLive() ? "live" : "playback");
  }
}

void Shutdown()
{
  s_debug.reset();
  s_recorder.Finish(nullptr, EndMethod::Interrupted);
  s_seeker.reset();
  s_player.reset();
  s_start_deadline = 0;
  std::lock_guard lock{s_mutex};
  s_status = {};
}

void HookStartupScreen(const Core::CPUThreadGuard& guard)
{
  // scStrap::process
  Memory memory{guard};
  if (s_player && IsHookValid(memory, 0x806CAC24, 0x9421FFF0))
    s_player->OnStartupScreen(memory, guard.GetSystem().GetPPCState().gpr[3]);
}

void HookBootSequence(const Core::CPUThreadGuard& guard)
{
  const Memory memory{guard};
  // bl gfSceneManager::setNextSequence
  if (!s_player || !IsHookValid(memory, 0x806DD610, 0x4B950031))
    return;
  if (s_player->OnBootSequence())
  {
    auto& ppc_state = guard.GetSystem().GetPPCState();
    ppc_state.gpr[4] = REPLAY_SEQUENCE_NAME;
    ppc_state.gpr[5] = 0;
  }
}

void HookReplaySequence(const Core::CPUThreadGuard& guard)
{
  // sqReplay::setNext
  Memory memory{guard};
  if (s_player && IsHookValid(memory, 0x806F1EE4, 0x9421FFB0))
    s_player->OnReplaySequence(memory, guard.GetSystem().GetPPCState().gpr[3]);
}

void HookMatchStart(const Core::CPUThreadGuard& guard)
{
  // scMelee::start
  Memory memory{guard};
  if (!IsHookValid(memory, 0x806CF140, 0x9421FF90))
    return;
  if (s_player)
    s_player->OnMatchStart(memory);
}

void HookMatchSettings(const Core::CPUThreadGuard& guard)
{
  // scMelee::start, after it calls scMelee::startPatch. That completes the match settings: it
  // numbers the players and picks the random seed, for example. The game skips most of it for
  // replays, and saves the settings for its own replays right after this too.
  const Memory memory{guard};
  if (!IsHookValid(memory, 0x806CF17C, 0x3C60805A))
    return;
  if (!s_player || !s_player->IsMatchRunning() || s_player->IsLive())
    s_recorder.OnMatchSettings(memory);
}

void HookRecordingStart(const Core::CPUThreadGuard& guard)
{
  // ipKeyRecorder::startRec
  const Memory memory{guard};
  if (IsHookValid(memory, 0x8004B328, 0x2C040000))
    s_recorder.OnRecordingStart(memory);
}

void HookPlaybackInput(const Core::CPUThreadGuard& guard)
{
  // ipSwitch::update, just before it calls ipKeyRecorder::play
  Memory memory{guard};
  if (s_player && IsHookValid(memory, 0x8004AB58, 0x38810008))
    s_player->OnPlaybackInput(memory);
}

void HookInput(const Core::CPUThreadGuard& guard)
{
  // The end of ipSwitch::update. The inputs are final now, and the next frame is simulated next.
  Memory memory{guard};
  if (!IsHookValid(memory, 0x8004AC0C, 0x38600001))
    return;
  const u32 seed = memory.Read32(RANDOM_SEED);
  if (s_player && s_player->IsLive() && s_recorder.IsRecording(memory))
    s_player->WriteLiveInput(memory, s_recorder.GetNextFrame());
  s_recorder.OnInput(memory);
  const bool is_over = s_player && s_player->OnInput(memory);
  const bool is_playing = s_player && !s_player->IsLive();
  if (const auto frame = is_playing ? s_player->GetFrame() : s_recorder.GetFrame())
  {
    if (is_playing && s_seeker)
      s_seeker->OnFrame(*frame);
    else if (*frame >= FIRST_VISIBLE_FRAME && s_start_deadline.exchange(0) != 0)
      NOTICE_LOG_FMT(CORE, "Replay: showing the match");
    if (s_debug)
      s_debug->OnFrame(memory, *frame, seed);
  }
  if (is_over)
    EndPlayback();
}

void HookSyncCommand(const Core::CPUThreadGuard& guard)
{
  // ipKeyRecorder::setSyncCommand
  const Memory memory{guard};
  if (!IsHookValid(memory, 0x8004B8BC, 0x80030000))
    return;
  const auto& ppc_state = guard.GetSystem().GetPPCState();
  s_recorder.OnSyncCommand(memory, ppc_state.gpr[4], ppc_state.gpr[5]);
}

void HookFileLoaded(const Core::CPUThreadGuard& guard)
{
  // gfFileIOManager::update, when the game is about to use a file that it has finished loading
  const Memory memory{guard};
  if (!IsHookValid(memory, 0x8002320C, 0x48027545))
    return;
  const u32 request = guard.GetSystem().GetPPCState().gpr[28];
  s_recorder.OnFileLoaded(memory, memory.Read16(request + 0x1C));
}

void HookRecordingStop(const Core::CPUThreadGuard& guard)
{
  // stOperatorController::stopController
  Memory memory{guard};
  if (!IsHookValid(memory, 0x80960038, 0x9421FFF0))
    return;
  s_recorder.Finish(&memory, EndMethod::Game);
  if (s_player)
    s_player->OnMatchEnd(memory, false);
}

void HookMatchExit(const Core::CPUThreadGuard& guard)
{
  // scMelee::exit
  Memory memory{guard};
  if (!IsHookValid(memory, 0x806D483C, 0x9421FFF0))
    return;
  s_recorder.Finish(&memory, EndMethod::NoContest);
  if (s_player && s_player->OnMatchEnd(memory, true))
    EndPlayback();
}
}  // namespace MinusReplay
