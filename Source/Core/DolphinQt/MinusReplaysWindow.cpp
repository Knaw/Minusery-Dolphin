// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "DolphinQt/MinusReplaysWindow.h"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include <QAbstractItemView>
#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QHideEvent>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPushButton>
#include <QScreen>
#include <QSplitter>
#include <QStringList>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include "Common/FileSearch.h"
#include "Common/FileUtil.h"

#include "Core/Core.h"
#include "Core/MinusReplay/ReplayFile.h"
#include "Core/MinusReplay/ReplayManager.h"
#include "Core/System.h"

#include "DolphinQt/MinusReplayMoments.h"
#include "DolphinQt/QtUtils/NonDefaultQPushButton.h"
#include "DolphinQt/Resources.h"
#include "DolphinQt/Settings.h"

#include "VideoCommon/VideoBackendBase.h"

namespace
{
enum Column : int
{
  COLUMN_DATE,
  COLUMN_PLAYERS,
  COLUMN_STAGE,
  COLUMN_LENGTH,
  COLUMN_NOTES,
  COLUMN_FILE,
  COLUMN_COUNT,
};

constexpr int PATH_ROLE = Qt::UserRole;
constexpr int FRAMES_PER_SECOND = 60;

QDateTime GetDate(const MinusReplay::Summary& replay)
{
  const QDateTime date =
      QDateTime::fromString(QString::fromStdString(replay.metadata.start_at), Qt::ISODate);
  // There is no metadata if Dolphin was closed abruptly.
  if (!date.isValid())
    return QFileInfo(QString::fromStdString(replay.path)).lastModified();
  return date.toLocalTime();
}

QString GetPlayers(const MinusReplay::Summary& replay)
{
  QStringList players;
  for (const MinusReplay::PlayerInfo& player : replay.start.GetPlayers())
  {
    QString text = QString::fromStdString(MinusReplay::GetCharacterName(player.character));
    if (player.is_cpu)
      text = MinusReplaysWindow::tr("%1 (CPU)").arg(text);
    else if (!player.tag.empty())
      text = QStringLiteral("%1 (%2)").arg(text, QString::fromStdString(player.tag));
    players.push_back(text);
  }
  return players.join(MinusReplaysWindow::tr(" vs. "));
}

QString GetLength(const MinusReplay::Summary& replay)
{
  if (replay.metadata.last_frame < 0)
    return MinusReplaysWindow::tr("Unknown");
  const int seconds = (replay.metadata.last_frame + 1) / FRAMES_PER_SECOND;
  return QStringLiteral("%1:%2").arg(seconds / 60).arg(seconds % 60, 2, 10, QLatin1Char{'0'});
}
}  // namespace

