/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
   Public License. The full license is in the file LICENSE, distributed with
   this software. */
#include "meta_qt/designs/industrial/section_header.hpp"

#include <algorithm>

#include <QEnterEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>

#include "meta_qt/ui/glide.hpp"
#include "meta_qt/ui/state_fade.hpp"

namespace meta::qt::industrial
{

namespace
{

/// `box` with rounded top corners of radius `top` and bottom ones of `bottom`.
/// A zero radius gives a square corner.
QPainterPath card_top(const QRectF &box, qreal top, qreal bottom)
{
  QPainterPath path;

  // One corner, clockwise from the top right. The arc's bounding square sits
  // in the corner; an empty one would be skipped by arcTo(), so a square
  // corner is a line to the corner point instead.
  const auto corner =
      [&path](const QPointF &at, qreal r, qreal dx, qreal dy, qreal start)
  {
    if (r <= 0.0)
    {
      path.lineTo(at);
      return;
    }
    const QPointF opposite(at.x() + 2 * r * dx, at.y() + 2 * r * dy);
    path.arcTo(QRectF(at, opposite).normalized(), start, -90);
  };

  path.moveTo(box.left() + top, box.top());
  corner(box.topRight(), top, -1, 1, 90);
  corner(box.bottomRight(), bottom, -1, -1, 0);
  corner(box.bottomLeft(), bottom, 1, -1, 270);
  corner(box.topLeft(), top, 1, 1, 180);
  path.closeSubpath();
  return path;
}

} // namespace

SectionHeader::SectionHeader(const QString &title,
                             const Theme   &theme,
                             QWidget       *parent)
    : QToolButton(parent), theme_(&theme), title_(title)
{
  // A literal "&", not a mnemonic.
  setText(QString(title).replace("&", "&&"));
  setCheckable(true);
  setChecked(true);
  setCursor(Qt::PointingHandCursor);
  setAttribute(Qt::WA_Hover, true);
  setAutoFillBackground(false);

  // Without this the header is only as wide as its text, which reads as a
  // floating pill rather than a section bar.
  setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

  // A fixed height cannot be taken from: while a section animates and the
  // panel hands out less height than its children want, a header with only a
  // minimum gives, and its title creeps upward until the animation ends.
  const Metrics &m = theme.metrics;
  setFixedHeight(m.section_header_height);

  hover_ = new StateFade(*this, m.hover_in_ms, m.hover_out_ms);
  press_ = new StateFade(*this, m.press_in_ms, m.press_out_ms);

  open_ = new Glide(m.section_ms, this);
  connect(open_,
          &Glide::tick,
          this,
          [this](qreal t)
          {
            open_t_ = t;
            update();
          });
  open_->jump(1.0);
}

void SectionHeader::set_open(bool open, bool animate)
{
  const qreal target = open ? 1.0 : 0.0;
  if (!animate)
  {
    open_->jump(target);
    return;
  }

  // The same duration and curves as the section body, so the two move as one.
  open_->to(target,
            theme_->metrics.section_ms,
            open ? enter_curve() : change_curve());
}

void SectionHeader::paintEvent(QPaintEvent *)
{
  QPainter painter(this);
  painter.setRenderHint(QPainter::Antialiasing, true);

  const Theme   &t = *theme_;
  const Metrics &m = t.metrics;
  const qreal    open = std::clamp(open_t_, 0.0, 1.0);
  const qreal    lit = hover_->value();
  const QRectF   box(rect());

  // The top of the card. Closed, the header is the whole card and rounds all
  // four corners; open, the body below carries the lower ones, so these square
  // off as it opens and the two meet without a notch.
  const qreal radius = m.section_card_radius;
  painter.setPen(Qt::NoPen);
  painter.setBrush(blend(blend(t.section_header, t.section_header_hover, lit),
                         t.section_header_press,
                         press_->value()));
  painter.drawPath(card_top(box, radius, radius * (1.0 - open)));

  // Chevron: pointing right closed, down open.
  const qreal half_w = m.chevron_width / 2.0;
  const qreal half_h = m.chevron_height / 2.0;
  painter.save();
  painter.translate(m.section_header_padding + half_w, box.center().y());
  painter.rotate(-90.0 * (1.0 - open));

  QPainterPath chevron;
  chevron.moveTo(-half_w, -half_h);
  chevron.lineTo(0.0, half_h);
  chevron.lineTo(half_w, -half_h);

  painter.setBrush(Qt::NoBrush);
  painter.setPen(QPen(blend(t.ink_icon, t.ink_primary, lit),
                      m.chevron_stroke,
                      Qt::SolidLine,
                      Qt::RoundCap,
                      Qt::RoundJoin));
  painter.drawPath(chevron);
  painter.restore();

  // Title
  QFont title_font = font();
  title_font.setBold(true);
  painter.setFont(title_font);
  painter.setPen(blend(t.ink_section_title, t.ink_primary, lit));

  const qreal left = m.section_header_padding + m.chevron_width +
                     m.section_chevron_gap;
  const QRectF text_rect = box.adjusted(left, 0, -m.section_header_padding, 0);
  painter.drawText(text_rect,
                   Qt::AlignLeft | Qt::AlignVCenter,
                   painter.fontMetrics().elidedText(title_,
                                                    Qt::ElideRight,
                                                    int(text_rect.width())));
}

void SectionHeader::enterEvent(QEnterEvent *event)
{
  hover_->set(true);
  QToolButton::enterEvent(event);
}

void SectionHeader::leaveEvent(QEvent *event)
{
  hover_->set(false);
  press_->set(false);
  QToolButton::leaveEvent(event);
}

void SectionHeader::mousePressEvent(QMouseEvent *event)
{
  if (event->button() == Qt::LeftButton) press_->set(true);
  QToolButton::mousePressEvent(event);
}

void SectionHeader::mouseReleaseEvent(QMouseEvent *event)
{
  press_->set(false);
  QToolButton::mouseReleaseEvent(event);
}

} // namespace meta::qt::industrial
