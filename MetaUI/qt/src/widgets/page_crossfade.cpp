/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
   Public License. The full license is in the file LICENSE, distributed with
   this software. */
#include "meta_qt/widgets/page_crossfade.hpp"

#include <algorithm>

#include <QPainter>
#include <QStackedWidget>

#include "meta_qt/ui/glide.hpp"

namespace meta::qt
{

void PageCrossfade::switch_page(QStackedWidget *stack,
                                int             index,
                                int             duration_ms)
{
  if (!stack || index < 0 || index >= stack->count()) return;
  if (stack->currentIndex() == index) return;

  const bool fade = Glide::duration(duration_ms) > 0 && stack->isVisible() &&
                    !stack->size().isEmpty();
  const QPixmap before = fade ? stack->grab() : QPixmap();

  // The picture goes on top after the switch: the stack raises the page it
  // switches to.
  stack->setCurrentIndex(index);
  if (fade) new PageCrossfade(*stack, before, duration_ms);
}

PageCrossfade::PageCrossfade(QWidget       &parent,
                             const QPixmap &picture,
                             int            duration_ms)
    : QWidget(&parent), picture_(picture)
{
  setAttribute(Qt::WA_TransparentForMouseEvents);
  setAttribute(Qt::WA_NoSystemBackground);
  setFocusPolicy(Qt::NoFocus);
  setGeometry(parent.rect());

  fade_ = new Glide(duration_ms, this);
  fade_->set_curve(change_curve());
  fade_->jump(1.0);
  connect(fade_, &Glide::tick, this, [this](qreal) { update(); });
  connect(fade_, &Glide::finished, this, [this](qreal) { deleteLater(); });

  raise();
  show();
  fade_->to(0.0);
}

void PageCrossfade::paintEvent(QPaintEvent *)
{
  QPainter painter(this);
  painter.setOpacity(std::clamp(fade_->current(), 0.0, 1.0));
  painter.drawPixmap(QPoint(0, 0), picture_);
}

} // namespace meta::qt
