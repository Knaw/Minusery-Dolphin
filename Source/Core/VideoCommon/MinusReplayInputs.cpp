// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "VideoCommon/MinusReplayInputs.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <numbers>
#include <string>
#include <vector>

#include <imgui.h>

#include "Common/CommonTypes.h"
#include "Core/MinusReplay/ReplayManager.h"

namespace VideoCommon
{
namespace
{
// The buttons of a GameCube controller, as in the SDK.
enum Button : u16
{
  BUTTON_LEFT = 0x0001,
  BUTTON_RIGHT = 0x0002,
  BUTTON_DOWN = 0x0004,
  BUTTON_UP = 0x0008,
  BUTTON_Z = 0x0010,
  BUTTON_R = 0x0020,
  BUTTON_L = 0x0040,
  BUTTON_A = 0x0100,
  BUTTON_B = 0x0200,
  BUTTON_X = 0x0400,
  BUTTON_Y = 0x0800,
  BUTTON_START = 0x1000,
};

// The size of the drawing, in its own units. There's no controller around the buttons, only the
// parts that move, so that they can be large and hide little of the game.
constexpr ImVec2 WIDE_SIZE{100, 56};
// With the buttons above the sticks.
constexpr ImVec2 TALL_SIZE{50, 80};

// Where the game shows the players' damage, as parts of the picture's width and height. Measured in
// Brawl Minus with 2, 3 and 4 fighters. A display is 0.145 wide, also with three digits, and the
// see-through emblem behind it reaches up to 0.011 further to the right.
constexpr float DAMAGE_BOTTOM = 0.945f;

// With two fighters, there's room for the wide drawing on the outer sides of their damage.
constexpr std::array<float, 2> OUTER_SIDES{0.314f, 0.726f};
// As a part of the picture's height.
constexpr float WIDE_WIDTH = 0.29f;
// Smaller than this many pixels it's hard to read, so in a small window it takes a larger part of
// the picture, but never more than there's room for (as a part of the picture's width).
constexpr float MIN_WIDE_WIDTH = 180;
constexpr float WIDE_ROOM = 0.26f;

// With more, everyone has the tall drawing in the gap on the right of their damage. These are the
// centers of the gaps. The last fighter of four is closer to the others.
constexpr std::array<float, 3> GAPS_OF_THREE{0.4105f, 0.6265f, 0.8425f};
constexpr std::array<float, 4> GAPS_OF_FOUR{0.291f, 0.5185f, 0.7405f, 0.9565f};
// As a part of the picture's width. The smallest gaps are 0.070.
constexpr float TALL_WIDTH = 0.066f;
// The names under the portraits end a bit higher, but like this it isn't higher than the stock
// icons.
constexpr float TALL_BOTTOM = 0.96f;

// The game's sticks don't get further than this.
constexpr float MAX_STICK = 102;

// How long a button keeps glowing after it was let go, in seconds. Many presses only last for two
// or three frames, which is hard to see otherwise.
constexpr float GLOW_TIME = 0.15f;

constexpr float LINE_WIDTH = 0.9f;
constexpr float SHADOW_WIDTH = 0.8f;

constexpr ImU32 SHADOW_COLOR = IM_COL32(0, 0, 0, 110);
constexpr ImU32 FILL_COLOR = IM_COL32(14, 15, 22, 185);
constexpr ImU32 NAME_COLOR = IM_COL32(10, 10, 14, 255);
constexpr ImU32 WHITE = IM_COL32(255, 255, 255, 255);
constexpr ImU32 LINE_COLOR = IM_COL32(225, 228, 236, 255);
constexpr ImU32 C_STICK_COLOR = IM_COL32(255, 214, 40, 255);
constexpr ImU32 A_COLOR = IM_COL32(20, 214, 160, 255);
constexpr ImU32 B_COLOR = IM_COL32(245, 60, 65, 255);
constexpr ImU32 Z_COLOR = IM_COL32(165, 115, 255, 255);

// The colors that Brawl gives to the four players.
constexpr std::array<ImU32, 4> PLAYER_COLORS{
    IM_COL32(245, 80, 80, 255), IM_COL32(75, 150, 250, 255), IM_COL32(245, 185, 40, 255),
    IM_COL32(60, 195, 85, 255)};

constexpr float PI = std::numbers::pi_v<float>;

ImU32 WithAlpha(ImU32 color, float alpha)
{
  const u32 old_alpha = (color >> IM_COL32_A_SHIFT) & 0xFF;
  return (color & ~IM_COL32_A_MASK) |
         (static_cast<u32>(std::lround(old_alpha * std::clamp(alpha, 0.0f, 1.0f)))
          << IM_COL32_A_SHIFT);
}

ImU32 Darken(ImU32 color, float brightness)
{
  const ImVec4 c = ImGui::ColorConvertU32ToFloat4(color);
  return ImGui::ColorConvertFloat4ToU32(
      {c.x * brightness, c.y * brightness, c.z * brightness, c.w});
}

// What was pressed a moment ago. Only for the looks, so it goes by the time on the screen.
class InputHistory
{
public:
  void Update(u16 buttons, double time)
  {
    // Another replay, or the overlay was hidden.
    if (time < m_time || time > m_time + 0.5)
      *this = {};
    m_time = time;
    for (u32 i = 0; i < m_pressed_at.size(); ++i)
    {
      if (((buttons >> i) & 1) != 0)
        m_pressed_at[i] = time;
    }
  }

