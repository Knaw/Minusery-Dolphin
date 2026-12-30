// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "UICommon/MinusHax.h"

#include <algorithm>
#include <iterator>

#include "Common/Align.h"
#include "Common/FatFsUtil.h"
#include "Common/FileUtil.h"
#include "Common/Logging/Log.h"
#include "Common/StringUtil.h"
#include "Common/Swap.h"

namespace MinusHax
{
namespace
{
constexpr size_t LINE_SIZE = 8;
constexpr std::string_view GCT_HEADER{"\x00\xD0\xC0\xDE\x00\xD0\xC0\xDE", LINE_SIZE};
constexpr std::string_view GCT_FOOTER{"\xF0\x00\x00\x00\x00\x00\x00\x00", LINE_SIZE};

// Minus loads the GCT at 0x80566528 (codeliststart in gc.txt). The random select codes keep their
// table of disabled characters at 0x8057FE00, near the end of that area.
constexpr size_t MAX_GCT_SIZE = 0x8057FE00 - 0x80566528;

constexpr std::string_view RANDOM_DISABLE_PREFIX = "Random: Disable ";

constexpr char SD_GCT_PATH[] = "Minusery/RSBE01.GCT";
constexpr char SD_RANDOM_SELECT_PATH[] = "Minusery/Source/codes/Extras/RandomSelect.asm";

std::string_view AsStringView(const std::vector<u8>& bytes)
{
  return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
}

// Parses "* XXXXXXXX XXXXXXXX".
bool ParseHexLine(std::string_view line, std::vector<u8>* out)
{
  line.remove_prefix(1);
  std::string digits;
  std::ranges::remove_copy_if(line, std::back_inserter(digits),
                              [](char c) { return c == ' ' || c == '\t'; });
  if (digits.size() != LINE_SIZE * 2 || !std::ranges::all_of(digits, Common::IsXDigit))
    return false;

  for (size_t i = 0; i < digits.size(); i += 2)
    out->push_back(static_cast<u8>(std::stoul(digits.substr(i, 2), nullptr, 16)));
  return true;
}

// Returns the length in bytes of the code at the start of the given data, or 0 if it's unknown.
// Codes with data attached have to be skipped as a whole, or that data could be mistaken for codes.
size_t GetCodeLength(std::string_view data)
{
  const u32 first = Common::swap32(reinterpret_cast<const u8*>(data.data()));
  const u32 second = Common::swap32(reinterpret_cast<const u8*>(data.data()) + 4);

  u32 type = (first >> 24) & 0xFE;
  // Below E0, this bit only selects which pointer the address is relative to.
  if (type < 0xE0)
    type &= ~0x10u;

  switch (type)
  {
  case 0x06:  // String write, second word is the length in bytes
    return LINE_SIZE + Common::AlignUp(static_cast<size_t>(second), LINE_SIZE);
  case 0x08:  // Serial write
    return LINE_SIZE * 2;
  case 0x66:  // Goto. Codes that jump forward unconditionally use it to step over embedded data.
    if ((first & 0x00F00000) == 0x00200000 && (first & 0xFFFF) < 0x8000)
      return LINE_SIZE + static_cast<size_t>(first & 0xFFFF) * LINE_SIZE;
    return LINE_SIZE;
  case 0xC0:  // Execute ASM, second word is the length in lines
  case 0xC2:  // Insert ASM
    return LINE_SIZE + static_cast<size_t>(second) * LINE_SIZE;
  case 0xF0:  // End of codes, which should only be at the very end
  case 0xF2:  // Not used by Minus, so don't guess
  case 0xF4:
  case 0xF6:
    return 0;
  default:
    return LINE_SIZE;
  }
}

bool WriteFileAtomically(const std::string& path, std::string_view contents)
{
  const std::string temp_path = File::GetTempFilenameForAtomicWrite(path);
  std::string read_back;
  if (File::WriteStringToFile(temp_path, contents) &&
      File::ReadFileToString(temp_path, read_back) && read_back == contents &&
      File::Rename(temp_path, path))
  {
    return true;
  }

  ERROR_LOG_FMT(COMMON, "Failed to write {}", path);
  File::Delete(temp_path, File::IfAbsentBehavior::NoConsoleWarning);
  return false;
}

bool BackUpGCT()
{
  const std::string folder = File::GetUserPath(D_BACKUP_IDX) + "MinusHax/";
  if (!File::CreateFullPath(folder))
    return false;

  // The first backup is never overwritten, so there is always a way back to where things started.
  const std::string first_path = folder + "RSBE01 (first).GCT";
  if (!File::Exists(first_path) && !File::CopyRegularFile(GetGCTPath(), first_path))
    return false;
  return File::CopyRegularFile(GetGCTPath(), folder + "RSBE01 (previous).GCT");
}
}  // namespace

std::optional<CodeFile> CodeFile::Parse(std::string text)
{
  CodeFile result;
  result.m_text = std::move(text);

  size_t line_start = 0;
  while (line_start < result.m_text.size())
  {
    const size_t line_end = std::min(result.m_text.find('\n', line_start), result.m_text.size());
    const std::string_view raw_line =
        std::string_view(result.m_text).substr(line_start, line_end - line_start);
    const std::string_view line = StripWhitespace(raw_line);

    if (line.starts_with('*'))
    {
      if (result.m_codes.empty() || !ParseHexLine(line, &result.m_codes.back().bytes))
        return std::nullopt;
    }
    else if (!line.empty() && !line.starts_with('#'))
    {
      Code& code = result.m_codes.emplace_back();
      code.enabled = !line.starts_with('!');
      code.name = StripWhitespace(line.substr(code.enabled ? 0 : 1));
      code.name_offset = static_cast<size_t>(line.data() - result.m_text.data());
    }

    line_start = line_end + 1;
  }

  if (result.m_codes.empty() || std::ranges::any_of(result.m_codes, [](const Code& code) {
        return code.name.empty() || code.bytes.empty();
      }))
  {
    return std::nullopt;
  }
  return result;
}

void CodeFile::SetEnabled(size_t index, bool enabled)
{
  Code& code = m_codes[index];
  if (code.enabled == enabled)
    return;

  code.enabled = enabled;
  if (enabled)
    m_text.erase(code.name_offset, 1);
  else
    m_text.insert(code.name_offset, 1, '!');

  for (size_t i = index + 1; i < m_codes.size(); ++i)
  {
    if (enabled)
      --m_codes[i].name_offset;
    else
      ++m_codes[i].name_offset;
  }
}

std::vector<RandomCharacter> GetRandomCharacters(const CodeFile& code_file)
{
  std::vector<RandomCharacter> result;
  const std::vector<Code>& codes = code_file.GetCodes();
  for (size_t i = 0; i < codes.size(); ++i)
  {
    if (codes[i].name.starts_with(RANDOM_DISABLE_PREFIX))
    {
      result.push_back({codes[i].name.substr(RANDOM_DISABLE_PREFIX.size()), i, !codes[i].enabled});
    }
  }
  return result;
}

CompileResult Compile(std::string_view gct, const CodeFile& code_file)
{
  if (gct.size() < GCT_HEADER.size() + GCT_FOOTER.size() || gct.size() % LINE_SIZE != 0 ||
      !gct.starts_with(GCT_HEADER) || !gct.ends_with(GCT_FOOTER))
  {
    return {{}, CompileError::InvalidGCT};
  }

  const std::vector<Code>& codes = code_file.GetCodes();
  const std::string_view body = gct.substr(0, gct.size() - GCT_FOOTER.size());

  std::string output{GCT_HEADER};
  // Our codes go back to where the first of them was, or to the end if there weren't any.
  std::optional<size_t> insert_position;

  size_t position = GCT_HEADER.size();
  while (position < body.size())
  {
    const std::string_view rest = body.substr(position);
    const size_t length = GetCodeLength(rest);
    if (length == 0 || length > rest.size())
      return {{}, CompileError::InvalidGCT};

    const std::string_view current = rest.substr(0, length);
    const auto is_current = [current](const Code& code) {
      return AsStringView(code.bytes) == current;
    };
    const auto has_same_target = [current](const Code& code) {
      return AsStringView(code.bytes).substr(0, 4) == current.substr(0, 4);
    };

    if (std::ranges::any_of(codes, is_current))
    {
      if (!insert_position)
        insert_position = output.size();
    }
    else if (std::ranges::any_of(codes, has_same_target))
    {
      return {{}, CompileError::ConflictingCode};
    }
    else
    {
      output += current;
    }
    position += length;
  }

  std::string enabled_codes;
  for (const Code& code : codes)
  {
    if (code.enabled)
      enabled_codes += AsStringView(code.bytes);
  }
  output.insert(insert_position.value_or(output.size()), enabled_codes);
  output += GCT_FOOTER;

  if (output.size() > MAX_GCT_SIZE)
    return {{}, CompileError::TooLarge};
  return {std::move(output), std::nullopt};
}

std::string GetGCTPath()
{
  return File::GetUserPath(D_WIISDCARDSYNCFOLDER_IDX) + SD_GCT_PATH;
}

std::string GetRandomSelectPath()
{
  return File::GetUserPath(D_WIISDCARDSYNCFOLDER_IDX) + SD_RANDOM_SELECT_PATH;
}

PackageResult Package(const std::string& gct, const CodeFile& code_file)
{
  if (!File::Exists(File::GetUserPath(F_WIISDCARDIMAGE_IDX)))
    return PackageResult::SDImageMissing;

  if (!BackUpGCT())
    return PackageResult::FolderWriteFailed;

  // The SD card goes first. If it fails, the folder still has the old GCT, so the settings show up
  // as not compiled yet. The source file is included so that unpacking the SD card doesn't bring
  // back old settings.
  if (!Common::WriteFilesToSDImage(
          {{SD_RANDOM_SELECT_PATH, code_file.GetText()}, {SD_GCT_PATH, gct}}))
  {
    return PackageResult::SDImageWriteFailed;
  }

  if (!WriteFileAtomically(GetGCTPath(), gct))
    return PackageResult::FolderWriteFailed;
  return PackageResult::Success;
}

bool SaveCodeFile(const CodeFile& code_file, const std::string& path)
{
  return WriteFileAtomically(path, code_file.GetText());
}
}  // namespace MinusHax
