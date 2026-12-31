// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "DolphinQt/MinusReplayMoments.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <utility>

#include <QAbstractItemView>
#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QHelpEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QToolTip>
#include <QVBoxLayout>

#include "Core/Core.h"
#include "Core/System.h"

#include "DolphinQt/QtUtils/NonDefaultQPushButton.h"

using MinusReplay::Moment;
using MinusReplay::MomentKind;
using MinusReplay::Side;

namespace
{
constexpr int FRAMES_PER_SECOND = 60;
constexpr int RANK_ROLE = Qt::UserRole;

constexpr int MARKER_RADIUS = 9;
constexpr int MARKER_STRIP = 2 * MARKER_RADIUS + 6;
constexpr int LANE_HEIGHT = 38;
constexpr int LANE_GAP = 6;

enum Column : int
{
  COLUMN_RANK,
  COLUMN_TIME,
  COLUMN_KIND,
  COLUMN_TEXT,
  COLUMN_STARS,
  COLUMN_COUNT,
};

QString FormatTime(u32 frame)
{
  const u32 seconds = frame / FRAMES_PER_SECOND;
  return QStringLiteral("%1:%2").arg(seconds / 60).arg(seconds % 60, 2, 10, QLatin1Char{'0'});
}

QString FormatDamage(float damage)
{
  return QStringLiteral("%1%").arg(static_cast<int>(damage));
}

QString GetStars(const Moment& moment)
{
  const int stars = moment.GetStars();
  return QString(stars, QChar{0x2605}) + QString(5 - stars, QChar{0x2606});
}

QString GetKindName(const Moment& moment)
{
  switch (moment.kind)
  {
  case MomentKind::KO:
    return moment.is_last_stock ? MinusReplayMoments::tr("Final KO") : MinusReplayMoments::tr("KO");
  case MomentKind::Combo:
    return MinusReplayMoments::tr("Combo");
  case MomentKind::Comeback:
    return MinusReplayMoments::tr("Comeback");
  case MomentKind::Clutch:
    return MinusReplayMoments::tr("Clutch KO");
  case MomentKind::CloseCall:
    return MinusReplayMoments::tr("Close call");
  case MomentKind::DoubleKO:
    return MinusReplayMoments::tr("Double KO");
  case MomentKind::SelfDestruct:
    return MinusReplayMoments::tr("Self-destruct");
  }
  return {};
}

// Off which side of the stage a KO was. Starts with a space, because it can be empty.
QString GetSideText(Side side)
{
  switch (side)
  {
  case Side::Left:
    return MinusReplayMoments::tr(" off the left side");
  case Side::Right:
    return MinusReplayMoments::tr(" off the right side");
  case Side::Top:
    return MinusReplayMoments::tr(" off the top");
  case Side::Bottom:
    return MinusReplayMoments::tr(" off the bottom");
  case Side::Unknown:
    break;
  }
  return {};
}

QString GetDescription(const Moment& moment, const std::map<u8, QString>& names)
{
  const auto get_name = [&names](u8 player) {
    const auto it = names.find(player);
    return it != names.end() ? it->second : QStringLiteral("P%1").arg(player + 1);
  };
  const QString name = get_name(moment.player);
  const QString other = moment.other_player ? get_name(*moment.other_player) : QString{};
  const QString damage = FormatDamage(moment.damage);
  const QString side = GetSideText(moment.side);

  switch (moment.kind)
  {
  case MomentKind::Combo:
  {
    const QString hits = MinusReplayMoments::tr("%1 hits").arg(moment.combo_hits);
    if (other.isEmpty())
    {
      return MinusReplayMoments::tr("%1 takes %2 in %3")
          .arg(name, FormatDamage(moment.combo_damage), hits);
    }
    return MinusReplayMoments::tr("%1 deals %2 to %3 in %4")
        .arg(other, FormatDamage(moment.combo_damage), name, hits);
  }
  case MomentKind::CloseCall:
    return moment.side == Side::Bottom ?
               MinusReplayMoments::tr("%1 makes it back from far below, at %2").arg(name, damage) :
               MinusReplayMoments::tr("%1 makes it back from far away, at %2").arg(name, damage);
  case MomentKind::DoubleKO:
    return MinusReplayMoments::tr("%1 and %2 are KO'd together").arg(name, other);
  case MomentKind::SelfDestruct:
    return MinusReplayMoments::tr("%1 falls%2 without being hit").arg(name, side);
  case MomentKind::KO:
  case MomentKind::Comeback:
  case MomentKind::Clutch:
    break;
  }

  QString text;
  if (other.isEmpty())
    text = MinusReplayMoments::tr("%1 is KO'd%2 at %3").arg(name, side, damage);
  else if (moment.kind == MomentKind::Clutch)
  {
    text = MinusReplayMoments::tr("%1, at %2, KOs %3%4 at %5")
               .arg(other, FormatDamage(moment.other_damage), name, side, damage);
  }
  else
    text = MinusReplayMoments::tr("%1 KOs %2%3 at %4").arg(other, name, side, damage);
  if (moment.combo_hits >= 2 && moment.combo_damage >= 25)
  {
    text += MinusReplayMoments::tr(", after a combo of %1").arg(FormatDamage(moment.combo_damage));
  }
  if (moment.kind == MomentKind::Comeback)
    text += MinusReplayMoments::tr(", and wins from far behind");
  return text;
}

bool IsKO(const Moment& moment)
{
  return moment.kind != MomentKind::Combo && moment.kind != MomentKind::CloseCall;
}

bool IsAbout(const Moment& moment, u8 player)
{
  return moment.player == player || moment.other_player == player;
}

// The colors that Brawl gives to the four players.
QColor GetPlayerColor(u8 player, bool is_dark)
{
  constexpr std::array<QRgb, 4> light{0xFFEC4647, 0xFF257DE0, 0xFFF2A600, 0xFF008A17};
  constexpr std::array<QRgb, 4> dark{0xFFEB6263, 0xFF338CED, 0xFFD28E05, 0xFF00861A};
  if (player >= light.size())
    return QColor{0x80, 0x80, 0x80};
  return QColor::fromRgb(is_dark ? dark[player] : light[player]);
}
}  // namespace

