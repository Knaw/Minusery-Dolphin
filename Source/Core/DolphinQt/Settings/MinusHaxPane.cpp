// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "DolphinQt/Settings/MinusHaxPane.h"

#include <algorithm>
#include <future>
#include <numeric>
#include <string>

#include <QCheckBox>
#include <QDir>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include "Common/FileUtil.h"

#include "Core/Core.h"
#include "Core/MinusReplay/ReplayManager.h"
#include "Core/System.h"

#include "DolphinQt/Config/ConfigControls/ConfigBool.h"
#include "DolphinQt/QtUtils/ModalMessageBox.h"
#include "DolphinQt/QtUtils/NonDefaultQPushButton.h"
#include "DolphinQt/QtUtils/ParallelProgressDialog.h"
#include "DolphinQt/Settings.h"

namespace
{
constexpr int CHARACTER_COLUMNS = 4;

QString NativePath(const std::string& path)
{
  return QDir::toNativeSeparators(QString::fromStdString(path));
}
}  // namespace

MinusHaxPane::MinusHaxPane(QWidget* parent) : QWidget(parent)
{
  auto* const main_layout = new QVBoxLayout{this};
  CreateRandomCharacterSection(main_layout);
  CreateReplaySection(main_layout);
  // New sections go here.
  main_layout->addStretch(1);
  CreateCompileSection(main_layout);

  connect(&Settings::Instance(), &Settings::EmulationStateChanged, this,
          &MinusHaxPane::UpdateCompileSection);

  Reload();
}

void MinusHaxPane::showEvent(QShowEvent* event)
{
  QWidget::showEvent(event);
  Reload();
}

void MinusHaxPane::CreateRandomCharacterSection(QVBoxLayout* main_layout)
{
  auto* const group = new QGroupBox{tr("Random Character Toggle")};
  main_layout->addWidget(group);
  auto* const layout = new QVBoxLayout{group};

  auto* const description =
      new QLabel{tr("Random only picks the characters that are checked. Unchecked characters stay "
                    "on the roster and can still be picked by hand.")};
  description->setWordWrap(true);
  layout->addWidget(description);

  m_random_grid = new QGridLayout;
  layout->addLayout(m_random_grid);

  m_random_status = new QLabel;
  m_random_status->setWordWrap(true);
  m_random_status->setTextInteractionFlags(Qt::TextSelectableByMouse);
  m_random_allow_all = new NonDefaultQPushButton(tr("Check All"));
  m_random_allow_none = new NonDefaultQPushButton(tr("Uncheck All"));

  auto* const bottom_layout = new QHBoxLayout;
  bottom_layout->addWidget(m_random_status, 1);
  bottom_layout->addWidget(m_random_allow_all);
  bottom_layout->addWidget(m_random_allow_none);
  layout->addLayout(bottom_layout);

  connect(m_random_allow_all, &QPushButton::clicked, this,
          [this] { SetAllCharactersAllowed(true); });
  connect(m_random_allow_none, &QPushButton::clicked, this,
          [this] { SetAllCharactersAllowed(false); });
}

void MinusHaxPane::CreateReplaySection(QVBoxLayout* main_layout)
{
  auto* const group = new QGroupBox(tr("Replays"));
  auto* const layout = new QHBoxLayout{group};

  auto* const record = new ConfigBool(tr("Record Every Match"), MinusReplay::RECORD_REPLAYS);
  record->SetDescription(
      tr("Saves every match to a small file in the Replays folder, including NetPlay matches. "
         "Replays can be watched from the replay list.<br><br>Doesn't need compiling. Takes "
         "effect from the next match.<br><br><dolphin_emphasis>If unsure, leave this "
         "checked.</dolphin_emphasis>"));
  auto* const show_replays = new NonDefaultQPushButton(tr("Show Replays..."));

  layout->addWidget(record);
  layout->addStretch(1);
  layout->addWidget(show_replays);
  main_layout->addWidget(group);

  connect(show_replays, &QPushButton::clicked, this, &MinusHaxPane::ShowReplays);
}

