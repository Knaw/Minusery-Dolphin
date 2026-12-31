// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <string>
#include <vector>

#include <QWidget>

#include "UICommon/MinusHax.h"

class MatchSettingsSection;
class QLabel;
class QPushButton;
class QVBoxLayout;
class RandomPoolSection;
class UnlocksSection;

// Settings for Brawl Minus itself, as opposed to Dolphin. Each section edits the settings of some
// Gecko codes, and the button at the bottom puts the result into the game.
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
  void CreateSections(QVBoxLayout* main_layout);
  void CreateReplaySection(QVBoxLayout* main_layout);
  void CreateCompileSection(QVBoxLayout* main_layout);

  void Reload();
  void UpdateCompileSection();
  void CompileAndPackage();

  // Returns the problem that keeps the sections from being compiled, if there is one.
  QString GetProblem() const;
  std::vector<MinusHax::CodeFile> GetCodeFiles() const;
  std::vector<MinusHax::SourceFile> GetSourceFiles() const;
  // Puts the fixes that come with Dolphin and the settings of all sections in the GCT.
  MinusHax::CompileResult Compile(const std::string& gct) const;

  RandomPoolSection* m_characters;
  RandomPoolSection* m_stages;
  MatchSettingsSection* m_match_settings;
  UnlocksSection* m_unlocks;

  QLabel* m_compile_status;
  QPushButton* m_compile_button;
};
