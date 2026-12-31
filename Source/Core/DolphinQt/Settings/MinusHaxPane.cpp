// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "DolphinQt/Settings/MinusHaxPane.h"

#include <future>
#include <optional>
#include <string>
#include <utility>

#include <QDir>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QTabWidget>
#include <QVBoxLayout>

#include "Common/FileUtil.h"

#include "Core/Core.h"
#include "Core/MinusReplay/ReplayManager.h"
#include "Core/System.h"

#include "DolphinQt/Config/ConfigControls/ConfigBool.h"
#include "DolphinQt/QtUtils/ModalMessageBox.h"
#include "DolphinQt/QtUtils/NonDefaultQPushButton.h"
#include "DolphinQt/QtUtils/ParallelProgressDialog.h"
#include "DolphinQt/QtUtils/WrapInScrollArea.h"
#include "DolphinQt/Settings.h"
#include "DolphinQt/Settings/MinusHaxSections.h"

#include "UICommon/MinusMatchSettings.h"

namespace
{
constexpr char RANDOM_SELECT_FILE[] = "RandomSelect.asm";
constexpr char STAGE_SELECT_FILE[] = "StageSelect.asm";
constexpr char MATCH_SETTINGS_FILE[] = "MatchSettings.asm";
constexpr char SAVE_UNLOCKS_FILE[] = "SaveUnlocks.asm";

QString NativePath(const std::string& path)
{
  return QDir::toNativeSeparators(QString::fromStdString(path));
}
}  // namespace

