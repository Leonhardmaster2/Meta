/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
   Public License. The full license is in the file LICENSE, distributed with
   this software. */
#include "meta_qt/designs/industrial/combo.hpp"

#include <algorithm>

#include <QApplication>
#include <QCloseEvent>
#include <QDateTime>
#include <QEasingCurve>
#include <QEnterEvent>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QScreen>
#include <QVariantAnimation>

#include "meta_qt/ui/glide.hpp"
#include "meta_qt/ui/state_fade.hpp"

namespace meta::qt::industrial
{

namespace
{

constexpr int kRowHeight = 26;
constexpr int kPopupPadding = 4;
constexpr int kMaxVisibleRows = 24;

/// Timestamp of the last popup close, for the close-then-reopen race.
qint64 g_last_close_ms = 0;

/// The item Left (-1) or Right (+1) leads to, held at either end of the list.
int stepped_index(int current, int steps, int count)
{
  return std::clamp(current + (steps > 0 ? 1 : -1), 0, count - 1);
}

} // namespace

// --- ComboPopup

ComboPopup::ComboPopup(const Theme       &theme,
                       const QStringList &items,
                       int                current,
                       QWidget           *parent)
    : QWidget(parent,
              Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint),
      theme_(&theme),
      items_(items),
      current_(current),
      hovered_(current)
{
  // Windows needs BOTH the frameless flag and an alpha backing store before
  // show(); otherwise the unrevealed part of the popup is an opaque black box.
  // Disable the native popup shadow too: it outlines the full window even
  // while the card is only partially revealed. paintEvent owns the border.
  setAttribute(Qt::WA_TranslucentBackground);

  setAttribute(Qt::WA_DeleteOnClose);
  setMouseTracking(true);
  setFocusPolicy(Qt::StrongFocus);

  animation_ = new QVariantAnimation(this);
  animation_->setDuration(theme_->metrics.section_ms);
  animation_->setEasingCurve(QEasingCurve::OutCubic);
  connect(animation_,
          &QVariantAnimation::valueChanged,
          this,
          [this](const QVariant &value)
          {
            revealed_ = value.toInt();
            update();
          });
  connect(animation_,
          &QVariantAnimation::finished,
          this,
          [this]()
          {
            if (closing_) close();
          });

  // The highlight starts on the current item and glides from item to item
  // under the pointer rather than jumping.
  const Metrics &m = theme_->metrics;
  highlight_y_ = new Glide(m.highlight_move_ms, this);
  highlight_y_->set_curve(enter_curve());
  connect(highlight_y_, &Glide::tick, this, [this](qreal) { update(); });

  highlight_ = new StateFade(*this, m.hover_in_ms, m.hover_out_ms);
  if (current_ >= 0)
  {
    highlight_y_->jump(kPopupPadding + current_ * row_height());
    highlight_->jump(true);
  }
}

void ComboPopup::set_hovered(int index)
{
  if (index == hovered_) return;
  const int previous = hovered_;
  hovered_ = index;

  if (index < 0)
  {
    highlight_->set(false);
    return;
  }

  // Coming from nowhere, appear in place; between items, glide.
  const qreal y = kPopupPadding + index * row_height();
  if (previous < 0 || highlight_->value() <= 0.0)
    highlight_y_->jump(y);
  else
    highlight_y_->to(y);
  highlight_->set(true);
}

int ComboPopup::row_height() const { return kRowHeight; }

bool ComboPopup::should_swallow_reopen()
{
  return QDateTime::currentMSecsSinceEpoch() - g_last_close_ms < 200;
}

void ComboPopup::popup_for(const QRect &field_global)
{
  const int visible = std::min<int>(items_.size(), kMaxVisibleRows);
  full_height_ = visible * row_height() + 2 * kPopupPadding;

  const int width = std::max(field_global.width(), 120);

  // The screen the field is on, which is not always the primary one.
  const QScreen *on = QGuiApplication::screenAt(field_global.center());
  if (!on) on = QGuiApplication::primaryScreen();
  const QRect screen = on->availableGeometry();
  const bool  fits_below = field_global.bottom() + full_height_ <=
                          screen.bottom();

  const int left = std::clamp(
      field_global.left(),
      screen.left(),
      std::max(screen.left(), screen.right() + 1 - width));
  flipped_ = !fits_below;

  const int y = fits_below ? field_global.bottom() + 2
                           : field_global.top() - 2 - full_height_;

  // The window is created at its final size and never resized. Animating a
  // top-level window is geometry does not work here: the platform enforces a
  // minimum window size and coalesces rapid resizes, so the popup simply snaps
  // to full size, and resizing a native window every frame is expensive anyway.
  // Reveal the card inside a fixed, translucent window instead.
  setGeometry(left, y, width, full_height_);
  revealed_ = 0;
  closing_ = false;
  animate_to(full_height_);
  show();
  setFocus(Qt::PopupFocusReason);
}

void ComboPopup::animate_to(int height)
{
  animation_->stop();
  {
    // Retarget from the current reveal without emitting samples at the old
    // animation time, including when dismissed before opening has finished.
    QSignalBlocker blocker(animation_);
    animation_->setStartValue(revealed_);
    animation_->setEndValue(height);
    animation_->setCurrentTime(0);
  }

  // A list arrives decelerating and is put away quicker than it came.
  const bool     opening = height > revealed_;
  const Metrics &m = theme_->metrics;
  animation_->setDuration(
      Glide::duration(opening ? m.section_ms : m.popup_close_ms));
  animation_->setEasingCurve(opening ? enter_curve() : change_curve());
  animation_->start();
}

QRect ComboPopup::card_rect() const
{
  const int h = std::clamp(revealed_, 0, full_height_);

  // Opening downward, the card grows from its top edge, which sits against the
  // field. Flipped, it grows upward from its bottom edge, which is the edge
  // touching the field -- otherwise it looks like it falls from the ceiling.
  return flipped_ ? QRect(0, full_height_ - h, width(), h)
                  : QRect(0, 0, width(), h);
}

int ComboPopup::index_at(const QPoint &pos) const
{
  if (!card_rect().contains(pos) || pos.y() < kPopupPadding ||
      pos.y() >= full_height_ - kPopupPadding)
    return -1;

  const int index = (pos.y() - kPopupPadding) / row_height();
  return index >= 0 && index < items_.size() ? index : -1;
}

void ComboPopup::paintEvent(QPaintEvent *)
{
  QPainter painter(this);
  // Clear the entire backing store, including the area uncovered by closing.
  painter.setCompositionMode(QPainter::CompositionMode_Source);
  painter.fillRect(rect(), Qt::transparent);
  painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
  painter.setRenderHint(QPainter::Antialiasing, true);

  const Theme &t = *theme_;
  const QRect  card = card_rect();
  if (card.isEmpty()) return;

  // Everything is clipped to the revealed card, so the rows stay put and are
  // uncovered rather than sliding. Laying them out against the animating height
  // would read as the list scrolling instead of opening.
  painter.setClipRect(card);

  // One surface, painted once: frame and rows come from the same pass so they
  // cannot disagree about colour part-way through opening.
  painter.setPen(QPen(t.hairline, 1));
  painter.setBrush(t.bar);
  painter.drawRoundedRect(QRectF(card).adjusted(0.5, 0.5, -0.5, -0.5),
                          t.metrics.radius,
                          t.metrics.radius);

  const qreal lit = highlight_->value();
  if (lit > 0.0)
  {
    const Metrics &m = t.metrics;
    const QRectF   pill(m.popup_highlight_inset,
                      highlight_y_->current() + 1.0,
                      width() - 2.0 * m.popup_highlight_inset,
                      row_height() - 2.0);
    QColor         fill = t.section_header;
    fill.setAlphaF(float(fill.alphaF() * lit));
    painter.setPen(Qt::NoPen);
    painter.setBrush(fill);
    painter.drawRoundedRect(pill,
                            m.popup_highlight_radius,
                            m.popup_highlight_radius);
  }

  painter.setFont(ui_font(12));

  for (int i = 0; i < items_.size(); ++i)
  {
    const QRect row(1,
                    kPopupPadding + i * row_height(),
                    width() - 2,
                    row_height());
    if (!row.intersects(card)) continue;

    painter.setPen(i == current_ ? t.accent : t.ink_primary);
    painter.drawText(row.adjusted(10, 0, -10, 0),
                     Qt::AlignLeft | Qt::AlignVCenter,
                     items_.at(i));
  }
}

void ComboPopup::mouseMoveEvent(QMouseEvent *event)
{
  if (closing_) return;
  set_hovered(index_at(event->pos()));
}

void ComboPopup::leaveEvent(QEvent *event)
{
  if (!closing_) set_hovered(-1);
  QWidget::leaveEvent(event);
}

void ComboPopup::mousePressEvent(QMouseEvent *event)
{
  if (closing_) return;
  // Overriding this at all suppresses Qt's built-in "press outside dismisses",
  // so an outside press has to be handled here.
  if (!card_rect().contains(event->pos()))
  {
    close();
    return;
  }

  QWidget::mousePressEvent(event);
}

void ComboPopup::mouseReleaseEvent(QMouseEvent *event)
{
  if (closing_) return;

  const int index = index_at(event->pos());

  if (event->button() == Qt::RightButton)
  {
    if (index >= 0)
    {
      const QPoint global_pos = mapToGlobal(event->pos());
      close();
      Q_EMIT item_context_menu_requested(index, global_pos);
      return;
    }

    if (!card_rect().contains(event->pos())) close();
    return;
  }

  if (index >= 0)
  {
    close();
    Q_EMIT selected(index);
    return;
  }

  if (!card_rect().contains(event->pos())) close();
}

void ComboPopup::keyPressEvent(QKeyEvent *event)
{
  if (closing_) return;
  switch (event->key())
  {
  case Qt::Key_Down:
    set_hovered(std::min<int>(hovered_ + 1, items_.size() - 1));
    return;
  case Qt::Key_Up: set_hovered(std::max(hovered_ - 1, 0)); return;
  case Qt::Key_Return:
  case Qt::Key_Enter:
    close();
    if (hovered_ >= 0) Q_EMIT selected(hovered_);
    return;
  case Qt::Key_Escape: close(); return;
  default: break;
  }

  QWidget::keyPressEvent(event);
}

void ComboPopup::closeEvent(QCloseEvent *event)
{
  if (!isVisible() || revealed_ == 0)
  {
    animation_->stop();
    QWidget::closeEvent(event);
    return;
  }

  // Keep the popup alive until its card reaches zero height. Further dismissal
  // events must not restart the animation or select an item a second time.
  event->ignore();
  if (closing_) return;
  closing_ = true;
  animate_to(0);
}

void ComboPopup::hideEvent(QHideEvent *event)
{
  animation_->stop();
  // hideEvent rather than destroyed(): WA_DeleteOnClose defers deletion by an
  // event-loop pass, by which point the dismissing click has already been
  // processed and reopened the popup.
  g_last_close_ms = QDateTime::currentMSecsSinceEpoch();
  QWidget::hideEvent(event);
}

// --- shared field painting

void paint_combo_box(QPainter      &painter,
                     const Theme   &theme,
                     const QRect   &field,
                     const QString &value,
                     qreal          hover,
                     qreal          open)
{
  const Metrics &m = theme.metrics;
  hover = std::clamp(hover, 0.0, 1.0);
  open = std::clamp(open, 0.0, 1.0);

  // An open combo takes the accent border, matching an editing value field.
  const QColor border = blend(
      blend(theme.field_border, theme.field_border_hover, hover),
      theme.accent,
      open);
  painter.setPen(QPen(border, 1));
  painter.setBrush(blend(theme.field, theme.field_hover, hover));
  painter.drawRoundedRect(QRectF(field).adjusted(0.5, 0.5, -0.5, -0.5),
                          m.radius,
                          m.radius);

  painter.setFont(ui_font(12));
  painter.setPen(theme.ink_primary);
  painter.drawText(field.adjusted(8, 0, -22, 0),
                   Qt::AlignLeft | Qt::AlignVCenter,
                   painter.fontMetrics().elidedText(value,
                                                    Qt::ElideRight,
                                                    field.width() - 30));

  // The chevron turns over as the list opens.
  painter.save();
  painter.translate(field.right() - m.combo_chevron_inset,
                    field.center().y() + 0.5);
  painter.rotate(180.0 * open);

  const qreal  half_w = m.chevron_width / 2.0;
  const qreal  half_h = m.chevron_height / 2.0;
  QPainterPath chevron;
  chevron.moveTo(-half_w, -half_h);
  chevron.lineTo(0.0, half_h);
  chevron.lineTo(half_w, -half_h);

  painter.setBrush(Qt::NoBrush);
  painter.setPen(
      QPen(blend(theme.ink_icon, theme.ink_primary, std::max(hover, open)),
           m.chevron_stroke,
           Qt::SolidLine,
           Qt::RoundCap,
           Qt::RoundJoin));
  painter.drawPath(chevron);
  painter.restore();
}

void paint_combo_field(QWidget       &widget,
                       const Theme   &theme,
                       const QString &label,
                       const QString &value,
                       qreal          hover,
                       qreal          open,
                       bool           modified,
                       bool           locked)
{
  QPainter painter(&widget);
  painter.setRenderHint(QPainter::Antialiasing, true);

  const Metrics &m = theme.metrics;
  const int      height = widget.height();

  const int label_width = int(
      std::clamp<qreal>(widget.width() * m.label_width_ratio,
                        m.label_min_width,
                        m.label_max_width));

  QFont label_font = row_label_font();
  painter.setFont(label_font);
  painter.setPen(theme.state_ink(modified, locked));
  painter.drawText(QRect(0, 0, label_width, height),
                   Qt::AlignLeft | Qt::AlignVCenter,
                   label);

  const QRect field(label_width + m.gap,
                    (height - m.value_field_height) / 2,
                    widget.width() - label_width - m.gap,
                    m.value_field_height);

  painter.setOpacity(locked ? theme.locked_thumb_alpha : 1.0);
  paint_combo_box(painter,
                  theme,
                  field,
                  value,
                  locked ? 0.0 : hover,
                  locked ? 0.0 : open);
  painter.setOpacity(1.0);
}

void paint_combo_field(QWidget       &widget,
                       const Theme   &theme,
                       const QString &label,
                       const QString &value,
                       bool           open,
                       bool           modified,
                       bool           locked)
{
  paint_combo_field(widget,
                    theme,
                    label,
                    value,
                    0.0,
                    open ? 1.0 : 0.0,
                    modified,
                    locked);
}

// --- EnumCombo

EnumCombo::EnumCombo(Attribute<int>   &attr,
                     const RowContext &ctx,
                     QWidget          *parent)
    : Control<int>(ctx, parent)
{
  label_ = meta::common::label(attr);
  items_ = meta::common::enum_items<int>(attr);
  value_ = attr.value();

  setFixedHeight(theme().metrics.row_height);
  setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);

