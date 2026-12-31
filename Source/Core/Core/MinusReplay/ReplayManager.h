// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "Common/CommonTypes.h"
#include "Common/Config/Config.h"
#include "Core/MinusReplay/ReplayFile.h"

namespace Core
{
class CPUThreadGuard;
class System;
}  // namespace Core

// Records Brawl Minus matches to replay files, and plays them back.
//
// Brawl has its own replay feature: it stores the match settings and the players' inputs, and
// simulates the match again. That's what makes playback possible here too. While a match is
// played, we make our own copy of the same data, for as long as the match lasts and in our own
// file format. For playback, we make the game start its own replay player, and feed that from our
// file. The random seed is also set on every frame, like Slippi does, so that small differences
// (such as different camera movements) don't make the replay go out of sync.
//
// All this is done by HLE hooks at fixed addresses in the game. They only look at the game while
// recording, so it doesn't matter on NetPlay whether other players have this feature. The game's
// code isn't changed, so there's no need for Gecko codes either.
namespace MinusReplay
{
extern const Config::Info<bool> RECORD_REPLAYS;

std::string GetReplayDirectory();
// The program that starts Brawl Minus. Empty if there is none.
std::string FindLauncher();

// What to show of a replay.
struct PlaybackRange
{
  u32 first_frame = 0;
  // Nothing to play until the end of the match, and then stop.
  std::optional<u32> last_frame;

  bool operator==(const PlaybackRange&) const = default;
};

// Loads a replay to play it back in the next emulation session, which should be Brawl Minus.
std::optional<ReadError> QueuePlayback(const std::string& path, const PlaybackRange& range = {});
void CancelQueuedPlayback();

// Called from the CPU thread a moment after the end of a replay, when there's nothing left to see.
void SetPlaybackEndedCallback(std::function<void()> callback);

// Shows another part of the replay that's being played. The game runs from the start of the match,
// or from the last save point before that part. Returns false if this replay isn't being played, or
// if emulation is paused.
bool JumpTo(Core::System& system, const std::string& path, const PlaybackRange& range);
// Whether to start over at the end of a range that isn't the whole match.
void SetLoop(bool loop);
// Called from the CPU thread on the last frame of a range, unless it's looped, and on the last
// frame of the match.
void SetRangeEndedCallback(std::function<void()> callback);

struct PlaybackStatus
{
  // Empty if no replay is being played.
  std::string path;
  // Nothing before the match starts.
  std::optional<u32> frame;
  PlaybackRange range;
  // Whether the game is still on its way to the first frame of the range.
  bool is_seeking = false;
  // Whether the last frame of the range was reached.
  bool has_ended = false;
  // Whether the last frame of the match was reached. It's still possible to go back.
  bool is_match_over = false;
};
PlaybackStatus GetPlaybackStatus();

// How to make and load save points. Only replaced by unit tests, which don't have a whole game.
struct SeekFunctions
{
  // Runs a job on the CPU thread soon, but not right away.
  std::function<void(std::function<void(Core::System&)>)> queue_job;
  std::function<std::shared_ptr<const void>(Core::System&)> save;
  std::function<bool(Core::System&, const void*)> load;
};
// Null to go back to the normal ones.
void SetSeekFunctions(std::optional<SeekFunctions> functions);

// Whether a replay is being played, but the game hasn't got to the part to show yet. Until then
// Dolphin runs as fast as it can, with a black screen and without sound. Can be called from any
// thread.
bool IsStartingPlayback();

// The start and end of an emulation session.
void Init();
void Shutdown();

struct HookAddress
{
  u32 address;
  const char* name;
};
// For HLE.cpp.
extern const std::array<HookAddress, 12> HOOK_ADDRESSES;
void HookStartupScreen(const Core::CPUThreadGuard& guard);
void HookBootSequence(const Core::CPUThreadGuard& guard);
void HookReplaySequence(const Core::CPUThreadGuard& guard);
void HookMatchStart(const Core::CPUThreadGuard& guard);
void HookMatchSettings(const Core::CPUThreadGuard& guard);
void HookRecordingStart(const Core::CPUThreadGuard& guard);
void HookPlaybackInput(const Core::CPUThreadGuard& guard);
void HookInput(const Core::CPUThreadGuard& guard);
void HookSyncCommand(const Core::CPUThreadGuard& guard);
void HookFileLoaded(const Core::CPUThreadGuard& guard);
void HookRecordingStop(const Core::CPUThreadGuard& guard);
void HookMatchExit(const Core::CPUThreadGuard& guard);
}  // namespace MinusReplay
