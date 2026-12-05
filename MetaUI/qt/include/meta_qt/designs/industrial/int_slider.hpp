/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
   Public License. The full license is in the file LICENSE, distributed with
   this software. */
#pragma once
#include <string>

#include "meta_common.hpp"

#include "meta_qt/designs/industrial/slider_chrome.hpp"
#include "meta_qt/ui/control.hpp"
#include "meta_qt/ui/glide.hpp"

class QLineEdit;

namespace meta::qt::industrial
{

class SliderHighlight;

/** @brief Label / rail / value-field row for an int attribute.
 *
 * SliderInt, roughly 13% of the rows in a Hesiod node panel once Seed is
 * counted.
 *
 * Shares its chrome with ParamSlider through slider_chrome, so the two rows
 * cannot drift apart visually. What differs is the value semantics: the rail
 * quantises to whole numbers, and the glide runs over the integer range rather
 * than a normalised float, so the readout never shows a value the model does
 * not hold.
 */
class IntSlider : public Control<int>
{
  Q_OBJECT

public:
  IntSlider(Attribute<int>   &attr,
            const RowContext &ctx,
            QWidget          *parent = nullptr);

  /** @brief Accept any attribute that declares a range, bounded or not.
   *
   * Both constraint keys must be present, but their values are not screened.
   * Seed is the case that matters: it declares [0, INT_MAX], which no rail can
   * span, and it appears on nearly every node. It is rendered in the unbounded
   * mode below rather than handed to another design.
   */
  static bool can_render(const Attribute<int> &attr);

  int  get() const override { return value_; }
  void set(const int &value) override;

  QSize sizeHint() const override;

protected:
  void paintEvent(QPaintEvent *event) override;
  void resizeEvent(QResizeEvent *event) override;
  void mousePressEvent(QMouseEvent *event) override;
  void mouseMoveEvent(QMouseEvent *event) override;
  void mouseReleaseEvent(QMouseEvent *event) override;
  void mouseDoubleClickEvent(QMouseEvent *event) override;
  void enterEvent(QEnterEvent *event) override;
  void leaveEvent(QEvent *event) override;
  void handle_wheel(QWheelEvent *event) override;
  bool handle_step(int steps, Qt::KeyboardModifiers modifiers) override;
  bool handle_activate() override;
  void on_state_changed() override;
  bool eventFilter(QObject *watched, QEvent *event) override;

private:
  qreal to_norm(int value) const;
  int   from_norm(qreal t) const;

  void set_from_position(int                   x,
                         Qt::KeyboardModifiers modifiers = Qt::NoModifier);
  void apply_value(int value, bool glide);
  void refresh_field(bool force = false);
  void restyle_field(bool editing = false);

  /// Measure a drag again from `x` when Shift or Ctrl changes part-way.
  void regear(int x, Qt::KeyboardModifiers modifiers);

  /** @brief Advance an unbounded drag to cursor position `x`.
   *
   * Moves the value by whole steps over the distance dragged rather than to
   * the position under the cursor. Ctrl is fine, Shift is coarse, as in stock.
   */
  void drag_by(int x, Qt::KeyboardModifiers modifiers);

  /** @brief Move to `value` as one complete edit.
   *
   * Glides when the rail can show the motion and seats immediately when it
   * cannot, so the three callers that just want "go there and commit" -- typed
   * value, wheel notch, double-click reset -- do not each repeat the branch.
   */
  void commit_value(int value);

  int         min_ = 0;
  int         max_ = 1;
  int         input_max_ = 1;
  int         value_ = 0;
  std::string label_;
  std::string category_;
  std::string key_;

  /** @brief No usable range, so the thumb reports drag rate, not position.
   *
   * Fixed at construction: an attribute's constraints do not change under it.
   */
  bool unbounded_ = false;

  Glide     *glide_ = nullptr; ///< animates the painted position only
  qreal      norm_ = 0.0;
  QLineEdit *field_ = nullptr;
  bool       dragging_ = false;

  SliderHighlight *highlight_ = nullptr; ///< pointer and drag, eased

  // --- drag reference, meaningful while dragging_
  int                   drag_press_x_ = 0; ///< where the button went down
  Qt::KeyboardModifiers drag_gear_;        ///< Shift and Ctrl as measured
  int                   drag_origin_x_ = 0;
  int                   value_at_press_ = 0;
  qreal                 norm_at_press_ = 0.0;

  // --- the last press, for the double-click that may follow it
  bool press_on_value_ = false; ///< landed on the value_zone()
  int  value_before_press_ = 0; ///< before the press jumped the value
};

} // namespace meta::qt::industrial