  // From 1 (let go just now) to 0.
  float GetGlow(u16 button) const
  {
    const double age = m_time - m_pressed_at[std::countr_zero(button)];
    return std::max(0.0f, 1 - static_cast<float>(age / GLOW_TIME));
  }

private:
  double m_time = 0;
  std::array<double, 16> m_pressed_at = [] {
    std::array<double, 16> times;
    times.fill(-1000);
    return times;
  }();
};

class ControllerDrawing
{
public:
  ControllerDrawing(ImDrawList* list, ImVec2 position, float scale)
      : m_list(list), m_position(position), m_scale(scale)
  {
  }

  void DrawWide(const MinusReplay::PlayerInputs& player, const InputHistory& history)
  {
    const MinusReplay::ControllerInput& input = player.controller;
    const ImU32 player_color = PLAYER_COLORS[player.player % PLAYER_COLORS.size()];
    DrawTrigger({3, 5}, {33, 5}, input.trigger_l, (input.buttons & BUTTON_L) != 0);
    DrawTrigger({97, 5}, {67, 5}, input.trigger_r, (input.buttons & BUTTON_R) != 0);
    DrawName({50, 5}, 4.5f, player_color, "P" + std::to_string(player.player + 1));
    DrawDirections({36.5f, 49.5f}, input.buttons, history);
    DrawStart({38, 18.5f}, input.buttons, history);
    DrawButtons({80, 38.5f}, {88.5f, 16}, input.buttons, history);
    // They can reach over their neighbors.
    DrawStick({17, 33.5f}, 14.5f, 8.5f, player_color, {input.stick_x, input.stick_y});
    DrawStick({51, 36}, 10.5f, 6, C_STICK_COLOR, {input.c_stick_x, input.c_stick_y});
  }

  void DrawTall(const MinusReplay::PlayerInputs& player, const InputHistory& history)
  {
    const MinusReplay::ControllerInput& input = player.controller;
    const ImU32 player_color = PLAYER_COLORS[player.player % PLAYER_COLORS.size()];
    DrawTrigger({3.6f, 5}, {12, 5}, input.trigger_l, (input.buttons & BUTTON_L) != 0);
    DrawTrigger({46.4f, 5}, {38, 5}, input.trigger_r, (input.buttons & BUTTON_R) != 0);
    DrawName({25, 5}, 3.2f, player_color, "P" + std::to_string(player.player + 1));
    DrawDirections({8, 23}, input.buttons, history);
    DrawStart({33, 49.5f}, input.buttons, history);
    DrawButtons({31, 34}, {40.5f, 16}, input.buttons, history);
    DrawStick({17, 64.5f}, 13, 7.8f, player_color, {input.stick_x, input.stick_y});
    DrawStick({40.5f, 63}, 8, 4.8f, C_STICK_COLOR, {input.c_stick_x, input.c_stick_y});
  }

private:
  ImVec2 Get(ImVec2 point) const
  {
    return {m_position.x + point.x * m_scale, m_position.y + point.y * m_scale};
  }

