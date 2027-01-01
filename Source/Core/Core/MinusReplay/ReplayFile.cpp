// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "Core/MinusReplay/ReplayFile.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <span>
#include <string_view>

#include <fmt/format.h>

#include "Common/FileUtil.h"
#include "Common/StringUtil.h"
#include "Common/Swap.h"

namespace MinusReplay
{
namespace
{
// {"raw": [$U#l<size>
constexpr std::array<u8, 11> FILE_HEADER{'{', 'U', 3, 'r', 'a', 'w', '[', '$', 'U', '#', 'l'};
constexpr size_t RAW_START = FILE_HEADER.size() + sizeof(u32);
constexpr std::array<u8, 11> METADATA_HEADER{'U', 8, 'm', 'e', 't', 'a', 'd', 'a', 't', 'a', '{'};

constexpr u32 GAME_START_MAGIC = 0x424D4E53;  // "BMNS"

constexpr size_t STAGE_NAME_SIZE = 32;
constexpr size_t MEMORY_BLOCK_SIZE = 512;

constexpr u16 GAME_START_SIZE = 4 + 4 + MATCH_SETTINGS_SIZE + RULES_SIZE + 2 + 2 + STAGE_NAME_SIZE;
constexpr u16 GAME_MEMORY_SIZE = 1 + 4 + 2 + MEMORY_BLOCK_SIZE;
constexpr u16 FRAME_START_SIZE = 4 + 4 + 4 + 1;
constexpr u16 PRE_FRAME_SIZE = 4 + 1 + 1 + 2 + 4 + 4 + 4 + 4 + 8;
constexpr u16 POST_FRAME_SIZE = 4 + 1 + 1 + 1 + 1 + 2 + 4 + 4 + 4 + 4 + 2 + 4 + 1 + 1 + 1;
constexpr u16 SYNC_COMMAND_SIZE = 4 + 1 + 2;
constexpr u16 FRAME_BOOKEND_SIZE = 4 + 4;
constexpr u16 FRAME_MEMORY_SIZE = 4 + 1 + 4 + 2 + MAX_FRAME_MEMORY_SIZE;
constexpr u16 GAME_END_SIZE = 1;

constexpr std::array<std::pair<Command, u16>, 9> EVENT_SIZES{{
    {Command::GameStart, GAME_START_SIZE},
    {Command::PreFrame, PRE_FRAME_SIZE},
    {Command::PostFrame, POST_FRAME_SIZE},
    {Command::GameEnd, GAME_END_SIZE},
    {Command::FrameStart, FRAME_START_SIZE},
    {Command::FrameBookend, FRAME_BOOKEND_SIZE},
    {Command::GameMemory, GAME_MEMORY_SIZE},
    {Command::SyncCommand, SYNC_COMMAND_SIZE},
    {Command::FrameMemory, FRAME_MEMORY_SIZE},
}};

// Frames are written to disk in chunks of this size.
constexpr size_t FLUSH_SIZE = 0x4000;

// Offsets in the match settings.
constexpr size_t STAGE_OFFSET = 0x1A;
constexpr size_t SEED_OFFSET = 0x54;
constexpr size_t PLAYERS_OFFSET = 0x98;
constexpr size_t PLAYER_SIZE = 0x5C;
constexpr size_t PLAYER_TAG_OFFSET = 0xC;
constexpr size_t PLAYER_TAG_LENGTH = 6;

template <typename T>
T ReadBE(const u8* data)
{
  T value;
  std::memcpy(&value, data, sizeof(T));
  return Common::FromBigEndian(value);
}

class ByteWriter
{
public:
  explicit ByteWriter(std::vector<u8>& out) : m_out(out) {}

  template <typename T>
  void Put(T value)
  {
    if constexpr (std::is_same_v<T, float>)
    {
      Put(std::bit_cast<u32>(value));
    }
    else if constexpr (std::is_enum_v<T>)
    {
      Put(std::to_underlying(value));
    }
    else
    {
      const T swapped = Common::FromBigEndian(value);
      PutBytes({reinterpret_cast<const u8*>(&swapped), sizeof(T)});
    }
  }

