/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
   Public License. The full license is in the file LICENSE, distributed with
   this software. */
#include <algorithm>
#include <cmath>
#include <functional>

#include <QHBoxLayout>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QVBoxLayout>

#include "meta/logger.hpp"

#include "meta_qt/container_group_widget.hpp"
#include "meta_qt/container_widget.hpp"
#include "meta_qt/ui/glide.hpp"
#include "meta_qt/ui/state_fade.hpp"
#include "meta_qt/ui/theme.hpp"
#include "meta_qt/widgets/page_crossfade.hpp"

namespace meta::qt
{

namespace
{

/** @brief The group switch drawn in a design's own colours.
 *
 * A rounded track with one equal segment per container and a highlight that
 * is thrown to the chosen one, a little past and back. Under the pointer a
 * fainter highlight glides from segment to segment. Replaces QTabWidget's tabs
 * for designs with their own chrome: native tabs sit on the panel like a
 * foreign widget (square, with a pane frame around the cards), while this reads
 * as part of the panel.
 */
class SegmentedTabs final : public QWidget
{
public:
  SegmentedTabs(const Theme &theme, QWidget *parent)
      : QWidget(parent), theme(theme)
  {
    this->setAttribute(Qt::WA_Hover);
    this->setMouseTracking(true);
    this->setCursor(Qt::PointingHandCursor);
    this->setFocusPolicy(Qt::TabFocus);
    this->setFixedHeight(theme.metrics.group_switch_height);
    this->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    const Metrics &m = theme.metrics;
    this->slide = new Glide(m.group_switch_ms, this);
    this->slide->set_curve(spring_curve());
    QObject::connect(this->slide,
                     &Glide::tick,
                     this,
                     [this](qreal v)
                     {
                       this->position = v;
                       this->update();
                     });

    this->hover_at = new Glide(m.highlight_move_ms, this);
    this->hover_at->set_curve(enter_curve());
    QObject::connect(this->hover_at,
                     &Glide::tick,
                     this,
                     [this](qreal) { this->update(); });

    this->hover = new StateFade(*this, m.hover_in_ms, m.hover_out_ms);
  }

  void    add(const QString &label) { this->labels.push_back(label); }
  int     count() const { return int(this->labels.size()); }
  QString text(int i) const { return this->labels.at(i); }

  void set_current(int index, bool animate)
  {
    if (index < 0 || index >= this->count()) return;
    this->current = index;
    if (!animate || !this->isVisible())
      this->slide->jump(qreal(index));
    else
      this->slide->to(qreal(index));
  }

  std::function<void(int)> on_selected;

protected:
  void paintEvent(QPaintEvent *) override
  {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);

    const Metrics &m = this->theme.metrics;
    const QRectF   track = QRectF(this->rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    const qreal    r = m.group_switch_radius;

    p.setPen(QPen(this->theme.rail_well_border, 1));
    p.setBrush(this->theme.rail_well);
    p.drawRoundedRect(track, r, r);

    if (this->labels.empty()) return;

    const qreal  inset = m.group_switch_inset;
    const qreal  w = this->segment_width();
    const QRectF first = this->segment(0, w, inset);

    // hover, then the highlight
    const qreal lit = this->hover->value();
    if (lit > 0.0)
    {
      QColor plate = this->theme.section_surface;
      plate.setAlphaF(float(this->theme.group_switch_hover_alpha * lit));
      p.setPen(Qt::NoPen);
      p.setBrush(plate);
      p.drawRoundedRect(first.translated(this->hover_at->current() * w, 0.0),
                        r - inset,
                        r - inset);
    }

    {
      // The spring may carry it past the last segment, as far as the inset.
      const qreal  slack = inset / w;
      const qreal  at = std::clamp(this->position,
                                  -slack,
                                  qreal(this->count() - 1) + slack);
      const QRectF knob = first.translated(at * w, 0.0);
      p.setPen(QPen(this->theme.field_border, 1));
      p.setBrush(this->theme.section_surface);
      p.drawRoundedRect(knob.adjusted(0.5, 0.5, -0.5, -0.5),
                        r - inset,
                        r - inset);
    }

    p.setFont(ui_font(12, true));
    for (int i = 0; i < this->count(); ++i)
    {
      const QRectF cell = this->segment(i, w, inset);
      // ink follows both highlights as they pass, rather than switching at
      // once
      const auto closeness = [i](qreal at)
      { return std::clamp(1.0 - std::abs(at - i), 0.0, 1.0); };
      const qreal on = std::max(closeness(this->position),
                                lit * closeness(this->hover_at->current()));
      p.setPen(blend(this->theme.ink_dim, this->theme.ink_primary, on));
      const QString text = p.fontMetrics().elidedText(this->labels[i],
                                                      Qt::ElideRight,
                                                      int(cell.width() - 10));
      p.drawText(cell, Qt::AlignCenter, text);
    }
  }

  void mouseMoveEvent(QMouseEvent *event) override
  {
    this->set_hovered(this->index_at(event->position()));
  }