  // These set the shape for DrawShape. They have to go clockwise.
  void MakeCircle(ImVec2 center, float radius)
  {
    m_shape.clear();
    AddArc(center, radius, 0, 2 * PI);
  }
  void MakeOctagon(ImVec2 center, float radius)
  {
    m_shape.clear();
    for (int i = 0; i < 8; ++i)
      m_shape.push_back(GetOnCircle(center, radius, i * PI / 4));
  }
  void MakePill(ImVec2 start, ImVec2 end, float radius)
  {
    const float angle = std::atan2(end.y - start.y, end.x - start.x);
    m_shape.clear();
    AddArc(end, radius, angle - PI / 2, angle + PI / 2);
    AddArc(start, radius, angle + PI / 2, angle + 3 * PI / 2);
  }
  // A pill that's bent around a center.
  void MakeArc(ImVec2 center, float distance, float radius, float start, float end)
  {
    m_shape.clear();
    AddArc(center, distance + radius, start, end);
    AddArc(GetOnCircle(center, distance, end), radius, end, end + PI);
    AddArc(center, distance - radius, end, start);
    AddArc(GetOnCircle(center, distance, start), radius, start + PI, start + 2 * PI);
  }
  void MakePlus(ImVec2 center, float length, float half_width)
  {
    const float a = half_width;
    const float b = length;
    m_shape.clear();
    for (const ImVec2 p : {ImVec2(-a, -b), ImVec2(a, -b), ImVec2(a, -a), ImVec2(b, -a),
                           ImVec2(b, a), ImVec2(a, a), ImVec2(a, b), ImVec2(-a, b), ImVec2(-a, a),
                           ImVec2(-b, a), ImVec2(-b, -a), ImVec2(-a, -a)})
    {
      m_shape.push_back({center.x + p.x, center.y + p.y});
    }
  }

  static ImVec2 GetOnCircle(ImVec2 center, float radius, float angle)
  {
    return {center.x + radius * std::cos(angle), center.y + radius * std::sin(angle)};
  }
  void AddArc(ImVec2 center, float radius, float start, float end)
  {
    // Enough for a smooth edge at this size.
    const float length = std::abs(end - start) * radius * m_scale;
    const int count = std::clamp(static_cast<int>(length / 2.5f), 5, 64);
    for (int i = 0; i <= count; ++i)
    {
      const ImVec2 point = GetOnCircle(center, radius, start + (end - start) * i / count);
      // Two arcs share the point where they meet, which must not be there twice.
      const auto is_same = [&point](const ImVec2& other) {
        return std::hypot(point.x - other.x, point.y - other.y) < 0.01f;
      };
      if (m_shape.empty() || (!is_same(m_shape.back()) && !is_same(m_shape.front())))
        m_shape.push_back(point);
    }
  }

  void UpdatePoints()
  {
    m_points.clear();
    for (const ImVec2& point : m_shape)
      m_points.push_back(Get(point));
  }
  // Has rough edges, because the outline covers them. ImGui's smooth edges leave marks inside of
  // bent shapes.
  void Fill(ImU32 color)
  {
    if ((color & IM_COL32_A_MASK) == 0)
      return;
    const ImDrawListFlags old_flags = m_list->Flags;
    m_list->Flags &= ~ImDrawListFlags_AntiAliasedFill;
    m_list->AddConcavePolyFilled(m_points.data(), static_cast<int>(m_points.size()), color);
    m_list->Flags = old_flags;
  }
  void Outline(ImU32 color, float width)
  {
    m_list->AddPolyline(m_points.data(), static_cast<int>(m_points.size()), color,
                        ImDrawFlags_Closed, std::max(1.0f, width * m_scale));
  }
  // The shadow around it keeps it readable on any stage.
  void DrawShape(ImU32 fill_color, ImU32 line_color, ImU32 glow_color = 0)
  {
    UpdatePoints();
    Outline(SHADOW_COLOR, LINE_WIDTH + 2 * SHADOW_WIDTH);
    Fill(fill_color);
    Fill(glow_color);
    Outline(line_color, LINE_WIDTH);
  }

