/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
   Public License. The full license is in the file LICENSE, distributed with
   this software. */
#include "meta_qt/designs/industrial/slider_highlight.hpp"

#include <QWidget>

#include "meta_qt/ui/glide.hpp"

namespace meta::qt::industrial
{

SliderHighlight::SliderHighlight(QWidget &owner, const Metrics &metrics)
    : QObject(&owner), owner_(&owner), metrics_(&metrics)
{
  hover_glide_ = new Glide(metrics.slider_hover_in_ms, this);
  connect(hover_glide_,
          &Glide::tick,
          this,
          [this](qreal t)
          {
            hover_ = t;
            if (owner_) owner_->update();
          });

  drag_glide_ = new Glide(metrics.slider_drag_in_ms, this);
  connect(drag_glide_,
          &Glide::tick,
          this,
          [this](qreal t)
          {
            drag_ = t;
            if (owner_) owner_->update();
          });
}

void SliderHighlight::set_hovered(bool hovered)
{
  if (hovered)
    hover_glide_->to(1.0, metrics_->slider_hover_in_ms, enter_curve());
  else
    hover_glide_->to(0.0, metrics_->slider_hover_out_ms, change_curve());
}

void SliderHighlight::set_dragged(bool dragged)
{
  if (dragged)
    drag_glide_->to(1.0, metrics_->slider_drag_in_ms, enter_curve());
  else
    drag_glide_->to(0.0, metrics_->slider_drag_out_ms, change_curve());
}

} // namespace meta::qt::industrial
