// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "Common/CommonTypes.h"
#include "Common/Config/Config.h"
#include "Core/MinusReplay/ReplayFile.h"

namespace Core
{
class CPUThreadGuard;
}

// Records Brawl Minus matches to replay files, and plays them back. Also makes the game
// start faster.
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
// Whether to show the players' inputs over a replay, and for which players. The lowest bit is the
// first player.
extern const Config::Info<bool> SHOW_REPLAY_INPUTS;
extern const Config::Info<u32> SHOW_REPLAY_INPUT_PLAYERS;
// Whether to skip the opening screens and to start as fast as possible when no replay is played.
extern const Config::Info<bool> FAST_START;

std::string GetReplayDirectory();
// The program that starts Brawl Minus. Empty if there is none.
std::string FindLauncher();
// Whether this is one of the launchers in the Launcher folder.
bool IsLauncher(std::string_view path);

// Loads a replay to play it back in the next emulation session, which should be Brawl Minus.
std::optional<ReadError> QueuePlayback(const std::string& path);
void CancelQueuedPlayback();

// Called from the CPU thread when the end of a replay was reached.
void SetPlaybackEndedCallback(std::function<void()> callback);

// Whether the game is still starting up. Dolphin then runs as fast as it can, with a black screen
// and without sound. For a replay, this ends when its match starts. Otherwise it ends when the first
// menu (normally the character select screen) appears. Can be called from any thread.
bool IsFastStarting();

struct PlayerInputs
{
  u8 player = 0;
  // Which of the fighters this is, counted from the left of the screen, and how many there are.
  // This includes the CPUs.
  u8 place = 0;
  u8 place_count = 0;
  ControllerInput controller;

  bool operator==(const PlayerInputs&) const = default;
};
// What to show of the frame that's being played. Only has human players who used a GameCube
// controller. Empty if no replay is being shown. Can be called from any thread.
std::vector<PlayerInputs> GetPlaybackInputs();

// The start and end of an emulation session. A fast start is only possible if the session is Brawl
// Minus, and if nobody else depends on its timing (NetPlay, input recordings).
void Init(bool can_start_fast = false);
void Shutdown();

struct HookAddress
{
  u32 address;
  const char* name;
};
// For HLE.cpp.
extern const std::array<HookAddress, 13> HOOK_ADDRESSES;
void HookScene(const Core::CPUThreadGuard& guard);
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
