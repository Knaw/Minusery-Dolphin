// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <array>
#include <bit>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <fmt/format.h>
#include <gtest/gtest.h>

#include "Common/CommonTypes.h"
#include "Common/Config/Config.h"
#include "Common/FileSearch.h"
#include "Common/FileUtil.h"
#include "Common/IOFile.h"
#include "Common/StringUtil.h"
#include "Core/ConfigManager.h"
#include "Core/Core.h"
#include "Core/HW/Memmap.h"
#include "Core/MinusReplay/ReplayChains.h"
#include "Core/MinusReplay/ReplayFile.h"
#include "Core/MinusReplay/ReplayManager.h"
#include "Core/MinusReplay/ReplayMoments.h"
#include "Core/PowerPC/PowerPC.h"
#include "Core/System.h"
#include "UICommon/UICommon.h"

using namespace MinusReplay;

namespace
{
constexpr size_t STAGE_OFFSET = 0x1A;
constexpr size_t PLAYERS_OFFSET = 0x98;
constexpr size_t PLAYER_SIZE = 0x5C;

// Mario against a CPU Mewtwo on Battlefield.
GameStart MakeGameStart()
{
  GameStart start;
  for (size_t i = 0; i < PLAYER_COUNT; ++i)
    start.match_settings[PLAYERS_OFFSET + i * PLAYER_SIZE + 1] = 3;
  u8* const player_1 = &start.match_settings[PLAYERS_OFFSET];
  player_1[0] = 0x00;
  player_1[1] = 0;
  player_1[0xD] = 'H';
  player_1[0xF] = 'i';
  u8* const player_3 = &start.match_settings[PLAYERS_OFFSET + 2 * PLAYER_SIZE];
  player_3[0] = 0x41;
  player_3[1] = 1;
  start.match_settings[STAGE_OFFSET + 1] = 0x01;
  start.match_settings[0x54] = 0x12;
  start.match_settings[0x57] = 0x34;
  start.rules[5] = 7;
  start.alternate_stage = 0x4001;
  start.initial_process_count = 77;
  start.stage_name = "Battlefield";
  return start;
}

Frame MakeFrame(u32 number)
{
  Frame frame;
  frame.seed = number * 0x01010101;
  frame.scene_frame = number + 100;
  frame.port_mask = 0b0101;
  frame.inputs[0] = {static_cast<u16>(number), static_cast<s8>(number), -5};
  frame.inputs[2] = {0x0800, -128, 127};
  frame.controllers[0] = {0x1100, 1, -2, 3, -4, 5, 200};
  frame.controllers[3] = {0x0001, 0, 0, 0, 0, 0, 0};
  for (u32 i = 0; i < number % 4; ++i)
    frame.commands.push_back({static_cast<u8>(i), static_cast<u16>(number)});
  if (number % 100 == 0)
  {
    frame.memory.push_back({MemoryBlock::Kind::FrameCounters, 0, std::vector<u8>(0x19, 5)});
    frame.memory.push_back({MemoryBlock::Kind::Characters, 0, std::vector<u8>(21, 6)});
  }
  frame.before = {{0, false, 0, 3, 0x10, 1.5f, -2.0f, 1.0f, 12.0f},
                  {2, false, 0x30, 2, 0x11, 4.0f, 0.0f, -1.0f, 99.5f},
                  {2, true, 0x31, 2, 0x12, 5.0f, 0.0f, -1.0f, 0.0f}};
  frame.after = frame.before;
  frame.after[0].x = static_cast<float>(number) / 3;
  frame.after[0].animation = 0x63;
  frame.after[0].animation_frame = number % 40 + 0.5f;
  frame.after[2].hit_source = HitSource::Projectile;
  frame.after[2].hit_by = 2;
  frame.after[2].is_hit_by_follower = true;
  return frame;
}

void ExpectEqual(const Frame& a, const Frame& b)
{
  EXPECT_EQ(a.seed, b.seed);
  EXPECT_EQ(a.scene_frame, b.scene_frame);
  EXPECT_EQ(a.port_mask, b.port_mask);
  EXPECT_EQ(a.commands, b.commands);
  EXPECT_EQ(a.memory, b.memory);
  EXPECT_EQ(a.after, b.after);
  for (size_t port = 0; port < PORT_COUNT; ++port)
  {
    EXPECT_EQ(a.inputs[port], b.inputs[port]);
    EXPECT_EQ(a.controllers[port], b.controllers[port]);
  }
}
}  // namespace

class MinusReplayTest : public testing::Test
{
protected:
  void SetUp() override
  {
    m_directory = File::CreateTempDir();
    ASSERT_FALSE(m_directory.empty());
    m_path = m_directory + "/test.bmslp";
  }
  void TearDown() override { File::DeleteDirRecursively(m_directory); }

  void WriteReplay(u32 frame_count, const std::vector<MemoryBlock>& memory = {}) const
  {
    Writer writer(m_path, MakeGameStart(), memory, "2026-12-30T11:22:33Z");
    for (u32 i = 0; i < frame_count; ++i)
      writer.WriteFrame(MakeFrame(i));
    ASSERT_TRUE(writer.Finish(EndMethod::Game));
  }

  std::string m_directory;
  std::string m_path;
};

TEST_F(MinusReplayTest, RoundTrip)
{
  std::vector<MemoryBlock> memory{
      {MemoryBlock::Kind::Absolute, 0x80588000, std::vector<u8>(0x280)},
      {MemoryBlock::Kind::BuilderStage, 0, std::vector<u8>(0x470)},
  };
  for (size_t i = 0; i < memory[1].data.size(); ++i)
    memory[1].data[i] = static_cast<u8>(i * 7);
  memory[0].data[0x27F] = 0xAB;
  WriteReplay(500, memory);

  const auto [replay, error] = ReadReplay(m_path);
  ASSERT_TRUE(replay);
  EXPECT_EQ(replay->end_method, EndMethod::Game);

  const GameStart expected = MakeGameStart();
  EXPECT_EQ(replay->start.version, FORMAT_VERSION);
  EXPECT_EQ(replay->start.match_settings, expected.match_settings);
  EXPECT_EQ(replay->start.rules, expected.rules);
  EXPECT_EQ(replay->start.alternate_stage, expected.alternate_stage);
  EXPECT_EQ(replay->start.initial_process_count, expected.initial_process_count);
  EXPECT_EQ(replay->start.stage_name, expected.stage_name);
  EXPECT_EQ(replay->start.GetSeed(), 0x12000034u);

  // The parts can be put together in any way, as long as every byte ends up where it was.
  std::array<std::vector<u8>, 2> blocks{std::vector<u8>(0x280), std::vector<u8>(0x470)};
  for (const MemoryBlock& block : replay->memory)
  {
    const bool is_stage = block.kind == MemoryBlock::Kind::BuilderStage;
    std::vector<u8>& out = blocks[is_stage ? 1 : 0];
    const u32 offset = is_stage ? block.address : block.address - 0x80588000;
    ASSERT_LE(offset + block.data.size(), out.size());
    std::ranges::copy(block.data, out.begin() + offset);
  }
  EXPECT_EQ(blocks[0], memory[0].data);
  EXPECT_EQ(blocks[1], memory[1].data);

  ASSERT_EQ(replay->frames.size(), 500u);
  for (u32 i = 0; i < 500; ++i)
    ExpectEqual(replay->frames[i], MakeFrame(i));
}

TEST_F(MinusReplayTest, Summary)
{
  WriteReplay(200);
  const auto summary = ReadSummary(m_path);
  ASSERT_TRUE(summary);
  EXPECT_EQ(summary->path, m_path);
  EXPECT_EQ(summary->metadata.start_at, "2026-12-30T11:22:33Z");
  EXPECT_EQ(summary->metadata.last_frame, 199);
  EXPECT_FALSE(summary->metadata.used_debug_mode);
  EXPECT_EQ(GetStageName(summary->start), "Battlefield");

  const auto players = summary->start.GetPlayers();
  ASSERT_EQ(players.size(), 2u);
  EXPECT_EQ(players[0].index, 0);
  EXPECT_EQ(players[0].tag, "Hi");
  EXPECT_FALSE(players[0].is_cpu);
  EXPECT_EQ(GetCharacterName(players[0].character), "Mario");
  EXPECT_EQ(players[1].index, 2);
  EXPECT_TRUE(players[1].is_cpu);
  EXPECT_EQ(GetCharacterName(players[1].character), "Mewtwo");
}

// The layout that Slippi parsers rely on.
TEST_F(MinusReplayTest, IsSlippiContainer)
{
  WriteReplay(10);
  std::string data;
  ASSERT_TRUE(File::ReadFileToString(m_path, data));
  ASSERT_TRUE(data.starts_with(std::string("{U\x03raw[$U#l", 11)));
  const auto byte = [&data](size_t i) { return static_cast<u8>(data[i]); };
  const u32 length = byte(11) << 24 | byte(12) << 16 | byte(13) << 8 | byte(14);
  constexpr size_t RAW = 15;
  ASSERT_LT(RAW + length, data.size());
  EXPECT_EQ(data.substr(RAW + length, 11), std::string("U\x08metadata{", 11));
  EXPECT_TRUE(data.ends_with("}}"));

  // Every event has the size that the first event says it has.
  ASSERT_EQ(byte(RAW), 0x35);
  std::array<u32, 256> sizes{};
  const u32 payloads_size = byte(RAW + 1);
  ASSERT_EQ((payloads_size - 1) % 3, 0u);
  for (size_t i = RAW + 2; i < RAW + 1 + payloads_size; i += 3)
    sizes[byte(i)] = byte(i + 1) << 8 | byte(i + 2);
  size_t position = RAW + 1 + payloads_size;
  u8 last_event = 0;
  while (position < RAW + length)
  {
    last_event = byte(position);
    ASSERT_NE(sizes[last_event], 0u);
    position += 1 + sizes[last_event];
  }
  EXPECT_EQ(position, RAW + length);
  EXPECT_EQ(last_event, 0x39);
}

