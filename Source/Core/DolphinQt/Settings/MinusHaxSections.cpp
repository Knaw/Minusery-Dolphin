// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "DolphinQt/Settings/MinusHaxSections.h"

#include <algorithm>
#include <numeric>
#include <utility>

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QRadioButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>
#include <QWheelEvent>

#include "Common/FileUtil.h"

#include "Core/Core.h"
#include "Core/System.h"

#include "DolphinQt/QtUtils/ModalMessageBox.h"
#include "DolphinQt/QtUtils/NonDefaultQPushButton.h"

namespace
{
constexpr int CHECKBOX_COLUMNS = 4;

// Scrolling through the page shouldn't change settings.
template <typename T>
class WithoutMouseWheel final : public T
{
protected:
  void wheelEvent(QWheelEvent* event) override { event->ignore(); }
};

QString ToQString(std::string_view text)
{
  return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

QString NativePath(const std::string& path)
{
  return QDir::toNativeSeparators(QString::fromStdString(path));
}

QCheckBox* CreateCheckBox(std::string_view name)
{
  // A single & would turn the next character into a keyboard shortcut.
  return new QCheckBox{ToQString(name).replace(QLatin1Char{'&'}, QStringLiteral("&&"))};
}

// Fills the grid column by column, so that the names read from top to bottom.
void FillGrid(QGridLayout* grid, const std::vector<QCheckBox*>& checkboxes)
{
  const int count = static_cast<int>(checkboxes.size());
  const int rows = (count + CHECKBOX_COLUMNS - 1) / CHECKBOX_COLUMNS;
  for (int i = 0; i < count; ++i)
    grid->addWidget(checkboxes[i], i % rows, i / rows);
  for (int i = 0; i < CHECKBOX_COLUMNS; ++i)
    grid->setColumnStretch(i, 1);
}

QLabel* CreateWrappedLabel(const QString& text = {})
{
  auto* const label = new QLabel{text};
  label->setWordWrap(true);
  return label;
}

void ShowSaveError(QWidget* parent, const std::string& path)
{
  ModalMessageBox::warning(parent, QObject::tr("Minus Hax"),
                           QObject::tr("Could not save %1.").arg(NativePath(path)));
}
}  // namespace

RandomPoolSection::RandomPoolSection(std::string file_name, std::string_view prefix, Strings strings,
                                     QWidget* parent)
    : QWidget(parent), m_file_name(std::move(file_name)), m_prefix(prefix), m_strings(std::move(strings))
{
  auto* const layout = new QVBoxLayout{this};
  layout->addWidget(CreateWrappedLabel(m_strings.description));

  m_groups_layout = new QVBoxLayout;
  layout->addLayout(m_groups_layout);

  m_status = CreateWrappedLabel();
  m_status->setTextInteractionFlags(Qt::TextSelectableByMouse);
  m_allow_all = new NonDefaultQPushButton(tr("Check All"));
  m_allow_none = new NonDefaultQPushButton(tr("Uncheck All"));

  auto* const bottom_layout = new QHBoxLayout;
  bottom_layout->addWidget(m_status, 1);
  bottom_layout->addWidget(m_allow_all);
  bottom_layout->addWidget(m_allow_none);
  layout->addLayout(bottom_layout);
  layout->addStretch(1);

  connect(m_allow_all, &QPushButton::clicked, this, [this] { SetAllAllowed(true); });
  connect(m_allow_none, &QPushButton::clicked, this, [this] { SetAllAllowed(false); });
}

void RandomPoolSection::Reload()
{
  const std::vector<MinusHax::RandomToggle> old_toggles = std::move(m_toggles);
  m_toggles.clear();
  m_code_file.reset();
  m_problem.clear();
  m_path = MinusHax::GetSourcePath(m_file_name);

  std::string text;
  if (File::ReadFileToString(m_path, text))
  {
    m_code_file = MinusHax::CodeFile::Parse(std::move(text));
    if (m_code_file)
      m_toggles = MinusHax::GetRandomToggles(*m_code_file, m_prefix);

    if (m_toggles.empty())
    {
      m_problem = tr("%1 is damaged.").arg(NativePath(m_path));
      m_code_file.reset();
    }
    else if (std::ranges::any_of(m_code_file->GetCodes(), [this](const MinusHax::Code& code) {
               return !code.enabled && !code.name.starts_with(m_prefix);
             }))
    {
      m_problem = tr("The main codes in %1 must stay on. Remove the ! in front of them.")
                      .arg(NativePath(m_path));
    }
  }

  // Usually only the check marks can have changed.
  const auto get_label = [](const MinusHax::RandomToggle& toggle) {
    return std::pair{toggle.section, toggle.name};
  };
  if (!std::ranges::equal(old_toggles, m_toggles, {}, get_label, get_label))
    RebuildCheckboxes();
  Update();
}

void RandomPoolSection::RebuildCheckboxes()
{
  delete m_groups;
  m_groups = new QWidget;
  m_groups_layout->addWidget(m_groups);
  auto* const layout = new QVBoxLayout{m_groups};
  layout->setContentsMargins(0, 0, 0, 0);

  m_checkboxes.clear();
  size_t i = 0;
  while (i < m_toggles.size())
  {
    const std::string& section = m_toggles[i].section;
    std::vector<QCheckBox*> group;
    for (; i < m_toggles.size() && m_toggles[i].section == section; ++i)
    {
      QCheckBox* const checkbox = CreateCheckBox(m_toggles[i].name);
      connect(checkbox, &QCheckBox::toggled, this,
              [this, i](bool checked) { SetAllowed({i}, checked); });
      group.push_back(checkbox);
    }
    m_checkboxes.insert(m_checkboxes.end(), group.begin(), group.end());

    auto* const grid = new QGridLayout;
    FillGrid(grid, group);
    if (section.empty())
    {
      layout->addLayout(grid);
    }
    else
    {
      auto* const box = new QGroupBox{ToQString(section)};
      box->setLayout(grid);
      layout->addWidget(box);
    }
  }
}

void RandomPoolSection::SetAllAllowed(bool allowed)
{
  std::vector<size_t> indices(m_toggles.size());
  std::iota(indices.begin(), indices.end(), size_t{0});
  SetAllowed(indices, allowed);
}

void RandomPoolSection::SetAllowed(const std::vector<size_t>& indices, bool allowed)
{
  if (!m_code_file)
    return;

  MinusHax::CodeFile edited = *m_code_file;
  for (const size_t i : indices)
    edited.SetEnabled(m_toggles[i].code_index, !allowed);

  if (MinusHax::SaveTextFile(m_path, edited.GetText()))
  {
    m_code_file = std::move(edited);
    m_toggles = MinusHax::GetRandomToggles(*m_code_file, m_prefix);
  }
  else
  {
    ShowSaveError(this, m_path);
  }

  Update();
  emit Changed();
}

void RandomPoolSection::Update()
{
  const size_t total = m_toggles.size();
  const size_t allowed =
      static_cast<size_t>(std::ranges::count_if(m_toggles, &MinusHax::RandomToggle::allowed));

  for (size_t i = 0; i < m_checkboxes.size(); ++i)
  {
    const QSignalBlocker blocker{m_checkboxes[i]};
    m_checkboxes[i]->setChecked(m_toggles[i].allowed);
  }

  m_allow_all->setEnabled(allowed != total);
  m_allow_none->setEnabled(allowed != 0);

  if (!m_problem.isEmpty())
    m_status->setText(m_problem);
  else if (total == 0)
    m_status->setText(tr("This page needs %1, which was not found.").arg(NativePath(m_path)));
  else if (allowed == 0)
    m_status->setText(m_strings.all_unchecked);
  else
    m_status->setText(m_strings.count.arg(allowed).arg(total));
}

UnlocksSection::UnlocksSection(std::string file_name, QWidget* parent)
    : QWidget(parent), m_file_name(std::move(file_name))
{
  auto* const layout = new QVBoxLayout{this};
  layout->addWidget(CreateWrappedLabel(tr(
      "Which characters, stages and modes can be used. Brawl Minus unlocks everything, no matter "
      "what is in the save file.")));

  m_modes = new QButtonGroup{this};
  const auto add_mode = [&](const QString& name, const QString& description) {
    auto* const button = new QRadioButton{name};
    m_modes->addButton(button);
    auto* const label = CreateWrappedLabel(description);
    label->setIndent(24);
    layout->addWidget(button);
    layout->addWidget(label);
    return button;
  };
  m_everything = add_mode(tr("Unlock everything (Brawl Minus default)"),
                          tr("Everything can be used, even with a new save file. This also unlocks "
                             "the Target Smash levels in the save file itself."));
  m_follow_save = add_mode(
      tr("Follow the save file"),
      tr("Only what has been unlocked in the save file can be used, as in the original game:"
         "<ul>"
         "<li>Locked characters are not on the roster, and Random doesn't pick them. Roy is "
         "unlocked together with Marth, and Mewtwo together with Lucario.</li>"
         "<li>Locked stages look like struck stages and can't be picked, by hand or by Random.</li>"
         "<li>All-Star Mode, Boss Battles, More Rules, the Random Stage Switch and the Target "
         "Smash levels have to be unlocked too.</li>"
         "<li>New characters can challenge you after a match. Brawl Minus normally turns this "
         "off.</li>"
         "</ul>"
         "Characters and stages that Brawl Minus added are always available, and so is all "
         "music."));

  m_status = CreateWrappedLabel();
  layout->addWidget(m_status);
  layout->addWidget(CreateSaveFileGroup());
  layout->addStretch(1);

  connect(m_everything, &QRadioButton::clicked, this,
          [this] { SetMode(MinusHax::UnlockMode::Everything); });
  connect(m_follow_save, &QRadioButton::clicked, this,
          [this] { SetMode(MinusHax::UnlockMode::FollowSave); });
}

void UnlocksSection::Reload()
{
  m_code_file.reset();
  m_path = MinusHax::GetSourcePath(m_file_name);
  m_problem.clear();

  std::string text;
  if (File::ReadFileToString(m_path, text))
  {
    m_code_file = MinusHax::CodeFile::Parse(std::move(text));
    if (!m_code_file)
      m_problem = tr("%1 is damaged.").arg(NativePath(m_path));
    else if (!MinusHax::GetUnlockMode(*m_code_file))
      m_problem = tr("%1 has a mix of both unlock settings. Pick one on the Unlocks page.")
                      .arg(NativePath(m_path));
  }
  Update();
}

QWidget* UnlocksSection::CreateSaveFileGroup()
{
  auto* const group = new QGroupBox(tr("Save File"));
  auto* const layout = new QVBoxLayout{group};
  layout->addWidget(CreateWrappedLabel(
      tr("Start over with a new save file, or go back to the completed one that comes with Brawl "
         "Minus. The current save file is backed up first. Doesn't need compiling.")));

  m_clear_save = new NonDefaultQPushButton(tr("Clear Save File..."));
  m_restore_save = new NonDefaultQPushButton(tr("Restore Completed Save File..."));
  auto* const buttons = new QHBoxLayout;
  buttons->addWidget(m_clear_save);
  buttons->addWidget(m_restore_save);
  layout->addLayout(buttons);

  m_save_status = CreateWrappedLabel();
  layout->addWidget(m_save_status);

  connect(m_clear_save, &QPushButton::clicked, this, &UnlocksSection::ClearSaveFile);
  connect(m_restore_save, &QPushButton::clicked, this, &UnlocksSection::RestoreCompletedSaveFile);
  return group;
}

void UnlocksSection::UpdateSaveFile()
{
  const bool running = !Core::IsUninitialized(Core::System::GetInstance());
  const bool has_save = MinusHax::HasSaveFile();
  m_clear_save->setEnabled(!running && has_save);
  m_restore_save->setEnabled(!running);

  if (running)
    m_save_status->setText(tr("Stop the game to change the save file."));
  else if (!has_save)
    m_save_status->setText(tr("There is no save file. The game makes a new one when it starts."));
  m_save_status->setVisible(running || !has_save);
}

void UnlocksSection::ClearSaveFile()
{
  if (ModalMessageBox::question(
          this, tr("Clear Save File"),
          tr("Clear the save file? This removes all unlocks, records, trophies and Subspace "
             "Emissary progress, and the custom stages, snapshots and replays in the save file.\n\n"
             "The current save file is backed up first."),
          ModalMessageBox::Yes | ModalMessageBox::Cancel,
          ModalMessageBox::Cancel) != ModalMessageBox::Yes)
  {
    return;
  }

  QString success = tr("The save file was cleared. The game makes a new one when it starts.");
  if (!m_code_file || MinusHax::GetUnlockMode(*m_code_file) != MinusHax::UnlockMode::FollowSave)
  {
    success += QStringLiteral("\n\n") +
               tr("Brawl Minus still unlocks everything. To start with only what the new save file "
                  "has, pick \"Follow the save file\", then use Compile and Package GCT.");
  }
  ShowSaveFileResult(MinusHax::ClearSaveFile(), success);
}

void UnlocksSection::RestoreCompletedSaveFile()
{
  if (ModalMessageBox::question(
          this, tr("Restore Completed Save File"),
          tr("Replace the save file with the completed one that comes with Brawl Minus? Your "
             "records and Subspace Emissary progress are replaced too, and so are the custom "
             "stages, snapshots and replays in the save file.\n\n"
             "The current save file is backed up first."),
          ModalMessageBox::Yes | ModalMessageBox::Cancel,
          ModalMessageBox::Cancel) != ModalMessageBox::Yes)
  {
    return;
  }

  ShowSaveFileResult(MinusHax::RestoreCompletedSaveFile(),
                     tr("The completed save file is in place. Start the game to use it."));
}

void UnlocksSection::ShowSaveFileResult(const MinusHax::SaveFileResult& result,
                                        const QString& success)
{
  UpdateSaveFile();

  QString text;
  switch (result.error)
  {
  case MinusHax::SaveFileError::None:
    text = success;
    break;
  case MinusHax::SaveFileError::CompletedSaveMissing:
    text = tr("The completed save file was not found in %1. Nothing was changed.")
               .arg(NativePath(MinusHax::GetCompletedSaveFolder()));
    break;
  case MinusHax::SaveFileError::BackupFailed:
    text = tr("The current save file could not be backed up. Nothing was changed.");
    break;
  case MinusHax::SaveFileError::WriteFailed:
    text = tr("The save file could not be changed. Make sure that no other program is using it, "
              "then try again.");
    break;
  }
  if (!result.backup_folder.empty())
  {
    text += QStringLiteral("\n\n") +
            tr("The previous save file was saved in %1.").arg(NativePath(result.backup_folder));
  }

  if (result.error == MinusHax::SaveFileError::None)
    ModalMessageBox::information(this, tr("Minus Hax"), text);
  else
    ModalMessageBox::critical(this, tr("Minus Hax"), text);
}

void UnlocksSection::SetMode(MinusHax::UnlockMode mode)
{
  if (!m_code_file)
    return;

  MinusHax::CodeFile edited = *m_code_file;
  MinusHax::SetUnlockMode(&edited, mode);
  if (MinusHax::SaveTextFile(m_path, edited.GetText()))
  {
    m_code_file = std::move(edited);
    m_problem.clear();
  }
  else
  {
    ShowSaveError(this, m_path);
  }

  Update();
  emit Changed();
}

void UnlocksSection::Update()
{
  const auto mode = m_code_file ? MinusHax::GetUnlockMode(*m_code_file) : std::nullopt;
  // Otherwise, one of them always has to be checked.
  m_modes->setExclusive(false);
  m_everything->setChecked(mode == MinusHax::UnlockMode::Everything);
  m_follow_save->setChecked(mode == MinusHax::UnlockMode::FollowSave);
  m_modes->setExclusive(true);
  m_everything->setEnabled(m_code_file.has_value());
  m_follow_save->setEnabled(m_code_file.has_value());

  if (!m_problem.isEmpty())
    m_status->setText(m_problem);
  else if (!m_code_file)
    m_status->setText(tr("This page needs %1, which was not found.").arg(NativePath(m_path)));
  else
    m_status->clear();
}

MatchSettingsSection::MatchSettingsSection(QObject* parent) : QObject(parent)
{
  m_editors.resize(MinusHax::GetMatchOptions().size());
  CreateRulesPage();
  CreateItemsPage();
}

void MatchSettingsSection::CreateRulesPage()
{
  m_rules_page = new QWidget;
  auto* const layout = new QVBoxLayout{m_rules_page};
  layout->addWidget(CreateWrappedLabel(
      tr("The game loads these when it starts, and again when you go back to the title screen. "
         "They can still be changed in the game's own menus.")));

  m_rules_options = new QWidget;
  auto* const columns = new QHBoxLayout{m_rules_options};
  columns->setContentsMargins(0, 0, 0, 0);
  auto* const right_column = new QVBoxLayout;

  auto* const rules_group = new QGroupBox{tr("Rules")};
  AddOptions(new QFormLayout{rules_group}, MinusHax::MatchSection::Rules);

  auto* const special_group = new QGroupBox{tr("Special Brawl")};
  special_group->setToolTip(
      tr("The game starts in Special Brawl. Brawl Minus has its own code that can switch these "
         "off again while you go through the menus."));
  AddOptions(new QFormLayout{special_group}, MinusHax::MatchSection::SpecialBrawl);

  auto* const solo_group = new QGroupBox{tr("Solo Modes")};
  solo_group->setToolTip(
      tr("Turbo in Classic, All-Star, the Subspace Emissary, Boss Battles, Events, Target Smash, "
         "Home-Run Contest and Multi-Man Brawl. This can't be changed in the game."));
  AddOptions(new QFormLayout{solo_group}, MinusHax::MatchSection::Solo);

  columns->addWidget(rules_group, 1);
  columns->addLayout(right_column, 1);
  right_column->addWidget(special_group);
  right_column->addWidget(solo_group);
  right_column->addStretch(1);
  layout->addWidget(m_rules_options);

  m_rules_problem = CreateWrappedLabel();
  auto* const restore = new NonDefaultQPushButton(tr("Restore Defaults"));
  auto* const bottom_layout = new QHBoxLayout;
  bottom_layout->addWidget(m_rules_problem, 1);
  bottom_layout->addWidget(restore);
  layout->addLayout(bottom_layout);
  layout->addStretch(1);

  connect(restore, &QPushButton::clicked, this, [this] { RestoreDefaults(m_rules_page); });
}

void MatchSettingsSection::CreateItemsPage()
{
  m_items_page = new QWidget;
  auto* const layout = new QVBoxLayout{m_items_page};
  layout->addWidget(CreateWrappedLabel(
      tr("The items that can appear in a match. The game loads these at the same time as the "
         "rules, and they can still be changed in its own menus.")));

  m_items_options = new QWidget;
  auto* const options_layout = new QVBoxLayout{m_items_options};
  options_layout->setContentsMargins(0, 0, 0, 0);
  auto* const frequency_layout = new QFormLayout;
  AddOptions(frequency_layout, MinusHax::MatchSection::ItemFrequency);
  options_layout->addLayout(frequency_layout);

  const auto options = MinusHax::GetMatchOptions();
  std::vector<QCheckBox*> checkboxes;
  for (size_t i = 0; i < options.size(); ++i)
  {
    if (options[i].section != MinusHax::MatchSection::Item)
      continue;
    QCheckBox* const checkbox = CreateCheckBox(options[i].label);
    connect(checkbox, &QCheckBox::toggled, this,
            [this, i](bool checked) { SetOption(i, checked ? 1 : 0); });
    checkboxes.push_back(checkbox);
    m_editors[i] = checkbox;
  }
  auto* const grid = new QGridLayout;
  FillGrid(grid, checkboxes);
  options_layout->addLayout(grid);

  m_items_status = CreateWrappedLabel();
  auto* const check_all = new NonDefaultQPushButton(tr("Check All"));
  auto* const uncheck_all = new NonDefaultQPushButton(tr("Uncheck All"));
  auto* const status_layout = new QHBoxLayout;
  status_layout->addWidget(m_items_status, 1);
  status_layout->addWidget(check_all);
  status_layout->addWidget(uncheck_all);
  options_layout->addLayout(status_layout);
  layout->addWidget(m_items_options);

  m_items_problem = CreateWrappedLabel();
  layout->addWidget(m_items_problem);
  layout->addStretch(1);

  connect(check_all, &QPushButton::clicked, this, [this] { SetAllItems(true); });
  connect(uncheck_all, &QPushButton::clicked, this, [this] { SetAllItems(false); });
}

void MatchSettingsSection::AddOptions(QFormLayout* layout, MinusHax::MatchSection section)
{
  const auto options = MinusHax::GetMatchOptions();
  for (size_t i = 0; i < options.size(); ++i)
  {
    if (options[i].section != section)
      continue;
    m_editors[i] = CreateEditor(i);
    layout->addRow(ToQString(options[i].label) + QLatin1Char{':'}, m_editors[i]);
  }
}

QWidget* MatchSettingsSection::CreateEditor(size_t option)
{
  const MinusHax::MatchOption& info = MinusHax::GetMatchOptions()[option];
  if (info.is_ratio)
  {
    auto* const spin_box = new WithoutMouseWheel<QDoubleSpinBox>;
    spin_box->setDecimals(1);
    spin_box->setSingleStep(0.1);
    spin_box->setRange(info.minimum / 10.0, info.maximum / 10.0);
    spin_box->setKeyboardTracking(false);
    connect(spin_box, &QDoubleSpinBox::valueChanged, this,
            [this, option](double value) { SetOption(option, qRound(value * 10)); });
    return spin_box;
  }

  if (info.choices.empty())
  {
    auto* const spin_box = new WithoutMouseWheel<QSpinBox>;
    spin_box->setRange(info.minimum, info.maximum);
    if (info.minimum == 0)
    {
      // Both numbers that can be "none" are times.
      spin_box->setSpecialValueText(tr("None"));
      spin_box->setSuffix(tr(" min"));
    }
    spin_box->setKeyboardTracking(false);
    connect(spin_box, &QSpinBox::valueChanged, this,
            [this, option](int value) { SetOption(option, value); });
    return spin_box;
  }

  auto* const combo_box = new WithoutMouseWheel<QComboBox>;
  for (const MinusHax::MatchChoice& choice : info.choices)
    combo_box->addItem(ToQString(choice.label), int{choice.value});
  connect(combo_box, &QComboBox::activated, this,
          [this, option, combo_box] { SetOption(option, combo_box->currentData().toInt()); });
  return combo_box;
}

void MatchSettingsSection::Reload()
{
  m_settings.reset();
  m_problem.clear();

  const std::string path = MinusHax::GetMatchSettingsPath();
  std::string text;
  if (File::ReadFileToString(path, text))
  {
    auto parsed = MinusHax::MatchSettings::Parse(std::move(text));
    if (parsed)
    {
      m_settings = std::move(*parsed);
    }
    else
    {
      m_problem = tr("There is a mistake in %1.\n%2")
                      .arg(NativePath(path), QString::fromStdString(parsed.error()));
    }
  }
  else if (File::Exists(path))
  {
    m_problem = tr("%1 can't be read.").arg(NativePath(path));
  }
  else
  {
    m_settings = MinusHax::MatchSettings::Defaults();
  }
  Update();
}

void MatchSettingsSection::SetOption(size_t option, int value)
{
  if (!m_settings)
    return;

  MinusHax::MatchSettings edited = *m_settings;
  edited.Set(option, value);
  Save(std::move(edited));
}

void MatchSettingsSection::SetAllItems(bool enabled)
{
  if (!m_settings)
    return;

  MinusHax::MatchSettings edited = *m_settings;
  const auto options = MinusHax::GetMatchOptions();
  for (size_t i = 0; i < options.size(); ++i)
  {
    if (options[i].section == MinusHax::MatchSection::Item)
      edited.Set(i, enabled ? 1 : 0);
  }
  Save(std::move(edited));
}

void MatchSettingsSection::RestoreDefaults(QWidget* page)
{
  if (!m_settings)
  {
    // The whole file is replaced, so keep a copy of what was typed into it.
    const std::string path = MinusHax::GetMatchSettingsPath();
    if (!File::CopyRegularFile(path, path + ".old"))
    {
      ShowSaveError(page, path + ".old");
      return;
    }
    Save(MinusHax::MatchSettings::Defaults());
    return;
  }

  MinusHax::MatchSettings edited = *m_settings;
  const auto options = MinusHax::GetMatchOptions();
  for (size_t i = 0; i < options.size(); ++i)
  {
    if (page->isAncestorOf(m_editors[i]))
      edited.SetToDefault(i);
  }
  Save(std::move(edited));
}

void MatchSettingsSection::Save(MinusHax::MatchSettings settings)
{
  // Coin matches can't be endless.
  const size_t time_limit = MinusHax::FindMatchOption("Time limit");
  if (settings.Get("Match type") == 2 && settings.Get(time_limit) == 0)
    settings.SetToDefault(time_limit);

  const std::string path = MinusHax::GetMatchSettingsPath();
  if (MinusHax::SaveTextFile(path, settings.GetText()))
  {
    m_settings = std::move(settings);
    m_problem.clear();
  }
  else
  {
    ShowSaveError(m_rules_page->window(), path);
  }

  Update();
  emit Changed();
}

void MatchSettingsSection::Update()
{
  m_rules_options->setEnabled(m_settings.has_value());
  m_items_options->setEnabled(m_settings.has_value());
  m_rules_problem->setText(m_problem);
  m_items_problem->setText(m_problem);
  m_items_problem->setVisible(!m_problem.isEmpty());
  if (!m_settings)
  {
    m_items_status->clear();
    return;
  }

  const auto options = MinusHax::GetMatchOptions();
  int items = 0;
  int enabled_items = 0;
  for (size_t i = 0; i < options.size(); ++i)
  {
    const int value = m_settings->Get(i);
    const QSignalBlocker blocker{m_editors[i]};
    if (auto* const checkbox = qobject_cast<QCheckBox*>(m_editors[i]))
    {
      checkbox->setChecked(value != 0);
      ++items;
      enabled_items += value != 0 ? 1 : 0;
    }
    else if (auto* const combo_box = qobject_cast<QComboBox*>(m_editors[i]))
    {
      combo_box->setCurrentIndex(combo_box->findData(value));
    }
    else if (auto* const spin_box = qobject_cast<QSpinBox*>(m_editors[i]))
    {
      spin_box->setValue(value);
    }
    else if (auto* const ratio_box = qobject_cast<QDoubleSpinBox*>(m_editors[i]))
    {
      ratio_box->setValue(value / 10.0);
    }
  }

  // In stamina, the game uses the same setting for both.
  const bool is_stamina = m_settings->Get("Mode") == 2;
  m_editors[MinusHax::FindMatchOption("Stamina type")]->setEnabled(is_stamina);
  QWidget* const stage_choice = m_editors[MinusHax::FindMatchOption("Stage choice")];
  stage_choice->setEnabled(!is_stamina);
  stage_choice->setToolTip(
      is_stamina ? tr("Brawl Minus uses this rule for the stamina type while stamina is on.") :
                   QString{});

  if (m_settings->Get("Item frequency") == 0)
    m_items_status->setText(tr("The frequency is None, so no items appear."));
  else
    m_items_status->setText(tr("%1 of %2 items on").arg(enabled_items).arg(items));
}
