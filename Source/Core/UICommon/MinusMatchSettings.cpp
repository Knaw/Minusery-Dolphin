// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "UICommon/MinusMatchSettings.h"

#include <algorithm>
#include <array>
#include <optional>

#include <fmt/format.h>

#include "Common/Assert.h"
#include "Common/CommonPaths.h"
#include "Common/FileUtil.h"
#include "Common/StringUtil.h"

namespace MinusHax
{
namespace
{
constexpr MatchChoice ON_OFF[] = {{"off", "Off", 0}, {"on", "On", 1}};
constexpr MatchChoice MATCH_TYPES[] = {
    {"time", "Time", 0}, {"stock", "Stock", 1}, {"coin", "Coin", 2}};
constexpr MatchChoice BUFFERS[] = {{"off", "Off", 0}, {"relay", "Relay", 1}, {"on", "On", 2}};
constexpr MatchChoice STAGE_CHOICES[] = {{"choose", "Choose", 0},
                                         {"random", "Random", 1},
                                         {"turns", "Turns", 2},
                                         {"ordered", "Ordered", 3},
                                         {"loser's pick", "Loser's Pick", 4}};
constexpr MatchChoice PAUSES[] = {{"hold", "Hold Start", 0}, {"normal", "Normal", 1}};
constexpr MatchChoice MODES[] = {{"off", "Off", 0}, {"300%", "300%", 1}, {"stamina", "Stamina", 2}};
constexpr MatchChoice STAMINA_TYPES[] = {{"normal", "Normal", 0},
                                         {"mahvel", "Mahvel", 1},
                                         {"dbz", "DBZ", 2},
                                         {"smash with hp", "Smash with HP", 3},
                                         {"dbz lite", "DBZ Lite", 4}};
constexpr MatchChoice SIZES[] = {{"off", "Off", 0}, {"mega", "Mega", 1}, {"mini", "Mini", 2}};
constexpr MatchChoice EFFECTS[] = {
    {"off", "Off", 0}, {"element", "Element", 1}, {"bunny", "Bunny", 2}};
constexpr MatchChoice BODIES[] = {{"off", "Off", 0}, {"metal", "Metal", 1}, {"clear", "Clear", 2}};
constexpr MatchChoice STATUSES[] = {
    {"off", "Off", 0}, {"turbo", "Turbo", 1}, {"reflect", "Reflect", 2}};
constexpr MatchChoice GRAVITIES[] = {
    {"off", "Off", 0}, {"light", "Light", 1}, {"heavy", "Heavy", 2}};
constexpr MatchChoice SPEEDS[] = {{"off", "Off", 0}, {"slow", "Slow", 1}, {"fast", "Fast", 2}};
constexpr MatchChoice MISCS[] = {
    {"off", "Off", 0}, {"fixed", "Fixed Camera", 1}, {"all-star", "All-Star", 2}};
// The values are the mode bits of the solo turbo codes: 1 = solo modes, 4 = CPUs too. Bit 2, for
// Training, has a setting of its own.
constexpr MatchChoice SOLO_TURBOS[] = {
    {"off", "Off", 0}, {"everyone", "Everyone", 5}, {"players", "Players Only (Not CPUs)", 1}};
constexpr MatchChoice FREQUENCIES[] = {
    {"none", "None", 0}, {"low", "Low", 1}, {"medium", "Medium", 2}, {"high", "High", 3}};

constexpr MatchOption NumberOption(std::string_view name, std::string_view label,
                                   std::string_view default_word, std::string_view description,
                                   int minimum, int maximum, bool is_ratio = false)
{
  return {
      MatchSection::Rules, name, label, default_word, description, {}, minimum, maximum, is_ratio};
}

constexpr MatchOption ItemOption(std::string_view name)
{
  return {MatchSection::Item, name, name, "on", "", ON_OFF};
}

constexpr MatchOption OPTIONS[] = {
    {MatchSection::Rules, "Match type", "Match type", "stock", "time, stock or coin", MATCH_TYPES},
    NumberOption("Stocks", "Stocks", "4", "1 to 99", 1, 99),
    NumberOption("Time limit", "Time limit (time, coin)", "2",
                 "minutes for time and coin matches: 1 to 99, or none (time matches only)", 0, 99),
    NumberOption("Stock time limit", "Time limit (stock)", "8",
                 "minutes for stock matches: 1 to 99, or none", 0, 99),
    NumberOption("Damage ratio", "Damage ratio", "1.0", "0.5 to 2.0, higher launches farther", 5,
                 20, true),
    {MatchSection::Rules, "Buffer", "Buffer", "on",
     "on, off or relay (Minus uses the old Handicap rule for this)", BUFFERS},
    {MatchSection::Rules, "Stage choice", "Stage choice", "choose",
     "choose, random, turns, ordered or loser's pick", STAGE_CHOICES},
    {MatchSection::Rules, "Team attack", "Team attack", "on", "on or off", ON_OFF},
    {MatchSection::Rules, "Pause", "Pause", "normal", "normal, or hold (hold Start to pause)",
     PAUSES},
    {MatchSection::Rules, "Score display", "Score display", "off", "on or off", ON_OFF},
    {MatchSection::Rules, "Damage gauge", "Damage gauge", "on", "on or off", ON_OFF},
    {MatchSection::SpecialBrawl, "Mode", "Mode", "off", "off, 300% or stamina", MODES},
    {MatchSection::SpecialBrawl, "Stamina type", "Stamina type", "normal",
     "normal, mahvel, dbz, smash with hp or dbz lite (stamina only)", STAMINA_TYPES},
    {MatchSection::SpecialBrawl, "Size", "Size", "off", "off, mega or mini", SIZES},
    {MatchSection::SpecialBrawl, "Effect", "Effect", "off", "off, element or bunny", EFFECTS},
    {MatchSection::SpecialBrawl, "Body", "Body", "off", "off, metal or clear", BODIES},
    {MatchSection::SpecialBrawl, "Status", "Status", "turbo", "off, turbo or reflect", STATUSES},
    {MatchSection::SpecialBrawl, "Gravity", "Gravity", "off", "off, light or heavy", GRAVITIES},
    {MatchSection::SpecialBrawl, "Speed", "Speed", "off", "off, slow or fast", SPEEDS},
    {MatchSection::SpecialBrawl, "Misc", "Misc", "off", "off, fixed (camera) or all-star", MISCS},
    {MatchSection::Solo, "Solo turbo", "Solo turbo", "everyone",
     "off, everyone, or players (not the CPU fighters)", SOLO_TURBOS},
    {MatchSection::Solo, "Training turbo", "Training turbo", "on", "on or off", ON_OFF},
    {MatchSection::ItemFrequency, "Item frequency", "Item frequency", "none",
     "none, low, medium or high", FREQUENCIES},
    ItemOption("Smash Ball"),
    ItemOption("Assist Trophy"),
    ItemOption("Poke Ball"),
    ItemOption("Containers"),
    ItemOption("Blast Box"),
    ItemOption("Sandbag"),
    ItemOption("Food"),
    ItemOption("Maxim Tomato"),
    ItemOption("Heart Container"),
    ItemOption("Dragoon Parts"),
    ItemOption("Super Mushroom"),
    ItemOption("Poison Mushroom"),
    ItemOption("Warp Star"),
    ItemOption("Starman"),
    ItemOption("Metal Box"),
    ItemOption("Bunny Hood"),
    ItemOption("Turbo"),
    ItemOption("Timer"),
    ItemOption("Lightning"),
    ItemOption("Beam Sword"),
    ItemOption("Home-Run Bat"),
    ItemOption("Fan"),
    ItemOption("Lip's Stick"),
    ItemOption("Star Rod"),
    ItemOption("Hammer"),
    ItemOption("Golden Hammer"),
    ItemOption("Minus Super Scope"),
    ItemOption("Ray Gun"),
    ItemOption("Fire Flower"),
    ItemOption("Cracker Launcher"),
    ItemOption("Bob-omb"),
    ItemOption("Motion-Sensor Bomb"),
    ItemOption("Gooey Bomb"),
    ItemOption("Smart Bomb"),
    ItemOption("Deku Nut"),
    ItemOption("Freezie"),
    ItemOption("Smoke Ball"),
    ItemOption("Pitfall"),
    ItemOption("Hothead"),
    ItemOption("Mr. Saturn"),
    ItemOption("Green Shell"),
    ItemOption("Banana Peel"),
    ItemOption("Bumper"),
    ItemOption("Spring"),
    ItemOption("Unira"),
    ItemOption("Soccer Ball"),
    ItemOption("Team Healer"),
    ItemOption("Franklin Badge"),
    ItemOption("Screw Attack"),
};

// The code that loads the rules and items: C2 at 0x806DD600, the end of sqTitle::setNext, right
// after "Boot Directly to CSS". Its 28 bytes of data are all zero here.
constexpr std::string_view MATCH_CODE =
    "C26DD60000000014480000210000000000000000000000000000000000000000"
    "00000000000000007D6802A63D808052618C33003D40DEAD614ABEEF914C0000"
    "8186001C814B0000914C0002814B0004914C0006814B00085549843EB12C000A"
    "5549C23E992C000C812B000C912C0018812B0010912C001C81860024994C0810"
    "814C0818554A001C812B00147D4A4B78914C0818812B0018912C081C80C60000"
    "6000000000000000";
constexpr size_t MATCH_DATA_OFFSET = 12;
constexpr size_t MATCH_DATA_SIZE = 28;

// Turbo in the solo modes: one code for the start of a match, one for each new fighter. The byte
// at 11 is the mode.
constexpr std::string_view SOLO_CODES[] = {
    "C26CF17400000011390000003D80805A818C0060818C0010818C00003D8C7F90"
    "280C3850550BFFFE41820018280C24D041800054280C37704181004C550B07FE"
    "280B0000418200403D80805A818C00E0818C0008396000077D6903A6880C0099"
    "280000004182000C7100000441820010880C00B460000002980C00B4398C005C"
    "4200FFDC7F03C3786000000000000000",
    "C29469C40000000D390000003D80805A818C0060818C0010818C00003D8C7F90"
    "280C3850550BFFFE41820018280C24D041800038280C377041810030550B07FE"
    "280B000041820024881F0001280000004182000C7100000441820010881F001C"
    "60000002981F001C881F001C00000000"};
constexpr size_t SOLO_DATA_OFFSET = 11;
constexpr size_t SOLO_DATA_SIZE = 1;
constexpr int SOLO_TRAINING = 2;
constexpr int SOLO_CPUS = 4;

std::string GetWord(const MatchOption& option, int value)
{
  if (option.is_ratio)
    return fmt::format("{}.{}", value / 10, value % 10);
  if (option.choices.empty())
    return value == 0 ? "none" : fmt::format("{}", value);
  return std::string(std::ranges::find(option.choices, value, &MatchChoice::value)->word);
}

std::optional<int> ParseWord(const MatchOption& option, const std::string& word)
{
  int value = 0;
  if (!option.choices.empty())
  {
    const auto it = std::ranges::find(option.choices, word, &MatchChoice::word);
    if (it == option.choices.end())
      return std::nullopt;
    return it->value;
  }

  const auto is_digit = [&word](size_t i) { return word[i] >= '0' && word[i] <= '9'; };
  if (option.is_ratio)
  {
    if ((word.size() != 1 && word.size() != 3) || !is_digit(0))
      return std::nullopt;
    value = (word[0] - '0') * 10;
    if (word.size() == 3)
    {
      if ((word[1] != '.' && word[1] != ',') || !is_digit(2))
        return std::nullopt;
      value += word[2] - '0';
    }
  }
  else if (word != "none")
  {
    if (word.empty() || word.size() > 2 || !is_digit(0) || !is_digit(word.size() - 1))
      return std::nullopt;
    value = std::stoi(word);
    // "none" is the only way to write it.
    if (value == 0)
      return std::nullopt;
  }

  if (value < option.minimum || value > option.maximum)
    return std::nullopt;
  return value;
}

// Lower case, with single spaces and straight apostrophes, as Match Settings.bat reads it.
std::string NormalizeWord(std::string_view text)
{
  std::string result = ReplaceAll(std::string(text), "\xE2\x80\x99", "'");
  std::ranges::replace(result, '\t', ' ');
  Common::ToLower(&result);
  const auto repeated =
      std::ranges::unique(result, [](char a, char b) { return a == ' ' && b == ' '; });
  result.erase(repeated.begin(), repeated.end());
  return result;
}

std::string MakeDefaultText()
{
  std::string text =
      "# Match settings for Brawl Minus 5.1.5\n"
      "#\n"
      "# Change the words after the = signs, save, then go back to the black window.\n"
      "# Anything after a # is only a note.\n"
      "#\n"
      "# The game loads these when it starts, and again if you go back to the title "
      "screen.\n"
      "# You can still change everything in the game's own menus until then.\n";

  std::optional<MatchSection> section;
  for (const MatchOption& option : OPTIONS)
  {
    if (section != option.section)
    {
      section = option.section;
      switch (option.section)
      {
      case MatchSection::Rules:
        text += "\n##### Rules #####\n\n";
        break;
      case MatchSection::SpecialBrawl:
        text += "\n##### Special Brawl #####\n"
                "# The game starts in Special Brawl, so these count right away. Brawl Minus has "
                "its\n"
                "# own code that can switch them off again while you go through the menus.\n\n";
        break;
      case MatchSection::Solo:
        text += "\n##### Solo modes #####\n"
                "# Turbo in Classic, All-Star, the Subspace Emissary, Boss Battles, Events, Target "
                "Smash,\n"
                "# Home-Run Contest and Multi-Man Brawl. These can't be changed in the game.\n\n";
        break;
      case MatchSection::ItemFrequency:
        text += "\n##### Items #####\n"
                "# With frequency none, no items appear, whatever is on below.\n\n";
        break;
      case MatchSection::Item:
        text += "\n";
        break;
      }
    }
    if (option.description.empty())
      text += fmt::format("{:<18} = {}\n", option.name, option.default_word);
    else
      text += fmt::format("{:<18} = {:<8}  # {}\n", option.name, option.default_word,
                          option.description);
  }
  return ReplaceAll(std::move(text), "\n", "\r\n");
}

std::string FormatCode(std::string_view name, std::string_view hex, size_t offset,
                       std::span<const u8> data)
{
  std::string digits{hex};
  for (size_t i = 0; i < data.size(); ++i)
    digits.replace((offset + i) * 2, 2, fmt::format("{:02X}", data[i]));

  std::string text = fmt::format("\r\n{}\r\n", name);
  for (size_t i = 0; i < digits.size(); i += 16)
    text += fmt::format("* {} {}\r\n", digits.substr(i, 8), digits.substr(i + 8, 8));
  return text;
}
}  // namespace

std::span<const MatchOption> GetMatchOptions()
{
  return OPTIONS;
}

size_t FindMatchOption(std::string_view name)
{
  const auto it = std::ranges::find(OPTIONS, name, &MatchOption::name);
  ASSERT(it != std::end(OPTIONS));
  return static_cast<size_t>(it - std::begin(OPTIONS));
}

std::expected<MatchSettings, std::string> MatchSettings::Parse(std::string text)
{
  MatchSettings result;
  result.m_text = std::move(text);
  result.m_values.resize(std::size(OPTIONS));

  const std::string_view view = result.m_text;
  constexpr std::string_view BYTE_ORDER_MARK = "\xEF\xBB\xBF";
  size_t line_start = view.starts_with(BYTE_ORDER_MARK) ? BYTE_ORDER_MARK.size() : 0;
  for (int number = 1; line_start < view.size(); ++number)
  {
    const size_t line_end = std::min(view.find('\n', line_start), view.size());
    std::string_view line = view.substr(line_start, line_end - line_start);
    line_start = line_end + 1;

    const size_t note = line.find('#');
    line = line.substr(0, note);
    if (note == std::string_view::npos && line.ends_with('\r'))
      line.remove_suffix(1);
    if (StripWhitespace(line).empty())
      continue;

    const size_t equals = line.find('=');
    const std::string name =
        ReplaceAll(std::string(StripWhitespace(line.substr(0, equals))), "\xE2\x80\x99", "'");
    const auto option = std::ranges::find_if(OPTIONS, [&name](const MatchOption& candidate) {
      return Common::CaseInsensitiveEquals(candidate.name, name);
    });
    if (equals == std::string_view::npos || option == std::end(OPTIONS))
    {
      return std::unexpected(
          fmt::format("Line {} is not a setting: {}", number, StripWhitespace(line)));
    }

    Value& value = result.m_values[static_cast<size_t>(option - std::begin(OPTIONS))];
    if (value.value != -1)
      return std::unexpected(
          fmt::format("Line {}: {} is in the file twice.", number, option->name));

    const std::string_view word = StripWhitespace(line.substr(equals + 1));
    const std::optional<int> parsed = ParseWord(*option, NormalizeWord(word));
    if (!parsed)
    {
      return std::unexpected(
          fmt::format("Line {}: {} can't be \"{}\".", number, option->name, word));
    }
    value.value = *parsed;
    value.offset = static_cast<size_t>(word.data() - view.data());
    value.length = static_cast<size_t>(line.data() + line.size() - word.data());
  }

  for (size_t i = 0; i < std::size(OPTIONS); ++i)
  {
    if (result.m_values[i].value == -1)
      return std::unexpected(fmt::format("{} is missing.", OPTIONS[i].name));
  }
  if (result.Get("Match type") == 2 && result.Get("Time limit") == 0)
    return std::unexpected("Coin matches need a time limit from 1 to 99.");
  return result;
}

MatchSettings MatchSettings::Defaults()
{
  return Parse(MakeDefaultText()).value();
}

void MatchSettings::Set(size_t option, int value)
{
  if (m_values[option].value == value)
    return;

  // Keep the notes lined up if there is room.
  const auto [old_value, offset, old_length] = m_values[option];
  std::string word = GetWord(OPTIONS[option], value);
  if (offset + old_length < m_text.size() && m_text[offset + old_length] == '#')
    word.resize(std::max(word.size() + 1, old_length), ' ');
  m_text.replace(offset, old_length, word);

  m_values[option].value = value;
  m_values[option].length = word.size();
  for (Value& other : m_values)
  {
    if (other.offset > offset)
      other.offset = other.offset + word.size() - old_length;
  }
}

void MatchSettings::SetToDefault(size_t option)
{
  Set(option, ParseWord(OPTIONS[option], std::string(OPTIONS[option].default_word)).value());
}

CodeFile MakeMatchCodes(const MatchSettings& settings)
{
  const auto get = [&settings](std::string_view name) {
    return static_cast<u8>(settings.Get(name));
  };

  // In stamina, Minus keeps the stamina type where the stage choice normally is.
  const bool is_stamina = get("Mode") == 2;
  std::array<u8, MATCH_DATA_SIZE> data{
      get("Match type"),
      get("Time limit"),
      get("Stocks"),
      get("Buffer"),
      get("Damage ratio"),
      get(is_stamina ? "Stamina type" : "Stage choice"),
      get("Stock time limit"),
      get("Team attack"),
      get("Pause"),
      get("Score display"),
      get("Damage gauge"),
      get("Item frequency"),
      get("Mode"),
      get("Size"),
      get("Effect"),
      get("Body"),
      get("Status"),
      get("Gravity"),
      get("Speed"),
      get("Misc"),
  };

  // The rest is a big endian 64-bit mask of the items.
  size_t bit = 0;
  for (size_t i = 0; i < std::size(OPTIONS); ++i)
  {
    if (OPTIONS[i].section != MatchSection::Item)
      continue;
    if (settings.Get(i) != 0)
      data[data.size() - 1 - bit / 8] |= static_cast<u8>(1 << (bit % 8));
    ++bit;
  }

  // If only players are chosen for the solo modes, that goes for Training too.
  u8 solo = get("Solo turbo");
  if (get("Training turbo") != 0)
    solo |= solo == 1 ? SOLO_TRAINING : SOLO_TRAINING | SOLO_CPUS;

  std::string text = "# Made from \"Match Settings.txt\" by the Minus Hax tab in Dolphin. Change "
                     "the settings there, not here.\r\n";
  text += FormatCode("Match Settings: Load rules and items at launch", MATCH_CODE,
                     MATCH_DATA_OFFSET, data);
  text += FormatCode("Match Settings: Turbo in solo modes, part 1", SOLO_CODES[0], SOLO_DATA_OFFSET,
                     {&solo, 1});
  text += FormatCode("Match Settings: Turbo in solo modes, part 2", SOLO_CODES[1], SOLO_DATA_OFFSET,
                     {&solo, 1});

  CodeFile code_file = CodeFile::Parse(std::move(text)).value();
  code_file.SetDataRange(0, MATCH_DATA_OFFSET, MATCH_DATA_SIZE);
  code_file.SetDataRange(1, SOLO_DATA_OFFSET, SOLO_DATA_SIZE);
  code_file.SetDataRange(2, SOLO_DATA_OFFSET, SOLO_DATA_SIZE);
  return code_file;
}

std::string GetMatchSettingsPath()
{
  static constexpr char FILE_PATH[] = "Match Settings/Match Settings.txt";
#ifdef __APPLE__
  // Without portable.txt, the app is usually in the Applications folder. Other files don't belong
  // there, and it may not be writable.
  if (!File::Exists(File::GetExeDirectory() + "/portable.txt"))
    return File::GetUserPath(D_USER_IDX) + FILE_PATH;
#endif
  return File::GetExeDirectory() + "/" + FILE_PATH;
}
}  // namespace MinusHax
