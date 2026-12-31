// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "UICommon/MinusSaveFile.h"

#include <ctime>
#include <optional>

#include <fmt/chrono.h>
#include <fmt/format.h>

#include "Common/CommonPaths.h"
#include "Common/CommonTypes.h"
#include "Common/FileUtil.h"
#include "Common/NandPaths.h"
#include "Common/TimeUtil.h"

namespace MinusHax
{
namespace
{
constexpr u64 BRAWL_TITLE_ID = 0x0001000052534245;

std::string GetSaveFolder()
{
  return Common::GetTitleDataPath(BRAWL_TITLE_ID, Common::FromWhichRoot::Configured);
}

// Returns an empty string if it fails.
std::string BackUpSaveFile()
{
  const std::optional<std::tm> time = Common::LocalTime(std::time(nullptr));
  const std::string name = time ? fmt::format("{:%Y-%m-%d %H.%M.%S}", *time) : "Save";
  const std::string base = File::GetUserPath(D_BACKUP_IDX) + "MinusHax/Saves/" + name;

  std::string folder = base;
  for (int i = 2; File::Exists(folder); ++i)
    folder = fmt::format("{} ({})", base, i);

  if (File::CreateFullPath(folder) && File::Copy(GetSaveFolder(), folder))
    return folder;

  File::DeleteDirRecursively(folder);
  return {};
}

// Without a source, there's no save file afterwards.
SaveFileResult ReplaceSaveFile(const std::optional<std::string>& source)
{
  const std::string save_folder = GetSaveFolder();
  const std::string new_folder = save_folder + ".new";

  SaveFileResult result;
  if (HasSaveFile())
  {
    result.backup_folder = BackUpSaveFile();
    if (result.backup_folder.empty())
      return {SaveFileError::BackupFailed, {}};
  }

  // Everything is copied before the old save file is deleted, in case the disk is full.
  File::DeleteDirRecursively(new_folder);
  if (source && !(File::CreateFullPath(new_folder) && File::Copy(*source, new_folder)))
  {
    File::DeleteDirRecursively(new_folder);
    result.error = SaveFileError::WriteFailed;
    return result;
  }

  if (!File::DeleteDirRecursively(save_folder) ||
      (source && !File::Rename(new_folder, save_folder)))
  {
    File::DeleteDirRecursively(new_folder);
    if (!result.backup_folder.empty())
      File::Copy(result.backup_folder, save_folder, true);
    result.error = SaveFileError::WriteFailed;
  }
  return result;
}
}  // namespace

std::string GetCompletedSaveFolder()
{
  return File::GetSysDirectory() + NETPLAY_SAVE_DIR + Common::GetTitleDataPath(BRAWL_TITLE_ID);
}

bool HasSaveFile()
{
  return File::IsDirectory(GetSaveFolder()) &&
         !File::ScanDirectoryTree(GetSaveFolder(), false).children.empty();
}

SaveFileResult ClearSaveFile()
{
  return ReplaceSaveFile(std::nullopt);
}

SaveFileResult RestoreCompletedSaveFile(const std::string& folder)
{
  // The game reads the unlocks from this file, or from its second copy.
  if (!File::Exists(folder + "/autosv0.bin") || !File::Exists(folder + "/banner.bin"))
    return {SaveFileError::CompletedSaveMissing, {}};
  return ReplaceSaveFile(folder);
}
}  // namespace MinusHax
