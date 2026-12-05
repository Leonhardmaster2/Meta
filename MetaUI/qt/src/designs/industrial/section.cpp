/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
   Public License. The full license is in the file LICENSE, distributed with
   this software. */
#include "meta_qt/designs/industrial/section.hpp"

#include <algorithm>

#include <QAbstractScrollArea>
#include <QEasingCurve>
#include <QPainter>
#include <QResizeEvent>
#include <QToolButton>
#include <QVBoxLayout>
#include <QVariantAnimation>

#include "meta/logger.hpp"
#include "meta_qt/designs/industrial/section_header.hpp"
#include "meta_qt/ui/glide.hpp"

namespace meta::qt::industrial
{

namespace
{

/// Object name the body background rule is selected by.
constexpr char kSectionBodyObjectName[] = "MetaIndustrialSectionBody";

} // namespace

// --- ClipBox

ClipBox::ClipBox(QWidget *parent) : QWidget(parent)
{
  setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void ClipBox::set_body(QWidget *body)
{
  body_ = body;
  if (!body_) return;

  body_->setParent(this);
  body_->move(0, 0);
  body_->show();

  // The body's height can change after it is first laid out -- a canvas that
  // derives its height from its width is the obvious case. Without this the
  // body stays frozen at whatever it measured first and gets cropped.
  body_->installEventFilter(this);

  updateGeometry();
}

bool ClipBox::eventFilter(QObject *watched, QEvent *event)
{
  if (watched == body_ && event->type() == QEvent::LayoutRequest)
  {
    body_->setGeometry(0, 0, width(), body_height());
    if (follow_) update_reveal_geometry();
  }

  return QWidget::eventFilter(watched, event);
}

int ClipBox::body_height() const
{
  if (!body_) return 0;

  if (body_->hasHeightForWidth())
  {
    const int height = body_->heightForWidth(width());
    if (height >= 0) return height;
  }

  // sizeHint() rather than height(): the body is laid out at its natural size
  // and never resized, so the hint is what it actually occupies.
  const int hint = body_->sizeHint().height();
  return hint > 0 ? hint : body_->height();
}

void ClipBox::set_reveal(int px)
{
  follow_ = false;
  reveal_ = std::max(0, px);
  update_reveal_geometry();
}

void ClipBox::follow_body()
{
  follow_ = true;
  update_reveal_geometry();
}

void ClipBox::update_reveal_geometry()
{
  updateGeometry();
  if (!isVisible()) return;

  // LayoutRequest travels one parent per event-loop pass. During an animation
  // that lets inner layouts squeeze sections into the previous frame's height
  // before the scroll content learns its new minimum. Invalidate the whole
  // chain first, then allocate from the outside in before anything is painted.
  QList<QLayout *> ancestors;
  for (QWidget *widget = parentWidget(); widget;
       widget = widget->parentWidget())
  {
    if (auto *ancestor = widget->layout())
    {
      ancestor->invalidate();
      ancestors.prepend(ancestor);
    }
    // The scroll content's minimum drives its viewport. Layouts outside that
    // scroll area do not need to be recalculated on every animation tick.
    QWidget *parent = widget->parentWidget();
    auto    *scroll = parent ? qobject_cast<QAbstractScrollArea *>(
                                parent->parentWidget())
                             : nullptr;
    if (scroll && scroll->viewport() == parent) break;
    if (widget->isWindow()) break;
  }
  for (auto *ancestor : ancestors)
    ancestor->activate();
}

QSize ClipBox::sizeHint() const
{
  const int w = body_ ? body_->sizeHint().width() : 0;
  return QSize(w, follow_ ? body_height() : reveal_);
}

QSize ClipBox::minimumSizeHint() const
{
  // A Fixed size policy alone does not protect the reveal when an ancestor
  // layout is briefly smaller than its new size hint. Propagate the animated
  // height as a minimum so the scroll content grows instead of clipping every
  // taller section to the same height. Keep horizontal sizing independent.
  return QSize(0, sizeHint().height());
}

void ClipBox::resizeEvent(QResizeEvent *event)
{
  // Keep the body at full height whatever this widget's height is. The crop is
  // free: a child is clipped to its parent's bounds.
  if (body_) body_->setGeometry(0, 0, width(), body_height());

  QWidget::resizeEvent(event);
}

// --- Section

Section::Section(const QString &title, const Theme &theme, QWidget *parent)
    : CollapsibleSection(title, parent), theme_(&theme)
{
  // The header is painted rather than styled, so its hover, press and opening
  // can ease. It replaces the base class's button in the same place and is
  // wired the same way.
  if (auto *outer = qobject_cast<QVBoxLayout *>(layout()))
  {
    auto *header = new SectionHeader(title, theme, this);
    outer->replaceWidget(toggle_button, header);
    delete toggle_button;
    toggle_button = header;
    connect(toggle_button,
            &QToolButton::toggled,
            this,
            [this](bool checked) { this->set_expanded(checked); });
  }

  // The header and the body each paint their own background, in the same colour
  // the section paints its card with. All three agree, so there is no seam to
  // line up.
  //
  // Painting only the card does not work: both children are opaque and cover
  // it. A magenta test card showed through as nothing but a three-pixel line in
  // the gap between them, which is exactly what the card is still useful for --
  // it fills that gap, and nothing else.
  content->setObjectName(QString::fromLatin1(kSectionBodyObjectName));
  content->setAttribute(Qt::WA_StyledBackground, true);
  content->setStyleSheet(
      QString("#%1 { background-color: %2; border-bottom-left-radius: %3px;"
              " border-bottom-right-radius: %3px; }"
              // Stock widgets bring their own labels, and some fill a
              // background from the palette, which shows as a pale strip.
              "#%1 QLabel { background: transparent; }")
          .arg(QString::fromLatin1(kSectionBodyObjectName))
          .arg(theme.section_surface.name())
          .arg(theme.metrics.section_card_radius));

  // Fixed vertically: the base class leaves sections Preferred, which lets the
  // panel's QVBoxLayout hand each one a share of the leftover space and
  // re-divide it whenever any section changes height. The trailing stretch in
  // the panel layout is where slack should go instead.
  setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);

  if (content_layout)
  {
    const Metrics &m = theme.metrics;
    content_layout->setContentsMargins(m.section_body_padding_x,
                                       m.section_body_padding_y,
                                       m.section_body_padding_x,
                                       m.section_body_padding_y);
    content_layout->setSpacing(m.section_row_spacing);
  }

  // Slot the body into a clip box so the animation never touches its size.
  if (auto *outer = qobject_cast<QVBoxLayout *>(layout()))
  {
    const Metrics &m = theme.metrics;
    // Matches the card inset in paintEvent, so the header and rows sit inside
    // the card rather than straddling its edge.
    outer->setContentsMargins(m.section_card_margin,
                              m.section_card_gap / 2,
                              m.section_card_margin,
                              m.section_card_gap / 2);

    outer->setSpacing(0);

    outer->removeWidget(content);

    clip_ = new ClipBox(this);
    clip_->setAutoFillBackground(false);
    clip_->setAttribute(Qt::WA_StyledBackground, false);
    clip_->set_body(content);
    outer->addWidget(clip_);
  }

  animation_ = new QVariantAnimation(this);
  animation_->setDuration(theme.metrics.section_ms);
  animation_->setEasingCurve(QEasingCurve::OutCubic);

  connect(animation_,
          &QVariantAnimation::valueChanged,
          this,
          [this](const QVariant &v) { clip_->set_reveal(v.toInt()); });

  connect(animation_,
          &QVariantAnimation::finished,
          this,
          [this]()
          {
            // Once open, track the body so later content changes are picked up
            // rather than being frozen at whatever the animation ended on.
            if (expanded_) clip_->follow_body();
          });
}

void Section::paintEvent(QPaintEvent *)
{
  QPainter painter(this);
  painter.setRenderHint(QPainter::Antialiasing, true);

  const Metrics &m = theme_->metrics;

  // One card for the whole section, inset vertically by half the gap at each
  // end so consecutive sections are separated by unpainted page.
  const QRect card = rect().adjusted(m.section_card_margin,
                                     m.section_card_gap / 2,
                                     -m.section_card_margin,
                                     -m.section_card_gap / 2);

  painter.setPen(Qt::NoPen);
  painter.setBrush(theme_->section_surface);
  painter.drawRoundedRect(card, m.section_card_radius, m.section_card_radius);
}

void Section::set_expanded(bool new_state)
{
  const bool was_expanded = expanded_;
  expanded_ = new_state;

  {
    QSignalBlocker blocker(toggle_button);
    toggle_button->setChecked(new_state);
  }

  auto *header = qobject_cast<SectionHeader *>(toggle_button);

  if (!clip_)
  {
    if (header) header->set_open(new_state, false);
    content->setVisible(new_state);
    Q_EMIT expanded_state_changed(new_state);
    return;
  }

  // The first call restores persisted state during construction, before
  // anything is on screen. Animating that would play every section open at
  // startup, so seat it directly.
  if (first_apply_)
  {
    first_apply_ = false;
    animation_->stop();
    if (header) header->set_open(new_state, false);

    if (new_state)
      clip_->follow_body();
    else
      clip_->set_reveal(0);

    update();
    Q_EMIT expanded_state_changed(new_state);
    return;
  }

  // Reapplying state must not finish a transition that is already heading
  // there.
  if (was_expanded == new_state) return;

  if (header) header->set_open(new_state, true);

  const int full = clip_->body_height();
  const int current = clip_->sizeHint().height();

  animation_->stop(); // a running animation ignores a retargeted end value
  clip_->set_reveal(current);
  {
    // Updating endpoints can emit values at the previous animation time.
    // Only publish samples after the new transition has been rewound.
    QSignalBlocker blocker(animation_);
    animation_->setStartValue(current);
    animation_->setEndValue(new_state ? full : 0);
    animation_->setCurrentTime(0);
  }
  if (theme_)
    animation_->setDuration(Glide::duration(theme_->metrics.section_ms));
  // Opening, the rows arrive and settle; closing, they ease away. The header
  // follows the same curves.
  animation_->setEasingCurve(new_state ? enter_curve() : change_curve());
  animation_->start();

  update();
  Q_EMIT expanded_state_changed(new_state);
}

SectionFactory make_section_factory(const Theme &theme)
{
  return [&theme](const QString &title) -> CollapsibleSection *
  { return new Section(title, theme); };
}

} // namespace meta::qt::industrial