QString GetMinusPlayerName(const MinusReplay::PlayerInfo& player)
{
  return QStringLiteral("P%1 %2")
      .arg(player.index + 1)
      .arg(QString::fromStdString(
          player.tag.empty() ? MinusReplay::GetCharacterName(player.character) : player.tag));
}

MinusReplayTimeline::MinusReplayTimeline(QWidget* parent) : QWidget(parent)
{
  setMouseTracking(true);
  setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void MinusReplayTimeline::SetReplay(const MinusReplay::Replay* replay)
{
  m_lanes.clear();
  m_moments.clear();
  m_frame_count = 0;
  m_max_damage = 150;
  m_selected_rank = 0;
  m_hovered_frame.reset();
  m_playhead.reset();
  if (replay)
  {
    m_frame_count = static_cast<u32>(replay->frames.size());
    for (const MinusReplay::PlayerInfo& player : replay->start.GetPlayers())
    {
      Lane& lane = m_lanes.emplace_back();
      lane.player = player.index;
      lane.name = GetMinusPlayerName(player);
      lane.damage.resize(m_frame_count);
      lane.stocks.resize(m_frame_count);
      for (u32 i = 0; i < m_frame_count; ++i)
      {
        const auto& fighters = replay->frames[i].after;
        const auto fighter = std::ranges::find_if(fighters, [&](const auto& state) {
          return state.player == player.index && !state.is_follower;
        });
        if (fighter == fighters.end())
        {
          // Someone who's out of the match isn't in the replay anymore.
          lane.stocks[i] = i != 0 ? lane.stocks[i - 1] : 0;
          continue;
        }
        lane.damage[i] = fighter->damage;
        lane.stocks[i] = fighter->stocks;
        lane.end = i + 1;
        m_max_damage = std::max(m_max_damage, fighter->damage);
      }
    }
  }
  updateGeometry();
  update();
}

void MinusReplayTimeline::SetMoments(std::vector<RankedMoment> moments,
                                     const std::vector<Moment>& all)
{
  m_moments = std::move(moments);
  // The best one on top.
  std::ranges::sort(m_moments, std::ranges::greater{}, &RankedMoment::rank);
  for (Lane& lane : m_lanes)
  {
    lane.kos.clear();
    for (const Moment& moment : all)
    {
      const bool is_double = moment.kind == MomentKind::DoubleKO;
      if (IsKO(moment) &&
          (moment.player == lane.player || (is_double && moment.other_player == lane.player)))
      {
        lane.kos.push_back(moment.frame);
      }
    }
  }
  update();
}

void MinusReplayTimeline::SetSelectedRank(int rank)
{
  m_selected_rank = rank;
  update();
}

void MinusReplayTimeline::SetPlayhead(std::optional<u32> frame)
{
  if (std::exchange(m_playhead, frame) != frame)
    update();
}

QSize MinusReplayTimeline::sizeHint() const
{
  const int lanes = std::max<int>(static_cast<int>(m_lanes.size()), 2);
  return {600, MARKER_STRIP + lanes * (LANE_HEIGHT + LANE_GAP) + fontMetrics().height() + 4};
}

QSize MinusReplayTimeline::minimumSizeHint() const
{
  return {300, sizeHint().height()};
}

QRect MinusReplayTimeline::GetPlotRect() const
{
  int label_width = 0;
  for (const Lane& lane : m_lanes)
    label_width = std::max(label_width, fontMetrics().horizontalAdvance(lane.name));
  const int left = std::min(label_width, width() / 4) + 20;
  const int height = static_cast<int>(m_lanes.size()) * (LANE_HEIGHT + LANE_GAP);
  // Leave room for a marker at the very end.
  return {left, MARKER_STRIP, std::max(1, width() - left - MARKER_RADIUS - 2), height};
}

int MinusReplayTimeline::GetX(u32 frame) const
{
  const QRect plot = GetPlotRect();
  if (m_frame_count < 2)
    return plot.left();
  return plot.left() +
         static_cast<int>(static_cast<u64>(plot.width() - 1) * frame / (m_frame_count - 1));
}

QPoint MinusReplayTimeline::GetMarkerCenter(const RankedMoment& moment) const
{
  return {GetX(moment.moment.frame), MARKER_RADIUS + 1};
}

std::vector<bool> MinusReplayTimeline::GetMarkersWithNumber() const
{
  std::vector<bool> result(m_moments.size());
  std::vector<int> taken;
  const auto add = [&](size_t i) {
    const int x = GetMarkerCenter(m_moments[i]).x();
    const auto is_near = [x](int other) { return std::abs(x - other) < 2 * MARKER_RADIUS; };
    if (std::ranges::any_of(taken, is_near))
      return;
    taken.push_back(x);
    result[i] = true;
  };
  // The selected one comes first, and then the best ones, which are at the end.
  for (size_t i = 0; i < m_moments.size(); ++i)
  {
    if (m_moments[i].rank == m_selected_rank)
      add(i);
  }
  for (size_t i = m_moments.size(); i-- > 0;)
  {
    if (!result[i])
      add(i);
  }
  return result;
}

const RankedMoment* MinusReplayTimeline::GetMomentAt(const QPoint& position) const
{
  // Bigger than the marker itself, so that it's easy to hit. The closest one wins.
  const RankedMoment* result = nullptr;
  int best_distance = MARKER_RADIUS + 4;
  for (const RankedMoment& moment : m_moments)
  {
    const QPoint offset = position - GetMarkerCenter(moment);
    const int distance = std::max(std::abs(offset.x()), std::abs(offset.y()));
    if (distance <= best_distance)
    {
      best_distance = distance;
      result = &moment;
    }
  }
  return result;
}

std::optional<u32> MinusReplayTimeline::GetFrameAt(const QPoint& position) const
{
  const QRect plot = GetPlotRect();
  if (m_frame_count < 2 || !plot.contains(position))
    return std::nullopt;
  return static_cast<u32>(static_cast<u64>(position.x() - plot.left()) * (m_frame_count - 1) /
                          std::max(1, plot.width() - 1));
}

void MinusReplayTimeline::paintEvent(QPaintEvent*)
{
  QPainter painter{this};
  painter.setRenderHint(QPainter::Antialiasing);
  const QColor surface = palette().color(QPalette::Base);
  const QColor text_color = palette().color(QPalette::Text);
  const bool is_dark = surface.lightness() < 128;
  QColor faint = text_color;
  faint.setAlphaF(0.15f);
  QColor muted = text_color;
  muted.setAlphaF(0.65f);

  if (m_lanes.empty() || m_frame_count == 0)
    return;
  const QRect plot = GetPlotRect();

  // What the selected moment covers.
  for (const RankedMoment& moment : m_moments)
  {
    if (moment.rank != m_selected_rank)
      continue;
    const int left = GetX(moment.moment.first_frame);
    const int right = GetX(moment.moment.last_frame);
    QColor band = palette().color(QPalette::Highlight);
    band.setAlphaF(0.2f);
    painter.fillRect(QRect{left, plot.top(), std::max(2, right - left), plot.height() - LANE_GAP},
                     band);
  }

  for (size_t i = 0; i < m_lanes.size(); ++i)
  {
    const Lane& lane = m_lanes[i];
    const QColor color = GetPlayerColor(lane.player, is_dark);
    const int top = plot.top() + static_cast<int>(i) * (LANE_HEIGHT + LANE_GAP);
    const int bottom = top + LANE_HEIGHT;

    const QRect label{0, top, plot.left() - 8, LANE_HEIGHT};
    painter.fillRect(QRect{0, top + 6, 3, LANE_HEIGHT - 12}, color);
    painter.setPen(text_color);
    painter.drawText(label.adjusted(8, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter,
                     fontMetrics().elidedText(lane.name, Qt::ElideRight, label.width() - 8));

    painter.setPen(QPen{faint, 1});
    painter.drawLine(plot.left(), bottom, plot.right(), bottom);

    // The highest damage in each pixel, so that nothing gets lost in long matches.
    QPainterPath line;
    for (int x = 0; x < plot.width() && plot.left() + x <= GetX(lane.end); ++x)
    {
      const u64 count = m_frame_count;
      const u32 first = static_cast<u32>(count * x / plot.width());
      const u32 last = std::max(first + 1, static_cast<u32>(count * (x + 1) / plot.width()));
      const float damage = *std::max_element(lane.damage.begin() + first,
                                             lane.damage.begin() + std::min(last, m_frame_count));
      const QPointF point{static_cast<qreal>(plot.left() + x),
                          bottom - 1 - damage / m_max_damage * (LANE_HEIGHT - 4)};
      if (x == 0)
        line.moveTo(point);
      else
        line.lineTo(point);
    }
    if (line.isEmpty())
      continue;
    QPainterPath area = line;
    area.lineTo(line.currentPosition().x(), bottom);
    area.lineTo(plot.left(), bottom);
    area.closeSubpath();
    QColor fill = color;
    fill.setAlphaF(0.18f);
    painter.fillPath(area, fill);
    painter.setPen(QPen{color, 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin});
    painter.drawPath(line);

    // A cross where a stock was lost.
    for (const u32 ko : lane.kos)
    {
      const QPointF center(GetX(ko), bottom - 6);
      for (const QPen& pen : {QPen{surface, 5, Qt::SolidLine, Qt::RoundCap},
                              QPen{text_color, 2, Qt::SolidLine, Qt::RoundCap}})
      {
        painter.setPen(pen);
        painter.drawLine(center + QPointF(-3.5, -3.5), center + QPointF(3.5, 3.5));
        painter.drawLine(center + QPointF(-3.5, 3.5), center + QPointF(3.5, -3.5));
      }
    }
  }

  // The time, at round numbers that fit.
  const int label_width = fontMetrics().horizontalAdvance(QStringLiteral("00:00")) + 24;
  const u32 max_labels = std::max(1, plot.width() / label_width);
  u32 step = 600;
  for (const u32 candidate : {5, 10, 15, 30, 60, 120, 300})
  {
    if (m_frame_count / (candidate * FRAMES_PER_SECOND) <= max_labels)
    {
      step = candidate;
      break;
    }
  }
  painter.setPen(muted);
  for (u32 frame = 0; frame < m_frame_count; frame += step * FRAMES_PER_SECOND)
  {
    const QString time = FormatTime(frame);
    const int time_width = fontMetrics().horizontalAdvance(time);
    const int x = std::clamp(GetX(frame) - time_width / 2, plot.left(), width() - time_width);
    painter.drawText(QPoint{x, plot.bottom() + fontMetrics().ascent()}, time);
  }

  if (m_hovered_frame)
  {
    painter.setPen(QPen{muted, 1});
    const int x = GetX(*m_hovered_frame);
    painter.drawLine(x, plot.top(), x, plot.bottom() - LANE_GAP);
  }

  if (m_playhead)
  {
    const int x = GetX(std::min(*m_playhead, m_frame_count - 1));
    painter.fillRect(QRect{x - 2, plot.top(), 4, plot.height() - LANE_GAP}, surface);
    painter.fillRect(QRect{x - 1, plot.top(), 2, plot.height() - LANE_GAP}, text_color);
  }

  const auto draw_marker = [&](const RankedMoment& moment, bool has_number) {
    const bool is_selected = moment.rank == m_selected_rank;
    const QPoint center = GetMarkerCenter(moment);
    painter.setPen(QPen{faint, 1});
    painter.drawLine(center.x(), MARKER_STRIP - 4, center.x(), plot.bottom() - LANE_GAP);
    painter.setPen(QPen{surface, has_number ? 2.0 : 1.0});
    painter.setBrush(is_selected ? palette().color(QPalette::Highlight) :
                                   QColor{is_dark ? 0xD8D8D8U : 0x4A4A4AU});
    if (!has_number)
    {
      painter.drawEllipse(center, 4, 4);
      return;
    }
    painter.drawEllipse(center, MARKER_RADIUS, MARKER_RADIUS);
    painter.setPen(is_selected ? palette().color(QPalette::HighlightedText) :
                                 QColor{is_dark ? 0x191919U : 0xFFFFFFU});
    QFont font = this->font();
    font.setPixelSize(moment.rank < 100 ? 11 : 9);
    font.setBold(true);
    painter.setFont(font);
    painter.drawText(QRect{center.x() - MARKER_RADIUS, center.y() - MARKER_RADIUS,
                           2 * MARKER_RADIUS, 2 * MARKER_RADIUS},
                     Qt::AlignCenter, QString::number(moment.rank));
  };
  const std::vector<bool> with_number = GetMarkersWithNumber();
  for (const bool has_number : {false, true})
  {
    for (size_t i = 0; i < m_moments.size(); ++i)
    {
      if (with_number[i] == has_number)
        draw_marker(m_moments[i], has_number);
    }
  }
}

bool MinusReplayTimeline::event(QEvent* event)
{
  if (event->type() != QEvent::ToolTip)
    return QWidget::event(event);

  const auto* const help_event = static_cast<QHelpEvent*>(event);
  QString text;
  if (const RankedMoment* const moment = GetMomentAt(help_event->pos()))
  {
    text = QStringLiteral("%1  %2\n%3")
               .arg(FormatTime(moment->moment.frame), GetKindName(moment->moment), moment->text);
  }
  else if (const auto frame = GetFrameAt(help_event->pos()))
  {
    text = FormatTime(*frame);
    for (const Lane& lane : m_lanes)
    {
      text += QLatin1Char{'\n'} + tr("%1: %2, stocks: %3")
                                      .arg(lane.name, FormatDamage(lane.damage[*frame]))
                                      .arg(lane.stocks[*frame]);
    }
  }
  if (text.isEmpty())
    QToolTip::hideText();
  else
    QToolTip::showText(help_event->globalPos(), text, this);
  return true;
}

void MinusReplayTimeline::mousePressEvent(QMouseEvent* event)
{
  if (event->button() != Qt::LeftButton)
    return;
  if (const RankedMoment* const moment = GetMomentAt(event->pos()))
    emit MomentClicked(moment->rank);
}

void MinusReplayTimeline::mouseDoubleClickEvent(QMouseEvent* event)
{
  if (event->button() != Qt::LeftButton)
    return;
  if (const RankedMoment* const moment = GetMomentAt(event->pos()))
    emit MomentDoubleClicked(moment->rank);
}

void MinusReplayTimeline::mouseMoveEvent(QMouseEvent* event)
{
  setCursor(GetMomentAt(event->pos()) ? Qt::PointingHandCursor : Qt::ArrowCursor);
  m_hovered_frame = GetFrameAt(event->pos());
  update();
}

void MinusReplayTimeline::leaveEvent(QEvent*)
{
  m_hovered_frame.reset();
  update();
}

MinusReplayMoments::MinusReplayMoments(QWidget* parent) : QWidget(parent)
{
  m_title = new QLabel;
  m_title->setTextFormat(Qt::PlainText);

  m_player_filter = new QComboBox;
  m_player_filter->setSizeAdjustPolicy(QComboBox::AdjustToContents);
  m_kind_filter = new QComboBox;
  m_kind_filter->addItem(tr("All moments"));
  m_kind_filter->addItem(tr("KOs"));
  m_kind_filter->addItem(tr("Combos"));
  m_kind_filter->addItem(tr("Close calls"));
  m_funny_filter = new QCheckBox(tr("Self-destructs"));
  m_funny_filter->setChecked(true);
  m_order = new QComboBox;
  m_order->addItem(tr("Best first"));
  m_order->addItem(tr("In order"));

  m_filters = new QWidget;
  auto* const filter_layout = new QHBoxLayout{m_filters};
  filter_layout->setContentsMargins(0, 0, 0, 0);
  filter_layout->addWidget(m_title, 1);
  filter_layout->addWidget(m_player_filter);
  filter_layout->addWidget(m_kind_filter);
  filter_layout->addWidget(m_funny_filter);
  filter_layout->addWidget(m_order);

  m_timeline = new MinusReplayTimeline;

  m_table = new QTableWidget;
  m_table->setColumnCount(COLUMN_COUNT);
  m_table->setHorizontalHeaderLabels(
      {tr("#"), tr("Time"), tr("Kind"), tr("Moment"), tr("Excitement")});
  m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
  m_table->setSelectionMode(QAbstractItemView::SingleSelection);
  m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
  m_table->setAlternatingRowColors(true);
  m_table->setShowGrid(false);
  m_table->setWordWrap(false);
  m_table->verticalHeader()->hide();
  m_table->horizontalHeader()->setHighlightSections(false);
  m_table->horizontalHeader()->setSectionResizeMode(COLUMN_TEXT, QHeaderView::Stretch);

  m_watch_button = new NonDefaultQPushButton(tr("Watch Moment"));
  m_previous_button = new NonDefaultQPushButton(tr("Previous"));
  m_previous_button->setToolTip(tr("Watch the moment above this one in the list"));
  m_next_button = new NonDefaultQPushButton(tr("Next"));
  m_next_button->setToolTip(tr("Watch the moment below this one in the list"));
  m_loop = new QCheckBox(tr("Loop"));
  m_loop->setToolTip(tr("Play the moment again and again"));
  m_status = new QLabel;
  // Long texts get cut off instead of making the window wider.
  m_status->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  m_compact_button = new NonDefaultQPushButton(tr("Hide Lists"));
  m_compact_button->hide();

  auto* const button_layout = new QHBoxLayout;
  button_layout->addWidget(m_watch_button);
  button_layout->addWidget(m_previous_button);
  button_layout->addWidget(m_next_button);
  button_layout->addWidget(m_loop);
  button_layout->addWidget(m_status, 1);
  button_layout->addWidget(m_compact_button);

  auto* const layout = new QVBoxLayout{this};
  layout->setContentsMargins(0, 0, 0, 0);
  layout->addWidget(m_filters);
  layout->addWidget(m_timeline);
  layout->addWidget(m_table, 1);
  layout->addLayout(button_layout);

  connect(m_player_filter, &QComboBox::currentIndexChanged, this, &MinusReplayMoments::UpdateList);
  connect(m_kind_filter, &QComboBox::currentIndexChanged, this, &MinusReplayMoments::UpdateList);
  connect(m_funny_filter, &QCheckBox::toggled, this, &MinusReplayMoments::UpdateList);
  connect(m_order, &QComboBox::currentIndexChanged, this, &MinusReplayMoments::UpdateList);
  connect(m_table, &QTableWidget::itemSelectionChanged, this,
          &MinusReplayMoments::OnSelectionChanged);
  connect(m_timeline, &MinusReplayTimeline::MomentClicked, this, &MinusReplayMoments::SelectRank);
  connect(m_timeline, &MinusReplayTimeline::MomentDoubleClicked, this, [this](int rank) {
    SelectRank(rank);
    Watch();
  });
  connect(m_table, &QTableWidget::itemDoubleClicked, this, &MinusReplayMoments::Watch);
  connect(m_watch_button, &QPushButton::clicked, this, &MinusReplayMoments::Watch);
  connect(m_previous_button, &QPushButton::clicked, this, [this] { Step(-1); });
  connect(m_next_button, &QPushButton::clicked, this, [this] { Step(1); });
  connect(m_loop, &QCheckBox::toggled, this, [this](bool loop) {
    MinusReplay::SetLoop(loop);
    // It was too late to start over by itself.
    if (loop && m_has_ended)
      Watch();
  });
  connect(m_compact_button, &QPushButton::clicked, this,
          [this] { emit CompactChanged(!m_is_compact); });

  SetReplay({});
}

void MinusReplayMoments::SetReplay(const QString& path)
{
  m_moments.clear();
  std::optional<MinusReplay::Replay> replay;
  if (!path.isEmpty())
    replay = MinusReplay::ReadReplay(path.toStdString()).first;

  {
    const QSignalBlocker blocker{m_player_filter};
    m_player_filter->clear();
    m_player_filter->addItem(tr("All players"));
    std::map<u8, QString> names;
    if (replay)
    {
      for (const MinusReplay::PlayerInfo& player : replay->start.GetPlayers())
      {
        names.emplace(player.index, GetMinusPlayerName(player));
        m_player_filter->addItem(names[player.index], player.index);
      }
      for (const Moment& moment : MinusReplay::FindMoments(*replay))
        m_moments.push_back({moment, 0, GetDescription(moment, names)});
    }
  }

  std::ranges::stable_sort(m_moments, std::ranges::greater{},
                           [](const RankedMoment& moment) { return moment.moment.score; });
  for (size_t i = 0; i < m_moments.size(); ++i)
    m_moments[i].rank = static_cast<int>(i) + 1;

  m_timeline->SetReplay(replay ? &*replay : nullptr);
  setEnabled(replay.has_value());
  if (path.isEmpty())
    m_title->setText(tr("Moments"));
  else if (!replay)
    m_title->setText(tr("This replay can't be read."));
  UpdateList();
}

void MinusReplayMoments::UpdateList()
{
  const QVariant player = m_player_filter->currentData();
  const int kind = m_kind_filter->currentIndex();
  std::vector<RankedMoment> shown;
  std::vector<Moment> all;
  for (const RankedMoment& ranked : m_moments)
  {
    const Moment& moment = ranked.moment;
    all.push_back(moment);
    if (player.isValid() && !IsAbout(moment, static_cast<u8>(player.toUInt())))
      continue;
    if (moment.kind == MomentKind::SelfDestruct && !m_funny_filter->isChecked())
      continue;
    const bool is_shown = kind == 0 || (kind == 1 && IsKO(moment)) ||
                          (kind == 2 && moment.kind == MomentKind::Combo) ||
                          (kind == 3 && moment.kind == MomentKind::CloseCall);
    if (is_shown)
      shown.push_back(ranked);
  }
  if (m_order->currentIndex() == 1)
  {
    std::ranges::stable_sort(shown, {},
                             [](const RankedMoment& moment) { return moment.moment.frame; });
  }

  if (isEnabled())
  {
    m_title->setText(shown.size() == m_moments.size() ?
                         tr("Moments: %1").arg(m_moments.size()) :
                         tr("Moments: %1 of %2").arg(shown.size()).arg(m_moments.size()));
  }

  {
    const QSignalBlocker blocker{m_table};
    m_table->clearContents();
    m_table->setRowCount(static_cast<int>(shown.size()));
    for (int row = 0; row < static_cast<int>(shown.size()); ++row)
    {
      const RankedMoment& ranked = shown[row];
      auto* const rank_item = new QTableWidgetItem(QString::number(ranked.rank));
      rank_item->setData(RANK_ROLE, ranked.rank);
      rank_item->setTextAlignment(Qt::AlignCenter);
      auto* const text_item = new QTableWidgetItem(ranked.text);
      text_item->setToolTip(ranked.text);
      m_table->setItem(row, COLUMN_RANK, rank_item);
      m_table->setItem(row, COLUMN_TIME, new QTableWidgetItem(FormatTime(ranked.moment.frame)));
      m_table->setItem(row, COLUMN_KIND, new QTableWidgetItem(GetKindName(ranked.moment)));
      m_table->setItem(row, COLUMN_TEXT, text_item);
      m_table->setItem(row, COLUMN_STARS, new QTableWidgetItem(GetStars(ranked.moment)));
    }
    for (const int column : {COLUMN_RANK, COLUMN_TIME, COLUMN_KIND, COLUMN_STARS})
      m_table->resizeColumnToContents(column);
    m_table->clearSelection();
  }
  m_timeline->SetMoments(std::move(shown), all);
  if (m_table->rowCount() != 0)
    m_table->selectRow(0);
  OnSelectionChanged();
}

void MinusReplayMoments::OnSelectionChanged()
{
  const QList<QTableWidgetItem*> items = m_table->selectedItems();
  const int rank =
      items.empty() ? 0 : m_table->item(items.front()->row(), COLUMN_RANK)->data(RANK_ROLE).toInt();
  m_timeline->SetSelectedRank(rank);
  UpdateButtons();
}

void MinusReplayMoments::UpdateButtons()
{
  const int row = m_table->currentRow();
  const bool has_selection = !m_table->selectedItems().empty();
  m_watch_button->setEnabled(has_selection);
  m_previous_button->setEnabled(has_selection && row > 0);
  m_next_button->setEnabled(has_selection && row + 1 < m_table->rowCount());
}

void MinusReplayMoments::SetCompact(bool compact)
{
  m_is_compact = compact;
  m_filters->setVisible(!compact);
  m_table->setVisible(!compact);
  m_compact_button->setText(compact ? tr("Show Lists") : tr("Hide Lists"));
}

void MinusReplayMoments::SetCanBeCompact(bool can_be_compact)
{
  m_compact_button->setVisible(can_be_compact);
}

void MinusReplayMoments::SetCanLoop(bool can_loop)
{
  MinusReplay::SetLoop(can_loop && m_loop->isChecked());
}

void MinusReplayMoments::Watch()
{
  const QList<QTableWidgetItem*> items = m_table->selectedItems();
  if (items.empty())
    return;
  const int rank = m_table->item(items.front()->row(), COLUMN_RANK)->data(RANK_ROLE).toInt();
  const auto moment = std::ranges::find(m_moments, rank, &RankedMoment::rank);
  if (moment != m_moments.end())
    emit WatchMoment({moment->moment.first_frame, moment->moment.last_frame});
}

void MinusReplayMoments::Step(int step)
{
  const int row = m_table->currentRow() + step;
  if (row < 0 || row >= m_table->rowCount())
    return;
  m_table->selectRow(row);
  m_table->scrollToItem(m_table->item(row, COLUMN_RANK));
  Watch();
}

void MinusReplayMoments::SetStatus(const MinusReplay::PlaybackStatus* status)
{
  m_timeline->SetPlayhead(status ? status->frame : std::nullopt);
  // The game may also play on after the moment.
  const bool is_paused = Core::GetState(Core::System::GetInstance()) == Core::State::Paused;
  m_has_ended = status && status->has_ended && status->range.last_frame && is_paused;
  QString text;
  if (status && status->is_seeking && status->frame)
  {
    text = tr("Going to %1, now at %2")
               .arg(FormatTime(status->range.first_frame), FormatTime(*status->frame));
  }
  else if (status && status->is_seeking)
  {
    text = tr("Starting the match...");
  }
  else if (status && status->is_match_over)
  {
    text = tr("The match is over");
  }
  else if (m_has_ended && !m_loop->isChecked())
  {
    text = tr("Paused at the end of the moment");
  }
  else if (status && !status->range.last_frame)
  {
    text = tr("Playing the whole match");
  }
  else if (const QList<QTableWidgetItem*> items = m_table->selectedItems();
           m_is_compact && !items.empty())
  {
    // The list isn't there to say what this is.
    const int row = items.front()->row();
    text =
        QStringLiteral("%1. %2  %3")
            .arg(m_table->item(row, COLUMN_RANK)->text(), m_table->item(row, COLUMN_TIME)->text(),
                 m_table->item(row, COLUMN_TEXT)->text());
  }
  if (m_status->text() != text)
    m_status->setText(text);
}

void MinusReplayMoments::SelectRank(int rank)
{
  for (int row = 0; row < m_table->rowCount(); ++row)
  {
    if (m_table->item(row, COLUMN_RANK)->data(RANK_ROLE).toInt() == rank)
    {
      m_table->selectRow(row);
      m_table->scrollToItem(m_table->item(row, COLUMN_RANK));
      return;
    }
  }
}