  void DrawButton(u16 button, ImU32 color, u16 buttons, const InputHistory& history)
  {
    if ((buttons & button) != 0)
      DrawShape(color, WHITE);
    else
      DrawShape(FILL_COLOR, color, WithAlpha(color, history.GetGlow(button) * 0.45f));
  }
  void DrawStart(ImVec2 center, u16 buttons, const InputHistory& history)
  {
    MakeCircle(center, 2.4f);
    DrawButton(BUTTON_START, LINE_COLOR, buttons, history);
  }
  // The others are around the A button, except for Z.
  void DrawButtons(ImVec2 a, ImVec2 z, u16 buttons, const InputHistory& history)
  {
    MakeCircle(a, 7.5f);
    DrawButton(BUTTON_A, A_COLOR, buttons, history);
    MakeCircle({a.x - 12, a.y + 8}, 4.6f);
    DrawButton(BUTTON_B, B_COLOR, buttons, history);
    MakeArc(a, 13.6f, 2.9f, -0.74f * PI, -0.44f * PI);
    DrawButton(BUTTON_Y, LINE_COLOR, buttons, history);
    MakeArc(a, 13.6f, 2.9f, -0.17f * PI, 0.13f * PI);
    DrawButton(BUTTON_X, LINE_COLOR, buttons, history);
    MakePill(z, {z.x + 6.2f, z.y + 3.6f}, 2.5f);
    DrawButton(BUTTON_Z, Z_COLOR, buttons, history);
  }

  void DrawName(ImVec2 center, float half_width, ImU32 color, const std::string& name)
  {
    MakePill({center.x - half_width, center.y}, {center.x + half_width, center.y}, 4.4f);
    DrawShape(color, color);
    ImFont* const font = ImGui::GetFont();
    const float font_size = std::round(8.5f * m_scale);
    const ImVec2 size = font->CalcTextSizeA(font_size, 1000, 0, name.c_str());
    const ImVec2 position = Get(center);
    const ImVec2 start{std::round(position.x - size.x / 2), std::round(position.y - size.y / 2)};
    // The font is thin, so it's drawn twice.
    for (const float offset : {0.0f, std::round(font_size / 20)})
      m_list->AddText(font, font_size, {start.x + offset, start.y}, NAME_COLOR, name.c_str());
  }

  // The start is the outer end. The analog part fills up to the click at the inner end.
  void DrawTrigger(ImVec2 start, ImVec2 end, u8 value, bool is_clicked)
  {
    constexpr float RADIUS = 3;
    const ImVec2 left = start.x < end.x ? start : end;
    const ImVec2 right = start.x < end.x ? end : start;
    MakePill(left, right, RADIUS);
    DrawShape(is_clicked ? WHITE : FILL_COLOR, is_clicked ? WHITE : LINE_COLOR);
    if (is_clicked || value == 0)
      return;
    const float x = start.x + (end.x - start.x) * value / 255.0f;
    MakePill({std::min(start.x, x), start.y}, {std::max(start.x, x), start.y},
             RADIUS - LINE_WIDTH * 1.2f);
    UpdatePoints();
    m_list->AddConvexPolyFilled(m_points.data(), static_cast<int>(m_points.size()), LINE_COLOR);
  }

  void DrawStick(ImVec2 center, float radius, float knob_radius, ImU32 color,
                 std::array<s8, 2> stick)
  {
    const float x = std::clamp(stick[0] / MAX_STICK, -1.0f, 1.0f);
    const float y = std::clamp(stick[1] / MAX_STICK, -1.0f, 1.0f);
    const float range = radius * 0.7f;
    // The hole that the stick is in has eight corners.
    MakeOctagon(center, radius);
    DrawShape(FILL_COLOR, LINE_COLOR);
    // Darker while nobody touches it, so that the eye goes to what's used.
    const float use = std::min(std::hypot(x, y) / 0.3f, 1.0f);
    MakeCircle({center.x + x * range, center.y - y * range}, knob_radius);
    DrawShape(Darken(color, 0.6f + 0.4f * use), Darken(WHITE, 0.75f + 0.25f * use));
  }