void MinusHaxPane::CreateCompileSection(QVBoxLayout* main_layout)
{
  m_compile_status = new QLabel;
  m_compile_status->setWordWrap(true);
  main_layout->addWidget(m_compile_status);

  m_compile_button = new NonDefaultQPushButton(tr("Compile and Package GCT"));
  m_compile_button->setToolTip(
      tr("Puts these settings into RSBE01.GCT, then copies it to the virtual SD card so the game "
         "uses it. Other codes and other files on the SD card are not changed."));
  main_layout->addWidget(m_compile_button);

  connect(m_compile_button, &QPushButton::clicked, this, &MinusHaxPane::CompileAndPackage);
}

void MinusHaxPane::Reload()
{
  m_random_select.reset();
  m_random_characters.clear();

  std::string text;
  if (File::ReadFileToString(MinusHax::GetRandomSelectPath(), text))
    m_random_select = MinusHax::CodeFile::Parse(std::move(text));
  if (m_random_select)
    m_random_characters = MinusHax::GetRandomCharacters(*m_random_select);

  RebuildCheckboxes();
  UpdateRandomCharacterSection();
  UpdateCompileSection();
}

void MinusHaxPane::RebuildCheckboxes()
{
  // Usually only the check marks can have changed.
  if (m_random_checkboxes.size() != m_random_characters.size())
  {
    for (QCheckBox* const checkbox : m_random_checkboxes)
      delete checkbox;
    m_random_checkboxes.clear();

    // Fill the grid column by column, so that the names read alphabetically from top to bottom.
    const int count = static_cast<int>(m_random_characters.size());
    const int rows = (count + CHARACTER_COLUMNS - 1) / CHARACTER_COLUMNS;
    for (int i = 0; i < count; ++i)
    {
      auto* const checkbox = new QCheckBox;
      m_random_grid->addWidget(checkbox, i % rows, i / rows);
      m_random_checkboxes.push_back(checkbox);
      connect(checkbox, &QCheckBox::toggled, this,
              [this, i](bool checked) { SetCharactersAllowed({static_cast<size_t>(i)}, checked); });
    }
  }

  for (size_t i = 0; i < m_random_characters.size(); ++i)
  {
    // A single & would turn the next character into a keyboard shortcut.
    m_random_checkboxes[i]->setText(QString::fromStdString(m_random_characters[i].name)
                                        .replace(QLatin1Char{'&'}, QStringLiteral("&&")));
  }
}

void MinusHaxPane::SetAllCharactersAllowed(bool allowed)
{
  std::vector<size_t> indices(m_random_characters.size());
  std::iota(indices.begin(), indices.end(), size_t{0});
  SetCharactersAllowed(indices, allowed);
}

void MinusHaxPane::SetCharactersAllowed(const std::vector<size_t>& character_indices, bool allowed)
{
  if (!m_random_select)
    return;

  MinusHax::CodeFile edited = *m_random_select;
  for (const size_t i : character_indices)
    edited.SetEnabled(m_random_characters[i].code_index, !allowed);

  if (MinusHax::SaveCodeFile(edited, MinusHax::GetRandomSelectPath()))
  {
    m_random_select = std::move(edited);
    m_random_characters = MinusHax::GetRandomCharacters(*m_random_select);
  }
  else
  {
    ModalMessageBox::warning(
        this, tr("Minus Hax"),
        tr("Could not save %1.").arg(NativePath(MinusHax::GetRandomSelectPath())));
  }

  UpdateRandomCharacterSection();
  UpdateCompileSection();
}

void MinusHaxPane::UpdateRandomCharacterSection()
{
  const size_t total = m_random_characters.size();
  const size_t allowed = static_cast<size_t>(
      std::ranges::count_if(m_random_characters, &MinusHax::RandomCharacter::allowed));

  for (size_t i = 0; i < m_random_checkboxes.size(); ++i)
  {
    const QSignalBlocker blocker{m_random_checkboxes[i]};
    m_random_checkboxes[i]->setChecked(m_random_characters[i].allowed);
  }

  m_random_allow_all->setEnabled(allowed != total);
  m_random_allow_none->setEnabled(allowed != 0);

  if (total == 0)
  {
    m_random_status->setText(tr("No random character codes found. This section needs %1.")
                                 .arg(NativePath(MinusHax::GetRandomSelectPath())));
  }
  else if (allowed == 0)
  {
    m_random_status->setText(
        tr("With every character unchecked, Random picks from the full roster."));
  }
  else
  {
    m_random_status->setText(tr("%1 of %2 characters in the random pool").arg(allowed).arg(total));
  }
}

