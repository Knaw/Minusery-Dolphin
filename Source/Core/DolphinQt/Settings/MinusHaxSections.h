// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <QString>
#include <QWidget>

#include "UICommon/MinusHax.h"
#include "UICommon/MinusMatchSettings.h"
#include "UICommon/MinusSaveFile.h"

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QFormLayout;
class QLabel;
class QPushButton;
class QRadioButton;
class QVBoxLayout;

// Characters or stages that the Random button can pick. Edits a code source file.
class RandomPoolSection final : public QWidget
{
  Q_OBJECT
public:
  struct Strings
  {
    QString description;
    // With placeholders for the number of checked boxes and the total
    QString count;
    QString all_unchecked;
  };

  RandomPoolSection(std::string file_name, std::string_view prefix, Strings strings,
                    QWidget* parent = nullptr);

  // Reads the source file again, in case it was edited or the SD card was unpacked.
  void Reload();

  const std::optional<MinusHax::CodeFile>& GetCodeFile() const { return m_code_file; }
  // Empty if there is no problem. A missing file is not a problem, its codes are just left alone.
  const QString& GetProblem() const { return m_problem; }

signals:
  void Changed();

private:
  void RebuildCheckboxes();
  void SetAllowed(const std::vector<size_t>& indices, bool allowed);
  void SetAllAllowed(bool allowed);
  void Update();

  std::string m_file_name;
  std::string m_path;
  std::string_view m_prefix;
  Strings m_strings;

  std::optional<MinusHax::CodeFile> m_code_file;
  std::vector<MinusHax::RandomToggle> m_toggles;
  QString m_problem;

  QVBoxLayout* m_groups_layout;
  QWidget* m_groups = nullptr;
  std::vector<QCheckBox*> m_checkboxes;
  QLabel* m_status;
  QPushButton* m_allow_all;
  QPushButton* m_allow_none;
};

// Whether everything is unlocked, or only what's unlocked in the save file. Edits a code source
// file.
class UnlocksSection final : public QWidget
{
  Q_OBJECT
public:
  explicit UnlocksSection(std::string file_name, QWidget* parent = nullptr);

  // Reads the source file again, in case it was edited or the SD card was unpacked.
  void Reload();

  const std::optional<MinusHax::CodeFile>& GetCodeFile() const { return m_code_file; }
  // Empty if there is no problem. A missing file is not a problem, its codes are just left alone.
  const QString& GetProblem() const { return m_problem; }

  // Turns the save file buttons on or off.
  void UpdateSaveFile();

signals:
  void Changed();

private:
  void SetMode(MinusHax::UnlockMode mode);
  void Update();
  QWidget* CreateSaveFileGroup();
  void ClearSaveFile();
  void RestoreCompletedSaveFile();
  void ShowSaveFileResult(const MinusHax::SaveFileResult& result, const QString& success);

  std::string m_file_name;
  std::string m_path;
  std::optional<MinusHax::CodeFile> m_code_file;
  QString m_problem;

  QButtonGroup* m_modes;
  QRadioButton* m_everything;
  QRadioButton* m_follow_save;
  QLabel* m_status;
  QLabel* m_save_status;
  QPushButton* m_clear_save;
  QPushButton* m_restore_save;
};

// The rules and items the game starts with. They are in one file, but on two pages.
class MatchSettingsSection final : public QObject
{
  Q_OBJECT
public:
  explicit MatchSettingsSection(QObject* parent = nullptr);

  QWidget* GetRulesPage() const { return m_rules_page; }
  QWidget* GetItemsPage() const { return m_items_page; }

  // Reads the file again, in case it was edited. Uses the default settings if there is none.
  void Reload();

  const std::optional<MinusHax::MatchSettings>& GetSettings() const { return m_settings; }
  // Empty if there is no problem.
  const QString& GetProblem() const { return m_problem; }

signals:
  void Changed();

private:
  void CreateRulesPage();
  void CreateItemsPage();
  void AddOptions(QFormLayout* layout, MinusHax::MatchSection section);
  QWidget* CreateEditor(size_t option);

  void SetOption(size_t option, int value);
  void SetAllItems(bool enabled);
  void RestoreDefaults(QWidget* page);
  void Save(MinusHax::MatchSettings settings);
  void Update();

  // In the order of MinusHax::GetMatchOptions()
  std::vector<QWidget*> m_editors;
  std::optional<MinusHax::MatchSettings> m_settings;
  QString m_problem;

  QWidget* m_rules_page;
  QWidget* m_rules_options;
  QLabel* m_rules_problem;
  QWidget* m_items_page;
  QWidget* m_items_options;
  QLabel* m_items_problem;
  QLabel* m_items_status;
};
