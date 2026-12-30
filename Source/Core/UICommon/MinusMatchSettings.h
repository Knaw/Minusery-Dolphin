// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Common/CommonTypes.h"
#include "UICommon/MinusHax.h"

// Match rules, Special Brawl options, solo turbo and items that the game loads when it starts.
//
// They are kept in "Match Settings/Match Settings.txt" next to the program, a list of "Name =
// value" lines that "Match Settings.bat" uses too. Three Gecko codes are made from it. On a Mac
// without portable.txt next to the app, they are in the user folder instead.
namespace MinusHax
{
enum class MatchSection
{
  Rules,
  SpecialBrawl,
  Solo,
  ItemFrequency,
  // On or off, in the order of the game's item switch
  Item,
};

struct MatchChoice
{
  // How it's written in the file
  std::string_view word;
  // How it's shown in the settings window
  std::string_view label;
  u8 value;
};

struct MatchOption
{
  MatchSection section;
  // How it's written in the file
  std::string_view name;
  // How it's shown in the settings window
  std::string_view label;
  std::string_view default_word;
  std::string_view description;
  // Empty for numbers
  std::span<const MatchChoice> choices;
  // For numbers. 0 is written as "none" if it's in range.
  int minimum = 0;
  int maximum = 0;
  // The number is in tenths.
  bool is_ratio = false;
};

std::span<const MatchOption> GetMatchOptions();
// The name must be the one of an existing option.
size_t FindMatchOption(std::string_view name);

class MatchSettings
{
public:
  // On failure, returns a sentence that tells what is wrong with the file.
  static std::expected<MatchSettings, std::string> Parse(std::string text);
  static MatchSettings Defaults();

  const std::string& GetText() const { return m_text; }

  int Get(size_t option) const { return m_values[option].value; }
  int Get(std::string_view name) const { return Get(FindMatchOption(name)); }
  // Replaces only the value in the text. The value must be valid for that option.
  void Set(size_t option, int value);
  void SetToDefault(size_t option);

private:
  struct Value
  {
    int value = -1;
    // Where the value is in the text, including the spaces between it and the note after it
    size_t offset = 0;
    size_t length = 0;
  };

  std::string m_text;
  std::vector<Value> m_values;
};

// The source file with the codes for these settings, MatchSettings.asm.
CodeFile MakeMatchCodes(const MatchSettings& settings);

std::string GetMatchSettingsPath();
}  // namespace MinusHax