  const Metrics &m = theme().metrics;
  hover_ = new StateFade(*this, m.hover_in_ms, m.hover_out_ms);
  open_ = new StateFade(*this, m.open_in_ms, m.open_out_ms);
}

bool EnumCombo::can_render(const Attribute<int> &attr)
{
  return !meta::common::enum_items<int>(attr).empty();
}

void EnumCombo::set(const int &value)
{
  value_ = value;
  update();
}

QSize EnumCombo::sizeHint() const
{
  return QSize(theme().metrics.label_min_width + 160,
               theme().metrics.row_height);
}

void EnumCombo::paintEvent(QPaintEvent *)
{
  QString text;
  for (const auto &[v, name] : items_)
    if (v == value_) text = QString::fromStdString(name);

  paint_combo_field(*this,
                    theme(),
                    QString::fromStdString(label_),
                    text,
                    hover_->value(),
                    open_->value(),
                    is_modified(),
                    is_locked());
}

void EnumCombo::enterEvent(QEnterEvent *event)
{
  hover_->set(true);
  Control<int>::enterEvent(event);
}

void EnumCombo::leaveEvent(QEvent *event)
{
  hover_->set(false);
  Control<int>::leaveEvent(event);
}

void EnumCombo::mouseReleaseEvent(QMouseEvent *event)
{
  // Open on release. Opening on press means the matching release lands outside
  // the new popup and dismisses it immediately.
  if (is_locked() || event->button() != Qt::LeftButton) return;
  if (ComboPopup::should_swallow_reopen()) return;

  open_popup();
}