  void DrawDirections(ImVec2 center, u16 buttons, const InputHistory& history)
  {
    constexpr float LENGTH = 5.8f;
    constexpr float HALF_WIDTH = 2.1f;
    MakePlus(center, LENGTH, HALF_WIDTH);
    DrawShape(FILL_COLOR, LINE_COLOR);
    const auto draw = [&](u16 button, ImVec2 start, ImVec2 end) {
      const float alpha = (buttons & button) != 0 ? 1.0f : history.GetGlow(button) * 0.45f;
      if (alpha > 0)
      {
        m_list->AddRectFilled(Get({center.x + start.x, center.y + start.y}),
                              Get({center.x + end.x, center.y + end.y}), WithAlpha(WHITE, alpha));
      }
    };
    draw(BUTTON_LEFT, {-LENGTH, -HALF_WIDTH}, {-HALF_WIDTH, HALF_WIDTH});
    draw(BUTTON_RIGHT, {HALF_WIDTH, -HALF_WIDTH}, {LENGTH, HALF_WIDTH});
    draw(BUTTON_UP, {-HALF_WIDTH, -LENGTH}, {HALF_WIDTH, -HALF_WIDTH});
    draw(BUTTON_DOWN, {-HALF_WIDTH, HALF_WIDTH}, {HALF_WIDTH, LENGTH});
  }

  ImDrawList* m_list;
  ImVec2 m_position;
  float m_scale;
  std::vector<ImVec2> m_shape;
  std::vector<ImVec2> m_points;
};
}  // namespace

void DrawMinusReplayInputs(const MathUtil::Rectangle<int>& picture)
{
  const std::vector<MinusReplay::PlayerInputs> players = MinusReplay::GetPlaybackInputs();
  if (players.empty())
    return;

  // Only used by the thread that draws.
  static std::array<InputHistory, 4> s_histories;

  // Behind Dolphin's own messages.
  ImDrawList* const list = ImGui::GetBackgroundDrawList();
  // Lines from a texture need a smooth sampler, and Dolphin's isn't.
  const ImDrawListFlags old_flags = list->Flags;
  list->Flags &= ~ImDrawListFlags_AntiAliasedLinesUseTex;

  const float picture_width = static_cast<float>(picture.GetWidth());
  const float picture_height = static_cast<float>(picture.GetHeight());
  for (const MinusReplay::PlayerInputs& player : players)
  {
    InputHistory& history = s_histories[player.player % s_histories.size()];
    history.Update(player.controller.buttons, ImGui::GetTime());

    const bool is_tall = player.place_count > 2;
    const ImVec2 size = is_tall ? TALL_SIZE : WIDE_SIZE;
    // The left side and the bottom, as parts of the picture.
    float width, left, bottom;
    if (is_tall)
    {
      width = TALL_WIDTH * picture_width;
      left = (player.place_count == 3 ? GAPS_OF_THREE[player.place % 3] :
                                        GAPS_OF_FOUR[player.place % 4]) -
             TALL_WIDTH / 2;
      bottom = TALL_BOTTOM;
    }
    else
    {
      width = std::min(std::max(WIDE_WIDTH * picture_height, MIN_WIDE_WIDTH),
                       WIDE_ROOM * picture_width);
      left = player.place == 0 ? OUTER_SIDES[0] - width / picture_width : OUTER_SIDES[1];
      bottom = DAMAGE_BOTTOM;
    }
    const float scale = width / size.x;
    ControllerDrawing drawing{list,
                              {std::round(picture.left + left * picture_width),
                               std::round(picture.top + bottom * picture_height - size.y * scale)},
                              scale};
    if (is_tall)
      drawing.DrawTall(player, history);
    else
      drawing.DrawWide(player, history);
  }
  list->Flags = old_flags;
}
}  // namespace VideoCommon