  void PutBytes(std::span<const u8> bytes) { m_out.insert(m_out.end(), bytes.begin(), bytes.end()); }
  void PutText(std::string_view text)
  {
    PutBytes({reinterpret_cast<const u8*>(text.data()), text.size()});
  }

  // UBJSON
  void PutKey(std::string_view key)
  {
    Put<u8>('U');
    Put(static_cast<u8>(key.size()));
    PutText(key);
  }
  void PutString(std::string_view text)
  {
    Put<u8>('S');
    PutKey(text);
  }
  void PutInt(s32 value)
  {
    Put<u8>('l');
    Put(value);
  }

private:
  std::vector<u8>& m_out;
};

// Reads zeroes past the end, for fields that the version that wrote the file didn't have.
class ByteReader
{
public:
  explicit ByteReader(std::span<const u8> data) : m_data(data) {}

  template <typename T>
  T Get()
  {
    if constexpr (std::is_same_v<T, float>)
    {
      return std::bit_cast<float>(Get<u32>());
    }
    else
    {
      T value{};
      GetBytes({reinterpret_cast<u8*>(&value), sizeof(T)});
      return Common::FromBigEndian(value);
    }
  }

  void GetBytes(std::span<u8> out)
  {
    const size_t size = std::min(out.size(), m_data.size());
    std::copy_n(m_data.begin(), size, out.begin());
    std::fill(out.begin() + size, out.end(), u8{0});
    m_data = m_data.subspan(size);
  }

  // The rest would be fields that the file's version doesn't have.
  bool IsAtEnd() const { return m_data.empty(); }

private:
  std::span<const u8> m_data;
};

std::vector<u8> EncodeEventPayloads()
{
  std::vector<u8> out;
  ByteWriter writer{out};
  writer.Put(Command::EventPayloads);
  writer.Put(static_cast<u8>(1 + EVENT_SIZES.size() * 3));
  for (const auto& [command, size] : EVENT_SIZES)
  {
    writer.Put(command);
    writer.Put(size);
  }
  return out;
}

void EncodeGameStart(ByteWriter& writer, const GameStart& start)
{
  writer.Put(Command::GameStart);
  writer.Put(GAME_START_MAGIC);
  writer.PutBytes(start.version);
  writer.Put<u8>(0);
  writer.PutBytes(start.match_settings);
  writer.PutBytes(start.rules);
  writer.Put(start.alternate_stage);
  writer.Put(start.initial_process_count);
  std::array<u8, STAGE_NAME_SIZE> stage_name{};
  std::copy_n(start.stage_name.begin(), std::min(start.stage_name.size(), STAGE_NAME_SIZE - 1),
              stage_name.begin());
  writer.PutBytes(stage_name);
}

std::optional<GameStart> DecodeGameStart(std::span<const u8> payload)
{
  ByteReader reader{payload};
  if (reader.Get<u32>() != GAME_START_MAGIC)
    return std::nullopt;
  GameStart start;
  reader.GetBytes(start.version);
  reader.Get<u8>();
  reader.GetBytes(start.match_settings);
  reader.GetBytes(start.rules);
  start.alternate_stage = reader.Get<u16>();
  start.initial_process_count = reader.Get<u16>();
  std::array<u8, STAGE_NAME_SIZE> stage_name;
  reader.GetBytes(stage_name);
  start.stage_name.assign(stage_name.begin(), std::ranges::find(stage_name, u8{0}));
  return start;
}

struct RawEvent
{
  Command command;
  std::span<const u8> payload;
};

// Splits the raw array into events.
class EventStream
{
public:
  explicit EventStream(std::span<const u8> raw) : m_data(raw)
  {
    if (m_data.size() < 2 || m_data[0] != std::to_underlying(Command::EventPayloads))
      return;
    const size_t size = 1 + m_data[1];
    if (m_data.size() < size)
      return;
    for (size_t i = 2; i + 3 <= size; i += 3)
      m_sizes[m_data[i]] = ReadBE<u16>(&m_data[i + 1]);
    m_data = m_data.subspan(size);
    m_valid = true;
  }

  bool IsValid() const { return m_valid; }