bool EnumCombo::handle_step(int steps, Qt::KeyboardModifiers)
{
  // Left and Right take the previous and next item without opening the list.
  select(stepped_index(current_index(), steps, int(items_.size())));
  return true;
}

bool EnumCombo::handle_activate()
{
  if (ComboPopup::should_swallow_reopen()) return false;
  open_popup();
  return true;
}

void EnumCombo::keyPressEvent(QKeyEvent *event)
{
  // Space opens the list, as on a push button.
  if (event->key() == Qt::Key_Space && !is_locked() && handle_activate())
  {
    event->accept();
    return;
  }
  Control<int>::keyPressEvent(event);
}

int EnumCombo::current_index() const
{
  for (int i = 0; i < int(items_.size()); ++i)
    if (items_.at(i).first == value_) return i;
  return -1;
}

void EnumCombo::select(int index)
{
  if (index < 0 || index >= int(items_.size()) || index == current_index())
    return;

  value_ = items_.at(index).first;
  update();

  begin_edit();
  notify_value_changed();
  end_edit();
}

void EnumCombo::open_popup()
{
  QStringList names;
  for (int i = 0; i < int(items_.size()); ++i)
    names << QString::fromStdString(items_.at(i).second);

  auto *popup = new ComboPopup(theme(), names, current_index(), this);

  connect(popup,
          &ComboPopup::selected,
          this,
          [this](int index) { select(index); });

  connect(popup,
          &QObject::destroyed,
          this,
          // Guarded: a combo destroyed with its list open deletes the fade
          // before the list.
          [fade = QPointer<StateFade>(open_)]()
          {
            if (fade) fade->set(false);
          });

  open_->set(true);

  const Metrics &m = theme().metrics;
  const int   label_width = int(std::clamp<qreal>(width() * m.label_width_ratio,
                                                m.label_min_width,
                                                m.label_max_width));
  const QRect field(label_width + m.gap,
                    (height() - m.value_field_height) / 2,
                    width() - label_width - m.gap,
                    m.value_field_height);

  popup->popup_for(QRect(mapToGlobal(field.topLeft()), field.size()));
}

