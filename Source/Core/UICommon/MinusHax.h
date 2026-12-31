// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Common/CommonTypes.h"

// Edits the Gecko codes Brawl Minus loads from its SD card (Minusery/RSBE01.GCT).
//
// The settings live in GCTRealMate source files in the SD sync folder, so a full rebuild with
// Minus's own build.bat gives the same settings. That rebuild also changes unrelated codes, because
// the RSBE01.GCT released with 5.1.5 doesn't match its released source. So instead of rebuilding,
// this replaces only our own codes in the existing GCT and leaves every other byte alone.
namespace MinusHax
{
struct Code
{
  // Without the "!" that marks a disabled code.
  std::string name;
  bool enabled = false;
  std::vector<u8> bytes;
  // Offset in the source text of the "!", or of where it would go.
  size_t name_offset = 0;
  // The last "##### Section #####" comment above the code.
  std::string section;
  // Part of the bytes that holds settings, so it can be different in the GCT.
  size_t data_offset = 0;
  size_t data_size = 0;
};

// A GCTRealMate source file made up only of raw "* XXXXXXXX XXXXXXXX" codes. Changing which codes
// are enabled leaves the rest of the text (comments, line endings) as it was.
class CodeFile
{
public:
  static std::optional<CodeFile> Parse(std::string text);

  const std::string& GetText() const { return m_text; }
  const std::vector<Code>& GetCodes() const { return m_codes; }

  void SetEnabled(size_t index, bool enabled);
  void SetDataRange(size_t index, size_t offset, size_t size);

private:
  std::string m_text;
  std::vector<Code> m_codes;
};

// Something the Random button doesn't pick while its code is enabled. The main codes in the same
// file, which do the filtering, have to stay enabled.
struct RandomToggle
{
  std::string name;
  std::string section;
  size_t code_index;
  bool allowed;
};
// The names start with these, followed by the name of the character or stage.
constexpr std::string_view RANDOM_CHARACTER_PREFIX = "Random: Disable ";
constexpr std::string_view RANDOM_STAGE_PREFIX = "Stage: Disable ";
std::vector<RandomToggle> GetRandomToggles(const CodeFile& code_file, std::string_view prefix);

// Which characters, stages and modes can be used
enum class UnlockMode
{
  // Everything, no matter what's in the save file. This is what Brawl Minus does on its own.
  Everything,
  // What has been unlocked in the save file
  FollowSave,
};
// SaveUnlocks.asm has a group of codes for each mode. Their names start with these.
constexpr std::string_view UNLOCK_EVERYTHING_PREFIX = "Unlock Everything: ";
constexpr std::string_view FOLLOW_SAVE_PREFIX = "Follow Save: ";
// Returns nothing if the enabled codes aren't exactly those of one mode.
std::optional<UnlockMode> GetUnlockMode(const CodeFile& code_file);
void SetUnlockMode(CodeFile* code_file, UnlockMode mode);

enum class CompileError
{
  // Not a GCT, or it has code types we don't know the length of.
  InvalidGCT,
  // The result would run into the memory that the codes use for their data.
  TooLarge,
};

struct CompileResult
{
  std::string gct;
  std::optional<CompileError> error;
};

// Returns gct with the codes of code_file replaced by the ones that are currently enabled. Other
// codes for the same addresses are taken to be older versions of ours, and are replaced too. If the
// enabled codes are the only ones for these addresses already, the GCT stays as it is.
CompileResult Compile(std::string_view gct, const CodeFile& code_file);
CompileResult Compile(std::string_view gct, std::span<const CodeFile> code_files);

// Replaces each enabled code of fixes where it is in the GCT, going by its address, or adds it at the
// end. Disabled ones are taken out. All other codes stay where they are.
CompileResult ApplyFixes(std::string_view gct, const CodeFile& fixes);

// Path of the GCT in the SD sync folder. It doesn't have to exist.
std::string GetGCTPath();
// Reads the GCT from the SD sync folder, or from the virtual SD card if the folder has none.
std::optional<std::string> ReadGCT();
// Path of a source file of the codes, such as "RandomSelect.asm". It's in the SD sync folder, or in
// User/MinusHax if that folder has no GCT.
std::string GetSourcePath(std::string_view file_name);

// Where Dolphin keeps its own copies of the source files.
std::string GetBundledSourceFolder();

// Dolphin comes with the source files that aren't part of Brawl Minus itself. This puts missing ones
// where GetSourcePath says. If the codes in one have changed since, it's replaced, but the codes in it
// stay on or off as they were, and the old file is kept in the Backup folder. Any file added to
// Sys/MinusHax (with .txt at the end, or CMake would try to assemble it) is included.
// Returns false if a file couldn't be written.
bool InstallSourceFiles(const std::string& bundled_folder = GetBundledSourceFolder());

// Changes to codes that are part of Brawl Minus, see Sys/MinusHax/GCT/Fixes.txt. Returns nothing if
// the file is missing or damaged.
std::optional<CodeFile> LoadFixes(const std::string& bundled_folder = GetBundledSourceFolder());

struct SourceFile
{
  std::string file_name;
  std::string text;
};

// What keeps the Brawl Minus launcher from starting the game. It doesn't say so itself, it only shows
// a black screen.
enum class LaunchProblem
{
  NoGame,
  GameNotFound,
  GameNotReadable,
  SDCardOff,
  SDImageMissing,
  // Dolphin makes an empty SD card if there is none.
  SDImageIncomplete,
};
std::optional<LaunchProblem> FindLaunchProblem();
// Whether this is one of the launchers in the Launcher folder.
bool IsLauncher(std::string_view path);

enum class PackageResult
{
  Success,
  SDImageMissing,
  SDImageWriteFailed,
  FolderWriteFailed,
};

// Puts the GCT and the source files on the virtual SD card, and in the SD sync folder if that has a
// GCT. The GCT being replaced is kept in the Backup folder. Must not be called while emulation is running.
PackageResult Package(const std::string& gct, std::span<const SourceFile> source_files);

// Creates the folder if needed. The old file is kept if this fails.
bool SaveTextFile(const std::string& path, std::string_view text);
}  // namespace MinusHax
