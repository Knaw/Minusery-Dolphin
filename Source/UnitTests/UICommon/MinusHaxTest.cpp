// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <gtest/gtest.h>

#include <string>
#include <string_view>
#include <vector>

#include "Common/CommonTypes.h"
#include "Common/FatFsUtil.h"
#include "Common/FileUtil.h"
#include "UICommon/MinusHax.h"
#include "UICommon/UICommon.h"

namespace
{
constexpr std::string_view SOURCE = "# Comment, with a ! in it\r\n"
                                    "\r\n"
                                    "Random Select Filter (main code)\r\n"
                                    "* C2683154 00000001\r\n"
                                    "* 60000000 00000000\r\n"
                                    "\r\n"
                                    "!Random: Disable Bowser\r\n"
                                    "* 0457FE30 524E4F46\r\n"
                                    "\r\n"
                                    "Random: Disable Mr. Game & Watch\r\n"
                                    "* 0457FE48 524E4F46\r\n"
                                    "\r\n"
                                    "!Random: Disable Yoshi\r\n"
                                    "* 0457FE14 524E4F46";

std::string GCT(const std::vector<u32>& words)
{
  std::string result;
  const auto append = [&result](u32 word) {
    for (int shift = 24; shift >= 0; shift -= 8)
      result += static_cast<char>(word >> shift);
  };
  append(0x00D0C0DE);
  append(0x00D0C0DE);
  for (const u32 word : words)
    append(word);
  append(0xF0000000);
  append(0);
  return result;
}

MinusHax::CodeFile ParseSource()
{
  return MinusHax::CodeFile::Parse(std::string(SOURCE)).value();
}
}  // namespace

TEST(MinusHax, ParsesSource)
{
  const auto code_file = ParseSource();
  ASSERT_EQ(code_file.GetCodes().size(), 4u);
  EXPECT_TRUE(code_file.GetCodes()[0].enabled);
  EXPECT_EQ(code_file.GetCodes()[0].bytes.size(), 16u);

  const auto characters = MinusHax::GetRandomCharacters(code_file);
  ASSERT_EQ(characters.size(), 3u);
  EXPECT_EQ(characters[0].name, "Bowser");
  EXPECT_TRUE(characters[0].allowed);
  EXPECT_EQ(characters[1].name, "Mr. Game & Watch");
  EXPECT_FALSE(characters[1].allowed);
  EXPECT_EQ(characters[2].name, "Yoshi");
  EXPECT_TRUE(characters[2].allowed);
}

TEST(MinusHax, RejectsUnsupportedSource)
{
  EXPECT_FALSE(MinusHax::CodeFile::Parse(""));
  EXPECT_FALSE(MinusHax::CodeFile::Parse("* 0457FE30 524E4F46\n"));
  EXPECT_FALSE(MinusHax::CodeFile::Parse("Name\n* 0457FE30 524E4F4\n"));
  EXPECT_FALSE(MinusHax::CodeFile::Parse("Name\nHOOK @ $80683154\n"));
}

TEST(MinusHax, SetEnabledOnlyChangesTheMarks)
{
  auto code_file = ParseSource();
  code_file.SetEnabled(1, true);
  code_file.SetEnabled(2, false);
  code_file.SetEnabled(3, true);

  const auto reparsed = MinusHax::CodeFile::Parse(code_file.GetText());
  ASSERT_TRUE(reparsed);
  EXPECT_TRUE(reparsed->GetCodes()[1].enabled);
  EXPECT_FALSE(reparsed->GetCodes()[2].enabled);
  EXPECT_TRUE(reparsed->GetCodes()[3].enabled);

  code_file.SetEnabled(3, false);
  code_file.SetEnabled(1, false);
  code_file.SetEnabled(2, true);
  EXPECT_EQ(code_file.GetText(), SOURCE);
}

TEST(MinusHax, CompileAddsAndReplacesCodes)
{
  auto code_file = ParseSource();
  const std::string original = GCT({0x04000000, 0x12345678});
  const std::string expected =
      GCT({0x04000000, 0x12345678, 0xC2683154, 1, 0x60000000, 0, 0x0457FE48, 0x524E4F46});

  const auto added = MinusHax::Compile(original, code_file);
  ASSERT_FALSE(added.error);
  EXPECT_EQ(added.gct, expected);

  // Compiling without changes gives the same file.
  EXPECT_EQ(MinusHax::Compile(expected, code_file).gct, expected);

  code_file.SetEnabled(1, true);
  code_file.SetEnabled(2, false);
  EXPECT_EQ(MinusHax::Compile(expected, code_file).gct,
            GCT({0x04000000, 0x12345678, 0xC2683154, 1, 0x60000000, 0, 0x0457FE30, 0x524E4F46}));
}