TEST_F(MinusReplayTest, Truncated)
{
  WriteReplay(100);
  std::string data;
  ASSERT_TRUE(File::ReadFileToString(m_path, data));

  // Dolphin was closed abruptly: the length is 0, and the file ends anywhere.
  std::fill_n(data.begin() + 11, 4, '\0');
  size_t previous_count = 0;
  for (size_t size = 0; size < data.size(); size += 97)
  {
    ASSERT_TRUE(File::WriteStringToFile(m_path, std::string_view(data).substr(0, size)));
    const auto [replay, error] = ReadReplay(m_path);
    ReadSummary(m_path);
    const size_t count = replay ? replay->frames.size() : 0;
    EXPECT_GE(count, previous_count);
    EXPECT_LE(count, 100u);
    for (u32 i = 0; i < count; ++i)
      EXPECT_EQ(replay->frames[i].inputs[0], MakeFrame(i).inputs[0]);
    previous_count = count;
  }
  EXPECT_GE(previous_count, 98u);
}

TEST_F(MinusReplayTest, Damaged)
{
  WriteReplay(20);
  std::string data;
  ASSERT_TRUE(File::ReadFileToString(m_path, data));
  // Nothing should crash, whatever the file says.
  u32 random = 1;
  for (int i = 0; i < 2000; ++i)
  {
    std::string damaged = data;
    for (int j = 0; j < 4; ++j)
    {
      random = random * 1103515245 + 12345;
      // Mostly in the headers.
      const size_t range = (i % 2 != 0) ? damaged.size() : 80;
      damaged[(random >> 8) % range] = static_cast<char>(random >> 24);
    }
    ASSERT_TRUE(File::WriteStringToFile(m_path, damaged));
    ReadReplay(m_path);
    ReadSummary(m_path);
  }

  ASSERT_TRUE(File::WriteStringToFile(m_path, "This is something else entirely."));
  EXPECT_EQ(ReadReplay(m_path).second, ReadError::NotAReplay);
  EXPECT_EQ(ReadReplay(m_directory + "/missing.bmslp").second, ReadError::CantOpen);
}

// Before version 1.3.0, the events about fighters were shorter.
TEST_F(MinusReplayTest, WithoutMovesAndAttackers)
{
  WriteReplay(20);
  std::string data;
  ASSERT_TRUE(File::ReadFileToString(m_path, data));
  constexpr size_t RAW = 15;
  constexpr size_t NEW_FIELDS_SIZE = 9;
  const auto byte = [&data](size_t i) { return static_cast<u8>(data[i]); };
  std::array<u32, 256> sizes{};
  const size_t start = RAW + 1 + byte(RAW + 1);
  for (size_t i = RAW + 2; i < start; i += 3)
  {
    sizes[byte(i)] = byte(i + 1) << 8 | byte(i + 2);
    if (data[i] == 0x38)
      data[i + 2] -= NEW_FIELDS_SIZE;
  }
  // The length of 0 is for a recording that was interrupted.
  std::string old = data.substr(0, start);
  std::fill_n(old.begin() + 11, 4, '\0');
  for (size_t i = start; sizes[byte(i)] != 0; i += 1 + sizes[byte(i)])
    old += data.substr(i, 1 + sizes[byte(i)] - (data[i] == 0x38 ? NEW_FIELDS_SIZE : 0));
  ASSERT_TRUE(File::WriteStringToFile(m_path, old));

  const auto [replay, error] = ReadReplay(m_path);
  ASSERT_TRUE(replay);
  ASSERT_EQ(replay->frames.size(), 20u);
  for (u32 i = 0; i < 20; ++i)
  {
    Frame expected = MakeFrame(i);
    for (FighterState& state : expected.after)
    {
      state.animation = NO_ANIMATION;
      state.animation_frame = 0;
      state.hit_source = HitSource::Unknown;
      state.hit_by = NO_PLAYER;
      state.is_hit_by_follower = false;
    }
    ExpectEqual(replay->frames[i], expected);
  }
}

TEST_F(MinusReplayTest, NewerVersion)
{
  WriteReplay(5);
  std::string data;
  ASSERT_TRUE(File::ReadFileToString(m_path, data));
  // The Game Start event comes after the Event Payloads event. The version comes after the magic.
  const size_t version = 15 + 1 + static_cast<u8>(data[16]) + 1 + 4;
  ASSERT_EQ(data[version], 1);
  data[version] = 2;
  ASSERT_TRUE(File::WriteStringToFile(m_path, data));
  EXPECT_EQ(ReadReplay(m_path).second, ReadError::UnsupportedVersion);
}

// Runs the hooks in the way the game does, with a very small game.
class MinusReplayHookTest : public MinusReplayTest
{
protected:
  static constexpr u32 SWITCH = 0x80100000;
  static constexpr u32 RECORDER = 0x80101000;
  static constexpr u32 PADS = 0x80110000;
  static constexpr u32 APPLICATION = 0x80120000;
  static constexpr u32 FIGHTERS = 0x80130000;
  static constexpr u32 ENTRIES = 0x80140000;
  static constexpr u32 GLOBAL = 0x80160000;
  static constexpr u32 MATCH = 0x80170000;
  static constexpr u32 RULES = 0x80171000;
  static constexpr u32 SEQUENCE = 0x80172000;
  static constexpr u32 BUFFER = 0x80200000;
  static constexpr u32 SEED = 0x805A00BC;
  static constexpr u32 POSTURE = 0x80150000;
  static constexpr u32 SCHEDULER = 0x80175000;
  static constexpr u32 COUNTERS = 0x80176000;
  static constexpr u32 CHARACTER_SELECT = 0x80177000;

  void SetUp() override
  {
    MinusReplayTest::SetUp();
    UICommon::SetUserDirectory(m_directory);
    SConfig::Init();
    m_memory.Init();
    Core::DeclareAsCPUThread();
    MinusReplay::Init();
    MinusReplay::SetPlaybackEndedCallback([this] { ++m_ended_count; });
    PowerOn();
  }

  void TearDown() override
  {
    MinusReplay::Shutdown();
    MinusReplay::SetPlaybackEndedCallback({});
    Core::UndeclareAsCPUThread();
    m_memory.Shutdown();
    SConfig::Shutdown();
    MinusReplayTest::TearDown();
  }

  void W32(u32 address, u32 value) { m_memory.Write_U32(value, address); }
  u32 R32(u32 address) { return m_memory.Read_U32(address); }

  void PowerOn()
  {
    m_memory.Memset(0x80000000, 0, 0x01800000);
    m_last_counter = 0;
    m_last_character = 0;
    W32(0x80000000, 0x52534245);
    W32(0x806CAC24, 0x9421FFF0);
    W32(0x806DD610, 0x4B950031);
    W32(0x806F1EE4, 0x9421FFB0);
    W32(0x806CF140, 0x9421FF90);
    W32(0x806CF17C, 0x3C60805A);
    // Brawl Minus's stage loader: lhz r0, 0xFB8(r12), and lis r16, 0x9130; lhz r16, 0x1F4A(r16)
    W32(0x8053E000, 0xA00C0FB8);
    W32(0x8053E0E8, 0x3E009130);
    W32(0x8053E0EC, 0xA2101F4A);
    W32(0x8004B328, 0x2C040000);
    W32(0x8004AB58, 0x38810008);
    W32(0x8004AC0C, 0x38600001);
    W32(0x8004B8BC, 0x80030000);
    W32(0x8002320C, 0x48027545);
    W32(0x80960038, 0x9421FFF0);
    W32(0x806D483C, 0x9421FFF0);

    // Brawl Minus's debug mode
    W32(0x8002E5AC, 0x485451DC);
    W32(0x800505C8, 0x48516210);

    W32(0x805A00E0, GLOBAL);
    W32(0x805A00D0, SWITCH);
    W32(0x805A0040, PADS);
    W32(0x8059FFAC, APPLICATION);
    W32(0x80B87C28, FIGHTERS);
    W32(APPLICATION + 0xD8, SCHEDULER);
    W32(GLOBAL + 0x0, COUNTERS);
    W32(GLOBAL + 0x8, MATCH);
    W32(GLOBAL + 0x10, CHARACTER_SELECT);
    W32(GLOBAL + 0x1C, RULES);
    W32(SWITCH + 0x18, RECORDER);
    W32(RECORDER + 0x24, BUFFER);

    W32(FIGHTERS + 0x154, FIGHTERS + 0x1000);
    W32(FIGHTERS + 0x1000, ENTRIES);
    W32(FIGHTERS + 0x1004, 1);
    W32(ENTRIES + 0x4, 0x100);
    W32(ENTRIES + 0x28, ENTRIES + 0x1000);
    W32(ENTRIES + 0x1000, ENTRIES + 0x2000);
    W32(ENTRIES + 0x34, ENTRIES + 0x3000);
    W32(ENTRIES + 0x3060, ENTRIES + 0x4000);
    W32(ENTRIES + 0x40D8, ENTRIES + 0x5000);
    W32(ENTRIES + 0x500C, POSTURE);
    W32(ENTRIES + 0x5070, ENTRIES + 0x6000);
  }

  void StartMatch(u32 seed)
  {
    HookMatchStart(m_guard);
    // The game only completes the match settings when it's not playing a replay.
    if (!IsPlayingBack())
    {
      for (u8 i = 0; i < 7; ++i)
        m_memory.Write_U8(i, MATCH + PLAYERS_OFFSET + i * PLAYER_SIZE + 3);
      W32(MATCH + 0x54, seed);
    }
    HookMatchSettings(m_guard);
    W32(SEED, seed);
    m_position = 0;
    m_frame = 0;
    if (!IsPlayingBack())
    {
      m_memory.Write_U16(0x33, BUFFER + 0x370);
      HookRecordingStart(m_guard);
      W32(RECORDER, 2);
      m_memory.Write_U8(1, RECORDER + 0x5C);
      m_memory.Write_U16(0, RECORDER + 0x30);
    }
  }