// --- StringCombo

StringCombo::StringCombo(Attribute<std::string> &attr,
                         const RowContext       &ctx,
                         QWidget                *parent)
    : Control<std::string>(ctx, parent)
{
  label_ = meta::common::label(attr);
  items_ = meta::common::allowed_values<std::string>(attr);
  value_ = attr.value();

  setFixedHeight(theme().metrics.row_height);
  setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);

  const Metrics &m = theme().metrics;
  hover_ = new StateFade(*this, m.hover_in_ms, m.hover_out_ms);
  open_ = new StateFade(*this, m.open_in_ms, m.open_out_ms);
}

bool StringCombo::can_render(const Attribute<std::string> &attr)
{
  return !meta::common::allowed_values<std::string>(attr).empty();
}

void StringCombo::set(const std::string &value)
{
  value_ = value;
  update();
}

QSize StringCombo::sizeHint() const
{
  return QSize(theme().metrics.label_min_width + 160,
               theme().metrics.row_height);
}

void StringCombo::paintEvent(QPaintEvent *)
{
  paint_combo_field(*this,
                    theme(),
                    QString::fromStdString(label_),
                    QString::fromStdString(value_),
                    hover_->value(),
                    open_->value(),
                    is_modified(),
                    is_locked());
}

void StringCombo::enterEvent(QEnterEvent *event)
{
  hover_->set(true);
  Control<std::string>::enterEvent(event);
}