MinusReplaysWindow::MinusReplaysWindow(QWidget* parent) : QDialog(parent)
{
  setWindowTitle(tr("Brawl Minus Replays"));
  setWindowIcon(Resources::GetAppIcon());
  setAttribute(Qt::WA_QuitOnClose, false);
  resize(940, 760);

  m_table = new QTableWidget;
  m_table->setColumnCount(COLUMN_COUNT);
  m_table->setHorizontalHeaderLabels(
      {tr("Date"), tr("Players"), tr("Stage"), tr("Length"), tr("Notes"), tr("File")});
  m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
  m_table->setSelectionMode(QAbstractItemView::SingleSelection);
  m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
  m_table->setAlternatingRowColors(true);
  m_table->setShowGrid(false);
  m_table->setWordWrap(false);
  m_table->verticalHeader()->hide();
  m_table->horizontalHeader()->setHighlightSections(false);
  m_table->horizontalHeader()->setSectionResizeMode(COLUMN_PLAYERS, QHeaderView::Stretch);

  m_filter = new QLineEdit;
  m_filter->setPlaceholderText(tr("Find by character, player or stage"));
  m_filter->setClearButtonEnabled(true);

  m_moments = new MinusReplayMoments;

  m_status = new QLabel;
  m_status->setWordWrap(true);

  m_play_button = new QPushButton(tr("Play Match"));
  m_play_button->setDefault(true);
  m_reload_button = new NonDefaultQPushButton(tr("Refresh"));
  auto* const folder_button = new NonDefaultQPushButton(tr("Open Folder"));

  m_buttons = new QWidget;
  auto* const button_layout = new QHBoxLayout{m_buttons};
  button_layout->setContentsMargins(0, 0, 0, 0);
  button_layout->addWidget(m_status, 1);
  button_layout->addWidget(folder_button);
  button_layout->addWidget(m_reload_button);
  button_layout->addWidget(m_play_button);

  auto* const layout = new QVBoxLayout{this};
  m_list = new QWidget;
  auto* const list_layout = new QVBoxLayout{m_list};
  list_layout->setContentsMargins(0, 0, 0, 0);
  list_layout->addWidget(m_filter);
  list_layout->addWidget(m_table);
  m_splitter = new QSplitter{Qt::Vertical};
  m_splitter->setChildrenCollapsible(false);
  m_splitter->addWidget(m_list);
  m_splitter->addWidget(m_moments);
  m_splitter->setStretchFactor(0, 2);
  m_splitter->setStretchFactor(1, 3);
  layout->addWidget(m_splitter, 1);
  layout->addWidget(m_buttons);

  connect(m_table, &QTableWidget::itemSelectionChanged, this,
          &MinusReplaysWindow::OnSelectionChanged);
  connect(m_filter, &QLineEdit::textChanged, this, &MinusReplaysWindow::UpdateFilter);
  connect(m_table, &QTableWidget::itemDoubleClicked, this, &MinusReplaysWindow::PlaySelected);
  connect(m_play_button, &QPushButton::clicked, this, &MinusReplaysWindow::PlaySelected);
  connect(m_reload_button, &QPushButton::clicked, this, &MinusReplaysWindow::Reload);
  connect(folder_button, &QPushButton::clicked, this, &MinusReplaysWindow::OpenFolder);
  connect(&Settings::Instance(), &Settings::EmulationStateChanged, this,
          &MinusReplaysWindow::PrepareGraphics);
  connect(m_moments, &MinusReplayMoments::WatchMoment, this,
          [this](const MinusReplay::PlaybackRange& range) {
            if (!m_moments_path.isEmpty())
              Play(m_moments_path, range);
          });

  connect(m_moments, &MinusReplayMoments::CompactChanged, this, &MinusReplaysWindow::SetCompact);

  m_status_timer = new QTimer(this);
  m_status_timer->setInterval(50);
  connect(m_status_timer, &QTimer::timeout, this, &MinusReplaysWindow::UpdateStatus);
}

void MinusReplaysWindow::showEvent(QShowEvent* event)
{
  QDialog::showEvent(event);
  m_status_timer->start();
  m_moments->SetCanLoop(true);
  Reload();
  PrepareGraphics();
}

void MinusReplaysWindow::hideEvent(QHideEvent* event)
{
  QDialog::hideEvent(event);
  m_status_timer->stop();
  // There would be no way to stop it. Being minimized is spontaneous.
  if (!event->spontaneous())
    m_moments->SetCanLoop(false);
  if (Core::IsUninitialized(Core::System::GetInstance()))
    g_video_backend->EndPrewarm();
}

void MinusReplaysWindow::PrepareGraphics()
{
  // Someone is choosing a replay, so load the graphics drivers in the meantime.
  if (isVisible() && Core::IsUninitialized(Core::System::GetInstance()))
    g_video_backend->StartPrewarm();
}

