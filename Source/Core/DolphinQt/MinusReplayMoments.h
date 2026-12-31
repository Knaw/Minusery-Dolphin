// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <optional>
#include <vector>

#include <QString>
#include <QWidget>

#include "Common/CommonTypes.h"
#include "Core/MinusReplay/ReplayFile.h"
#include "Core/MinusReplay/ReplayManager.h"
#include "Core/MinusReplay/ReplayMoments.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
class QTableWidget;

// A moment and its place in the list from most to least exciting, starting at 1.
struct RankedMoment
{
  MinusReplay::Moment moment;
  int rank = 0;
  QString text;
};

// Everyone's damage during a match, with the moments above it.
class MinusReplayTimeline final : public QWidget
{
  Q_OBJECT
public:
  explicit MinusReplayTimeline(QWidget* parent = nullptr);

  void SetReplay(const MinusReplay::Replay* replay);
  // Only these are shown. The KOs in them are always marked.
  void SetMoments(std::vector<RankedMoment> moments, const std::vector<MinusReplay::Moment>& all);
  void SetSelectedRank(int rank);
  // Where the game is, if it's playing this replay.
  void SetPlayhead(std::optional<u32> frame);

  QSize sizeHint() const override;
  QSize minimumSizeHint() const override;

signals:
  void MomentClicked(int rank);
  void MomentDoubleClicked(int rank);

protected:
  bool event(QEvent* event) override;
  void paintEvent(QPaintEvent* event) override;
  void mousePressEvent(QMouseEvent* event) override;
  void mouseDoubleClickEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;
  void leaveEvent(QEvent* event) override;

private:
  struct Lane
  {
    u8 player = 0;
    QString name;
    std::vector<float> damage;
    std::vector<u8> stocks;
    // When the player left the match.
    u32 end = 0;
    std::vector<u32> kos;
  };

  QRect GetPlotRect() const;
  int GetX(u32 frame) const;
  // Whether there's room for the moment's number, next to those of better moments.
  std::vector<bool> GetMarkersWithNumber() const;
  QPoint GetMarkerCenter(const RankedMoment& moment) const;
  const RankedMoment* GetMomentAt(const QPoint& position) const;
  std::optional<u32> GetFrameAt(const QPoint& position) const;

  std::vector<Lane> m_lanes;
  std::vector<RankedMoment> m_moments;
  u32 m_frame_count = 0;
  float m_max_damage = 0;
  int m_selected_rank = 0;
  std::optional<u32> m_hovered_frame;
  std::optional<u32> m_playhead;
};

// The moments of one replay, with filters.
class MinusReplayMoments final : public QWidget
{
  Q_OBJECT
public:
  explicit MinusReplayMoments(QWidget* parent = nullptr);

  // Nothing is shown if the path is empty.
  void SetReplay(const QString& path);
  // What the game is doing. Null if it isn't playing this replay.
  void SetStatus(const MinusReplay::PlaybackStatus* status);
  // Shows only the timeline and the buttons, or everything.
  void SetCompact(bool compact);
  // Whether there's a button to switch between the two.
  void SetCanBeCompact(bool can_be_compact);
  // Whether moments start over if that's turned on.
  void SetCanLoop(bool can_loop);

signals:
  void WatchMoment(const MinusReplay::PlaybackRange& range);
  void CompactChanged(bool compact);

private:
  void UpdateList();
  void UpdateButtons();
  void Watch();
  // Watches the next or previous one in the list.
  void Step(int step);
  void OnSelectionChanged();
  void SelectRank(int rank);

  std::vector<RankedMoment> m_moments;

  QLabel* m_title;
  QComboBox* m_player_filter;
  QComboBox* m_kind_filter;
  QCheckBox* m_funny_filter;
  QComboBox* m_order;
  MinusReplayTimeline* m_timeline;
  QTableWidget* m_table;
  QPushButton* m_watch_button;
  QPushButton* m_previous_button;
  QPushButton* m_next_button;
  QCheckBox* m_loop;
  QLabel* m_status;
  QPushButton* m_compact_button;
  QWidget* m_filters;
  bool m_is_compact = false;
  bool m_has_ended = false;
};

// For instance "P1 Mario", or "P1 Tom" if the player has a tag.
QString GetMinusPlayerName(const MinusReplay::PlayerInfo& player);
