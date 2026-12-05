/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
   Public License. The full license is in the file LICENSE, distributed with
   this software. */
#include "meta_qt/designs/industrial/check_row.hpp"

#include <algorithm>
#include <cmath>

#include <QEnterEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>

#include "meta_qt/ui/state_fade.hpp"

namespace meta::qt::industrial
{

CheckRow::CheckRow(Attribute<bool>  &attr,
                   const RowContext &ctx,
                   QWidget          *parent)
    : Control<bool>(ctx, parent)
{
  key_ = attr.name();
  label_ = meta::common::label(attr);
  if (label_.find('_') != std::string::npos)
  {
    QString readable = QString::fromStdString(label_).replace('_', ' ');
    if (!readable.isEmpty()) readable[0] = readable[0].toUpper();
    label_ = readable.toStdString();
  }
  value_ = attr.value();
  knob_ = value_ ? 1.0 : 0.0;

  setFixedHeight(theme().metrics.check_row_height);
  setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);

  const Metrics &m = theme().metrics;

  // A knob is thrown rather than placed: a little past its seat, then home.
  glide_ = new Glide(m.switch_ms, this);
  glide_->set_curve(spring_curve());
  connect(glide_,
          &Glide::tick,
          this,
          [this](qreal t)
          {
            knob_ = t;
            update();
          });
  glide_->jump(knob_);

  hover_ = new StateFade(*this, m.hover_in_ms, m.hover_out_ms);
  press_ = new StateFade(*this, m.press_in_ms, m.press_out_ms);
}

void CheckRow::set(const bool &value)
{
  if (value_ == value) return;
  value_ = value;
  glide_->to(value_ ? 1.0 : 0.0);
  update();
}

QSize CheckRow::sizeHint() const
{
  const Metrics &m = theme().metrics;
  return QSize(m.label_min_width + m.gap + m.switch_width, m.check_row_height);
}

QRect CheckRow::switch_rect() const
{
  const Metrics &m = theme().metrics;
  return QRect(width() - m.switch_width,
               (height() - m.switch_height) / 2,
               m.switch_width,
               m.switch_height);
}

void CheckRow::paintEvent(QPaintEvent *)
{
  QPainter painter(this);
  painter.setRenderHint(QPainter::Antialiasing, true);

  const Theme   &t = theme();
  const Metrics &m = t.metrics;
  const bool     locked = is_locked();

  // --- label
  QFont label_font = row_label_font();
  painter.setFont(label_font);
  painter.setPen(t.state_ink(is_modified(), locked));
  const int label_w = width() - m.switch_width - m.gap;
  painter.drawText(
      QRect(0, 0, label_w, height()),
      Qt::AlignLeft | Qt::AlignVCenter,
      elide_label(QString::fromStdString(label_), label_font, label_w));

  painter.setOpacity(locked ? t.locked_thumb_alpha : 1.0);

  // --- track. On uses the accent, consistent with the rail: fills are accent,
  // never a state colour. The colours blend across the travel so the track
  // follows the knob rather than snapping at the midpoint; the spring carries
  // the knob a little past its seat, the colours stop there.
  const QRect track = switch_rect();
  const qreal on = std::clamp(knob_, 0.0, 1.0);
  const qreal lit = locked ? 0.0 : hover_->value();
  const qreal held = locked ? 0.0 : press_->value();

  const QColor track_on = t.switch_track_on();
  // Under the pointer the track and the knob lift; the edge keeps its line.
  painter.setPen(QPen(blend(t.hairline, track_on, on), 1));
  painter.setBrush(
      blend(blend(t.switch_track_off, t.field_hover, lit), track_on, on));
  const QRectF track_f = QRectF(track).adjusted(0.5, 0.5, -0.5, -0.5);
  painter.drawRoundedRect(track_f,
                          track_f.height() / 2.0,
                          track_f.height() / 2.0);

  // --- knob. Flat and round, placed in fractions of a pixel: rounded to whole
  // ones, its travel would be a few visible steps. It lengthens in flight and,
  // away from its seat, while pressed; it is round again at either end. The
  // spring may carry it half an inset past its seat, no further.
  const qreal travel = m.switch_width - m.knob_size - 2 * m.knob_inset;
  const qreal flight = m.knob_stretch * (1.0 - std::abs(2.0 * on - 1.0));
  const qreal press = m.knob_press_stretch * held;
  const qreal stretch = std::max(flight, press);
  const qreal left = track.x() + m.knob_inset + knob_ * travel -
                     (value_ ? press : 0.0) -
                     std::max(0.0, flight - press) / 2.0;
  const qreal  slack = m.knob_inset / 2.0;
  const QRectF knob(std::clamp<qreal>(left,
                                      track.x() + slack,
                                      track.x() + m.switch_width - slack -
                                          m.knob_size - stretch),
                    track.y() + m.knob_inset,
                    m.knob_size + stretch,
                    m.switch_height - 2 * m.knob_inset);

  const QColor knob_off = blend(t.knob_off_top,
                                t.ink_primary,
                                t.switch_knob_hover * lit);
  painter.setPen(Qt::NoPen);
  painter.setBrush(blend(knob_off, t.knob_on_top, on));
  painter.drawRoundedRect(knob, knob.height() / 2.0, knob.height() / 2.0);

  painter.setOpacity(1.0);
}

void CheckRow::enterEvent(QEnterEvent *event)
{
  hover_->set(true);
  Control<bool>::enterEvent(event);
}

void CheckRow::leaveEvent(QEvent *event)
{
  hover_->set(false);
  Control<bool>::leaveEvent(event);
}

void CheckRow::mousePressEvent(QMouseEvent *event)
{
  if (is_locked() || event->button() != Qt::LeftButton)
  {
    event->ignore();
    return;
  }

  setFocus(Qt::MouseFocusReason);
  pressed_ = true;
  press_->set(true);
}

void CheckRow::mouseReleaseEvent(QMouseEvent *event)
{
  if (!pressed_) return;
  pressed_ = false;
  press_->set(false);

  // The whole row is the hit target, not just the switch.
  if (rect().contains(event->pos())) toggle();
}

void CheckRow::keyPressEvent(QKeyEvent *event)
{
  if (!is_locked() &&
      (event->key() == Qt::Key_Space || event->key() == Qt::Key_Return))
  {
    toggle();
    event->accept();
    return;
  }

  Control<bool>::keyPressEvent(event);
}

bool CheckRow::handle_step(int steps, Qt::KeyboardModifiers)
{
  // Left is off, Right is on. A switch already there keeps the key all the
  // same: on this row it means off and on, never "go somewhere else".
  if (value_ != (steps > 0)) toggle();
  return true;
}

void CheckRow::toggle()
{
  value_ = !value_;
  glide_->to(value_ ? 1.0 : 0.0);
  update();

  // A discrete control has no drag, so the whole edit is one instant: the
  // binder still sees a well-formed started/changed/ended sequence.
  begin_edit();
  notify_value_changed();
  end_edit();
}

} // namespace meta::qt::industrial