  bool IsPlayingBack() { return (m_memory.Read_U8(SWITCH + 0x24) & 0x80) != 0; }

  // Returns the inputs of the first player.
  u32 Step(u32 input)
  {
    if (IsPlayingBack())
    {
      input = 0;
      W32(RECORDER + 0x28, 0);
      HookPlaybackInput(m_guard);
      const u32 record = R32(RECORDER + 0x28);
      if (record != 0)
      {
        m_last_commands = (m_memory.Read_U8(record) >> 4) & 7;
        EXPECT_EQ(m_memory.Read_U8(record) & 0xF, 1);
        input = R32(record + 1);
      }
    }
    W32(SWITCH + 0x8, input);
    HookInput(m_guard);
    if (!IsPlayingBack())
      m_memory.Write_U16(static_cast<u16>(++m_frame), RECORDER + 0x30);

    // The game's frame counters, which the debug mode doesn't pause.
    for (const u32 total : {COUNTERS + 0x4, COUNTERS + 0x14})
      W32(total, R32(total) + 1);
    if (const u8 rate = m_memory.Read_U8(COUNTERS + 0x8))
      m_memory.Write_U8((m_memory.Read_U8(COUNTERS + 0xA) + 1) % rate, COUNTERS + 0xA);

    const u8 pause = m_memory.Read_U8(SCHEDULER + 0xB);
    const bool is_paused =
        (pause & 4) != 0 || ((pause & 2) != 0 && m_memory.Read_U8(SCHEDULER + 0xA) == 0);
    if ((pause & 4) != 0)
      m_memory.Write_U8(0, SCHEDULER + 0xB);
    m_memory.Write_U8(0, SCHEDULER + 0xA);

    // The game notices another character on normal frames, and on the one that ends a pause.
    m_was_skipped = is_paused;
    if (!is_paused || (pause & 4) != 0)
    {
      const u8 character = m_memory.Read_U8(MATCH + PLAYERS_OFFSET);
      if (std::exchange(m_last_character, character) != character)
        m_position += is_paused ? 1000 : 2000;
    }
    if (is_paused)
      return input;

    // The game itself.
    m_position += m_memory.Read_U8(COUNTERS + 0xA);
    m_position += R32(COUNTERS + 0x4) - std::exchange(m_last_counter, R32(COUNTERS + 0x4));
    m_position += m_memory.Read_U8(MATCH + PLAYERS_OFFSET);
    const u32 random = R32(SEED) * 214013 + 2531011;
    W32(SEED, random);
    m_position += static_cast<s8>(input >> 8) + ((random >> 16) & 0xF);
    W32(POSTURE + 0xC, std::bit_cast<u32>(static_cast<float>(m_position)));
    return input;
  }

  Core::System& m_system = Core::System::GetInstance();
  ::Memory::MemoryManager& m_memory = m_system.GetMemory();
  Core::CPUThreadGuard m_guard{m_system};
  int m_ended_count = 0;
  int m_position = 0;
  u32 m_frame = 0;
  u32 m_last_commands = 0;
  u32 m_last_counter = 0;
  u8 m_last_character = 0;
  bool m_was_skipped = false;
};

TEST_F(MinusReplayHookTest, RecordAndPlayBack)
{
  const auto start = MakeGameStart();
  m_memory.CopyToEmu(MATCH, start.match_settings.data(), start.match_settings.size());
  m_memory.CopyToEmu(RULES, start.rules.data(), start.rules.size());

  // More frames than fit in the game's buffer.
  constexpr u32 FRAME_COUNT = 70000;
  const auto get_input = [](u32 frame) { return (frame * 2654435761u) & 0xFFFFFFFF; };
  std::vector<int> positions;
  m_memory.Write_U16(0x4001, 0x800B9EA2);
  StartMatch(0x5555);
  for (u32 i = 0; i < FRAME_COUNT; ++i)
  {
    if (i % 100 == 50)
    {
      m_system.GetPPCState().gpr[4] = 0;
      m_system.GetPPCState().gpr[5] = i & 0xFFFF;
      HookSyncCommand(m_guard);
    }
    Step(get_input(i));
    positions.push_back(m_position);
  }
  HookRecordingStop(m_guard);

  const std::vector<std::string> files =
      Common::DoFileSearch(GetReplayDirectory(), FILE_EXTENSION);
  ASSERT_EQ(files.size(), 1u);
  {
    const auto [replay, error] = ReadReplay(files[0]);
    ASSERT_TRUE(replay);
    EXPECT_EQ(replay->end_method, EndMethod::Game);
    auto match_settings = start.match_settings;
    for (u8 i = 0; i < 7; ++i)
      match_settings[PLAYERS_OFFSET + i * PLAYER_SIZE + 3] = i;
    match_settings[0x54] = match_settings[0x55] = 0;
    match_settings[0x56] = match_settings[0x57] = 0x55;
    EXPECT_EQ(replay->start.match_settings, match_settings);
    EXPECT_EQ(replay->start.GetSeed(), 0x5555u);
    EXPECT_EQ(replay->start.rules, start.rules);
    EXPECT_EQ(replay->start.initial_process_count, 0x33);
    ASSERT_EQ(replay->frames.size(), FRAME_COUNT);
    ASSERT_EQ(replay->frames[1234].after.size(), 1u);
    EXPECT_EQ(replay->frames[1234].after[0].x, static_cast<float>(positions[1234]));
  }

  // Start the game again, with different settings.
  MinusReplay::Shutdown();
  ASSERT_FALSE(QueuePlayback(files[0]).has_value());
  MinusReplay::Init();
  PowerOn();
  m_memory.Write_U8(9, RULES + 5);

  auto& ppc_state = m_system.GetPPCState();
  ppc_state.gpr[4] = 0;
  ppc_state.gpr[5] = 1;
  HookBootSequence(m_guard);
  EXPECT_EQ(ppc_state.gpr[4], 0x807039D8u);
  EXPECT_EQ(ppc_state.gpr[5], 0u);
  ppc_state.gpr[3] = SEQUENCE;
  HookReplaySequence(m_guard);
  EXPECT_EQ(R32(SEQUENCE + 0x8), 1u);
  EXPECT_EQ(R32(SEQUENCE + 0xC), 5u);
  // The game went to the first scene, and asks what's next when it's done. Don't start over.
  W32(SEQUENCE + 0x8, 2);
  HookReplaySequence(m_guard);
  EXPECT_EQ(R32(SEQUENCE + 0x8), 2u);
  // Not the same seed. The replay has the right one for every frame.
  StartMatch(0x9999);
  ASSERT_TRUE(IsPlayingBack());
  EXPECT_EQ(R32(BUFFER), 0x50523035u);
  // The stage loader takes the version of the stage from the replay, and not from the controller.
  EXPECT_EQ(m_memory.Read_U8(0x8053F003), 'R');
  EXPECT_EQ(m_memory.Read_U16(BUFFER + 0x34A), 0x4001);
  EXPECT_EQ(m_memory.Read_U8(RULES + 5), 7);
  EXPECT_EQ(m_memory.Read_U8(MATCH + PLAYERS_OFFSET + 2 * PLAYER_SIZE), 0x41);
  EXPECT_EQ(m_memory.Read_U8(MATCH + PLAYERS_OFFSET + 2 * PLAYER_SIZE + 3), 2);
  EXPECT_EQ(R32(MATCH + 0x54), 0x5555u);

  for (u32 i = 0; i < FRAME_COUNT; ++i)
  {
    ASSERT_EQ(Step(0), get_input(i));
    ASSERT_EQ(m_position, positions[i]);
    // Something that didn't happen when recording.
    W32(SEED, 0);
  }
  EXPECT_EQ(m_ended_count, 0);

  HookRecordingStop(m_guard);
  for (int i = 0; i < 200; ++i)
    Step(0);
  HookMatchExit(m_guard);
  EXPECT_EQ(m_ended_count, 1);
  EXPECT_EQ(m_memory.Read_U8(RULES + 5), 9);

  // Playing a replay doesn't make another replay.
  EXPECT_EQ(Common::DoFileSearch(GetReplayDirectory(), FILE_EXTENSION).size(), 1u);
}

