// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "UICommon/MinusHax.h"

#include <algorithm>
#include <filesystem>
#include <iterator>
#include <set>

#include "Common/Align.h"
#include "Common/FatFsUtil.h"
#include "Common/FileSearch.h"
#include "Common/FileUtil.h"
#include "Common/Logging/Log.h"
#include "Common/StringUtil.h"
#include "Common/Swap.h"

#include "Core/Config/MainSettings.h"

#include "DiscIO/Volume.h"
#include "DiscIO/VolumeDisc.h"

namespace MinusHax
{
namespace
{
constexpr size_t LINE_SIZE = 8;
constexpr std::string_view GCT_HEADER{"\x00\xD0\xC0\xDE\x00\xD0\xC0\xDE", LINE_SIZE};
constexpr std::string_view GCT_FOOTER{"\xF0\x00\x00\x00\x00\x00\x00\x00", LINE_SIZE};

// Minus loads the GCT at 0x80566528 (codeliststart in gc.txt). The random stage codes keep their
// table at 0x8057FC00, near the end of that area, and the random character codes at 0x8057FE00.
constexpr size_t MAX_GCT_SIZE = 0x8057FC00 - 0x80566528;

constexpr char SD_GCT_PATH[] = "Minusery/RSBE01.GCT";
constexpr char SD_SOURCE_FOLDER[] = "Minusery/Source/codes/Extras/";

std::string_view AsStringView(const std::vector<u8>& bytes)
{
  return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
}

// Compares everything but the settings inside the code.
bool IsSameCode(const Code& code, std::string_view other)
{
  const std::string_view bytes = AsStringView(code.bytes);
  const size_t data_end = code.data_offset + code.data_size;
  return other.size() == bytes.size() &&
         other.substr(0, code.data_offset) == bytes.substr(0, code.data_offset) &&
         other.substr(data_end) == bytes.substr(data_end);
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

// Whether both are for the same address, and of the same type.
bool HasSameTarget(const Code& code, std::string_view other)
{
  return AsStringView(code.bytes).substr(0, 4) == other.substr(0, 4);
}

// Returns the codes in a GCT, or nothing if it isn't valid.
std::optional<std::vector<std::string_view>> SplitGCT(std::string_view gct)
{
  if (gct.size() < GCT_HEADER.size() + GCT_FOOTER.size() || gct.size() % LINE_SIZE != 0 ||
      !gct.starts_with(GCT_HEADER) || !gct.ends_with(GCT_FOOTER))
  {
    return std::nullopt;
  }

  std::vector<std::string_view> result;
  std::string_view rest = gct;
  rest.remove_prefix(GCT_HEADER.size());
  rest.remove_suffix(GCT_FOOTER.size());
  while (!rest.empty())
  {
    const size_t length = GetCodeLength(rest);
    if (length == 0 || length > rest.size())
      return std::nullopt;
    result.push_back(rest.substr(0, length));
    rest.remove_prefix(length);
  }
  return result;
}

CompileResult FinishGCT(std::string gct)
{
  gct += GCT_FOOTER;
  if (gct.size() > MAX_GCT_SIZE)
    return {{}, CompileError::TooLarge};
  return {std::move(gct), std::nullopt};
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

// A fresh copy of Brawl Minus only has the SD card image. The folder isn't used then, because packing
// an SD card from a folder that isn't complete would replace a good one.
bool UsesSDFolder()
{
  return File::Exists(GetGCTPath());
}

bool BackUpGCT()
{
  const auto gct = ReadGCT();
  if (!gct)
    return false;

  const std::string folder = File::GetUserPath(D_BACKUP_IDX) + "MinusHax/";
  // The first backup is never overwritten, so there is always a way back to where things started.
  const std::string first_path = folder + "RSBE01 (first).GCT";
  if (!File::Exists(first_path) && !SaveTextFile(first_path, *gct))
    return false;
  return SaveTextFile(folder + "RSBE01 (previous).GCT", *gct);
}

bool InstallSourceFile(const std::string& bundled_path, const std::string& file_name)
{
  std::string text;
  if (!File::ReadFileToString(bundled_path, text))
    return false;

  const std::string path = GetSourcePath(file_name);
  std::string old_text;
  if (!File::ReadFileToString(path, old_text))
  {
    if (File::Exists(path))
      return false;
    // The SD card can have one with settings from another computer.
    if (auto sd_text = UsesSDFolder() ? std::nullopt :
                                        Common::ReadFileFromSDImage(SD_SOURCE_FOLDER + file_name);
        sd_text && CodeFile::Parse(*sd_text))
    {
      old_text = std::move(*sd_text);
      if (!SaveTextFile(path, old_text))
        return false;
    }
    else
    {
      return SaveTextFile(path, text);
    }
  }

  auto new_file = CodeFile::Parse(std::move(text));
  if (!new_file)
    return false;
  // If it's damaged, the tab says so. Don't throw away what's in it.
  const auto old_file = CodeFile::Parse(old_text);
  if (!old_file)
    return true;

  const std::vector<Code>& old_codes = old_file->GetCodes();
  if (std::ranges::equal(new_file->GetCodes(), old_codes, [](const Code& a, const Code& b) {
        return a.name == b.name && a.bytes == b.bytes;
      }))
  {
    return true;
  }

  for (size_t i = 0; i < new_file->GetCodes().size(); ++i)
  {
    const auto old_code = std::ranges::find(old_codes, new_file->GetCodes()[i].name, &Code::name);
    if (old_code != old_codes.end())
      new_file->SetEnabled(i, old_code->enabled);
  }
  return SaveTextFile(File::GetUserPath(D_BACKUP_IDX) + "MinusHax/" + file_name, old_text) &&
         SaveTextFile(path, new_file->GetText());
}
}  // namespace

std::optional<CodeFile> CodeFile::Parse(std::string text)
{
  CodeFile result;
  result.m_text = std::move(text);

  std::string section;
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
    else if (line.starts_with("#####"))
    {
      const size_t first = line.find_first_not_of("# ");
      if (first != std::string_view::npos)
        section = line.substr(first, line.find_last_not_of("# ") + 1 - first);
    }
    else if (!line.empty() && !line.starts_with('#'))
    {
      Code& code = result.m_codes.emplace_back();
      code.enabled = !line.starts_with('!');
      code.name = StripWhitespace(line.substr(code.enabled ? 0 : 1));
      code.section = section;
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

void CodeFile::SetDataRange(size_t index, size_t offset, size_t size)
{
  m_codes[index].data_offset = offset;
  m_codes[index].data_size = size;
}

std::vector<RandomToggle> GetRandomToggles(const CodeFile& code_file, std::string_view prefix)
{
  std::vector<RandomToggle> result;
  const std::vector<Code>& codes = code_file.GetCodes();
  for (size_t i = 0; i < codes.size(); ++i)
  {
    if (codes[i].name.starts_with(prefix))
    {
      result.push_back(
          {codes[i].name.substr(prefix.size()), codes[i].section, i, !codes[i].enabled});
    }
  }
  return result;
}

std::optional<UnlockMode> GetUnlockMode(const CodeFile& code_file)
{
  for (const UnlockMode mode : {UnlockMode::Everything, UnlockMode::FollowSave})
  {
    CodeFile expected = code_file;
    SetUnlockMode(&expected, mode);
    if (expected.GetText() == code_file.GetText())
      return mode;
  }
  return std::nullopt;
}

void SetUnlockMode(CodeFile* code_file, UnlockMode mode)
{
  const std::string_view prefix =
      mode == UnlockMode::Everything ? UNLOCK_EVERYTHING_PREFIX : FOLLOW_SAVE_PREFIX;
  for (size_t i = 0; i < code_file->GetCodes().size(); ++i)
    code_file->SetEnabled(i, code_file->GetCodes()[i].name.starts_with(prefix));
}

CompileResult Compile(std::string_view gct, const CodeFile& code_file)
{
  const auto current_codes = SplitGCT(gct);
  if (!current_codes)
    return {{}, CompileError::InvalidGCT};

  const std::vector<Code>& codes = code_file.GetCodes();
  std::string output{GCT_HEADER};
  std::set<std::string_view> replaced_codes;
  // Our codes go back to where the first of them was, or to the end if there weren't any.
  std::optional<size_t> insert_position;

  for (const std::string_view current : *current_codes)
  {
    if (std::ranges::any_of(codes, [current](const Code& code) {
          return IsSameCode(code, current) || HasSameTarget(code, current);
        }))
    {
      if (!insert_position)
        insert_position = output.size();
      replaced_codes.insert(current);
    }
    else
    {
      output += current;
    }
  }

  std::string enabled_codes;
  std::set<std::string_view> new_codes;
  for (const Code& code : codes)
  {
    if (!code.enabled)
      continue;
    enabled_codes += AsStringView(code.bytes);
    new_codes.insert(AsStringView(code.bytes));
  }
  // Brawl Minus has some codes twice, and in another order.
  if (new_codes == replaced_codes)
    return {std::string(gct), std::nullopt};

  output.insert(insert_position.value_or(output.size()), enabled_codes);
  return FinishGCT(std::move(output));
}

CompileResult Compile(std::string_view gct, std::span<const CodeFile> code_files)
{
  CompileResult result{std::string(gct), std::nullopt};
  for (const CodeFile& code_file : code_files)
  {
    result = Compile(result.gct, code_file);
    if (result.error)
      break;
  }
  return result;
}

CompileResult ApplyFixes(std::string_view gct, const CodeFile& fixes)
{
  const auto current_codes = SplitGCT(gct);
  if (!current_codes)
    return {{}, CompileError::InvalidGCT};

  const std::vector<Code>& codes = fixes.GetCodes();
  std::vector<bool> done(codes.size());
  std::string output{GCT_HEADER};
  for (const std::string_view current : *current_codes)
  {
    const auto code = std::ranges::find_if(codes, [current](const Code& candidate) {
      // Only take out exactly what's in the file.
      return candidate.enabled ? HasSameTarget(candidate, current) : IsSameCode(candidate, current);
    });
    if (code == codes.end())
    {
      output += current;
      continue;
    }

    const size_t index = static_cast<size_t>(code - codes.begin());
    if (code->enabled && !done[index])
      output += AsStringView(code->bytes);
    done[index] = true;
  }

  for (size_t i = 0; i < codes.size(); ++i)
  {
    if (codes[i].enabled && !done[i])
      output += AsStringView(codes[i].bytes);
  }
  return FinishGCT(std::move(output));
}

std::string GetGCTPath()
{
  return File::GetUserPath(D_WIISDCARDSYNCFOLDER_IDX) + SD_GCT_PATH;
}

std::optional<std::string> ReadGCT()
{
  if (!UsesSDFolder())
    return Common::ReadFileFromSDImage(SD_GCT_PATH);

  std::string gct;
  if (!File::ReadFileToString(GetGCTPath(), gct))
    return std::nullopt;
  return gct;
}

std::string GetSourcePath(std::string_view file_name)
{
  const std::string folder = UsesSDFolder() ?
                                 File::GetUserPath(D_WIISDCARDSYNCFOLDER_IDX) + SD_SOURCE_FOLDER :
                                 File::GetUserPath(D_USER_IDX) + "MinusHax/";
  return folder + std::string(file_name);
}

std::string GetBundledSourceFolder()
{
  return File::GetSysDirectory() + "MinusHax/";
}

bool InstallSourceFiles(const std::string& bundled_folder)
{
  constexpr std::string_view EXTENSION = ".txt";
  bool success = true;
  for (const std::string& bundled_path : Common::DoFileSearch(bundled_folder, EXTENSION))
  {
    std::string file_name = PathToFileName(bundled_path);
    file_name.resize(file_name.size() - EXTENSION.size());
    if (!InstallSourceFile(bundled_path, file_name))
    {
      ERROR_LOG_FMT(COMMON, "Failed to install {}", file_name);
      success = false;
    }
  }
  return success;
}

std::optional<CodeFile> LoadFixes(const std::string& bundled_folder)
{
  std::string text;
  if (!File::ReadFileToString(bundled_folder + "GCT/Fixes.txt", text))
    return std::nullopt;
  return CodeFile::Parse(std::move(text));
}

std::optional<LaunchProblem> FindLaunchProblem()
{
  const std::string game_path = Config::Get(Config::MAIN_DEFAULT_ISO);
  if (game_path.empty())
    return LaunchProblem::NoGame;
  if (!File::Exists(game_path))
    return LaunchProblem::GameNotFound;
  if (!DiscIO::CreateDisc(game_path))
    return LaunchProblem::GameNotReadable;

  if (!Config::Get(Config::MAIN_WII_SD_CARD))
    return LaunchProblem::SDCardOff;
  // In this case, the SD card is made from the folder when the game starts.
  if (Config::Get(Config::MAIN_WII_SD_CARD_ENABLE_FOLDER_SYNC) && File::Exists(GetGCTPath()))
    return std::nullopt;
  if (!File::Exists(File::GetUserPath(F_WIISDCARDIMAGE_IDX)))
    return LaunchProblem::SDImageMissing;
  if (!Common::SDImageHasFile(SD_GCT_PATH))
    return LaunchProblem::SDImageIncomplete;
  return std::nullopt;
}

bool IsLauncher(std::string_view path)
{
  std::error_code error;
  const auto folder = StringToPath(File::GetUserPath(D_LAUNCHERS_IDX));
  return std::filesystem::equivalent(StringToPath(path).parent_path(), folder, error);
}

PackageResult Package(const std::string& gct, std::span<const SourceFile> source_files)
{
  if (!File::Exists(File::GetUserPath(F_WIISDCARDIMAGE_IDX)))
    return PackageResult::SDImageMissing;

  if (!BackUpGCT())
    return PackageResult::FolderWriteFailed;

  // The SD card goes first. If it fails, the folder (if used) still has the old GCT, so the settings
  // show up as not compiled yet. The source files are included so that unpacking the SD card doesn't
  // bring back old settings.
  std::vector<Common::SDImageFile> sd_files;
  for (const SourceFile& source_file : source_files)
    sd_files.push_back({SD_SOURCE_FOLDER + source_file.file_name, source_file.text});
  sd_files.push_back({SD_GCT_PATH, gct});
  if (!Common::WriteFilesToSDImage(sd_files))
    return PackageResult::SDImageWriteFailed;

  for (const SourceFile& source_file : source_files)
  {
    if (!SaveTextFile(GetSourcePath(source_file.file_name), source_file.text))
      return PackageResult::FolderWriteFailed;
  }
  if (UsesSDFolder() && !WriteFileAtomically(GetGCTPath(), gct))
    return PackageResult::FolderWriteFailed;
  return PackageResult::Success;
}

bool SaveTextFile(const std::string& path, std::string_view text)
{
  std::string current;
  if (File::ReadFileToString(path, current) && current == text)
    return true;
  return File::CreateFullPath(path) && WriteFileAtomically(path, text);
}
}  // namespace MinusHax