  void leaveEvent(QEvent *event) override
  {
    this->set_hovered(-1);
    QWidget::leaveEvent(event);
  }

  void mousePressEvent(QMouseEvent *event) override
  {
    const int index = this->index_at(event->position());
    if (event->button() != Qt::LeftButton || index < 0 ||
        index == this->current)
      return;
    this->set_current(index, true);
    this->set_hovered(index);
    if (this->on_selected) this->on_selected(index);
  }

  /// Left and Right take the neighboring page; held at either end.
  void keyPressEvent(QKeyEvent *event) override
  {
    const int key = event->key();
    if ((key != Qt::Key_Left && key != Qt::Key_Right) || this->labels.empty())
    {
      QWidget::keyPressEvent(event);
      return;
    }

    const int next = std::clamp(this->current + (key == Qt::Key_Right ? 1 : -1),
                                0,
                                this->count() - 1);
    if (next != this->current)
    {
      this->set_current(next, true);
      if (this->on_selected) this->on_selected(next);
    }
    event->accept();
  }

private:
  /// The chosen segment needs no hover; elsewhere the hover glides between
  /// segments, or appears in place when it comes from outside.
  void set_hovered(int index)
  {
    if (index == this->hovered) return;
    const int previous = this->hovered;
    this->hovered = index;

    if (index < 0 || index == this->current)
    {
      this->hover->set(false);
      return;
    }
    if (previous < 0 || previous == this->current ||
        this->hover->value() <= 0.0)
      this->hover_at->jump(qreal(index));
    else
      this->hover_at->to(qreal(index));
    this->hover->set(true);
  }

  qreal segment_width() const
  {
    const qreal inset = this->theme.metrics.group_switch_inset;
    return (this->width() - 1.0 - 2 * inset) / this->count();
  }

  QRectF segment(int i, qreal w, qreal inset) const
  {
    return QRectF(inset + i * w, inset, w, this->height() - 2 * inset);
  }

  int index_at(const QPointF &pos) const
  {
    if (this->labels.empty()) return -1;
    const qreal inset = this->theme.metrics.group_switch_inset;
    const int   i = int(std::floor((pos.x() - inset) / this->segment_width()));
    return (i >= 0 && i < this->count()) ? i : -1;
  }

