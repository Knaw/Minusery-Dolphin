// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QDialog>

class QLabel;
class QPushButton;
class QTableWidget;

// The list of recorded Brawl Minus matches.
class MinusReplaysWindow final : public QDialog
{
  Q_OBJECT
public:
  explicit MinusReplaysWindow(QWidget* parent = nullptr);

signals:
  void PlayReplay(const QString& path);

protected:
  void showEvent(QShowEvent* event) override;
  void hideEvent(QHideEvent* event) override;

private:
  void Reload();
  void PrepareGraphics();
  void UpdateButtons();
  QString GetSelectedPath() const;
  void PlaySelected();
  void OpenFolder();

  QTableWidget* m_table;
  QLabel* m_status;
  QPushButton* m_play_button;
  QPushButton* m_reload_button;
};