// The first version saved the match settings before the game had numbered the players.
TEST_F(MinusReplayHookTest, MovesAndAttackers)
{
  // A second player who has two fighters.
  constexpr u32 SIZE = 0x244;
  W32(FIGHTERS + 0x1004, 3);
  const auto get_modules = [](u32 i) { return ENTRIES + 0x10000 * (i + 1); };
  const std::array<u32, 3> ids{0x100, 0x501, 0x302};
  for (u32 i = 0; i < 3; ++i)
  {
    const u32 entry = ENTRIES + i * SIZE;
    const u32 data = get_modules(i);
    W32(entry + 0x4, ids[i]);
    W32(entry + 0x28, ENTRIES + 0x1000);
    W32(entry + 0x34, data);
    W32(entry + 0x58, i == 0 ? 0 : 1);
    W32(data + 0x60, data + 0x1000);
    W32(data + 0x10D8, data + 0x2000);
    W32(data + 0x2008, data + 0x3000);
    W32(data + 0x200C, POSTURE);
    W32(data + 0x2038, data + 0x4000);
    W32(data + 0x2070, data + 0x5000);
    W32(data + 0x3040, std::bit_cast<u32>(12.5f + i));
    W32(data + 0x3058, 0x62 + i);
  }
  const auto set_attacker = [&](u32 fighter, u32 source, u32 entry_id) {
    W32(get_modules(fighter) + 0x4064 + 0x8, source);
    W32(get_modules(fighter) + 0x4064 + 0x20, entry_id);
  };

  // Each frame is complete when the next one starts.
  StartMatch(0x1234);
  Step(0);
  // Nothing so far, a projectile of the follower, and the stage.
  set_attacker(0, 0xFFFFFFFF, 0xFFFFFFFF);
  set_attacker(1, 2, 0x302);
  set_attacker(2, 3, 0xFFFFFFFF);
  Step(0);
  // A hit by the second player, something that can't be right, and someone who's gone.
  set_attacker(0, 0, 0x501);
  set_attacker(1, 77, 0x100);
  set_attacker(2, 0, 0x402);
  Step(0);
  HookRecordingStop(m_guard);

  const std::vector<std::string> files =
      Common::DoFileSearch(GetReplayDirectory(), FILE_EXTENSION);
  ASSERT_EQ(files.size(), 1u);
  const auto [replay, error] = ReadReplay(files[0]);
  ASSERT_TRUE(replay);
  ASSERT_GE(replay->frames.size(), 2u);
  const auto expect_hit = [&](size_t frame, size_t fighter, HitSource source, u8 player,
                              bool is_follower) {
    SCOPED_TRACE(fmt::format("frame {}, fighter {}", frame, fighter));
    ASSERT_EQ(replay->frames[frame].after.size(), 3u);
    const FighterState& state = replay->frames[frame].after[fighter];
    EXPECT_EQ(state.animation, 0x62 + fighter);
    EXPECT_EQ(state.animation_frame, 12.5f + fighter);
    EXPECT_EQ(state.hit_source, source);
    EXPECT_EQ(state.hit_by, player);
    EXPECT_EQ(state.is_hit_by_follower, is_follower);
  };
  expect_hit(0, 0, HitSource::None, NO_PLAYER, false);
  expect_hit(0, 1, HitSource::Projectile, 1, true);
  expect_hit(0, 2, HitSource::Stage, NO_PLAYER, false);
  expect_hit(1, 0, HitSource::Fighter, 1, false);
  expect_hit(1, 1, HitSource::Unknown, NO_PLAYER, false);
  expect_hit(1, 2, HitSource::Unknown, NO_PLAYER, false);
}

TEST_F(MinusReplayHookTest, StartImmediately)
{
  constexpr u32 STARTUP_SCENE = 0x80173000;
  constexpr u32 LOADER = 0x80174000;
  const auto show_startup_screen = [this](u32 state) {
    W32(STARTUP_SCENE + 0x28, state);
    m_system.GetPPCState().gpr[3] = STARTUP_SCENE;
    HookStartupScreen(m_guard);
    return R32(STARTUP_SCENE + 0x28);
  };
  const auto load_files = [this](bool done) {
    W32(0x80708C60, LOADER);
    m_memory.Write_U8(3, STARTUP_SCENE + 0x2C);
    m_memory.Write_U8(done, LOADER + 0x12);
  };

  // Without a replay, the game starts as usual.
  load_files(true);
  EXPECT_FALSE(IsFastStarting());
  EXPECT_EQ(show_startup_screen(5), 5u);

  {
    Writer writer(m_path, MakeGameStart(), {}, "2026-12-30T11:22:33Z");
    for (u32 i = 0; i < 10; ++i)
    {
      Frame frame = MakeFrame(i);
      frame.port_mask = 1;
      writer.WriteFrame(frame);
    }
    ASSERT_TRUE(writer.Finish(EndMethod::Game));
  }
  MinusReplay::Shutdown();
  ASSERT_FALSE(QueuePlayback(m_path).has_value());
  EXPECT_FALSE(IsFastStarting());
  MinusReplay::Init();
  PowerOn();
  EXPECT_TRUE(IsFastStarting());

  // The startup screen goes away as soon as the files are loaded.
  load_files(false);
  EXPECT_EQ(show_startup_screen(5), 5u);
  load_files(true);
  EXPECT_EQ(show_startup_screen(1), 1u);
  EXPECT_EQ(show_startup_screen(5), 0xFu);

  HookBootSequence(m_guard);
  m_system.GetPPCState().gpr[3] = SEQUENCE;
  HookReplaySequence(m_guard);
  StartMatch(0);
  EXPECT_TRUE(IsFastStarting());
  for (int i = 0; i < 3; ++i)
    Step(0);
  EXPECT_FALSE(IsFastStarting());

  MinusReplay::Shutdown();
  ASSERT_FALSE(QueuePlayback(m_path).has_value());
  MinusReplay::Init();
  EXPECT_TRUE(IsFastStarting());
  MinusReplay::Shutdown();
  EXPECT_FALSE(IsFastStarting());
}

TEST_F(MinusReplayHookTest, StartsFastWithoutReplay)
{
  constexpr u32 MANAGER = 0x80180000;
  constexpr u32 SCENE = 0x80180400;
  constexpr u32 NAME = 0x80181000;
  constexpr u32 LOADER = 0x80182000;
  constexpr u32 MENU = SCENE + 0x400;

  const auto start = [this](bool can_start_fast) {
    MinusReplay::Shutdown();
    MinusReplay::Init(can_start_fast);
    PowerOn();
    W32(0x8002D1A0, 0x9421FFE0);
    W32(0x806CAC24, 0x9421FFF0);
    W32(MENU, 0);
  };
  const auto run_scene = [this](const std::string& name, int frames = 1) {
    W32(MANAGER + 4, name.empty() ? 0 : SCENE);
    W32(SCENE, NAME);
    m_memory.CopyToEmu(NAME, name.c_str(), name.size() + 1);
    for (int i = 0; i < frames; ++i)
    {
      m_system.GetPPCState().gpr[3] = MANAGER;
      HookScene(m_guard);
    }
    return IsFastStarting();
  };
  const auto show_startup_screen = [this](bool is_loaded) {
    W32(0x80708C60, LOADER);
    m_memory.Write_U8(3, SCENE + 0x2C);
    m_memory.Write_U8(is_loaded, LOADER + 0x12);
    W32(SCENE + 0x28, 5);
    m_system.GetPPCState().gpr[3] = SCENE;
    HookStartupScreen(m_guard);
    return R32(SCENE + 0x28);
  };

  // Another game, or NetPlay
  start(false);
  EXPECT_FALSE(run_scene("scStrap"));
  EXPECT_EQ(show_startup_screen(true), 5u);

  // A normal start
  start(true);
  EXPECT_TRUE(IsFastStarting());
  EXPECT_TRUE(run_scene(""));
  EXPECT_TRUE(run_scene("scStrap", 1000));
  EXPECT_EQ(show_startup_screen(false), 5u);
  EXPECT_EQ(show_startup_screen(true), 0xFu);
  EXPECT_TRUE(run_scene("scMemoryChange", 400));
  EXPECT_TRUE(run_scene("scBoot", 100));
  EXPECT_TRUE(run_scene("scMemoryChange"));
  EXPECT_TRUE(run_scene("scSelctCharacter", 400));
  W32(MENU, 0x81000000);
  EXPECT_FALSE(run_scene("scSelctCharacter"));
  // It's over for good.
  EXPECT_FALSE(run_scene("scMemoryChange"));

  // Any other scene has something to show right away.
  start(true);
  EXPECT_TRUE(run_scene("scStrap"));
  EXPECT_FALSE(run_scene("scTitle"));

  // The game asks whether it should create a save file.
  start(true);
  EXPECT_TRUE(run_scene("scBoot", 300));
  EXPECT_FALSE(run_scene("scBoot"));

  // Not the game yet
  start(true);
  W32(0x80000000, 0);
  EXPECT_TRUE(run_scene("scTitle"));

  Config::Init();
  Config::SetCurrent(FAST_START, false);
  start(true);
  EXPECT_FALSE(IsFastStarting());
  EXPECT_EQ(show_startup_screen(true), 5u);
  Config::Shutdown();
}

TEST_F(MinusReplayHookTest, ShowInputs)
{
  {
    Writer writer(m_path, MakeGameStart(), {}, "2026-12-30T11:22:33Z");
    for (u32 i = 0; i < 10; ++i)
    {
      Frame frame = MakeFrame(i);
      frame.port_mask = 1;
      frame.controllers[0].buttons = static_cast<u16>(i);
      // A CPU's controller doesn't do anything in the match, even if someone uses it.
      frame.controllers[2].buttons = 1;
      writer.WriteFrame(frame);
    }
    ASSERT_TRUE(writer.Finish(EndMethod::Game));
  }
  MinusReplay::Shutdown();
  ASSERT_FALSE(QueuePlayback(m_path).has_value());
  MinusReplay::Init();
  PowerOn();
  HookBootSequence(m_guard);
  m_system.GetPPCState().gpr[3] = SEQUENCE;
  HookReplaySequence(m_guard);
  StartMatch(0);
  // Nothing while the game is still hidden.
  Step(0);
  EXPECT_TRUE(GetPlaybackInputs().empty());
  Step(0);
  for (u16 i = 2; i < 10; ++i)
  {
    Step(0);
    const std::vector<PlayerInputs> inputs = GetPlaybackInputs();
    ASSERT_EQ(inputs.size(), 1u);
    EXPECT_EQ(inputs[0], (PlayerInputs{0, 0, 2, {i, 1, -2, 3, -4, 5, 200}}));
  }

  Config::Init();
  Config::SetCurrent(SHOW_REPLAY_INPUT_PLAYERS, 0xEu);
  EXPECT_TRUE(GetPlaybackInputs().empty());
  Config::SetCurrent(SHOW_REPLAY_INPUT_PLAYERS, 0x1u);
  EXPECT_EQ(GetPlaybackInputs().size(), 1u);
  Config::SetCurrent(SHOW_REPLAY_INPUTS, false);
  EXPECT_TRUE(GetPlaybackInputs().empty());
  Config::SetCurrent(SHOW_REPLAY_INPUTS, true);
  Config::SetCurrent(SHOW_REPLAY_INPUT_PLAYERS, 0xFu);
  EXPECT_EQ(GetPlaybackInputs().size(), 1u);
  Config::Shutdown();
  MinusReplay::Shutdown();
  EXPECT_TRUE(GetPlaybackInputs().empty());
}