  // Returns nothing at the end of the data, or when the last event was cut off.
  std::optional<RawEvent> Next()
  {
    if (!m_valid || m_data.empty())
      return std::nullopt;
    const auto it = m_sizes.find(m_data[0]);
    if (it == m_sizes.end() || m_data.size() < size_t{1} + it->second)
      return std::nullopt;
    const RawEvent event{static_cast<Command>(m_data[0]), m_data.subspan(1, it->second)};
    m_data = m_data.subspan(size_t{1} + it->second);
    return event;
  }

private:
  std::span<const u8> m_data;
  std::map<u8, u16> m_sizes;
  bool m_valid = false;
};

// Reads the few kinds of UBJSON values that Writer puts in the metadata, and skips other ones.
class MetadataReader
{
public:
  explicit MetadataReader(std::span<const u8> data) : m_data(data) {}

  std::optional<Metadata> Read()
  {
    if (m_data.size() < METADATA_HEADER.size() ||
        !std::equal(METADATA_HEADER.begin(), METADATA_HEADER.end(), m_data.begin()))
    {
      return std::nullopt;
    }
    m_data = m_data.subspan(METADATA_HEADER.size());

    Metadata metadata;
    while (!m_data.empty() && m_data[0] != '}')
    {
      const auto key = ReadKey();
      if (!key || !ReadValue(*key, &metadata, 0))
        return std::nullopt;
    }
    return metadata;
  }

private:
  std::optional<std::string> ReadKey()
  {
    if (m_data.size() < 2 || m_data[0] != 'U' || m_data.size() < size_t{2} + m_data[1])
      return std::nullopt;
    const auto text = m_data.subspan(2, m_data[1]);
    m_data = m_data.subspan(size_t{2} + m_data[1]);
    return std::string{text.begin(), text.end()};
  }

  bool ReadValue(const std::string& key, Metadata* metadata, int depth)
  {
    if (m_data.empty() || depth > 8)
      return false;
    const u8 type = m_data[0];
    m_data = m_data.subspan(1);
    switch (type)
    {
    case 'S':
    {
      const auto text = ReadKey();
      if (text && depth == 0 && key == "startAt")
        metadata->start_at = *text;
      return text.has_value();
    }
    case 'l':
    {
      if (m_data.size() < sizeof(s32))
        return false;
      const s32 value = ReadBE<s32>(m_data.data());
      if (depth == 0 && key == "lastFrame")
        metadata->last_frame = value;
      else if (depth == 0 && key == "debugMode")
        metadata->used_debug_mode = value != 0;
      m_data = m_data.subspan(sizeof(s32));
      return true;
    }
    case '{':
      while (!m_data.empty() && m_data[0] != '}')
      {
        const auto inner_key = ReadKey();
        if (!inner_key || !ReadValue(*inner_key, metadata, depth + 1))
          return false;
      }
      if (m_data.empty())
        return false;
      m_data = m_data.subspan(1);
      return true;
    default:
      return false;
    }
  }

