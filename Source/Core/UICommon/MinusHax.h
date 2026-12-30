// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <optional>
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

private:
  std::string m_text;
  std::vector<Code> m_codes;
};

// Characters the Random button can't pick. The first code in the file does the filtering, and is
// always on. Every other code is named "Random: Disable <character>".
struct RandomCharacter
{
  std::string name;
  size_t code_index;
  bool allowed;
};
std::vector<RandomCharacter> GetRandomCharacters(const CodeFile& code_file);

enum class CompileError
{
  // Not a GCT, or it has code types we don't know the length of.
  InvalidGCT,
  // The GCT has a different code where one of ours goes.
  ConflictingCode,
  // The result would run into the memory that the codes use for their data.
  TooLarge,
};

struct CompileResult
{
  std::string gct;
  std::optional<CompileError> error;
};

// Returns gct with the codes of code_file replaced by the ones that are currently enabled.
CompileResult Compile(std::string_view gct, const CodeFile& code_file);

std::string GetGCTPath();
std::string GetRandomSelectPath();

enum class PackageResult
{
  Success,
  SDImageMissing,
  SDImageWriteFailed,
  FolderWriteFailed,
};

// Puts the GCT and the source file on the virtual SD card and in the SD sync folder. The GCT being
// replaced is kept in the Backup folder. Must not be called while emulation is running.
PackageResult Package(const std::string& gct, const CodeFile& code_file);

bool SaveCodeFile(const CodeFile& code_file, const std::string& path);
}  // namespace MinusHax