TEST_F(MinusReplayHookTest, FirstVersion)
{
  for (const u8 minor_version : {0, 1})
  {
    auto start = MakeGameStart();
    start.version = {1, minor_version, 0};
    for (int i = 0; i < 7; ++i)
    {
      start.match_settings[PLAYERS_OFFSET + i * PLAYER_SIZE + 3] = 0;
      start.match_settings[PLAYERS_OFFSET + i * PLAYER_SIZE + 0x1F] = static_cast<u8>(100 - i);
    }
    const std::string path = fmt::format("{}/version{}.bmslp", m_directory, minor_version);
    {
      Writer writer(path, start, {}, "2026-12-30T12:00:00Z");
      ASSERT_TRUE(writer.IsGood());
      writer.WriteFrame(MakeFrame(0));
      writer.Finish(EndMethod::Game);
    }
    MinusReplay::Shutdown();
    ASSERT_FALSE(QueuePlayback(path).has_value());
    MinusReplay::Init();
    PowerOn();
    HookBootSequence(m_guard);
    m_system.GetPPCState().gpr[3] = SEQUENCE;
    HookReplaySequence(m_guard);
    StartMatch(1);
    for (int i = 0; i < 7; ++i)
    {
      EXPECT_EQ(m_memory.Read_U8(MATCH + PLAYERS_OFFSET + i * PLAYER_SIZE + 3),
                minor_version == 0 ? i : 0);
      EXPECT_EQ(m_memory.Read_U16(CHARACTER_SELECT + 0xDE + i * PLAYER_SIZE), 100 - i);
    }
  }
}

TEST_F(MinusReplayHookTest, Pause)
{
  const auto start = MakeGameStart();
  m_memory.CopyToEmu(MATCH, start.match_settings.data(), start.match_settings.size());
  StartMatch(1);
  for (int i = 0; i < 10; ++i)
    Step(i);
  W32(RECORDER + 0x3C, 1);
  for (int i = 0; i < 30; ++i)
    HookInput(m_guard);
  W32(RECORDER + 0x3C, 0);
  for (int i = 0; i < 10; ++i)
    Step(i);

  // Quit the match.
  m_system.GetPPCState().gpr[4] = 6;
  m_system.GetPPCState().gpr[5] = 0;
  HookSyncCommand(m_guard);
  HookMatchExit(m_guard);

  const std::vector<std::string> files =
      Common::DoFileSearch(GetReplayDirectory(), FILE_EXTENSION);
  ASSERT_EQ(files.size(), 1u);
  const auto [replay, error] = ReadReplay(files[0]);
  ASSERT_TRUE(replay);
  EXPECT_EQ(replay->end_method, EndMethod::NoContest);
  ASSERT_EQ(replay->frames.size(), 20u);
  EXPECT_EQ(replay->frames[19].commands, (std::vector<SyncCommand>{{6, 0}}));
}

TEST_F(MinusReplayHookTest, DebugMode)
{
  const auto set_pause = [this](u8 pause, u8 advance) {
    m_memory.Write_U8(advance, SCHEDULER + 0xA);
    m_memory.Write_U8(pause, SCHEDULER + 0xB);
  };
  const auto start = MakeGameStart();
  m_memory.CopyToEmu(MATCH, start.match_settings.data(), start.match_settings.size());
  W32(COUNTERS + 0x4, 5000);
  W32(COUNTERS + 0x14, 6000);
  m_last_counter = 5000;
  m_memory.Write_U8(3, COUNTERS + 0x8);
  m_memory.Write_U16(100, CHARACTER_SELECT + 0xDE);
  m_memory.Write_U16(30, CHARACTER_SELECT + 0xDE + 2 * PLAYER_SIZE);
  StartMatch(1);

  std::vector<u32> positions;
  u32 count = 0;
  const auto play = [&](u32 steps, bool is_paused) {
    for (u32 i = 0; i < steps; ++i)
    {
      Step(++count * 0x01010101);
      if (!is_paused)
        positions.push_back(m_position);
    }
  };
  play(100, false);
  m_memory.Write_U16(1, 0x80583FFE);
  play(10, false);
  set_pause(2, 0);
  play(50, true);
  // Switch to another character.
  m_memory.Write_U8(0x23, MATCH + PLAYERS_OFFSET);
  play(7, true);
  // Advance a few frames.
  for (int i = 0; i < 5; ++i)
  {
    set_pause(2, 1);
    play(1, false);
    play(4, true);
  }
  // Go on.
  set_pause(6, 0);
  play(1, true);
  play(100, false);
  // Switch during a pause without advancing any frames, and once without a pause.
  set_pause(2, 0);
  play(5, true);
  m_memory.Write_U8(0x24, MATCH + PLAYERS_OFFSET);
  play(5, true);
  set_pause(6, 0);
  play(1, true);
  play(50, false);
  m_memory.Write_U8(0x25, MATCH + PLAYERS_OFFSET);
  play(50, false);
  HookRecordingStop(m_guard);

  const std::vector<std::string> files =
      Common::DoFileSearch(GetReplayDirectory(), FILE_EXTENSION);
  ASSERT_EQ(files.size(), 1u);
  const auto summary = ReadSummary(files[0]);
  ASSERT_TRUE(summary);
  EXPECT_TRUE(summary->metadata.used_debug_mode);
  EXPECT_EQ(summary->metadata.last_frame, 314);
  EXPECT_EQ(summary->start.GetPlayers().at(0).character, 0);

  MinusReplay::Shutdown();
  ASSERT_FALSE(QueuePlayback(files[0]).has_value());
  MinusReplay::Init();
  PowerOn();
  W32(COUNTERS + 0x4, 333);
  W32(COUNTERS + 0x14, 444);
  m_last_counter = 333;
  m_memory.Write_U8(3, COUNTERS + 0x8);
  HookBootSequence(m_guard);
  m_system.GetPPCState().gpr[3] = SEQUENCE;
  HookReplaySequence(m_guard);
  StartMatch(1);
  EXPECT_EQ(m_memory.Read_U16(CHARACTER_SELECT + 0xDE), 100);
  EXPECT_EQ(m_memory.Read_U16(CHARACTER_SELECT + 0xDE + 2 * PLAYER_SIZE), 30);
  EXPECT_EQ(R32(0x80584084), 2u);
  ASSERT_EQ(positions.size(), 315u);
  for (size_t i = 0; i < positions.size(); ++i)
  {
    // Pausing the replay itself makes no difference.
    if (i == 50 || i == 112)
    {
      set_pause(2, 0);
      for (int j = 0; j < 40; ++j)
        Step(0);
      set_pause(6, 0);
      Step(0);
    }
    Step(0);
    // The replay ends a pause itself for the switch that the game noticed at the end of one.
    ASSERT_EQ(m_was_skipped, i == 215);
    if (m_was_skipped)
      Step(0);
    ASSERT_EQ(static_cast<u32>(m_position), positions[i]) << i;
  }
  EXPECT_EQ(m_ended_count, 0);
}

TEST_F(MinusReplayHookTest, SaveStateDuringMatch)
{
  const auto start = MakeGameStart();
  m_memory.CopyToEmu(MATCH, start.match_settings.data(), start.match_settings.size());
  StartMatch(1);
  for (int i = 0; i < 100; ++i)
    Step(i);
  m_frame = 40;
  m_memory.Write_U16(40, RECORDER + 0x30);
  for (int i = 0; i < 100; ++i)
    Step(i);

  const std::vector<std::string> files =
      Common::DoFileSearch(GetReplayDirectory(), FILE_EXTENSION);
  ASSERT_EQ(files.size(), 1u);
  const auto [replay, error] = ReadReplay(files[0]);
  ASSERT_TRUE(replay);
  EXPECT_EQ(replay->end_method, EndMethod::Interrupted);
  EXPECT_EQ(replay->frames.size(), 100u);
}

TEST_F(MinusReplayHookTest, OtherGames)
{
  W32(0x80000000, 0x47414C45);
  const auto start = MakeGameStart();
  m_memory.CopyToEmu(MATCH, start.match_settings.data(), start.match_settings.size());
  StartMatch(1);
  for (int i = 0; i < 100; ++i)
    Step(i);
  HookRecordingStop(m_guard);
  EXPECT_TRUE(Common::DoFileSearch(GetReplayDirectory(), FILE_EXTENSION).empty());
}

namespace
{
constexpr u16 STANDING = 0x00;
constexpr u16 IN_AIR = 0x0E;
constexpr u16 LAUNCHED = 0x45;
constexpr u16 LOST_STOCK = 0xBD;

// Two players who stand still for a minute, 80 apart.
Replay MakeMatch()
{
  Replay replay;
  replay.start = MakeGameStart();
  replay.frames.resize(3600);
  for (Frame& frame : replay.frames)
  {
    frame.after = {{0, false, 0, 3, STANDING, -40.0f, 0.0f, 1.0f, 0.0f},
                   {2, false, 0x30, 3, STANDING, 40.0f, 0.0f, -1.0f, 0.0f}};
  }
  return replay;
}

void Hit(Replay* replay, size_t fighter, u32 frame, float damage, u32 stun)
{
  for (u32 i = frame; i < replay->frames.size(); ++i)
  {
    replay->frames[i].after[fighter].damage += damage;
    if (i < frame + stun)
      replay->frames[i].after[fighter].action = LAUNCHED;
  }
}

// The fighter flies off to the right before that, unless something else is given.
void KnockOut(Replay* replay, size_t fighter, u32 frame, float speed_x = 10, float speed_y = 0)
{
  for (u32 i = 0; i < 20; ++i)
  {
    FighterState& state = replay->frames[frame - 20 + i].after[fighter];
    state.action = LAUNCHED;
    state.x += speed_x * i;
    state.y += speed_y * i;
  }
  for (u32 i = frame; i < replay->frames.size(); ++i)
  {
    FighterState& state = replay->frames[i].after[fighter];
    state.damage = 0;
    --state.stocks;
    if (i < frame + 60)
      state.action = LOST_STOCK;
  }
}
}  // namespace

