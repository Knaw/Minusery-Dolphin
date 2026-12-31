// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QDialog>
#include <QRect>
#include <QString>

class MinusReplayMoments;
class QLabel;
class QLineEdit;
class QPushButton;
class QSplitter;
class QTableWidget;
class QTimer;

namespace MinusReplay
{
struct PlaybackRange;
}

// The list of recorded Brawl Minus matches, and the best moments of the selected one.
class MinusReplaysWindow final : public QDialog
{
  Q_OBJECT
public:
  explicit MinusReplaysWindow(QWidget* parent = nullptr);

  // While a replay is being played, this window only has the timeline and the buttons, so that it
  // fits next to the game. The game's window may have to get a bit smaller for that.
  void AttachToGame(QWidget* game_window, bool can_move_game);
  void DetachFromGame();

signals:
  void PlayReplay(const QString& path, const MinusReplay::PlaybackRange& range);

protected:
  void showEvent(QShowEvent* event) override;
  void hideEvent(QHideEvent* event) override;

private:
  void Reload();
  void PrepareGraphics();
  void UpdateFilter();
  void OnSelectionChanged();
  QString GetSelectedPath() const;
  void PlaySelected();
  void Play(const QString& path, const MinusReplay::PlaybackRange& range);
  void UpdateStatus();
  void SetCompact(bool compact);
  void OpenFolder();

  QTableWidget* m_table;
  QLineEdit* m_filter;
  MinusReplayMoments* m_moments;
  QString m_moments_path;
  bool m_is_reloading = false;
  bool m_is_attached = false;
  bool m_is_compact = false;
  // Of the whole window, from before it was attached.
  QRect m_full_geometry;
  QLabel* m_status;
  QSplitter* m_splitter;
  QWidget* m_list;
  QWidget* m_buttons;
  QPushButton* m_play_button;
  QPushButton* m_reload_button;
  QTimer* m_status_timer;
};
