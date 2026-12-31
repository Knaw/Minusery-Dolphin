// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "VideoCommon/MinusReplayInputs.h"

#include <algorithm>
#include <array>
#include <cmath>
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

// The size of the drawing, in its own units.
constexpr float WIDTH = 100;
constexpr float HEIGHT = 68;
// As a part of the height of the game's picture.
constexpr float PICTURE_WIDTH = 0.25f;

// Where the game shows the players' damage, as parts of the picture's width and height.
constexpr float DAMAGE_CENTER = 0.52f;
constexpr float DAMAGE_DISTANCE = 0.24f;
constexpr float DAMAGE_WIDTH = 0.152f;
constexpr float DAMAGE_TOP = 0.778f;
constexpr float DAMAGE_BOTTOM = 0.947f;
constexpr float DAMAGE_GAP = 0.012f;

// The game's sticks don't get further than this.
constexpr float MAX_STICK = 102;

constexpr ImU32 BODY_COLOR = IM_COL32(16, 16, 20, 150);
constexpr ImU32 EDGE_COLOR = IM_COL32(235, 235, 240, 120);
constexpr ImU32 WELL_COLOR = IM_COL32(235, 235, 240, 35);
constexpr ImU32 STICK_COLOR = IM_COL32(225, 225, 232, 255);
constexpr ImU32 C_STICK_COLOR = IM_COL32(250, 205, 50, 255);
constexpr ImU32 A_COLOR = IM_COL32(40, 210, 150, 255);
constexpr ImU32 B_COLOR = IM_COL32(240, 65, 70, 255);
constexpr ImU32 Z_COLOR = IM_COL32(150, 110, 245, 255);
constexpr ImU32 PRESSED_COLOR = IM_COL32(255, 255, 255, 255);

// The colors that Brawl gives to the four players.
constexpr std::array<ImU32, 4> PLAYER_COLORS{
    IM_COL32(245, 80, 80, 255), IM_COL32(75, 150, 250, 255), IM_COL32(245, 185, 40, 255),
    IM_COL32(60, 195, 85, 255)};

// Where to put the controller of a player, without covering anyone's damage. The width and height
// are those of the controller, and everything is a part of the size of the picture.
ImVec2 GetPosition(u8 place, u8 place_count, float width, float height)
{
  const float distance = std::min(DAMAGE_DISTANCE, 0.96f / std::max<u8>(place_count, 1));
  const float damage = DAMAGE_CENTER + (place - (place_count - 1) / 2.0f) * distance;
  // In a match of two there's room on both sides, and that's out of the way of the fighters.
  if (place_count <= 2)
  {
    const float left = place == 0 ? damage - DAMAGE_WIDTH / 2 - DAMAGE_GAP - width :
                                    damage + DAMAGE_WIDTH / 2 + DAMAGE_GAP;
    return {left, DAMAGE_BOTTOM - height};
  }
  return {damage - width / 2, DAMAGE_TOP - DAMAGE_GAP - height};
}

class ControllerDrawing
{
public:
  ControllerDrawing(ImDrawList* list, ImVec2 position, float scale)
      : m_list(list), m_position(position), m_scale(scale)
  {
  }

  void Draw(const MinusReplay::PlayerInputs& player)
  {
    const MinusReplay::ControllerInput& input = player.controller;
    const auto is_pressed = [&input](u16 button) { return (input.buttons & button) != 0; };
    const ImU32 player_color = PLAYER_COLORS[player.player % PLAYER_COLORS.size()];

    DrawTrigger(10, input.trigger_l, is_pressed(BUTTON_L));
    DrawTrigger(66, input.trigger_r, is_pressed(BUTTON_R));
    DrawBody(player_color);
    DrawBar({69, 10}, {87, 13.5f}, is_pressed(BUTTON_Z), Z_COLOR);

    DrawStick({20, 31}, 11, 6.5f, input.stick_x, input.stick_y, STICK_COLOR);
    DrawStick({64, 50}, 7.5f, 4.2f, input.c_stick_x, input.c_stick_y, C_STICK_COLOR);
    DrawDirections({36, 50}, input.buttons);

    DrawButton({78.5f, 31}, 6.5f, is_pressed(BUTTON_A), A_COLOR);
    DrawButton({67.5f, 35}, 4, is_pressed(BUTTON_B), B_COLOR);
    DrawBar({72, 18}, {82, 22.5f}, is_pressed(BUTTON_Y), PRESSED_COLOR);
    DrawBar({88, 25}, {92.5f, 36}, is_pressed(BUTTON_X), PRESSED_COLOR);
    DrawButton({50, 34}, 2.5f, is_pressed(BUTTON_START), PRESSED_COLOR);

    const std::string name = "P" + std::to_string(player.player + 1);
    const float font_size = 12 * m_scale;
    const ImVec2 text_size = ImGui::GetFont()->CalcTextSizeA(font_size, 1000, 0, name.c_str());
    m_list->AddText(ImGui::GetFont(), font_size,
                    {std::round(Get({50, 0}).x - text_size.x / 2), std::round(Get({0, 14}).y)},
                    player_color, name.c_str());
  }

private:
  ImVec2 Get(ImVec2 point) const
  {
    return {m_position.x + point.x * m_scale, m_position.y + point.y * m_scale};
  }
  float GetLineWidth() const { return std::max(1.0f, m_scale * 0.9f); }