TEST(MinusReplayMomentsTest, QuietMatch)
{
  EXPECT_TRUE(FindMoments(Replay{}).empty());
  Replay replay = MakeMatch();
  // Two hits with time in between aren't a combo, whatever the damage.
  Hit(&replay, 1, 100, 20, 30);
  Hit(&replay, 1, 200, 20, 30);
  EXPECT_TRUE(FindMoments(replay).empty());
}

TEST(MinusReplayMomentsTest, Combo)
{
  Replay replay = MakeMatch();
  Hit(&replay, 1, 500, 10, 40);
  Hit(&replay, 1, 530, 12, 40);
  Hit(&replay, 1, 573, 15, 40);
  const std::vector<Moment> moments = FindMoments(replay);
  ASSERT_EQ(moments.size(), 1u);
  EXPECT_EQ(moments[0].kind, MomentKind::Combo);
  EXPECT_EQ(moments[0].player, 2);
  EXPECT_EQ(moments[0].other_player, 0);
  EXPECT_EQ(moments[0].combo_hits, 3u);
  EXPECT_FLOAT_EQ(moments[0].combo_damage, 37);
  EXPECT_EQ(moments[0].first_frame, 380u);
  EXPECT_EQ(moments[0].frame, 573u);
  EXPECT_EQ(moments[0].last_frame, 693u);
}

TEST(MinusReplayMomentsTest, KO)
{
  Replay replay = MakeMatch();
  Hit(&replay, 1, 1000, 30, 40);
  Hit(&replay, 1, 1030, 30, 40);
  KnockOut(&replay, 1, 1070);
  const std::vector<Moment> moments = FindMoments(replay);
  // The combo is part of the KO.
  ASSERT_EQ(moments.size(), 1u);
  EXPECT_EQ(moments[0].kind, MomentKind::KO);
  EXPECT_EQ(moments[0].player, 2);
  EXPECT_EQ(moments[0].other_player, 0);
  EXPECT_EQ(moments[0].frame, 1070u);
  EXPECT_EQ(moments[0].side, Side::Right);
  EXPECT_FLOAT_EQ(moments[0].damage, 60);
  EXPECT_FLOAT_EQ(moments[0].combo_damage, 60);
  EXPECT_FALSE(moments[0].is_last_stock);
}

TEST(MinusReplayMomentsTest, SideOfKO)
{
  // Where the last frame before the KO was, from a real match for the first two.
  const std::array<std::pair<std::array<float, 2>, Side>, 4> cases{{
      {{239.5f, 36.5f}, Side::Right},
      {{88.0f, 179.3f}, Side::Top},
      {{-30.0f, -140.0f}, Side::Bottom},
      {{-240.0f, 60.0f}, Side::Left},
  }};
  for (const auto& [position, side] : cases)
  {
    Replay replay = MakeMatch();
    Hit(&replay, 1, 1000, 30, 40);
    KnockOut(&replay, 1, 1040);
    replay.frames[1039].after[1].x = position[0];
    replay.frames[1039].after[1].y = position[1];
    const std::vector<Moment> moments = FindMoments(replay);
    ASSERT_EQ(moments.size(), 1u);
    EXPECT_EQ(moments[0].side, side);
  }
}

TEST(MinusReplayMomentsTest, KindsOfKO)
{
  Replay replay = MakeMatch();
  // Nobody touched player 1.
  KnockOut(&replay, 0, 600);
  // Player 1 is at 130% when taking a stock.
  Hit(&replay, 0, 900, 130, 10);
  Hit(&replay, 1, 1200, 50, 40);
  KnockOut(&replay, 1, 1240);
  // Both at once. For player 1 it's the last stock but one.
  Hit(&replay, 0, 2000, 10, 40);
  Hit(&replay, 1, 2000, 10, 40);
  KnockOut(&replay, 0, 2050);
  KnockOut(&replay, 1, 2080);
  const std::vector<Moment> moments = FindMoments(replay);
  ASSERT_EQ(moments.size(), 3u);
  EXPECT_EQ(moments[0].kind, MomentKind::SelfDestruct);
  EXPECT_EQ(moments[0].player, 0);
  EXPECT_EQ(moments[1].kind, MomentKind::Clutch);
  EXPECT_EQ(moments[1].player, 2);
  EXPECT_FLOAT_EQ(moments[1].other_damage, 130);
  EXPECT_EQ(moments[2].kind, MomentKind::DoubleKO);
  EXPECT_EQ(moments[2].player, 0);
  EXPECT_EQ(moments[2].other_player, 2);
  EXPECT_GT(moments[1].score, moments[0].score);
}

TEST(MinusReplayMomentsTest, Comeback)
{
  Replay replay = MakeMatch();
  Hit(&replay, 0, 300, 20, 40);
  KnockOut(&replay, 0, 340);
  Hit(&replay, 0, 700, 20, 40);
  KnockOut(&replay, 0, 740);
  for (const u32 frame : {1200, 1800, 2400})
  {
    Hit(&replay, 1, frame, 50, 40);
    KnockOut(&replay, 1, frame + 40);
  }
  const std::vector<Moment> moments = FindMoments(replay);
  ASSERT_EQ(moments.size(), 5u);
  EXPECT_EQ(moments[3].kind, MomentKind::KO);
  EXPECT_EQ(moments[4].kind, MomentKind::Comeback);
  EXPECT_TRUE(moments[4].is_last_stock);
  EXPECT_EQ(moments[4].GetStars(), 5);
}

TEST(MinusReplayMomentsTest, CloseCall)
{
  Replay replay = MakeMatch();
  for (u32 i = 1000; i < 1100; ++i)
  {
    FighterState& state = replay.frames[i].after[0];
    state.action = IN_AIR;
    state.x = -40.0f - 2.0f * std::min(i - 1000, 1100 - i);
  }
  const std::vector<Moment> moments = FindMoments(replay);
  ASSERT_EQ(moments.size(), 1u);
  EXPECT_EQ(moments[0].kind, MomentKind::CloseCall);
  EXPECT_EQ(moments[0].player, 0);
  EXPECT_EQ(moments[0].side, Side::Left);
  EXPECT_EQ(moments[0].frame, 1050u);
}

namespace
{
constexpr u16 LYING = 0x4D;
constexpr u32 ATTACK_STARTUP = 5;

struct TestMove
{
  u16 action;
  s8 stick_x = 0;
  s8 stick_y = 0;
};

// The first player uses a move that hits the other one. The stick is relative to the direction that
// the fighter faces, which is right.
void Attack(Replay* replay, u32 frame, const TestMove& move, float damage, u32 stun)
{
  for (u32 i = frame; i < frame + 10; ++i)
    replay->frames[i].after[0].action = move.action;
  replay->frames[frame].inputs[0] = {0x8001, move.stick_x, move.stick_y};
  Hit(replay, 1, frame + ATTACK_STARTUP, damage, stun);
}

Replay MakeMatchWith(u8 character)
{
  Replay replay = MakeMatch();
  replay.start.match_settings[PLAYERS_OFFSET] = character;
  for (Frame& frame : replay.frames)
  {
    frame.port_mask = 1;
    // Zero Suit Samus and Sheik.
    frame.after[0].fighter_kind = character == 0x04 ? 0x18 : character == 0x0F ? 0x0E : 0;
  }
  return replay;
}

const std::map<std::string, TestMove, std::less<>> TEST_MOVES{
    {"jab", {0x24}},
    {"dash attack", {0x26}},
    {"ftilt", {0x27}},
    {"utilt", {0x28}},
    {"dtilt", {0x29}},
    {"fsmash", {0x2C}},
    {"dsmash", {0x2F}},
    {"usmash", {0x32}},
    {"nair", {0x33}},
    {"aerial", {0x33}},
    {"fair", {0x33, 90, 20}},
    {"bair", {0x33, -90, 20}},
    {"uair", {0x33, 20, 90}},
    {"dair", {0x33, 20, -90}},
    {"throw", {0x3C, 90}},
    {"fthrow", {0x3C, 90}},
    {"bthrow", {0x3C, -90}},
    {"uthrow", {0x3C, 0, 90}},
    {"dthrow", {0x3C, 0, -90}},
    {"B", {0x112}},
    {"side B", {0x113}},
    {"up B", {0x114}},
    {"down B", {0x115}},
    {"any", {0x29}},
};
}  // namespace