void MinusReplaysWindow::Reload()
{
  const QString selected_path = GetSelectedPath();

  std::vector<std::pair<QDateTime, MinusReplay::Summary>> replays;
  int unreadable_count = 0;
  for (const std::string& path : Common::DoFileSearch(MinusReplay::GetReplayDirectory(),
                                                      MinusReplay::FILE_EXTENSION, true))
  {
    if (auto replay = MinusReplay::ReadSummary(path))
      replays.emplace_back(GetDate(*replay), std::move(*replay));
    else
      ++unreadable_count;
  }
  // Newest first.
  std::ranges::stable_sort(replays, [](const auto& a, const auto& b) { return a.first > b.first; });

  // Show the moments once, for the replay that ends up selected.
  m_is_reloading = true;
  m_table->clearContents();
  m_table->setRowCount(static_cast<int>(replays.size()));
  int selected_row = 0;
  for (int row = 0; row < static_cast<int>(replays.size()); ++row)
  {
    const auto& [date, replay] = replays[row];
    const QString path = QString::fromStdString(replay.path);
    if (path == selected_path)
      selected_row = row;

    auto* const date_item =
        new QTableWidgetItem(QLocale().toString(date, QLocale::FormatType::ShortFormat));
    date_item->setData(PATH_ROLE, path);
    auto* const players_item = new QTableWidgetItem(GetPlayers(replay));
    players_item->setToolTip(players_item->text());
    m_table->setItem(row, COLUMN_DATE, date_item);
    m_table->setItem(row, COLUMN_PLAYERS, players_item);
    m_table->setItem(row, COLUMN_STAGE,
                     new QTableWidgetItem(QString::fromStdString(GetStageName(replay.start))));
    m_table->setItem(row, COLUMN_LENGTH, new QTableWidgetItem(GetLength(replay)));
    auto* const notes_item = new QTableWidgetItem;
    if (replay.metadata.used_debug_mode)
    {
      notes_item->setText(tr("Debug mode"));
      notes_item->setToolTip(tr("Debug mode was on during this match. The replay leaves out the "
                                "time the match was paused with it."));
    }
    m_table->setItem(row, COLUMN_NOTES, notes_item);
    m_table->setItem(row, COLUMN_FILE, new QTableWidgetItem(QFileInfo(path).fileName()));
  }
  for (const int column : {COLUMN_DATE, COLUMN_STAGE, COLUMN_LENGTH, COLUMN_NOTES, COLUMN_FILE})
    m_table->resizeColumnToContents(column);

  if (!replays.empty())
    m_table->selectRow(selected_row);

  if (replays.empty())
  {
    m_status->setText(Config::Get(MinusReplay::RECORD_REPLAYS) ?
                          tr("No replays yet. Your next match will be recorded.") :
                          tr("No replays yet. Recording is turned off in the Minus Hax settings."));
  }
  else
  {
    m_status->setText(tr("Replays: %1.").arg(replays.size()));
  }
  if (unreadable_count != 0)
  {
    m_status->setText(m_status->text() + QLatin1Char{' '} +
                      tr("Files that could not be read: %1").arg(unreadable_count));
  }
  m_is_reloading = false;
  // This also shows the moments.
  UpdateFilter();
}

void MinusReplaysWindow::UpdateFilter()
{
  const QStringList words = m_filter->text().split(QLatin1Char{' '}, Qt::SkipEmptyParts);
  int first_row = -1;
  for (int row = 0; row < m_table->rowCount(); ++row)
  {
    const QString text = m_table->item(row, COLUMN_PLAYERS)->text() + QLatin1Char{' '} +
                         m_table->item(row, COLUMN_STAGE)->text();
    const bool is_shown = std::ranges::all_of(
        words, [&text](const QString& word) { return text.contains(word, Qt::CaseInsensitive); });
    m_table->setRowHidden(row, !is_shown);
    if (is_shown && first_row == -1)
      first_row = row;
  }

  const int current_row = m_table->currentRow();
  if (first_row == -1)
    m_table->clearSelection();
  else if (current_row == -1 || m_table->isRowHidden(current_row) || GetSelectedPath().isEmpty())
    m_table->selectRow(first_row);
  OnSelectionChanged();
}

void MinusReplaysWindow::OnSelectionChanged()
{
  if (m_is_reloading)
    return;
  const QString path = GetSelectedPath();
  m_play_button->setEnabled(!path.isEmpty());
  if (path != m_moments_path || path.isEmpty())
  {
    m_moments_path = path;
    m_moments->SetReplay(path);
  }
}

