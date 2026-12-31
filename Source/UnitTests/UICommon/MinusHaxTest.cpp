// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <gtest/gtest.h>

#include <string>
#include <string_view>
#include <vector>

#include "Common/CommonTypes.h"
#include "Common/Config/Config.h"
#include "Common/FatFsUtil.h"
#include "Common/FileUtil.h"
#include "Core/Config/MainSettings.h"
#include "UICommon/MinusHax.h"
#include "UICommon/MinusMatchSettings.h"
#include "UICommon/MinusSaveFile.h"
#include "UICommon/UICommon.h"

using namespace std::string_literals;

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

  const auto characters = MinusHax::GetRandomToggles(code_file, MinusHax::RANDOM_CHARACTER_PREFIX);
  ASSERT_EQ(characters.size(), 3u);
  EXPECT_EQ(characters[0].name, "Bowser");
  EXPECT_TRUE(characters[0].allowed);
  EXPECT_EQ(characters[1].name, "Mr. Game & Watch");
  EXPECT_FALSE(characters[1].allowed);
  EXPECT_EQ(characters[2].name, "Yoshi");
  EXPECT_TRUE(characters[2].allowed);
}

TEST(MinusHax, FindsSections)
{
  const auto code_file = MinusHax::CodeFile::Parse("##########\n"
                                                   "# Not a section\n"
                                                   "##########\n"
                                                   "Main\n* 04000000 00000001\n"
                                                   "##### Page 1 #####\n"
                                                   "!Stage: Disable A\n* 04000000 00000002\n"
                                                   "# (note)\n"
                                                   "Stage: Disable B\n* 04000000 00000003\n"
                                                   "##### Page 2 #####\n"
                                                   "!Stage: Disable C\n* 04000000 00000004\n");
  ASSERT_TRUE(code_file);
  const auto stages = MinusHax::GetRandomToggles(*code_file, MinusHax::RANDOM_STAGE_PREFIX);
  ASSERT_EQ(stages.size(), 3u);
  EXPECT_EQ(code_file->GetCodes()[0].section, "");
  EXPECT_EQ(stages[0].section, "Page 1");
  EXPECT_EQ(stages[1].section, "Page 1");
  EXPECT_EQ(stages[1].name, "B");
  EXPECT_FALSE(stages[1].allowed);
  EXPECT_EQ(stages[2].section, "Page 2");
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
  EXPECT_EQ(MinusHax::Compile(GCT(std::vector<u32>(0x198D8 / 4)), code_file).error,
            CompileError::TooLarge);
}