TEST(MinusHax, CompileKeepsPositionAndEmbeddedData)
{
  auto code_file = ParseSource();
  // The same bytes as a character code, but as data of an ASM insert, a string write and a goto.
  const std::vector<u32> before{0xC2000000, 1, 0x0457FE48, 0x524E4F46,
                                0x16000000, 5, 0x0457FE48, 0x524E4F46,
                                0x66200001, 0, 0x0457FE48, 0x524E4F46};
  const std::vector<u32> ours{0xC2683154, 1, 0x60000000, 0, 0x0457FE48, 0x524E4F46};
  const std::vector<u32> after{0x04000000, 1};

  std::vector<u32> words = before;
  words.insert(words.end(), ours.begin(), ours.end());
  words.insert(words.end(), after.begin(), after.end());
  EXPECT_EQ(MinusHax::Compile(GCT(words), code_file).gct, GCT(words));

  code_file.SetEnabled(2, false);
  std::vector<u32> expected = before;
  expected.insert(expected.end(), ours.begin(), ours.begin() + 4);
  expected.insert(expected.end(), after.begin(), after.end());
  EXPECT_EQ(MinusHax::Compile(GCT(words), code_file).gct, GCT(expected));
}

TEST(MinusHax, CompileErrors)
{
  using MinusHax::CompileError;
  const auto code_file = ParseSource();
  EXPECT_EQ(MinusHax::Compile("", code_file).error, CompileError::InvalidGCT);
  // ASM insert that is longer than the file
  EXPECT_EQ(MinusHax::Compile(GCT({0xC2000000, 9}), code_file).error, CompileError::InvalidGCT);
  // End of codes in the middle of the file
  EXPECT_EQ(MinusHax::Compile(GCT({0xF0000000, 0, 0x04000000, 0}), code_file).error,
            CompileError::InvalidGCT);
  // Another code hooks the same address
  EXPECT_EQ(MinusHax::Compile(GCT({0xC2683154, 1, 0x38600000, 0}), code_file).error,
            CompileError::ConflictingCode);
  EXPECT_EQ(MinusHax::Compile(GCT(std::vector<u32>(0x198D8 / 4)), code_file).error,
            CompileError::TooLarge);
}

TEST(MinusHax, PackageReplacesOnlyItsFiles)
{
  const std::string user_dir = File::CreateTempDir();
  ASSERT_FALSE(user_dir.empty());
  UICommon::SetUserDirectory(user_dir);

  const std::string other_path =
      File::GetUserPath(D_WIISDCARDSYNCFOLDER_IDX) + "Minusery/pf/other.bin";
  const std::string old_gct = GCT({0x04000000, 0x12345678});
  auto code_file = ParseSource();

  ASSERT_TRUE(File::CreateFullPath(other_path));
  ASSERT_TRUE(File::CreateFullPath(MinusHax::GetRandomSelectPath()));
  ASSERT_TRUE(File::CreateFullPath(File::GetUserPath(F_WIISDCARDIMAGE_IDX)));
  ASSERT_TRUE(File::WriteStringToFile(other_path, "before"));
  ASSERT_TRUE(File::WriteStringToFile(MinusHax::GetGCTPath(), old_gct));
  ASSERT_TRUE(MinusHax::SaveCodeFile(code_file, MinusHax::GetRandomSelectPath()));

  const std::string new_gct = MinusHax::Compile(old_gct, code_file).gct;
  EXPECT_EQ(MinusHax::Package(new_gct, code_file), MinusHax::PackageResult::SDImageMissing);

  const auto not_cancelled = [] { return false; };
  ASSERT_TRUE(Common::SyncSDFolderToSDImage(not_cancelled, false));

  // Only on the SD card from here on, like a stage that was made in the game.
  ASSERT_TRUE(File::Delete(other_path));
  code_file.SetEnabled(1, true);
  ASSERT_EQ(MinusHax::Package(new_gct, code_file), MinusHax::PackageResult::Success);

  std::string contents;
  EXPECT_TRUE(File::ReadFileToString(MinusHax::GetGCTPath(), contents));
  EXPECT_EQ(contents, new_gct);
  EXPECT_TRUE(File::ReadFileToString(
      File::GetUserPath(D_BACKUP_IDX) + "MinusHax/RSBE01 (previous).GCT", contents));
  EXPECT_EQ(contents, old_gct);

  ASSERT_TRUE(Common::SyncSDImageToSDFolder(not_cancelled));
  EXPECT_TRUE(File::ReadFileToString(MinusHax::GetGCTPath(), contents));
  EXPECT_EQ(contents, new_gct);
  EXPECT_TRUE(File::ReadFileToString(MinusHax::GetRandomSelectPath(), contents));
  EXPECT_EQ(contents, code_file.GetText());
  EXPECT_TRUE(File::ReadFileToString(other_path, contents));
  EXPECT_EQ(contents, "before");

  File::DeleteDirRecursively(user_dir);
}