// Does the shortest version of every chain, with the first move of each choice.
TEST(MinusReplayMomentsTest, EveryFamousChain)
{
  using Condition = FamousChain::Condition;
  EXPECT_EQ(GetFamousChains().size(), 47u);
  for (const FamousChain& chain : GetFamousChains())
  {
    SCOPED_TRACE(chain.name);
    Replay replay =
        MakeMatchWith(chain.character == FamousChain::ANY_FIGHTER ? u8{0x41} : chain.character);
    u32 frame = 1000;
    bool has_ko = false;
    // Otherwise, some are a zero to death too.
    if (chain.condition != Condition::FromZero)
    {
      for (Frame& f : replay.frames)
        f.after[1].damage = 20;
    }
    if (chain.condition == Condition::Lying)
    {
      for (u32 i = frame - 20; i < frame + ATTACK_STARTUP; ++i)
        replay.frames[i].after[1].action = LYING;
    }

    const std::string moves = ReplaceAll(std::string{chain.moves}, "~", ">~");
    for (const std::string& step : SplitString(moves, '>'))
    {
      std::string name{StripWhitespace(SplitString(step, '/')[0])};
      const bool is_read = name.starts_with('~');
      if (is_read)
        name = StripWhitespace(std::string_view{name}.substr(1));
      const size_t side = name.find("KO");
      if (side != name.npos)
      {
        has_ko = true;
        frame += 20;
        const bool is_top = name.ends_with("top");
        const bool is_bottom = name.ends_with("bottom");
        KnockOut(&replay, 1, frame, is_top || is_bottom ? 0 : 10,
                 is_top    ? 10 :
                 is_bottom ? -10 :
                             0);
        if (chain.condition == Condition::BothFall)
          KnockOut(&replay, 0, frame + 30, 0, -10);
        continue;
      }

      const size_t digit = step.find(" x");
      const int count = digit != step.npos ? step[digit + 2] - '0' : 1;
      name = name.substr(0, name.find(" x"));
      if (is_read)
      {
        for (u32 i = frame; i < frame + 20; ++i)
          replay.frames[i].after[1].action = LYING;
        frame += 20;
      }
      for (int i = 0; i < count; ++i)
      {
        if (name == "footstool")
        {
          for (u32 j = 0; j < 30; ++j)
            replay.frames[frame + j].after[1].action = 0x6E;
        }
        else
        {
          ASSERT_TRUE(TEST_MOVES.contains(name)) << name;
          Attack(&replay, frame, TEST_MOVES.find(name)->second, 8, 28);
        }
        frame += 30;
      }
    }
    if (chain.condition == Condition::OffStage || chain.condition == Condition::EarlyOffStage)
    {
      for (u32 i = frame - 50 + ATTACK_STARTUP; i < frame; ++i)
        replay.frames[i].after[1].x += 100;
    }

    std::vector<Moment> moments = FindMoments(replay);
    ASSERT_EQ(moments.size(), 1u);
    EXPECT_EQ(moments[0].chain, chain.name) << moments[0].chain_moves;
    EXPECT_EQ(moments[0].kind, chain.condition == Condition::BothFall ? MomentKind::DoubleKO :
                               has_ko                                 ? MomentKind::KO :
                                                                        MomentKind::Combo);
  }
}

TEST(MinusReplayMomentsTest, ChainMoves)
{
  constexpr TestMove FAIR{0x33, 90, 0};
  constexpr TestMove DAIR{0x33, 0, -90};
  const auto make_ken_combo = [&] {
    Replay replay = MakeMatchWith(0x13);
    Attack(&replay, 1000, FAIR, 10, 28);
    Attack(&replay, 1030, FAIR, 10, 28);
    // One other hit in between is fine.
    Attack(&replay, 1060, {0x24}, 3, 28);
    Attack(&replay, 1090, DAIR, 12, 28);
    KnockOut(&replay, 1, 1140, 0, -10);
    return replay;
  };
  Replay replay = make_ken_combo();
  std::vector<Moment> moments = FindMoments(replay);
  ASSERT_EQ(moments.size(), 1u);
  EXPECT_EQ(moments[0].chain, "Ken Combo");
  EXPECT_EQ(moments[0].chain_moves, "fair > fair > jab > dair");
  EXPECT_EQ(moments[0].side, Side::Bottom);
  EXPECT_FLOAT_EQ(moments[0].combo_damage, 35);

  // Facing the other way, the same stick is a back air.
  for (Frame& frame : replay.frames)
    frame.after[0].facing = -1;
  moments = FindMoments(replay);
  ASSERT_EQ(moments.size(), 1u);
  EXPECT_EQ(moments[0].chain, "Zero to death");
  EXPECT_EQ(moments[0].chain_moves, "bair > bair > jab > dair");

  // Nobody knows which aerials a CPU uses.
  replay = make_ken_combo();
  for (Frame& frame : replay.frames)
    frame.port_mask = 0;
  moments = FindMoments(replay);
  ASSERT_EQ(moments.size(), 1u);
  EXPECT_EQ(moments[0].chain, "Zero to death");
  EXPECT_EQ(moments[0].chain_moves, "aerial > aerial > jab > aerial");

  // Someone else doesn't get the name of Ken's combo.
  replay = make_ken_combo();
  Hit(&replay, 1, 500, 40, 5);
  replay.start.match_settings[PLAYERS_OFFSET] = 0x41;
  moments = FindMoments(replay);
  ASSERT_EQ(moments.size(), 1u);
  EXPECT_EQ(moments[0].chain, "Spike finish");
}

TEST(MinusReplayMomentsTest, MovesWithSeveralHits)
{
  Replay replay = MakeMatchWith(0x0F);
  // One move that hits three times isn't a tilt lock.
  for (const u32 delay : {0, 5, 10})
    Hit(&replay, 1, 1005 + delay, 10, 28);
  for (u32 i = 1000; i < 1030; ++i)
    replay.frames[i].after[0].action = 0x27;
  Attack(&replay, 1035, {0x29}, 5, 28);
  std::vector<Moment> moments = FindMoments(replay);
  ASSERT_EQ(moments.size(), 1u);
  EXPECT_EQ(moments[0].chain, "");
  EXPECT_EQ(moments[0].combo_hits, 4u);
}

TEST(MinusReplayMomentsTest, TechChase)
{
  const auto make_match = [](u16 action) {
    Replay replay = MakeMatchWith(0x41);
    for (const u32 frame : {1000, 1060, 1120})
    {
      // With a pummel before each throw.
      for (u32 i = frame - 10; i < frame; ++i)
      {
        replay.frames[i].after[0].action = 0x39;
        replay.frames[i].after[1].action = 0x3E;
      }
      Hit(&replay, 1, frame - 5, 1, 10);
      Attack(&replay, frame, {0x3C, 90}, 8, 14);
      for (u32 i = frame + 20; i < frame + 45; ++i)
        replay.frames[i].after[1].action = action;
    }
    return replay;
  };
  std::vector<Moment> moments = FindMoments(make_match(0x61));
  ASSERT_EQ(moments.size(), 1u);
  EXPECT_EQ(moments[0].chain, "Tech chase");
  EXPECT_EQ(moments[0].chain_moves, "fthrow ~ fthrow ~ fthrow");
  EXPECT_FLOAT_EQ(moments[0].combo_damage, 27);

  // It doesn't count if the opponent just stood there.
  EXPECT_TRUE(FindMoments(make_match(STANDING)).empty());
}

TEST(MinusReplayMomentsTest, FlameChoke)
{
  constexpr u16 CHOKED = 0xEA;
  Replay replay = MakeMatchWith(0x16);
  // If both fall, there's no damage at all.
  for (u32 i = 1000; i < 1060; ++i)
  {
    replay.frames[i].after[0].action = i < 1010 ? 0x113 : 0x118;
    if (i >= 1010)
      replay.frames[i].after[1].action = CHOKED;
  }
  KnockOut(&replay, 1, 1080, 0, -10);
  KnockOut(&replay, 0, 1090, 0, -10);
  const std::vector<Moment> moments = FindMoments(replay);
  ASSERT_EQ(moments.size(), 1u);
  EXPECT_EQ(moments[0].chain, "Ganoncide");
  EXPECT_EQ(moments[0].kind, MomentKind::DoubleKO);
}

TEST(MinusReplayMomentsTest, WomboCombo)
{
  Replay replay = MakeMatch();
  // Players 1 and 2 against player 3.
  u8* const players = &replay.start.match_settings[PLAYERS_OFFSET];
  players[PLAYER_SIZE + 1] = 0;
  players[2 * PLAYER_SIZE + 0xB] = 1;
  for (Frame& frame : replay.frames)
    frame.after.push_back({1, false, 0, 3, STANDING, 0.0f, 0.0f, 1.0f, 0.0f});
  for (const u32 frame : {1000, 1030, 1060})
    Hit(&replay, 1, frame, 30, 40);
  KnockOut(&replay, 1, 1110);
  std::vector<Moment> moments = FindMoments(replay);
  ASSERT_EQ(moments.size(), 1u);
  EXPECT_EQ(moments[0].chain, "Wombo Combo");

  // Everyone for themselves.
  players[PLAYER_SIZE + 0xB] = 2;
  moments = FindMoments(replay);
  ASSERT_EQ(moments.size(), 1u);
  EXPECT_EQ(moments[0].chain, "");
}

namespace
{
constexpr u16 NAIR_ANIMATION = 0x62;
constexpr u16 FAIR_ANIMATION = 0x63;
constexpr u16 UAIR_ANIMATION = 0x65;
constexpr u16 DAIR_ANIMATION = 0x66;
constexpr u16 DOWN_THROW_ANIMATION = 0x75;

// Like MakeMatch, but as a recording since version 1.3.0, and without humans. after[i] is player i.
Replay MakeNewMatch(u8 player_count)
{
  Replay replay = MakeMatch();
  u8* const players = &replay.start.match_settings[PLAYERS_OFFSET];
  for (u8 i = 0; i < player_count; ++i)
  {
    players[i * PLAYER_SIZE] = 0x41;
    players[i * PLAYER_SIZE + 1] = 1;
    players[i * PLAYER_SIZE + 0xB] = i;
  }
  for (Frame& frame : replay.frames)
  {
    frame.after.clear();
    for (u8 i = 0; i < player_count; ++i)
    {
      FighterState& state = frame.after.emplace_back();
      state = {i, false, 0x30, 3, STANDING, i * 20.0f, 0.0f, 1.0f, 0.0f};
      state.animation = 0;
      state.hit_source = HitSource::None;
    }
  }
  return replay;
}

struct NewMove
{
  u16 action;
  u16 animation = 0;
};

void UseMove(Replay* replay, size_t fighter, u32 frame, const NewMove& move)
{
  for (u32 i = frame; i < frame + 10; ++i)
  {
    FighterState& state = replay->frames[i].after[fighter];
    state.action = move.action;
    state.animation = move.animation;
    state.animation_frame = static_cast<float>(i - frame);
  }
}

void HitBy(Replay* replay, size_t fighter, u32 frame, u8 attacker, HitSource source, float damage)
{
  Hit(replay, fighter, frame, damage, 28);
  // Here, the game only says it a frame later.
  for (u32 i = frame + 1; i < replay->frames.size(); ++i)
  {
    replay->frames[i].after[fighter].hit_source = source;
    replay->frames[i].after[fighter].hit_by = attacker;
  }
}

void NewAttack(Replay* replay, size_t attacker, size_t fighter, u32 frame, const NewMove& move,
               float damage)
{
  UseMove(replay, attacker, frame, move);
  HitBy(replay, fighter, frame + ATTACK_STARTUP, static_cast<u8>(attacker), HitSource::Fighter,
        damage);
}
}  // namespace