TEST(MinusHax, MatchSettingsDefaults)
{
  const auto settings = MinusHax::MatchSettings::Defaults();
  EXPECT_EQ(settings.Get("Match type"), 1);
  EXPECT_EQ(settings.Get("Stocks"), 4);
  EXPECT_EQ(settings.Get("Damage ratio"), 10);
  EXPECT_EQ(settings.Get("Status"), 1);

  const auto codes = MinusHax::MakeMatchCodes(settings);
  ASSERT_EQ(codes.GetCodes().size(), 3u);
  // The data that Match Settings.bat makes from its default settings
  const std::vector<u8> expected{0x01, 0x02, 0x04, 0x02, 0x0A, 0x00, 0x08, 0x01, 0x01, 0x00,
                                 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
                                 0x00, 0x01, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  const auto& bytes = codes.GetCodes()[0].bytes;
  EXPECT_EQ(std::vector<u8>(bytes.begin() + 12, bytes.begin() + 40), expected);
  EXPECT_EQ(codes.GetCodes()[1].bytes[11], 7);
  EXPECT_EQ(codes.GetCodes()[2].bytes[11], 7);
}

TEST(MinusHax, MatchSettingsEveryValueSurvivesTheFile)
{
  const auto options = MinusHax::GetMatchOptions();
  for (size_t i = 0; i < options.size(); ++i)
  {
    std::vector<int> values;
    for (const auto& choice : options[i].choices)
      values.push_back(choice.value);
    if (values.empty())
    {
      for (int value = options[i].minimum; value <= options[i].maximum; ++value)
        values.push_back(value);
    }

    auto settings = MinusHax::MatchSettings::Defaults();
    const std::string original = settings.GetText();
    for (const int value : values)
    {
      settings.Set(i, value);
      const auto reparsed = MinusHax::MatchSettings::Parse(settings.GetText());
      ASSERT_TRUE(reparsed) << reparsed.error();
      for (size_t j = 0; j < options.size(); ++j)
      {
        EXPECT_EQ(reparsed->Get(j), settings.Get(j)) << options[j].name;
        if (i != j)
        {
          EXPECT_EQ(reparsed->Get(j), MinusHax::MatchSettings::Defaults().Get(j));
        }
      }
    }
    settings.SetToDefault(i);
    // A longer value moves the note, so only that line can differ.
    if (options[i].name != "Solo turbo" && options[i].name != "Stage choice" &&
        options[i].name != "Stamina type")
    {
      EXPECT_EQ(settings.GetText(), original) << options[i].name;
    }
  }
}

TEST(MinusHax, MatchSettingsAcceptsHandEditedFile)
{
  std::string text = MinusHax::MatchSettings::Defaults().GetText();
  const auto replace = [&text](std::string_view from, std::string_view to) {
    const size_t position = text.find(from);
    ASSERT_NE(position, std::string::npos);
    text.replace(position, from.size(), to);
  };
  replace("Stocks             = 4         # 1 to 99", "stocks=12");
  replace("= choose  ", "=  LOSER\xE2\x80\x99S   pick");
  replace("= 1.0", "= 1,5");
  replace("= 2  ", "= None");
  replace("Lip's Stick        = on", "Lip\xE2\x80\x99s Stick\t= off");
  text = "\xEF\xBB\xBF" + text;

  auto settings = MinusHax::MatchSettings::Parse(text);
  ASSERT_TRUE(settings) << settings.error();
  EXPECT_EQ(settings->Get("Stocks"), 12);
  EXPECT_EQ(settings->Get("Stage choice"), 4);
  EXPECT_EQ(settings->Get("Damage ratio"), 15);
  EXPECT_EQ(settings->Get("Time limit"), 0);
  EXPECT_EQ(settings->Get("Lip's Stick"), 0);

  settings->Set(MinusHax::FindMatchOption("Stocks"), 3);
  replace("stocks=12", "stocks=3");
  EXPECT_EQ(settings->GetText(), text);
}

TEST(MinusHax, MatchSettingsErrors)
{
  const std::string text = MinusHax::MatchSettings::Defaults().GetText();
  const auto error = [&text](std::string_view from, std::string_view to) {
    std::string edited = text;
    edited.replace(edited.find(from), from.size(), to);
    const auto result = MinusHax::MatchSettings::Parse(edited);
    return result ? std::string{} : result.error();
  };
  EXPECT_EQ(error("= 4  ", "= 0  "), "Line 12: Stocks can't be \"0\".");
  EXPECT_EQ(error("= 4  ", "= 100"), "Line 12: Stocks can't be \"100\".");
  EXPECT_EQ(error("= 4  ", "= none "), "Line 12: Stocks can't be \"none\".");
  EXPECT_EQ(error("= 4  ", "=    "), "Line 12: Stocks can't be \"\".");
  EXPECT_EQ(error("= 1.0", "= 2.1"), "Line 15: Damage ratio can't be \"2.1\".");
  EXPECT_EQ(error("Stocks             =", "Stonks ="), "Line 12 is not a setting: Stonks = 4");
  EXPECT_EQ(error("Pause ", "Stocks"), "Line 19: Stocks is in the file twice.");
  EXPECT_EQ(error("Stocks", "#"), "Stocks is missing.");
  EXPECT_EQ(MinusHax::MatchSettings::Parse("").error(), "Match type is missing.");
}

TEST(MinusHax, CompileReplacesMatchSettings)
{
  auto settings = MinusHax::MatchSettings::Defaults();
  const std::vector<MinusHax::CodeFile> before{ParseSource(), MinusHax::MakeMatchCodes(settings)};
  settings.Set(MinusHax::FindMatchOption("Stocks"), 3);
  settings.Set(MinusHax::FindMatchOption("Mode"), 2);
  settings.Set(MinusHax::FindMatchOption("Stamina type"), 3);
  settings.Set(MinusHax::FindMatchOption("Solo turbo"), 1);
  settings.Set(MinusHax::FindMatchOption("Smash Ball"), 0);
  settings.Set(MinusHax::FindMatchOption("Screw Attack"), 0);
  const std::vector<MinusHax::CodeFile> after{ParseSource(), MinusHax::MakeMatchCodes(settings)};

  const auto first = MinusHax::Compile(GCT({0x04000000, 0x12345678}), before);
  ASSERT_FALSE(first.error);
  EXPECT_EQ(MinusHax::Compile(first.gct, before).gct, first.gct);
  const auto second = MinusHax::Compile(first.gct, after);
  ASSERT_FALSE(second.error);
  ASSERT_EQ(second.gct.size(), first.gct.size());

  std::vector<std::pair<int, int>> changes;
  for (size_t i = 0; i < first.gct.size(); ++i)
  {
    if (first.gct[i] != second.gct[i])
      changes.emplace_back(static_cast<u8>(first.gct[i]), static_cast<u8>(second.gct[i]));
  }
  // Stocks, stamina type, mode, both ends of the item mask, and both solo codes
  const std::vector<std::pair<int, int>> expected{{4, 3},       {0, 3}, {0, 2}, {1, 0},
                                                  {0xFF, 0xFE}, {7, 3}, {7, 3}};
  EXPECT_EQ(changes, expected);
  EXPECT_EQ(MinusHax::Compile(second.gct, before).gct, first.gct);

  // An older version of a code is replaced.
  std::string other = first.gct;
  other[other.size() - 9] ^= 1;
  EXPECT_EQ(MinusHax::Compile(other, before).gct, first.gct);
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
  ASSERT_TRUE(File::CreateFullPath(MinusHax::GetSourcePath("RandomSelect.asm")));
  ASSERT_TRUE(File::CreateFullPath(File::GetUserPath(F_WIISDCARDIMAGE_IDX)));
  ASSERT_TRUE(File::WriteStringToFile(other_path, "before"));
  ASSERT_TRUE(File::WriteStringToFile(MinusHax::GetGCTPath(), old_gct));
  ASSERT_TRUE(
      MinusHax::SaveTextFile(MinusHax::GetSourcePath("RandomSelect.asm"), code_file.GetText()));

  const std::string new_gct = MinusHax::Compile(old_gct, code_file).gct;
  const auto package = [&] {
    const std::vector<MinusHax::SourceFile> source_files{{"RandomSelect.asm", code_file.GetText()},
                                                         {"New.asm", "Only made for the SD card"}};
    return MinusHax::Package(new_gct, source_files);
  };
  EXPECT_EQ(package(), MinusHax::PackageResult::SDImageMissing);

  EXPECT_FALSE(Common::SDImageHasFile("Minusery/RSBE01.GCT"));
  const auto not_cancelled = [] { return false; };
  ASSERT_TRUE(Common::SyncSDFolderToSDImage(not_cancelled, false));
  EXPECT_TRUE(Common::SDImageHasFile("Minusery/RSBE01.GCT"));
  EXPECT_FALSE(Common::SDImageHasFile("Minusery/missing.bin"));

  // Only on the SD card from here on, like a stage that was made in the game.
  ASSERT_TRUE(File::Delete(other_path));
  code_file.SetEnabled(1, true);
  ASSERT_EQ(package(), MinusHax::PackageResult::Success);

  std::string contents;
  EXPECT_TRUE(File::ReadFileToString(MinusHax::GetGCTPath(), contents));
  EXPECT_EQ(contents, new_gct);
  EXPECT_TRUE(File::ReadFileToString(
      File::GetUserPath(D_BACKUP_IDX) + "MinusHax/RSBE01 (previous).GCT", contents));
  EXPECT_EQ(contents, old_gct);

  ASSERT_TRUE(Common::SyncSDImageToSDFolder(not_cancelled));
  EXPECT_TRUE(File::ReadFileToString(MinusHax::GetGCTPath(), contents));
  EXPECT_EQ(contents, new_gct);
  EXPECT_TRUE(File::ReadFileToString(MinusHax::GetSourcePath("RandomSelect.asm"), contents));
  EXPECT_EQ(contents, code_file.GetText());
  EXPECT_TRUE(File::ReadFileToString(MinusHax::GetSourcePath("New.asm"), contents));
  EXPECT_EQ(contents, "Only made for the SD card");
  EXPECT_TRUE(File::ReadFileToString(other_path, contents));
  EXPECT_EQ(contents, "before");

  File::DeleteDirRecursively(user_dir);
}

namespace
{
std::string GetRealSysFolder()
{
  std::string folder = File::GetExeDirectory();
#ifdef __APPLE__
  // Without an app bundle, this is one level too high.
  folder += "/Tests";
#endif
  return folder + "/Sys/";
}

std::string GetRealBundledFolder()
{
  return GetRealSysFolder() + "MinusHax/";
}
}  // namespace

TEST(MinusHax, InstallsSourceFiles)
{
  const std::string user_dir = File::CreateTempDir();
  ASSERT_FALSE(user_dir.empty());
  UICommon::SetUserDirectory(user_dir);
  const std::string backup = File::GetUserPath(D_BACKUP_IDX) + "MinusHax/RandomSelect.asm";
  const auto install = [] { return MinusHax::InstallSourceFiles(GetRealBundledFolder()); };
  ASSERT_TRUE(File::IsDirectory(GetRealBundledFolder()));

  // Without a GCT, nothing is put in the SD folder.
  const std::string sd_folder = File::GetUserPath(D_WIISDCARDSYNCFOLDER_IDX);
  EXPECT_TRUE(install());
  EXPECT_TRUE(File::Exists(user_dir + "/MinusHax/RandomSelect.asm"));
  EXPECT_FALSE(File::Exists(sd_folder + "Minusery"));

  const std::string gct = GCT({0x04000000, 0x12345678});
  ASSERT_TRUE(File::CreateFullPath(MinusHax::GetGCTPath()));
  ASSERT_TRUE(File::WriteStringToFile(MinusHax::GetGCTPath(), gct));
  const std::string characters = MinusHax::GetSourcePath("RandomSelect.asm");
  const std::string stages = MinusHax::GetSourcePath("StageSelect.asm");
  EXPECT_TRUE(characters.starts_with(sd_folder));
  EXPECT_FALSE(File::Exists(characters));
  EXPECT_TRUE(install());

  std::string text;
  ASSERT_TRUE(File::ReadFileToString(stages, text));
  const auto stage_file = MinusHax::CodeFile::Parse(text);
  ASSERT_TRUE(stage_file);
  EXPECT_EQ(MinusHax::GetRandomToggles(*stage_file, MinusHax::RANDOM_STAGE_PREFIX).size(), 60u);

  std::string original;
  ASSERT_TRUE(File::ReadFileToString(characters, original));
  auto character_file = MinusHax::CodeFile::Parse(original).value();
  const auto toggles =
      MinusHax::GetRandomToggles(character_file, MinusHax::RANDOM_CHARACTER_PREFIX);
  EXPECT_EQ(toggles.size(), 45u);
  for (const auto& toggle : toggles)
    EXPECT_TRUE(toggle.allowed) << toggle.name;
  EXPECT_FALSE(MinusHax::Compile(gct, std::vector{character_file, *stage_file}).error);

  // A file with other choices, but the same codes, stays exactly as it is.
  character_file.SetEnabled(toggles[3].code_index, true);
  const std::string with_choice = character_file.GetText();
  ASSERT_TRUE(File::WriteStringToFile(characters, with_choice + "# My comment"));
  EXPECT_TRUE(install());
  ASSERT_TRUE(File::ReadFileToString(characters, text));
  EXPECT_EQ(text, with_choice + "# My comment");
  EXPECT_FALSE(File::Exists(backup));

  // A file with older codes is replaced, but keeps the choices.
  std::string older = with_choice;
  older.replace(older.find("60000000"), 8, "60000001");
  ASSERT_TRUE(File::WriteStringToFile(characters, older));
  EXPECT_TRUE(install());
  ASSERT_TRUE(File::ReadFileToString(characters, text));
  EXPECT_EQ(text, with_choice);
  ASSERT_TRUE(File::ReadFileToString(backup, text));
  EXPECT_EQ(text, older);

  // The older codes are replaced in the GCT too.
  const auto older_file = MinusHax::CodeFile::Parse(older).value();
  EXPECT_EQ(MinusHax::Compile(MinusHax::Compile(gct, older_file).gct, character_file).gct,
            MinusHax::Compile(gct, character_file).gct);

  ASSERT_TRUE(File::WriteStringToFile(characters, "Damaged"));
  EXPECT_TRUE(install());
  ASSERT_TRUE(File::ReadFileToString(characters, text));
  EXPECT_EQ(text, "Damaged");

  File::DeleteDirRecursively(user_dir);
}

TEST(MinusHax, SwitchesUnlocks)
{
  using MinusHax::UnlockMode;
  std::string text;
  ASSERT_TRUE(File::ReadFileToString(GetRealBundledFolder() + "SaveUnlocks.asm.txt", text));
  auto code_file = MinusHax::CodeFile::Parse(text).value();
  EXPECT_EQ(MinusHax::GetUnlockMode(code_file), UnlockMode::Everything);

  // Like the GCT that Brawl Minus comes with: some codes are there twice, with others in between.
  const std::string original =
      GCT({0x04000000, 1,          0x0404E818, 0x38600001, 0x0404E83C, 0x38600001, 0x046AB860,
           0x38000FFF, 0x046AB8DC, 0x38000FFF, 0x0404E7D0, 0x38600001, 0x0404E818, 0x38600001,
           0x0404E83C, 0x38600001, 0x0404E7F4, 0x38600001, 0x046AB860, 0x38000FFF, 0x046AB8DC,
           0x38000FFF, 0x066838E8, 8,          0x60000000, 0x38000005, 0xC26838C0, 3,
           0x3D805555, 0x618C5555, 0x7D83012E, 0x7C03002E, 0x60000000, 0,          0x046F5D58,
           0x930F0008, 0x0604F4A0, 8,          0x38600001, 0x4E800020, 0x0604F654, 8,
           0x38600001, 0x4E800020, 0x04000004, 2});
  EXPECT_EQ(MinusHax::Compile(original, code_file).gct, original);

  MinusHax::SetUnlockMode(&code_file, UnlockMode::FollowSave);
  EXPECT_EQ(MinusHax::GetUnlockMode(code_file), UnlockMode::FollowSave);
  const std::string follow_save = MinusHax::Compile(original, code_file).gct;
  const std::string start = GCT({0x04000000, 1, 0xC2683150});
  EXPECT_TRUE(follow_save.starts_with(start.substr(0, 20)));
  const std::vector<u32> removed_codes{0x0604F4A0, 0x0604F654, 0x0404E7D0, 0x0404E7F4,
                                       0x0404E818, 0x0404E83C, 0x046AB860, 0x046AB8DC,
                                       0x066838E8, 0xC26838C0, 0x046F5D58};
  for (const u32 removed : removed_codes)
  {
    EXPECT_EQ(follow_save.find(GCT({removed}).substr(8, 4)), std::string::npos) << removed;
  }
  EXPECT_EQ(MinusHax::Compile(follow_save, code_file).gct, follow_save);

  // Going back gives the same codes, but each of them only once.
  MinusHax::SetUnlockMode(&code_file, UnlockMode::Everything);
  EXPECT_EQ(code_file.GetText(), text);
  const std::string everything = MinusHax::Compile(follow_save, code_file).gct;
  EXPECT_EQ(everything.size(), original.size() - 4 * 8);
  EXPECT_EQ(everything.find(GCT({0xC2683150}).substr(8, 4)), std::string::npos);
  EXPECT_EQ(MinusHax::Compile(everything, code_file).gct, everything);

  // Edited by hand
  code_file.SetEnabled(0, false);
  EXPECT_FALSE(MinusHax::GetUnlockMode(code_file));
}

// Brawl Minus comes with an SD card image, but not with the folder it was made from.
TEST(MinusHax, WorksWithOnlyTheSDImage)
{
  const std::string user_dir = File::CreateTempDir();
  ASSERT_FALSE(user_dir.empty());
  UICommon::SetUserDirectory(user_dir);
  const std::string sd_folder = File::GetUserPath(D_WIISDCARDSYNCFOLDER_IDX);
  const std::string gct = GCT({0x04000000, 0x12345678});
  const auto not_cancelled = [] { return false; };
  EXPECT_FALSE(MinusHax::ReadGCT());

  ASSERT_TRUE(File::CreateFullPath(MinusHax::GetGCTPath()));
  ASSERT_TRUE(File::WriteStringToFile(MinusHax::GetGCTPath(), gct));
  ASSERT_TRUE(File::CreateFullPath(File::GetUserPath(F_WIISDCARDIMAGE_IDX)));
  ASSERT_TRUE(Common::SyncSDFolderToSDImage(not_cancelled, false));
  ASSERT_TRUE(File::DeleteDirRecursively(sd_folder));
  EXPECT_EQ(MinusHax::ReadGCT(), gct);

  ASSERT_TRUE(MinusHax::InstallSourceFiles(GetRealBundledFolder()));
  const std::string path = MinusHax::GetSourcePath("RandomSelect.asm");
  EXPECT_EQ(path, user_dir + "/MinusHax/RandomSelect.asm");
  std::string text;
  ASSERT_TRUE(File::ReadFileToString(path, text));
  auto code_file = MinusHax::CodeFile::Parse(text).value();
  code_file.SetEnabled(
      MinusHax::GetRandomToggles(code_file, MinusHax::RANDOM_CHARACTER_PREFIX)[3].code_index, true);

  const std::string new_gct = MinusHax::Compile(gct, code_file).gct;
  // The folder for the source files isn't on the SD card yet.
  ASSERT_EQ(MinusHax::Package(new_gct, std::vector<MinusHax::SourceFile>{
                                           {"RandomSelect.asm", code_file.GetText()}}),
            MinusHax::PackageResult::Success);
  EXPECT_FALSE(File::Exists(sd_folder + "Minusery"));
  EXPECT_EQ(MinusHax::ReadGCT(), new_gct);
  ASSERT_TRUE(File::ReadFileToString(path, text));
  EXPECT_EQ(text, code_file.GetText());
  ASSERT_TRUE(File::ReadFileToString(
      File::GetUserPath(D_BACKUP_IDX) + "MinusHax/RSBE01 (previous).GCT", text));
  EXPECT_EQ(text, gct);

  // Settings that came with the SD card are used.
  ASSERT_TRUE(File::Delete(path));
  ASSERT_TRUE(MinusHax::InstallSourceFiles(GetRealBundledFolder()));
  ASSERT_TRUE(File::ReadFileToString(path, text));
  EXPECT_EQ(text, code_file.GetText());

  File::DeleteDirRecursively(user_dir);
}

TEST(MinusHax, ApplyFixes)
{
  const auto fixes = MinusHax::CodeFile::Parse("Replaced\n* C2000010 00000001\n* 11111111 00000000\n"
                                               "Added\n* C2000020 00000001\n* 22222222 00000000\n"
                                               "!Taken out\n* 04000030 00000001\n")
                         .value();
  const std::string gct = GCT({0x04000000, 1, 0xC2000010, 2, 0x33333333, 0x44444444, 0x55555555, 0,
                               0x04000030, 1, 0x04000040, 1});
  const std::string expected = GCT({0x04000000, 1, 0xC2000010, 1, 0x11111111, 0, 0x04000040, 1,
                                    0xC2000020, 1, 0x22222222, 0});
  EXPECT_EQ(MinusHax::ApplyFixes(gct, fixes).gct, expected);
  EXPECT_EQ(MinusHax::ApplyFixes(expected, fixes).gct, expected);

  // Something else for the address of a code that's taken out isn't touched.
  const std::string other = GCT({0x04000030, 2});
  EXPECT_TRUE(MinusHax::ApplyFixes(other, fixes).gct.starts_with(other.substr(0, 16)));
  EXPECT_EQ(MinusHax::ApplyFixes("", fixes).error, MinusHax::CompileError::InvalidGCT);

  EXPECT_TRUE(MinusHax::LoadFixes(GetRealBundledFolder()));
  EXPECT_FALSE(MinusHax::LoadFixes("does not exist/"));
}

TEST(MinusHax, FindsLaunchProblems)
{
  const std::string user_dir = File::CreateTempDir();
  ASSERT_FALSE(user_dir.empty());
  UICommon::SetUserDirectory(user_dir);
  Config::Init();
  using MinusHax::LaunchProblem;

  EXPECT_EQ(MinusHax::FindLaunchProblem(), LaunchProblem::NoGame);
  Config::SetCurrent(Config::MAIN_DEFAULT_ISO, "C:/Brawl.iso");
  EXPECT_EQ(MinusHax::FindLaunchProblem(), LaunchProblem::GameNotFound);
  const std::string iso = user_dir + "/Brawl.iso";
  ASSERT_TRUE(File::WriteStringToFile(iso, "Not a game"));
  Config::SetCurrent(Config::MAIN_DEFAULT_ISO, iso);
  EXPECT_EQ(MinusHax::FindLaunchProblem(), LaunchProblem::GameNotReadable);

  const std::string launchers = File::GetUserPath(D_LAUNCHERS_IDX);
  ASSERT_TRUE(File::CreateFullPath(launchers));
  EXPECT_TRUE(MinusHax::IsLauncher(launchers + "Minus Launcher.dol"));
  EXPECT_FALSE(MinusHax::IsLauncher(user_dir + "/other.dol"));
  EXPECT_FALSE(MinusHax::IsLauncher("/does not exist/other.dol"));

  Config::Shutdown();
  File::DeleteDirRecursively(user_dir);
}

TEST(MinusHax, ChangesSaveFile)
{
  const std::string user_dir = File::CreateTempDir();
  ASSERT_FALSE(user_dir.empty());
  UICommon::SetUserDirectory(user_dir);
  const std::string save_folder =
      File::GetUserPath(D_WIIROOT_IDX) + "/title/00010000/52534245/data/";
  const std::string completed = GetRealSysFolder() + "NetplaySave/title/00010000/52534245/data";
  EXPECT_TRUE(
      MinusHax::GetCompletedSaveFolder().ends_with("NetplaySave/title/00010000/52534245/data"));
  const auto read = [](const std::string& path) {
    std::string contents;
    EXPECT_TRUE(File::ReadFileToString(path, contents)) << path;
    return contents;
  };

  // All characters and stages are unlocked in the save file that Dolphin comes with.
  const std::string completed_save = read(completed + "/autosv0.bin");
  ASSERT_EQ(completed_save.size(), 50816u);
  EXPECT_EQ(read(completed + "/autosv1.bin"), completed_save);
  EXPECT_EQ(completed_save.substr(8, 8), "\xB6\xDB\x6D\xB6\x00\x00\x03\x6D"s);
  EXPECT_EQ(completed_save.substr(0x20, 4), "\x00\x00\x0F\xFF"s);

  // Nothing to back up yet
  EXPECT_FALSE(MinusHax::HasSaveFile());
  MinusHax::SaveFileResult result = MinusHax::ClearSaveFile();
  EXPECT_EQ(result.error, MinusHax::SaveFileError::None);
  EXPECT_EQ(result.backup_folder, "");

  ASSERT_TRUE(File::CreateFullPath(save_folder));
  ASSERT_TRUE(File::WriteStringToFile(save_folder + "autosv0.bin", "mine"));
  ASSERT_TRUE(File::WriteStringToFile(save_folder + "extra.bin", "mine too"));
  EXPECT_TRUE(MinusHax::HasSaveFile());

  result = MinusHax::RestoreCompletedSaveFile(user_dir + "/missing");
  EXPECT_EQ(result.error, MinusHax::SaveFileError::CompletedSaveMissing);
  EXPECT_EQ(read(save_folder + "autosv0.bin"), "mine");

  result = MinusHax::RestoreCompletedSaveFile(completed);
  EXPECT_EQ(result.error, MinusHax::SaveFileError::None);
  EXPECT_EQ(read(result.backup_folder + "/autosv0.bin"), "mine");
  EXPECT_EQ(read(result.backup_folder + "/extra.bin"), "mine too");
  EXPECT_FALSE(File::Exists(save_folder + "extra.bin"));
  const auto files = File::ScanDirectoryTree(completed, false).children;
  EXPECT_EQ(files.size(), 10u);
  EXPECT_EQ(File::ScanDirectoryTree(save_folder, false).children.size(), files.size());
  for (const File::FSTEntry& file : files)
    EXPECT_EQ(read(save_folder + file.virtualName), read(file.physicalName));

  // Also within the same second, each backup has its own folder.
  const std::string first_backup = result.backup_folder;
  result = MinusHax::ClearSaveFile();
  EXPECT_EQ(result.error, MinusHax::SaveFileError::None);
  EXPECT_NE(result.backup_folder, first_backup);
  EXPECT_EQ(read(result.backup_folder + "/autosv0.bin"), completed_save);
  EXPECT_EQ(read(first_backup + "/autosv0.bin"), "mine");
  EXPECT_FALSE(MinusHax::HasSaveFile());

  File::DeleteDirRecursively(user_dir);
}
