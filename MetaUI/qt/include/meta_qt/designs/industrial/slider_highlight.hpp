/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
   Public License. The full license is in the file LICENSE, distributed with
   this software. */
#pragma once
#include <QObject>

#include "meta_qt/ui/theme.hpp"

class QWidget;

namespace meta::qt
{
class Glide;
}

namespace meta::qt::industrial
{

/** @brief How far a slider row has woken up: the pointer over it, a drag on
 * it.
 *
 * Two eased values, 0..1, that paint_slider_row() turns into a brighter level
 * mark and border. Each comes in faster than it goes out. The float and int
 * sliders share it so they cannot drift apart. Repaints `owner` on every
 * frame.
 */
class SliderHighlight : public QObject
{
  Q_OBJECT

public:
  SliderHighlight(QWidget &owner, const Metrics &metrics);

  void set_hovered(bool hovered);
  void set_dragged(bool dragged);

  qreal hover() const { return hover_; }
  qreal drag() const { return drag_; }

private:
  QWidget       *owner_ = nullptr;
  const Metrics *metrics_ = nullptr;
  Glide         *hover_glide_ = nullptr;
  Glide         *drag_glide_ = nullptr;
  qreal          hover_ = 0.0;
  qreal          drag_ = 0.0;
};

} // namespace meta::qt::industrial