TEST(MinusReplayMomentsTest, ExactMoves)
{
  // Computer players don't press anything, but the animation says which aerial it is.
  Replay replay = MakeNewMatch(2);
  replay.start.match_settings[PLAYERS_OFFSET] = 0x13;
  NewAttack(&replay, 0, 1, 1000, {0x33, FAIR_ANIMATION}, 10);
  NewAttack(&replay, 0, 1, 1030, {0x33, DAIR_ANIMATION}, 10);
  KnockOut(&replay, 1, 1080, 0, -10);
  std::vector<Moment> moments = FindMoments(replay);
  ASSERT_EQ(moments.size(), 1u);
  EXPECT_EQ(moments[0].chain, "Ken Combo");
  EXPECT_EQ(moments[0].chain_moves, "fair > dair");

  // The same move again, without anything in between.
  replay = MakeNewMatch(2);
  replay.start.match_settings[PLAYERS_OFFSET] = 0x06;
  for (const u32 frame : {1000, 1010, 1020})
    NewAttack(&replay, 0, 1, frame, {0x28, 0x54}, 5);
  NewAttack(&replay, 0, 1, 1030, {0x33, UAIR_ANIMATION}, 5);
  moments = FindMoments(replay);
  ASSERT_EQ(moments.size(), 1u);
  EXPECT_EQ(moments[0].chain, "Kirby's up tilts");
  EXPECT_EQ(moments[0].chain_moves, "utilt > utilt > utilt > uair");
}

TEST(MinusReplayMomentsTest, AttackersInLargerMatches)
{
  Replay replay = MakeNewMatch(4);
  replay.start.match_settings[PLAYERS_OFFSET + 2 * PLAYER_SIZE] = 0x1C;
  for (Frame& frame : replay.frames)
    frame.after[2].damage = 130;
  // Player 2 hits in between, and player 1 attacks nobody.
  NewAttack(&replay, 2, 3, 1000, {0x3C, DOWN_THROW_ANIMATION}, 10);
  NewAttack(&replay, 1, 3, 1015, {0x24}, 2);
  UseMove(&replay, 0, 1020, {0x29});
  NewAttack(&replay, 2, 3, 1030, {0x33, UAIR_ANIMATION}, 10);
  KnockOut(&replay, 3, 1080, 0, 10);
  // A combo by one player, and one by two.
  NewAttack(&replay, 0, 1, 2000, {0x29}, 15);
  NewAttack(&replay, 0, 1, 2030, {0x2C}, 15);
  NewAttack(&replay, 0, 1, 2500, {0x29}, 15);
  NewAttack(&replay, 2, 1, 2530, {0x2C}, 15);
  std::vector<Moment> moments = FindMoments(replay);
  ASSERT_EQ(moments.size(), 3u);
  EXPECT_EQ(moments[0].kind, MomentKind::Clutch);
  EXPECT_EQ(moments[0].player, 3);
  EXPECT_EQ(moments[0].other_player, 2);
  EXPECT_EQ(moments[0].chain, "Hoo-Hah");
  EXPECT_EQ(moments[0].chain_moves, "dthrow > uair");
  EXPECT_EQ(moments[0].combo_hits, 3u);
  EXPECT_EQ(moments[1].other_player, 0);
  EXPECT_FALSE(moments[2].other_player.has_value());

  // Without the new fields, all of that is unknown.
  for (Frame& frame : replay.frames)
  {
    for (FighterState& state : frame.after)
    {
      state.animation = NO_ANIMATION;
      state.hit_source = HitSource::Unknown;
      state.hit_by = NO_PLAYER;
    }
  }
  moments = FindMoments(replay);
  ASSERT_EQ(moments.size(), 3u);
  for (const Moment& moment : moments)
  {
    EXPECT_FALSE(moment.other_player.has_value());
    EXPECT_EQ(moment.chain, "");
  }
}

TEST(MinusReplayMomentsTest, HitSources)
{
  // A projectile hits while its owner does something else.
  Replay replay = MakeNewMatch(3);
  UseMove(&replay, 0, 1000, {0x112});
  UseMove(&replay, 0, 1030, {0x33, NAIR_ANIMATION});
  HitBy(&replay, 1, 1035, 0, HitSource::Projectile, 10);
  NewAttack(&replay, 0, 1, 1045, {0x3C, DOWN_THROW_ANIMATION}, 10);
  NewAttack(&replay, 0, 1, 1070, {0x3C, DOWN_THROW_ANIMATION}, 10);
  NewAttack(&replay, 0, 1, 1095, {0x3C, DOWN_THROW_ANIMATION}, 10);
  // An item could be anything.
  HitBy(&replay, 1, 1120, 0, HitSource::Item, 10);
  KnockOut(&replay, 1, 1160);
  std::vector<Moment> moments = FindMoments(replay);
  ASSERT_EQ(moments.size(), 1u);
  EXPECT_EQ(moments[0].chain, "Zero to death");
  EXPECT_EQ(moments[0].chain_moves, "B > dthrow > dthrow > dthrow > ?");

  // The stage is nobody's move, but player 1 caused it.
  replay = MakeNewMatch(2);
  NewAttack(&replay, 0, 1, 1000, {0x29}, 10);
  HitBy(&replay, 1, 1030, NO_PLAYER, HitSource::Stage, 10);
  KnockOut(&replay, 1, 1070);
  moments = FindMoments(replay);
  ASSERT_EQ(moments.size(), 1u);
  EXPECT_EQ(moments[0].kind, MomentKind::KO);
  EXPECT_EQ(moments[0].other_player, 0);

  // Only the stage.
  replay = MakeNewMatch(2);
  HitBy(&replay, 1, 1030, NO_PLAYER, HitSource::Stage, 10);
  KnockOut(&replay, 1, 1070);
  moments = FindMoments(replay);
  ASSERT_EQ(moments.size(), 1u);
  EXPECT_EQ(moments[0].kind, MomentKind::KO);
  EXPECT_FALSE(moments[0].other_player.has_value());

  // Their own bomb.
  replay = MakeNewMatch(2);
  HitBy(&replay, 1, 1030, 1, HitSource::Item, 10);
  KnockOut(&replay, 1, 1070);
  moments = FindMoments(replay);
  ASSERT_EQ(moments.size(), 1u);
  EXPECT_EQ(moments[0].kind, MomentKind::SelfDestruct);
}

TEST(MinusReplayMomentsTest, FootstoolInLargerMatch)
{
  Replay replay = MakeNewMatch(3);
  NewAttack(&replay, 2, 0, 1000, {0x29}, 5);
  for (u32 i = 1030; i < 1060; ++i)
  {
    replay.frames[i].after[2].action = 0x6D;
    replay.frames[i].after[0].action = 0x70;
  }
  NewAttack(&replay, 2, 0, 1055, {0x33, DAIR_ANIMATION}, 5);
  const std::vector<Moment> moments = FindMoments(replay);
  ASSERT_EQ(moments.size(), 1u);
  EXPECT_EQ(moments[0].chain, "Footstool combo");
  EXPECT_EQ(moments[0].chain_moves, "dtilt > footstool > dair");
  EXPECT_EQ(moments[0].other_player, 2);
}

TEST(MinusReplayMomentsTest, Teams)
{
  const auto make_match = [](size_t second_attacker) {
    Replay replay = MakeNewMatch(3);
    // Players 1 and 2 against player 3.
    replay.start.match_settings[PLAYERS_OFFSET + PLAYER_SIZE + 0xB] = 0;
    NewAttack(&replay, 0, 2, 1000, {0x29}, 40);
    NewAttack(&replay, second_attacker, 2, 1030, {0x2C}, 40);
    KnockOut(&replay, 2, 1080);
    return replay;
  };
  std::vector<Moment> moments = FindMoments(make_match(1));
  ASSERT_EQ(moments.size(), 1u);
  EXPECT_EQ(moments[0].chain, "Wombo Combo");
  EXPECT_EQ(moments[0].other_player, 1);
  // Nobody helped.
  moments = FindMoments(make_match(0));
  ASSERT_EQ(moments.size(), 1u);
  EXPECT_EQ(moments[0].chain, "");
}

TEST(MinusReplayMomentsTest, ComebackInLargerMatch)
{
  const auto make_match = [](bool has_other_opponent) {
    Replay replay = MakeNewMatch(3);
    for (const u32 frame : {300, 700})
      KnockOut(&replay, 0, frame);
    for (Frame& frame : replay.frames)
      frame.after[1].stocks = has_other_opponent ? 1 : 0;
    for (const u32 frame : {1200, 1800, 2400})
    {
      NewAttack(&replay, 0, 2, frame - 40, {0x29}, 50);
      KnockOut(&replay, 2, frame);
    }
    return replay;
  };
  std::vector<Moment> moments = FindMoments(make_match(false));
  ASSERT_EQ(moments.size(), 5u);
  EXPECT_EQ(moments[3].kind, MomentKind::KO);
  EXPECT_EQ(moments[4].kind, MomentKind::Comeback);
  // The match isn't over.
  moments = FindMoments(make_match(true));
  ASSERT_EQ(moments.size(), 5u);
  EXPECT_EQ(moments[4].kind, MomentKind::KO);
}