  void DrawBody(ImU32 player_color)
  {
    m_list->PathLineTo(Get({26, 11}));
    m_list->PathLineTo(Get({74, 11}));
    m_list->PathBezierCubicCurveTo(Get({91, 11}), Get({98, 24}), Get({98.5f, 40}));
    m_list->PathBezierCubicCurveTo(Get({99, 56}), Get({96, 67}), Get({89, 67}));
    m_list->PathBezierCubicCurveTo(Get({82, 67}), Get({81, 59}), Get({73, 59}));
    m_list->PathLineTo(Get({27, 59}));
    m_list->PathBezierCubicCurveTo(Get({19, 59}), Get({18, 67}), Get({11, 67}));
    m_list->PathBezierCubicCurveTo(Get({4, 67}), Get({1, 56}), Get({1.5f, 40}));
    m_list->PathBezierCubicCurveTo(Get({2, 24}), Get({9, 11}), Get({26, 11}));
    // The last point is the same as the first one.
    m_list->_Path.pop_back();
    const ImVector<ImVec2> outline = m_list->_Path;
    m_list->PathFillConcave(BODY_COLOR);
    m_list->AddPolyline(outline.Data, outline.Size, player_color, ImDrawFlags_Closed,
                        std::max(1.5f, m_scale * 1.6f));
  }

  void DrawTrigger(float left, u8 value, bool is_clicked)
  {
    constexpr float TRIGGER_WIDTH = 24;
    const ImVec2 start = Get({left, 1});
    const ImVec2 end = Get({left + TRIGGER_WIDTH, 7});
    const float rounding = 2 * m_scale;
    m_list->AddRectFilled(start, end, BODY_COLOR, rounding);
    // The digital button is at the very end.
    const float part = is_clicked ? 1.0f : value / 255.0f;
    if (part > 0)
    {
      m_list->AddRectFilled(start, {start.x + (end.x - start.x) * part, end.y},
                            is_clicked ? PRESSED_COLOR : STICK_COLOR, rounding);
    }
    m_list->AddRect(start, end, EDGE_COLOR, rounding, 0, GetLineWidth());
  }

  void DrawStick(ImVec2 center, float radius, float knob_radius, s8 x, s8 y, ImU32 color)
  {
    m_list->AddCircleFilled(Get(center), radius * m_scale, WELL_COLOR);
    // The hole that the stick is in has eight corners.
    m_list->AddNgon(Get(center), radius * m_scale, EDGE_COLOR, 8, GetLineWidth());
    const float range = radius - knob_radius * 0.6f;
    const ImVec2 knob{center.x + std::clamp(x / MAX_STICK, -1.0f, 1.0f) * range,
                      center.y - std::clamp(y / MAX_STICK, -1.0f, 1.0f) * range};
    if (x != 0 || y != 0)
      m_list->AddLine(Get(center), Get(knob), color, 2 * m_scale);
    m_list->AddCircleFilled(Get(knob), knob_radius * m_scale, color);
  }

  void DrawDirections(ImVec2 center, u16 buttons)
  {
    constexpr float LENGTH = 7.5f;
    constexpr float HALF_WIDTH = 2.3f;
    const auto draw = [&](u16 button, ImVec2 start, ImVec2 end) {
      m_list->AddRectFilled(Get({center.x + start.x, center.y + start.y}),
                            Get({center.x + end.x, center.y + end.y}),
                            (buttons & button) != 0 ? PRESSED_COLOR : EDGE_COLOR, m_scale);
    };
    draw(BUTTON_LEFT, {-LENGTH, -HALF_WIDTH}, {-HALF_WIDTH, HALF_WIDTH});
    draw(BUTTON_RIGHT, {HALF_WIDTH, -HALF_WIDTH}, {LENGTH, HALF_WIDTH});
    draw(BUTTON_UP, {-HALF_WIDTH, -LENGTH}, {HALF_WIDTH, -HALF_WIDTH});
    draw(BUTTON_DOWN, {-HALF_WIDTH, HALF_WIDTH}, {HALF_WIDTH, LENGTH});
  }

  void DrawButton(ImVec2 center, float radius, bool is_pressed, ImU32 color)
  {
    m_list->AddCircleFilled(Get(center), radius * m_scale, is_pressed ? color : WELL_COLOR);
    m_list->AddCircle(Get(center), radius * m_scale, is_pressed ? color : EDGE_COLOR, 0,
                      GetLineWidth());
  }

  void DrawBar(ImVec2 start, ImVec2 end, bool is_pressed, ImU32 color)
  {
    const float rounding = std::min(end.x - start.x, end.y - start.y) / 2 * m_scale;
    m_list->AddRectFilled(Get(start), Get(end), is_pressed ? color : WELL_COLOR, rounding);
    m_list->AddRect(Get(start), Get(end), is_pressed ? color : EDGE_COLOR, rounding, 0,
                    GetLineWidth());
  }

  ImDrawList* m_list;
  ImVec2 m_position;
  float m_scale;
};
}  // namespace

void DrawMinusReplayInputs(const MathUtil::Rectangle<int>& picture)
{
  const std::vector<MinusReplay::PlayerInputs> players = MinusReplay::GetPlaybackInputs();
  if (players.empty())
    return;

  const float picture_width = static_cast<float>(picture.GetWidth());
  const float picture_height = static_cast<float>(picture.GetHeight());
  const float scale = picture_height * PICTURE_WIDTH / WIDTH;
  for (const MinusReplay::PlayerInputs& player : players)
  {
    const ImVec2 position =
        GetPosition(player.place, player.place_count, WIDTH * scale / picture_width,
                    HEIGHT * scale / picture_height);
    // Behind Dolphin's own messages.
    ControllerDrawing drawing{ImGui::GetBackgroundDrawList(),
                              {std::round(picture.left + position.x * picture_width),
                               std::round(picture.top + position.y * picture_height)},
                              scale};
    drawing.Draw(player);
  }
}
}  // namespace VideoCommon