void StringCombo::leaveEvent(QEvent *event)
{
  hover_->set(false);
  Control<std::string>::leaveEvent(event);
}

void StringCombo::mouseReleaseEvent(QMouseEvent *event)
{
  if (is_locked() || event->button() != Qt::LeftButton) return;
  if (ComboPopup::should_swallow_reopen()) return;

  open_popup();
}

bool StringCombo::handle_step(int steps, Qt::KeyboardModifiers)
{
  // Left and Right take the previous and next item without opening the list.
  select(stepped_index(current_index(), steps, int(items_.size())));
  return true;
}

bool StringCombo::handle_activate()
{
  if (ComboPopup::should_swallow_reopen()) return false;
  open_popup();
  return true;
}

void StringCombo::keyPressEvent(QKeyEvent *event)
{
  // Space opens the list, as on a push button.
  if (event->key() == Qt::Key_Space && !is_locked() && handle_activate())
  {
    event->accept();
    return;
  }
  Control<std::string>::keyPressEvent(event);
}

int StringCombo::current_index() const
{
  for (int i = 0; i < int(items_.size()); ++i)
    if (items_.at(i) == value_) return i;
  return -1;
}

void StringCombo::select(int index)
{
  if (index < 0 || index >= int(items_.size()) || index == current_index())
    return;

  value_ = items_.at(index);
  update();

  begin_edit();
  notify_value_changed();
  end_edit();
}

void StringCombo::open_popup()
{
  QStringList names;
  for (int i = 0; i < int(items_.size()); ++i)
    names << QString::fromStdString(items_.at(i));

  auto *popup = new ComboPopup(theme(), names, current_index(), this);

  connect(popup,
          &ComboPopup::selected,
          this,
          [this](int index) { select(index); });

  connect(popup,
          &QObject::destroyed,
          this,
          // Guarded: a combo destroyed with its list open deletes the fade
          // before the list.
          [fade = QPointer<StateFade>(open_)]()
          {
            if (fade) fade->set(false);
          });

  open_->set(true);

  const Metrics &m = theme().metrics;
  const int   label_width = int(std::clamp<qreal>(width() * m.label_width_ratio,
                                                m.label_min_width,
                                                m.label_max_width));
  const QRect field(label_width + m.gap,
                    (height() - m.value_field_height) / 2,
                    width() - label_width - m.gap,
                    m.value_field_height);

  popup->popup_for(QRect(mapToGlobal(field.topLeft()), field.size()));
}

} // namespace meta::qt::industrial
