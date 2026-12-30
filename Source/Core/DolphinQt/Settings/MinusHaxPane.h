// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <optional>
#include <vector>

#include <QWidget>

#include "UICommon/MinusHax.h"

class QCheckBox;
class QGridLayout;
class QGroupBox;
class QLabel;
class QPushButton;
class QVBoxLayout;

// Settings for Brawl Minus itself, as opposed to Dolphin. Each section edits a Gecko code source
// file in the SD sync folder, and the button at the bottom puts the result into the game.
class MinusHaxPane final : public QWidget
{
  Q_OBJECT
public:
  explicit MinusHaxPane(QWidget* parent = nullptr);

signals:
  void ShowReplays();

protected:
  void showEvent(QShowEvent* event) override;

private:
  void CreateRandomCharacterSection(QVBoxLayout* main_layout);
  void CreateReplaySection(QVBoxLayout* main_layout);
  void CreateCompileSection(QVBoxLayout* main_layout);

  // Reads the source file again, in case it was edited or the SD card was unpacked.
  void Reload();
  void RebuildCheckboxes();
  void SetCharactersAllowed(const std::vector<size_t>& character_indices, bool allowed);
  void SetAllCharactersAllowed(bool allowed);

  void UpdateRandomCharacterSection();
  void UpdateCompileSection();
  void CompileAndPackage();

  std::optional<MinusHax::CodeFile> m_random_select;
  std::vector<MinusHax::RandomCharacter> m_random_characters;

  QLabel* m_random_status;
  QGridLayout* m_random_grid;
  std::vector<QCheckBox*> m_random_checkboxes;
  QPushButton* m_random_allow_all;
  QPushButton* m_random_allow_none;

  QLabel* m_compile_status;
  QPushButton* m_compile_button;
};
