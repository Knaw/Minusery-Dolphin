// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <string>

// Changes the save file that Brawl Minus uses, which is the one of Brawl.
namespace MinusHax
{
// The save file with everything unlocked that Brawl Minus comes with. Dolphin always has it,
// because NetPlay needs it too.
std::string GetCompletedSaveFolder();

enum class SaveFileError
{
  None,
  // The completed save file isn't there. Nothing was changed.
  CompletedSaveMissing,
  // Nothing was changed.
  BackupFailed,
  // The current save file is damaged now if it couldn't be put back, but there's a backup.
  WriteFailed,
};

struct SaveFileResult
{
  SaveFileError error = SaveFileError::None;
  // Where the previous save file is now. Empty if there was none.
  std::string backup_folder;
};

bool HasSaveFile();

// These back up the current save file first. Neither may be called while emulation is running,
// because the game keeps the save file in memory and would write it again.
//
// Without a save file, the game makes a new one.
SaveFileResult ClearSaveFile();
SaveFileResult RestoreCompletedSaveFile(const std::string& folder = GetCompletedSaveFolder());
}  // namespace MinusHax
