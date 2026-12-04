/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
   Public License. The full license is in the file LICENSE, distributed with
   this software. */
#pragma once
#include <QPixmap>
#include <QWidget>

class QStackedWidget;

namespace meta::qt
{

class Glide;

/** @brief A picture of the page a stack was showing, fading out over the page
 * it shows now, so switching pages crossfades instead of cutting.
 *
 * Covers its parent, lets every event through and deletes itself once
 * faded. Use switch_page() rather than constructing one.
 */
class PageCrossfade : public QWidget
{
  Q_OBJECT

public:
  /** @brief Show page `index` of `stack`, fading from the current one over
   * `duration_ms`.
   *
   * Switches without a fade while the stack is hidden or while motion is off
   * (Glide::set_enabled(false)).
   */
  static void switch_page(QStackedWidget *stack, int index, int duration_ms);

protected:
  void paintEvent(QPaintEvent *event) override;

private:
  PageCrossfade(QWidget &parent, const QPixmap &picture, int duration_ms);

  QPixmap picture_;
  Glide  *fade_ = nullptr;
};

} // namespace meta::qt