  std::span<const u8> m_data;
};

// The size is 0 while the file is being written. In that case the data goes on until the end.
std::optional<u64> GetRawSize(std::span<const u8> file_start, u64 file_size)
{
  if (file_start.size() < RAW_START ||
      !std::equal(FILE_HEADER.begin(), FILE_HEADER.end(), file_start.begin()))
  {
    return std::nullopt;
  }
  const u64 available = file_size - RAW_START;
  const u64 size = ReadBE<u32>(&file_start[FILE_HEADER.size()]);
  return size == 0 ? available : std::min(size, available);
}
}  // namespace

u32 GameStart::GetSeed() const
{
  return ReadBE<u32>(&match_settings[SEED_OFFSET]);
}

u16 GameStart::GetStage() const
{
  return ReadBE<u16>(&match_settings[STAGE_OFFSET]);
}

std::vector<PlayerInfo> GameStart::GetPlayers() const
{
  std::vector<PlayerInfo> players;
  for (size_t i = 0; i < PLAYER_COUNT; ++i)
  {
    const u8* const data = &match_settings[PLAYERS_OFFSET + i * PLAYER_SIZE];
    // 0 is a human, 1 is a CPU, 3 is nobody.
    if (data[1] > 1)
      continue;

    PlayerInfo player;
    player.index = static_cast<u8>(i);
    player.character = data[0];
    player.is_cpu = data[1] == 1;
    player.stocks = data[4];
    player.color = data[5];
    player.team = data[0xB];

    std::u16string tag;
    for (size_t j = 0; j < PLAYER_TAG_LENGTH; ++j)
    {
      const u16 c = ReadBE<u16>(&data[PLAYER_TAG_OFFSET + j * 2]);
      if (c == 0)
        break;
      tag.push_back(static_cast<char16_t>(c));
    }
    player.tag = UTF16ToUTF8(tag);
    players.push_back(std::move(player));
  }
  return players;
}

Writer::Writer(std::string path, const GameStart& start, const std::vector<MemoryBlock>& memory,
               std::string start_at)
    : m_path(std::move(path)), m_start_at(std::move(start_at)), m_players(start.GetPlayers()),
      m_file(m_path, "wb")
{
  m_file.WriteArray(FILE_HEADER);
  constexpr std::array<u8, 4> unknown_size{};
  m_file.WriteArray(unknown_size);

  m_buffer = EncodeEventPayloads();
  ByteWriter writer{m_buffer};
  EncodeGameStart(writer, start);
  for (const MemoryBlock& block : memory)
  {
    for (size_t offset = 0; offset < block.data.size(); offset += MEMORY_BLOCK_SIZE)
    {
      std::array<u8, MEMORY_BLOCK_SIZE> data{};
      const size_t size = std::min(block.data.size() - offset, MEMORY_BLOCK_SIZE);
      std::copy_n(block.data.begin() + offset, size, data.begin());
      writer.Put(Command::GameMemory);
      writer.Put(block.kind);
      writer.Put(static_cast<u32>(block.address + offset));
      writer.Put(static_cast<u16>(size));
      writer.PutBytes(data);
    }
  }
  Flush();
}

Writer::~Writer()
{
  Finish(EndMethod::Interrupted);
}

void Writer::Flush()
{
  m_file.WriteBytes(m_buffer.data(), m_buffer.size());
  m_file.Flush();
  m_raw_size += m_buffer.size();
  m_buffer.clear();
}

void Writer::WriteFrame(const Frame& frame)
{
  if (!m_file.IsOpen())
    return;

  const s32 number = m_frame_count++;
  ByteWriter writer{m_buffer};

  writer.Put(Command::FrameStart);
  writer.Put(number);
  writer.Put(frame.seed);
  writer.Put(frame.scene_frame);
  writer.Put(frame.port_mask);

  // Every port gets an event, even without a fighter, because playback needs all the inputs.
  for (u8 port = 0; port < PLAYER_COUNT; ++port)
  {
    const auto is_fighter = [port](const FighterState& f) { return f.player == port; };
    auto fighter = std::ranges::find_if(frame.before, is_fighter);
    if (port >= PORT_COUNT && fighter == frame.before.end())
      continue;
    do
    {
      const FighterState state = fighter != frame.before.end() ? *fighter : FighterState{};
      const GameInput input = port < PORT_COUNT ? frame.inputs[port] : GameInput{};
      const ControllerInput controller =
          port < PORT_COUNT ? frame.controllers[port] : ControllerInput{};
      writer.Put(Command::PreFrame);
      writer.Put(number);
      writer.Put(port);
      writer.Put(static_cast<u8>(state.is_follower));
      writer.Put(state.action);
      writer.Put(state.x);
      writer.Put(state.y);
      writer.Put(state.facing);
      writer.Put(input.buttons);
      writer.Put(input.stick_x);
      writer.Put(input.stick_y);
      writer.Put(controller.buttons);
      writer.Put(controller.stick_x);
      writer.Put(controller.stick_y);
      writer.Put(controller.c_stick_x);
      writer.Put(controller.c_stick_y);
      writer.Put(controller.trigger_l);
      writer.Put(controller.trigger_r);
      if (fighter != frame.before.end())
        fighter = std::find_if(fighter + 1, frame.before.end(), is_fighter);
    } while (fighter != frame.before.end());
  }

  for (const SyncCommand& command : frame.commands)
  {
    writer.Put(Command::SyncCommand);
    writer.Put(number);
    writer.Put(command.command);
    writer.Put(command.argument);
  }

  for (const MemoryBlock& block : frame.memory)
  {
    std::array<u8, MAX_FRAME_MEMORY_SIZE> data{};
    const size_t size = std::min(block.data.size(), data.size());
    std::copy_n(block.data.begin(), size, data.begin());
    writer.Put(Command::FrameMemory);
    writer.Put(number);
    writer.Put(block.kind);
    writer.Put(block.address);
    writer.Put(static_cast<u16>(size));
    writer.PutBytes(data);
  }

  for (const FighterState& fighter : frame.after)
  {
    writer.Put(Command::PostFrame);
    writer.Put(number);
    writer.Put(fighter.player);
    writer.Put(static_cast<u8>(fighter.is_follower));
    writer.Put(fighter.fighter_kind);
    writer.Put(fighter.stocks);
    writer.Put(fighter.action);
    writer.Put(fighter.x);
    writer.Put(fighter.y);
    writer.Put(fighter.facing);
    writer.Put(fighter.damage);
    writer.Put(fighter.animation);
    writer.Put(fighter.animation_frame);
    writer.Put(fighter.hit_source);
    writer.Put(fighter.hit_by);
    writer.Put(static_cast<u8>(fighter.is_hit_by_follower));
  }

  writer.Put(Command::FrameBookend);
  writer.Put(number);
  writer.Put(number);

  if (m_buffer.size() >= FLUSH_SIZE)
    Flush();
}

bool Writer::Finish(EndMethod end_method)
{
  if (!m_file.IsOpen())
    return false;

  ByteWriter writer{m_buffer};
  writer.Put(Command::GameEnd);
  writer.Put(end_method);
  Flush();

  // Not part of the raw array.
  writer.PutBytes(METADATA_HEADER);
  writer.PutKey("startAt");
  writer.PutString(m_start_at);
  writer.PutKey("lastFrame");
  writer.PutInt(m_frame_count - 1);
  if (m_used_debug_mode)
  {
    writer.PutKey("debugMode");
    writer.PutInt(1);
  }
  writer.PutKey("players");
  writer.Put<u8>('{');
  for (const PlayerInfo& player : m_players)
  {
    writer.PutKey(fmt::format("{}", player.index));
    writer.Put<u8>('{');
    writer.PutKey("characters");
    writer.Put<u8>('{');
    writer.PutKey(fmt::format("{}", player.character));
    writer.PutInt(m_frame_count);
    writer.Put<u8>('}');
    writer.PutKey("names");
    writer.Put<u8>('{');
    if (!player.tag.empty())
    {
      writer.PutKey("tag");
      writer.PutString(player.tag);
    }
    writer.Put<u8>('}');
    writer.Put<u8>('}');
  }
  writer.Put<u8>('}');
  writer.PutKey("playedOn");
  writer.PutString("dolphin");
  writer.PutKey("game");
  writer.PutString("Brawl Minus");
  writer.Put<u8>('}');
  writer.Put<u8>('}');
  m_file.WriteBytes(m_buffer.data(), m_buffer.size());
  m_buffer.clear();

  const u32 raw_size = Common::FromBigEndian(static_cast<u32>(m_raw_size));
  m_file.Seek(FILE_HEADER.size(), File::SeekOrigin::Begin);
  m_file.WriteBytes(&raw_size, sizeof(raw_size));
  const bool good = m_file.IsGood();
  return m_file.Close() && good;
}

std::pair<std::optional<Replay>, ReadError> ReadReplay(const std::string& path)
{
  std::string contents;
  if (!File::ReadFileToString(path, contents))
    return {std::nullopt, ReadError::CantOpen};
  const std::span<const u8> file{reinterpret_cast<const u8*>(contents.data()), contents.size()};

  const std::optional<u64> raw_size = GetRawSize(file, file.size());
  if (!raw_size)
    return {std::nullopt, ReadError::NotAReplay};

  EventStream events{file.subspan(RAW_START, static_cast<size_t>(*raw_size))};
  Replay replay;
  bool has_start = false;
  bool finished_frame = true;
  while (const std::optional<RawEvent> event = events.Next())
  {
    if (!has_start && event->command != Command::GameStart)
      return {std::nullopt, ReadError::NotAReplay};

    ByteReader reader{event->payload};
    // The events between Frame Start and Frame Bookend are about this frame.
    const auto get_frame = [&]() -> Frame* {
      const s32 number = reader.Get<s32>();
      return !finished_frame && number == static_cast<s32>(replay.frames.size()) - 1 ?
                 &replay.frames.back() :
                 nullptr;
    };

    switch (event->command)
    {
    case Command::GameStart:
    {
      auto start = DecodeGameStart(event->payload);
      if (!start)
        return {std::nullopt, ReadError::NotAReplay};
      if (start->version[0] != FORMAT_VERSION[0])
        return {std::nullopt, ReadError::UnsupportedVersion};
      replay.start = std::move(*start);
      has_start = true;
      break;
    }
    case Command::GameMemory:
    {
      MemoryBlock block;
      block.kind = static_cast<MemoryBlock::Kind>(reader.Get<u8>());
      block.address = reader.Get<u32>();
      block.data.resize(std::min<size_t>(reader.Get<u16>(), MEMORY_BLOCK_SIZE));
      reader.GetBytes(block.data);
      replay.memory.push_back(std::move(block));
      break;
    }
    case Command::FrameStart:
    {
      if (!finished_frame || reader.Get<s32>() != static_cast<s32>(replay.frames.size()))
        return {std::nullopt, ReadError::NotAReplay};
      Frame& frame = replay.frames.emplace_back();
      frame.seed = reader.Get<u32>();
      frame.scene_frame = reader.Get<u32>();
      frame.port_mask = reader.Get<u8>();
      finished_frame = false;
      break;
    }
    case Command::PreFrame:
    {
      Frame* const frame = get_frame();
      if (!frame)
        break;
      const u8 port = reader.Get<u8>();
      // Skip the state of the fighter.
      reader.Get<u8>();
      reader.Get<u16>();
      reader.Get<float>();
      reader.Get<float>();
      reader.Get<float>();
      GameInput input;
      input.buttons = reader.Get<u16>();
      input.stick_x = reader.Get<s8>();
      input.stick_y = reader.Get<s8>();
      ControllerInput controller;
      controller.buttons = reader.Get<u16>();
      controller.stick_x = reader.Get<s8>();
      controller.stick_y = reader.Get<s8>();
      controller.c_stick_x = reader.Get<s8>();
      controller.c_stick_y = reader.Get<s8>();
      controller.trigger_l = reader.Get<u8>();
      controller.trigger_r = reader.Get<u8>();
      if (port < PORT_COUNT)
      {
        frame->inputs[port] = input;
        frame->controllers[port] = controller;
      }
      break;
    }
    case Command::SyncCommand:
    {
      Frame* const frame = get_frame();
      if (!frame)
        break;
      SyncCommand command;
      command.command = reader.Get<u8>();
      command.argument = reader.Get<u16>();
      frame->commands.push_back(command);
      break;
    }
    case Command::FrameMemory:
    {
      Frame* const frame = get_frame();
      if (!frame)
        break;
      MemoryBlock& block = frame->memory.emplace_back();
      block.kind = static_cast<MemoryBlock::Kind>(reader.Get<u8>());
      block.address = reader.Get<u32>();
      block.data.resize(std::min<size_t>(reader.Get<u16>(), MAX_FRAME_MEMORY_SIZE));
      reader.GetBytes(block.data);
      break;
    }
    case Command::PostFrame:
    {
      Frame* const frame = get_frame();
      if (!frame)
        break;
      FighterState& state = frame->after.emplace_back();
      state.player = reader.Get<u8>();
      state.is_follower = reader.Get<u8>() != 0;
      state.fighter_kind = reader.Get<u8>();
      state.stocks = reader.Get<u8>();
      state.action = reader.Get<u16>();
      state.x = reader.Get<float>();
      state.y = reader.Get<float>();
      state.facing = reader.Get<float>();
      state.damage = reader.Get<float>();
      if (reader.IsAtEnd())
        break;
      state.animation = reader.Get<u16>();
      state.animation_frame = reader.Get<float>();
      state.hit_source = static_cast<HitSource>(reader.Get<u8>());
      state.hit_by = reader.Get<u8>();
      state.is_hit_by_follower = reader.Get<u8>() != 0;
      break;
    }
    case Command::FrameBookend:
      if (get_frame())
        finished_frame = true;
      break;
    case Command::GameEnd:
      replay.end_method = static_cast<EndMethod>(reader.Get<u8>());
      break;
    default:
      // Something that a newer version added.
      break;
    }
  }

  // The last frame was cut off.
  if (!finished_frame)
    replay.frames.pop_back();

  if (!has_start)
    return {std::nullopt, ReadError::NotAReplay};
  if (replay.frames.empty())
    return {std::nullopt, ReadError::Empty};
  return {std::move(replay), {}};
}

std::optional<Summary> ReadSummary(const std::string& path)
{
  File::IOFile file{path, "rb"};
  if (!file)
    return std::nullopt;
  const u64 file_size = file.GetSize();

  // Event Payloads and Game Start.
  std::vector<u8> start_data(static_cast<size_t>(std::min<u64>(file_size, 0x1000)));
  if (!file.ReadBytes(start_data.data(), start_data.size()))
    return std::nullopt;
  const std::optional<u64> raw_size = GetRawSize(start_data, file_size);
  if (!raw_size)
    return std::nullopt;

  EventStream events{std::span<const u8>{start_data}.subspan(RAW_START)};
  const std::optional<RawEvent> event = events.Next();
  if (!event || event->command != Command::GameStart)
    return std::nullopt;
  std::optional<GameStart> start = DecodeGameStart(event->payload);
  if (!start)
    return std::nullopt;

  Summary summary;
  summary.path = path;
  summary.start = std::move(*start);

  // There is no metadata if Dolphin was closed abruptly.
  const u64 metadata_start = RAW_START + *raw_size;
  if (metadata_start < file_size && file_size - metadata_start <= 0x10000)
  {
    std::vector<u8> metadata(static_cast<size_t>(file_size - metadata_start));
    if (file.Seek(static_cast<s64>(metadata_start), File::SeekOrigin::Begin) &&
        file.ReadBytes(metadata.data(), metadata.size()))
    {
      summary.metadata = MetadataReader{metadata}.Read().value_or(Metadata{});
    }
  }
  return summary;
}

std::string GetCharacterName(u8 character)
{
  static const std::map<u8, std::string_view> names{
      {0x00, "Mario"},
      {0x01, "Donkey Kong"},
      {0x02, "Link"},
      {0x03, "Samus"},
      {0x04, "Zero Suit Samus"},
      {0x05, "Yoshi"},
      {0x06, "Kirby"},
      {0x07, "Fox"},
      {0x08, "Pikachu"},
      {0x09, "Luigi"},
      {0x0A, "Captain Falcon"},
      {0x0B, "Ness"},
      {0x0C, "Bowser"},
      {0x0D, "Peach"},
      {0x0E, "Zelda"},
      {0x0F, "Sheik"},
      {0x10, "Ice Climbers"},
      {0x11, "Popo"},
      {0x12, "Nana"},
      {0x13, "Marth"},
      {0x14, "Mr. Game & Watch"},
      {0x15, "Falco"},
      {0x16, "Ganondorf"},
      {0x17, "Wario"},
      {0x18, "Meta Knight"},
      {0x19, "Pit"},
      {0x1A, "Olimar"},
      {0x1B, "Lucas"},
      {0x1C, "Diddy Kong"},
      {0x1D, "Charizard"},
      {0x1E, "Charizard"},
      {0x1F, "Squirtle"},
      {0x20, "Squirtle"},
      {0x21, "Ivysaur"},
      {0x22, "Ivysaur"},
      {0x23, "King Dedede"},
      {0x24, "Lucario"},
      {0x25, "Ike"},
      {0x26, "R.O.B."},
      {0x27, "Jigglypuff"},
      {0x28, "Toon Link"},
      {0x29, "Wolf"},
      {0x2A, "Snake"},
      {0x2B, "Sonic"},
      {0x2C, "Giga Bowser"},
      {0x2D, "Wario-Man"},
      {0x2E, "Red Alloy"},
      {0x2F, "Blue Alloy"},
      {0x30, "Yellow Alloy"},
      {0x31, "Green Alloy"},
      // Added by Brawl Minus.
      {0x3F, "Pichu"},
      {0x40, "Roy"},
      {0x41, "Mewtwo"},
      {0x42, "Waluigi"},
      {0x44, "Dr. Mario"},
      {0x50, "Ridley"},
      {0x48, "Pokemon Trainer"},
      {0x49, "Samus"},
      {0x4A, "Zelda"},
  };
  const auto it = names.find(character);
  return it != names.end() ? std::string{it->second} : fmt::format("Character {:02X}", character);
}

std::string GetStageName(const GameStart& start)
{
  // Brawl Minus's list of stage slots.
  static const std::map<u16, std::string_view> names{
      {0x01, "Battlefield"},
      {0x02, "Final Destination"},
      {0x03, "Delfino Plaza"},
      {0x04, "Luigi's Mansion"},
      {0x05, "Mushroomy Kingdom"},
      {0x06, "Mario Circuit"},
      {0x07, "75m"},
      {0x08, "Rumble Falls"},
      {0x09, "Pirate Ship"},
      {0x0B, "Norfair"},
      {0x0C, "Frigate Orpheon"},
      {0x0D, "Yoshi's Island (Brawl)"},
      {0x0E, "Halberd"},
      {0x13, "Lylat Cruise"},
      {0x14, "Pokemon Stadium 2"},
      {0x15, "Spear Pillar"},
      {0x16, "Port Town"},
      {0x17, "Summit"},
      {0x18, "Lavender Town"},
      {0x19, "Castle Siege"},
      {0x1C, "WarioWare"},
      {0x1D, "Distant Planet"},
      {0x1E, "Skyworld"},
      {0x1F, "Mario Bros."},
      {0x20, "New Pork City"},
      {0x21, "Smashville"},
      {0x22, "Shadow Moses Island"},
      {0x23, "Green Hill Zone"},
      {0x24, "PictoChat"},
      {0x25, "Hanenbow"},
      {0x29, "Temple"},
      {0x2A, "Yoshi's Story"},
      {0x2B, "Jungle Japes"},
      {0x2C, "Onett"},
      {0x2D, "Dream Land 64"},
      {0x2E, "Pokemon Stadium"},
      {0x2F, "Rainbow Cruise"},
      {0x30, "Corneria"},
      {0x31, "Big Blue"},
      {0x32, "Brinstar"},
      {0x33, "Bridge of Eldin"},
      {0x34, "Home-Run Contest"},
      {0x35, "Stage Builder"},
      {0x40, "Peach 64"},
      {0x42, "Lethal League"},
      {0x43, "King of the Hill"},
      {0x44, "Lethal League"},
      {0x45, "Subspace"},
      {0x46, "Green Greens"},
      {0x47, "Fawful's Lair"},
      {0x48, "Venus Lighthouse"},
      {0x49, "Grab the Trophies"},
      {0x4B, "Mushroom Kingdom I"},
      {0x4C, "Kongo Falls"},
      {0x4F, "Hyrule 64"},
      {0x50, "Another Dimension"},
      {0x51, "Metal Cavern"},
      {0x53, "Peach 64"},
      {0x56, "Dinosaur Land"},
      {0x57, "Flat Zone 2"},
      {0x61, "Brawl Minus Arena"},
      {0x62, "Fountain of Dreams"},
      {0x63, "Gyromite"},
      {0x66, "Green Greens"},
  };
  const auto it = names.find(start.GetStage());
  if (it != names.end())
    return std::string{it->second};
  if (!start.stage_name.empty())
    return start.stage_name;
  return fmt::format("Stage {:02X}", start.GetStage());
}
}  // namespace MinusReplay