MinusHaxPane::MinusHaxPane(QWidget* parent) : QWidget(parent)
{
  auto* const main_layout = new QVBoxLayout{this};
  CreateSections(main_layout);
  CreateReplaySection(main_layout);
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

void MinusHaxPane::CreateSections(QVBoxLayout* main_layout)
{
  m_characters = new RandomPoolSection(
      RANDOM_SELECT_FILE, MinusHax::RANDOM_CHARACTER_PREFIX,
      {tr("Random only picks the characters that are checked. Unchecked characters stay on the "
          "roster and can still be picked by hand."),
       tr("%1 of %2 characters in the random pool"),
       tr("With every character unchecked, Random picks from the full roster.")});
  m_stages = new RandomPoolSection(
      STAGE_SELECT_FILE, MinusHax::RANDOM_STAGE_PREFIX,
      {tr("Random only picks the stages that are checked. Unchecked stages stay on the stage "
          "select screen and can still be picked by hand. This replaces the game's own Random "
          "Stage Switch each time the game starts."),
       tr("%1 of %2 stages in the random pool"),
       tr("With every stage unchecked, Random picks from all of them.")});
  m_match_settings = new MatchSettingsSection(this);
  m_unlocks = new UnlocksSection(SAVE_UNLOCKS_FILE);

  // New sections go here.
  auto* const tabs = new QTabWidget;
  tabs->addTab(GetWrappedWidget(m_characters), tr("Random Characters"));
  tabs->addTab(GetWrappedWidget(m_stages), tr("Random Stages"));
  tabs->addTab(GetWrappedWidget(m_match_settings->GetRulesPage()), tr("Rules"));
  tabs->addTab(GetWrappedWidget(m_match_settings->GetItemsPage()), tr("Items"));
  tabs->addTab(GetWrappedWidget(m_unlocks), tr("Unlocks"));
  main_layout->addWidget(tabs, 1);

  connect(m_characters, &RandomPoolSection::Changed, this, &MinusHaxPane::UpdateCompileSection);
  connect(m_stages, &RandomPoolSection::Changed, this, &MinusHaxPane::UpdateCompileSection);
  connect(m_match_settings, &MatchSettingsSection::Changed, this,
          &MinusHaxPane::UpdateCompileSection);
  connect(m_unlocks, &UnlocksSection::Changed, this, &MinusHaxPane::UpdateCompileSection);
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
  MinusHax::InstallSourceFiles();
  m_characters->Reload();
  m_stages->Reload();
  m_match_settings->Reload();
  m_unlocks->Reload();
  UpdateCompileSection();
}

QString MinusHaxPane::GetProblem() const
{
  for (const QString& problem : {m_characters->GetProblem(), m_stages->GetProblem(),
                                 m_match_settings->GetProblem(), m_unlocks->GetProblem()})
  {
    if (!problem.isEmpty())
      return problem;
  }
  return {};
}

std::vector<MinusHax::CodeFile> MinusHaxPane::GetCodeFiles() const
{
  std::vector<MinusHax::CodeFile> code_files;
  if (m_characters->GetCodeFile())
    code_files.push_back(*m_characters->GetCodeFile());
  if (m_stages->GetCodeFile())
    code_files.push_back(*m_stages->GetCodeFile());
  if (m_match_settings->GetSettings())
    code_files.push_back(MinusHax::MakeMatchCodes(*m_match_settings->GetSettings()));
  if (m_unlocks->GetCodeFile())
    code_files.push_back(*m_unlocks->GetCodeFile());
  return code_files;
}

std::vector<MinusHax::SourceFile> MinusHaxPane::GetSourceFiles() const
{
  std::vector<MinusHax::SourceFile> source_files;
  if (m_characters->GetCodeFile())
    source_files.push_back({RANDOM_SELECT_FILE, m_characters->GetCodeFile()->GetText()});
  if (m_stages->GetCodeFile())
    source_files.push_back({STAGE_SELECT_FILE, m_stages->GetCodeFile()->GetText()});
  if (m_match_settings->GetSettings())
  {
    source_files.push_back({MATCH_SETTINGS_FILE,
                            MinusHax::MakeMatchCodes(*m_match_settings->GetSettings()).GetText()});
  }
  if (m_unlocks->GetCodeFile())
    source_files.push_back({SAVE_UNLOCKS_FILE, m_unlocks->GetCodeFile()->GetText()});
  return source_files;
}

MinusHax::CompileResult MinusHaxPane::Compile(const std::string& gct) const
{
  const auto fixes = MinusHax::LoadFixes();
  if (!fixes)
    return MinusHax::Compile(gct, GetCodeFiles());

  const MinusHax::CompileResult fixed = MinusHax::ApplyFixes(gct, *fixes);
  return fixed.error ? fixed : MinusHax::Compile(fixed.gct, GetCodeFiles());
}

void MinusHaxPane::UpdateCompileSection()
{
  const bool running = !Core::IsUninitialized(Core::System::GetInstance());
  const QString problem = GetProblem();
  m_compile_button->setEnabled(problem.isEmpty() && !running);
  m_unlocks->UpdateSaveFile();

  std::optional<std::string> gct;
  if (!problem.isEmpty())
  {
    m_compile_status->setText(problem);
  }
  else if (running)
  {
    m_compile_status->setText(tr("Stop the game to compile and package a new GCT."));
  }
  else if (gct = MinusHax::ReadGCT(); !gct)
  {
    m_compile_status->setText(tr("RSBE01.GCT was not found on the virtual SD card (%1) or in the SD "
                                 "sync folder. Check both paths in the Wii settings.")
                                  .arg(NativePath(File::GetUserPath(F_WIISDCARDIMAGE_IDX))));
    m_compile_button->setEnabled(false);
  }
  else
  {
    const MinusHax::CompileResult result = Compile(*gct);
    const bool up_to_date = !result.error && result.gct == *gct;
    m_compile_status->setText(up_to_date ? tr("RSBE01.GCT already has these settings.") :
                                           tr("You have changes that are not in RSBE01.GCT yet."));
  }
}

void MinusHaxPane::CompileAndPackage()
{
  // The files could have been changed by something else since they were last read.
  Reload();
  if (!m_compile_button->isEnabled())
    return;

  const auto gct = MinusHax::ReadGCT();
  if (!gct)
    return;

  const MinusHax::CompileResult compiled = Compile(*gct);
  if (compiled.error)
  {
    QString reason;
    switch (*compiled.error)
    {
    case MinusHax::CompileError::InvalidGCT:
      reason = tr("RSBE01.GCT is damaged or uses codes that this tab doesn't support.");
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
  auto future = std::async(std::launch::async, [&, source_files = GetSourceFiles()] {
    const MinusHax::PackageResult result = MinusHax::Package(compiled.gct, source_files);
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
        tr("Could not back up or replace RSBE01.GCT, or the source files of its codes in %1.")
            .arg(NativePath(MinusHax::GetSourcePath(""))));
    break;
  }
}