void MinusHaxPane::UpdateCompileSection()
{
  const bool running = !Core::IsUninitialized(Core::System::GetInstance());
  m_compile_button->setEnabled(m_random_select && !running);

  std::string gct;
  if (!m_random_select)
  {
    m_compile_status->clear();
  }
  else if (running)
  {
    m_compile_status->setText(tr("Stop the game to compile and package a new GCT."));
  }
  else if (!File::ReadFileToString(MinusHax::GetGCTPath(), gct))
  {
    m_compile_status->setText(tr("%1 was not found.").arg(NativePath(MinusHax::GetGCTPath())));
    m_compile_button->setEnabled(false);
  }
  else
  {
    const MinusHax::CompileResult result = MinusHax::Compile(gct, *m_random_select);
    const bool up_to_date = !result.error && result.gct == gct;
    m_compile_status->setText(up_to_date ? tr("RSBE01.GCT already has these settings.") :
                                           tr("You have changes that are not in RSBE01.GCT yet."));
  }
}

void MinusHaxPane::CompileAndPackage()
{
  // The file could have been changed by something else since it was last read.
  Reload();
  if (!m_compile_button->isEnabled())
    return;

  std::string gct;
  if (!File::ReadFileToString(MinusHax::GetGCTPath(), gct))
    return;

  const MinusHax::CompileResult compiled = MinusHax::Compile(gct, *m_random_select);
  if (compiled.error)
  {
    QString reason;
    switch (*compiled.error)
    {
    case MinusHax::CompileError::InvalidGCT:
      reason = tr("RSBE01.GCT is damaged or uses codes that this tab doesn't support.");
      break;
    case MinusHax::CompileError::ConflictingCode:
      reason = tr("RSBE01.GCT has a different code in the place of one of these.");
      break;
    case MinusHax::CompileError::TooLarge:
      reason = tr("The new RSBE01.GCT would be too large for the game to load.");
      break;
    }
    ModalMessageBox::critical(this, tr("Minus Hax"),
                              tr("Compiling failed. Nothing was changed.") +
                                  QStringLiteral("\n\n") + reason);
    return;
  }

  ParallelProgressDialog progress_dialog(tr("Packaging RSBE01.GCT..."), QString{}, 0, 0, this);
  progress_dialog.GetRaw()->setWindowModality(Qt::WindowModal);
  progress_dialog.GetRaw()->setWindowTitle(tr("Progress"));
  auto future = std::async(std::launch::async, [&] {
    const MinusHax::PackageResult result = MinusHax::Package(compiled.gct, *m_random_select);
    progress_dialog.Reset();
    return result;
  });
  progress_dialog.GetRaw()->exec();

  const MinusHax::PackageResult package_result = future.get();
  UpdateCompileSection();

  switch (package_result)
  {
  case MinusHax::PackageResult::Success:
    ModalMessageBox::information(
        this, tr("Minus Hax"),
        tr("The new RSBE01.GCT is on the virtual SD card. Start the game to use it.\n\nThe "
           "previous version was saved in %1.")
            .arg(NativePath(File::GetUserPath(D_BACKUP_IDX) + "MinusHax")));
    break;
  case MinusHax::PackageResult::SDImageMissing:
    ModalMessageBox::critical(this, tr("Minus Hax"),
                              tr("There is no virtual SD card at %1.\n\nCreate it with Pack SD "
                                 "Card Now in the Wii settings, then try again.")
                                  .arg(NativePath(File::GetUserPath(F_WIISDCARDIMAGE_IDX))));
    break;
  case MinusHax::PackageResult::SDImageWriteFailed:
    ModalMessageBox::critical(
        this, tr("Minus Hax"),
        tr("Could not write the new RSBE01.GCT to the virtual SD card at %1.\n\nMake sure that no "
           "other program is using it. If this keeps happening, use Pack SD Card Now in the Wii "
           "settings, then try again.")
            .arg(NativePath(File::GetUserPath(F_WIISDCARDIMAGE_IDX))));
    break;
  case MinusHax::PackageResult::FolderWriteFailed:
    ModalMessageBox::critical(
        this, tr("Minus Hax"),
        tr("Could not back up or replace %1.").arg(NativePath(MinusHax::GetGCTPath())));
    break;
  }
}