QString MinusReplaysWindow::GetSelectedPath() const
{
  const QList<QTableWidgetItem*> items = m_table->selectedItems();
  if (items.empty())
    return {};
  return m_table->item(items.front()->row(), COLUMN_DATE)->data(PATH_ROLE).toString();
}

void MinusReplaysWindow::PlaySelected()
{
  const QString path = GetSelectedPath();
  if (!path.isEmpty())
    Play(path, {});
}

void MinusReplaysWindow::Play(const QString& path, const MinusReplay::PlaybackRange& range)
{
  // Make room for the game again if someone opened the lists to choose this.
  if (m_is_attached)
    SetCompact(true);
  emit PlayReplay(path, range);
}

void MinusReplaysWindow::SetCompact(bool compact)
{
  if (m_is_compact == compact)
    return;
  m_is_compact = compact;
  const QRect old_geometry = geometry();
  const int title_height = old_geometry.top() - frameGeometry().top();
  m_list->setVisible(!compact);
  m_buttons->setVisible(!compact);
  m_moments->SetCompact(compact);
  // Find out right away how much space the rest needs.
  m_moments->layout()->activate();
  QCoreApplication::sendPostedEvents(m_splitter, QEvent::LayoutRequest);
  layout()->activate();

  // Keep the bottom where it is, because this is usually at the bottom of the screen.
  const int new_height = compact ? minimumSizeHint().height() : m_full_geometry.height();
  const int top = std::max(screen()->availableGeometry().top() + title_height,
                           old_geometry.bottom() + 1 - new_height);
  setGeometry(old_geometry.x(), top, old_geometry.width(), new_height);
}

void MinusReplaysWindow::AttachToGame(QWidget* game_window, bool can_move_game)
{
  if (!isVisible() || m_is_attached)
    return;
  m_is_attached = true;
  m_full_geometry = geometry();
  m_moments->SetCanBeCompact(true);
  SetCompact(true);

  const QRect available = game_window->screen()->availableGeometry();
  const int height = frameGeometry().height();
  const auto is_resizable = [](const QWidget* window) {
    return !window->isFullScreen() && !window->isMaximized();
  };
  QRect game = game_window->frameGeometry();
  if (can_move_game && is_resizable(game_window) &&
      game.bottom() + 1 + height > available.bottom() + 1)
  {
    // Make the game smaller, but keep its shape. Then move it up as far as needed.
    const int max_height = available.height() - height;
    const int border = game.height() - game_window->height();
    if (game.height() > max_height && max_height > 300)
    {
      const int new_height = max_height - border;
      game_window->resize(game_window->width() * new_height / game_window->height(), new_height);
      game = game_window->frameGeometry();
    }
    if (game.height() <= max_height)
    {
      game_window->move(game.x(), available.bottom() + 1 - height - game.height());
      game = game_window->frameGeometry();
    }
  }
  const int x =
      std::clamp(game.center().x() - frameGeometry().width() / 2, available.left(),
                 std::max(available.left(), available.right() + 1 - frameGeometry().width()));
  move(x, std::min(game.bottom() + 1, available.bottom() + 1 - height));
  raise();
}

void MinusReplaysWindow::DetachFromGame()
{
  if (!std::exchange(m_is_attached, false))
    return;
  SetCompact(false);
  m_moments->SetCanBeCompact(false);
  setGeometry(m_full_geometry);
}

void MinusReplaysWindow::UpdateStatus()
{
  const MinusReplay::PlaybackStatus status = MinusReplay::GetPlaybackStatus();
  const bool is_shown = !status.path.empty() && status.path == m_moments_path.toStdString();
  m_moments->SetStatus(is_shown ? &status : nullptr);
}

void MinusReplaysWindow::OpenFolder()
{
  const std::string directory = MinusReplay::GetReplayDirectory();
  File::CreateFullPath(directory);
  QDesktopServices::openUrl(
      QUrl::fromLocalFile(QDir(QString::fromStdString(directory)).absolutePath()));
}