  const Theme         &theme;
  std::vector<QString> labels;
  int                  current = 0;
  int                  hovered = -1;
  qreal                position = 0.0;
  Glide               *slide = nullptr;
  Glide               *hover_at = nullptr; ///< segment under the hover
  StateFade           *hover = nullptr;
};

} // namespace

ContainerGroupWidget::ContainerGroupWidget(meta::ContainerGroup  &group,
                                           ContainerRenderOptions options,
                                           QWidget               *parent)
    : MetaWidget(parent), group(group), options(options)
{
  Logger::log()->trace("ContainerGroupWidget::ContainerGroupWidget");

  auto *root = new QVBoxLayout(this);
  this->setLayout(root);

  // designs with their own chrome get a segmented switch in their colours
  // (stock keeps Qt's tabs: it is the unmodified-Qt reference)
  if (options.group_switch_mode == GroupSwitchMode::Tabs &&
      options.design != "stock" && options.row_context.theme)
  {
    const Metrics &m = options.row_context.theme->metrics;
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(m.section_card_gap);

    auto *bar = new SegmentedTabs(*options.row_context.theme, this);
    this->segments = bar;
    auto *bar_row = new QHBoxLayout();
    // aligned with the section cards
    bar_row->setContentsMargins(m.section_card_margin,
                                m.group_switch_margin_top,
                                m.section_card_margin,
                                0);
    bar_row->addWidget(bar);
    root->addLayout(bar_row);

    stacked = new QStackedWidget(this);
    root->addWidget(stacked);

    for (const auto &key : group.insertion_order())
    {
      bar->add(QString::fromStdString(key));
      auto *w = build_container_widget(key);
      pages[key] = w;
      stacked->addWidget(w);
    }

    bar->on_selected = [this, bar](int index)
    {
      const std::string new_current = bar->text(index).toStdString();
      Logger::log()->trace("ContainerGroupWidget: switching to '{}'",
                           new_current);
      this->group.set_current(new_current);
      PageCrossfade::switch_page(
          this->stacked,
          index,
          this->options.row_context.theme->metrics.page_fade_ms);
      Q_EMIT current_container_changed(new_current);
    };
  }
  else if (options.group_switch_mode == GroupSwitchMode::Tabs)
  {
    tabs = new QTabWidget(this);
    root->addWidget(tabs);

    for (const auto &key : group.insertion_order())
    {
      Logger::log()->trace(
          "ContainerGroupWidget::ContainerGroupWidget: adding tab '{}'",
          key);

      auto *w = build_container_widget(key);
      pages[key] = w;
      tabs->addTab(w, QString::fromStdString(key));
    }

    connect(
        tabs,
        &QTabWidget::currentChanged,
        this,
        [this](int index)
        {
          if (index < 0 || index >= tabs->count()) return;
          const std::string new_current = tabs->tabText(index).toStdString();

          Logger::log()->trace("ContainerGroupWidget: switching to '{}'",
                               new_current);

          this->group.set_current(new_current);
          Q_EMIT current_container_changed(new_current);
        });
  }
  else
  {
    combo = new QComboBox(this);
    root->addWidget(combo);

    stacked = new QStackedWidget(this);
    root->addWidget(stacked);

    for (const auto &key : group.insertion_order())
    {
      Logger::log()->trace(
          "ContainerGroupWidget::ContainerGroupWidget: adding page '{}'",
          key);

      combo->addItem(QString::fromStdString(key));

      auto *w = build_container_widget(key);
      pages[key] = w;
      stacked->addWidget(w);
    }

    connect(combo,
            &QComboBox::currentTextChanged,
            this,
            [this](const QString &text)
            {
              const std::string new_current = text.toStdString();

              Logger::log()->trace("ContainerGroupWidget: switching to '{}'",
                                   new_current);

              this->group.set_current(new_current);
              sync_stack();

              Q_EMIT current_container_changed(new_current);
            });
  }

  // set initial
  sync_stack();

  // pass through for the synching from the model (the
  // ContainerGroupWidget is derived from a MetaWidget)
  set_sync_from_model([this]() { this->on_sync_meta_widgets_from_model(); });
}

QWidget *ContainerGroupWidget::build_container_widget(const std::string &key)
{
  Logger::log()->trace("ContainerGroupWidget::build_container_widget: '{}'",
                       key);

  auto *container = group.find(key);

  if (!container)
  {
    Logger::log()->warn("ContainerGroupWidget::build_container_widget: "
                        "container '{}' not found",
                        key);

    return new QWidget(); // dummy
  }

  MetaWidget *container_widget = meta::qt::render(*container, options);

  // pass-through signals
  connect(container_widget,
          &MetaWidget::edit_started,
          this,
          &MetaWidget::edit_started);

  connect(container_widget,
          &MetaWidget::value_changed,
          this,
          &MetaWidget::value_changed);

  connect(container_widget,
          &MetaWidget::edit_ended,
          this,
          &MetaWidget::edit_ended);

  return container_widget;
}

void ContainerGroupWidget::on_sync_meta_widgets_from_model()
{
  Logger::log()->trace("ContainerGroupWidget::on_sync_meta_widgets_from_model");

  sync_stack();

  for (const auto &[key, widget] : pages)
  {
    if (auto *meta_widget = qobject_cast<MetaWidget *>(widget))
      meta_widget->sync_widget_from_model();
  }
}

void ContainerGroupWidget::sync_stack()
{
  Logger::log()->trace("ContainerGroupWidget::sync_stack");

  std::optional<std::string> current_name = group.current_container_name();

  if (!current_name)
  {
    Logger::log()->trace(
        "ContainerGroupWidget::sync_stack: no current container");

    return;
  }

  if (auto *bar = static_cast<SegmentedTabs *>(this->segments))
  {
    for (int i = 0; i < bar->count(); ++i)
      if (bar->text(i).toStdString() == *current_name)
      {
        bar->set_current(i, true);
        PageCrossfade::switch_page(
            stacked,
            i,
            options.row_context.theme->metrics.page_fade_ms);
        return;
      }

    Logger::log()->warn("ContainerGroupWidget::sync_stack: container '{}' not "
                        "found in the switch",
                        *current_name);
  }
  else if (tabs)
  {
    for (int i = 0; i < tabs->count(); ++i)
    {
      if (tabs->tabText(i).toStdString() == *current_name)
      {
        Logger::log()->trace(
            "ContainerGroupWidget::sync_stack: current='{}' index={}",
            *current_name,
            i);

        tabs->setCurrentIndex(i);
        return;
      }
    }

    Logger::log()->warn(
        "ContainerGroupWidget::sync_stack: container '{}' not found in tabs",
        *current_name);
  }
  else if (combo && stacked)
  {
    int index = combo->findText(QString::fromStdString(*current_name));

    if (index >= 0)
    {
      Logger::log()->trace(
          "ContainerGroupWidget::sync_stack: current='{}' index={}",
          *current_name,
          index);

      stacked->setCurrentIndex(index);
      combo->setCurrentIndex(index);
    }
    else
    {
      Logger::log()->warn(
          "ContainerGroupWidget::sync_stack: container '{}' not found in combo",
          *current_name);
    }
  }
}

// --- Function

MetaWidget *render(meta::ContainerGroup  &group,
                   ContainerRenderOptions options,
                   QWidget               *parent,
                   bool                   render_single_group_as_a_container)
{
  Logger::log()->trace("ContainerGroupWidget::render");

  if (group.size() == 0)
  {
    Logger::log()->error("render / meta::ContainerGroup: empty group");
    return nullptr;
  }

  // group with 1 container => flatten to a single attribute container
  // if requested
  if (render_single_group_as_a_container && group.size() == 1)
  {
    auto &containers = group.containers();
    return render(*containers.begin()->second, options, parent);
  }

  // default
  return new ContainerGroupWidget(group, options, parent);
}

} // namespace meta::qt
