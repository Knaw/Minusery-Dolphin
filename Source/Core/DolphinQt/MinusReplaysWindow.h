// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QDialog>
#include <QString>

class MinusReplayMoments;
class QLabel;
class QLineEdit;
class QPushButton;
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
  void UpdateStatus();
  void OpenFolder();

  QTableWidget* m_table;
  QLineEdit* m_filter;
  MinusReplayMoments* m_moments;
  QString m_moments_path;
  bool m_is_reloading = false;
  QLabel* m_status;
  QPushButton* m_play_button;
  QPushButton* m_reload_button;
  QTimer* m_status_timer;
};
