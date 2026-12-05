/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
   Public License. The full license is in the file LICENSE, distributed with
   this software. */
#pragma once
#include <limits>
#include <vector>

#include <QPainterPath>
#include <QRect>
#include <QString>

#include "meta_qt/ui/theme.hpp"

class QPainter;

namespace meta::qt::industrial
{

/** @brief Geometry of one slider row.
 *
 * The rail is the whole row, a rounded field with the label at its left end
 * and the value at its right end, both over the fill. Shared so the float and
 * int sliders cannot drift apart. Every measurement keys off the row's own
 * width, never the window's.
 */
struct SliderGeometry
{
  QRect label;      ///< room for the label, up to the right end of the value
  QRect rail;       ///< the field the fill and level mark sit in
  QRect fill;       ///< tinted part of the rail, left of the mark
  QRect thumb;      ///< the level mark, at its resting width
  QRect field;      ///< value readout, inside the rail at its right end
  qreal fill_w = 0; ///< fill width to the sub-pixel, so a glide never steps

  static SliderGeometry compute(const Theme &theme,
                                int          width,
                                int          height,
                                qreal        norm);
};

/// What the shared painter needs to know about the row's current state.
struct SliderVisual
{
  QString     label;
  std::string category; ///< selects the group accent for the rail fill
  bool        modified = false;
  bool        locked = false;

  /** @brief The range has no usable limits, so the thumb is a rate handle.
   *
   * Changes what the rail means. A bounded rail fills from its left edge to
   * the thumb, because the thumb's position *is* the value. An unbounded one
   * has no such position to fill towards: the thumb rests at the centre and
   * reports drag distance, so a fill would be claiming a proportion that does
   * not exist.
   */
  bool unbounded = false;

  /// Drag in progress.
  bool dragging = false;

  /// How far the pointer's arrival has eased in, 0..1. See SliderHighlight.
  qreal hover = 0.0;

  /// How far a drag has eased in, 0..1.
  qreal drag = 0.0;

  /** @brief Where the value's digits are, for a level mark to step back in
   * as it does over the label. Empty: over the label only.
   *
   * A range row's value holds two numbers, so its marks run into them far
   * more often than a slider row's one mark runs into its one number.
   */
  QRect value_zone;
};

/** @brief Paint the field, the fill, the level mark and the label.
 *
 * The value field is a real QLineEdit owned by the control, so it is not
 * painted here, only measured.
 *
 * Elision is the caller's job because it needs the control's tooltip; pass a
 * label that already fits.
 */
void paint_slider_row(QPainter             &painter,
                      const Theme          &theme,
                      const SliderGeometry &geometry,
                      const SliderVisual   &visual,
                      int                   height);

/// One end of a range row: where its level mark is and how awake it is.
struct RangeMark
{
  qreal edge = 0.0;  ///< from the rail's left, as SliderGeometry::fill_w
  qreal hover = 0.0; ///< the pointer would grab this end, eased 0..1
  qreal drag = 0.0;  ///< this end is being dragged, eased 0..1
};

/// A bar of a range row's histogram, in the rail's coordinates.
struct HistogramBin
{
  qreal left = 0.0;       ///< from the rail's left
  qreal right = 0.0;      ///< from the rail's left
  qreal height = 0.0;     ///< 0..1 of the room in the field
  bool  selected = false; ///< inside the range
};

/** @brief Paint a range row: a slider row whose tint spans [low, high].
 *
 * The same field, border, label and level marks as paint_slider_row(), with
 * a mark at each end. `geometry` gives the rail and the label (its own fill
 * is ignored), `visual` the row's hover and drag. The histogram, if any, is
 * drawn faintly over the tint and under the marks. The value is the caller's
 * to draw, like a slider's value field.
 */
void paint_range_row(QPainter                        &painter,
                     const Theme                     &theme,
                     const SliderGeometry            &geometry,
                     const SliderVisual              &visual,
                     const RangeMark                 &low,
                     const RangeMark                 &high,
                     const std::vector<HistogramBin> &histogram);

/** @brief The part of the row that belongs to the value: its digits, and the
 * gap that keeps the label off them, over the rail's full height.
 *
 * At rest the value field lets the pointer through, so a press here grabs the
 * rail like anywhere else. Only a double-click here opens the field for typing;
 * elsewhere on the row it resets the value.
 */
QRect value_zone(const Theme          &theme,
                 const SliderGeometry &geometry,
                 const QFont          &value_font,
                 const QString        &value_text);

/** @brief Width the label may take without running into the value.
 *
 * The value is right-aligned in its field and usually short, so the label
 * may run on under the empty part of the field, up to the value_zone().
 */
int label_room(const Theme          &theme,
               const SliderGeometry &geometry,
               const QFont          &value_font,
               const QString        &value_text);

/** @brief True when a rail can meaningfully represent the range [lo, hi].
 *
 * A bound of FLT_MAX or INT_MAX does not mean "a very wide slider", it means
 * "no limit". A rail a couple of hundred pixels wide cannot show that: every
 * value a user would type lands in the first pixel, and a drag moves the value
 * by astronomical steps.
 *
 * This used to gate can_render(), so those rows fell through to stock. That
 * fixed the drag but cost more than it bought: it hit 197 rows, 86 of them the
 * Seed that sits near the top of nearly every node, so almost every panel grew
 * a stock row among the industrial ones. The sliders now carry their own
 * unbounded mode instead, and this selects between the two.
 *
 * The sentinel test deliberately matches stock's `is_range_bounded()` exactly,
 * against the type's own limits. A looser threshold would leave a gap where a
 * merely huge range counted as unbounded here but bounded there, so the two
 * designs would disagree about which control a row gets.
 *
 * Note a half-open range still lands here: Seed is [0, INT_MAX], and a lower
 * bound alone cannot give the rail a span. The real bound is still enforced,
 * it just clamps the value rather than positioning the thumb.
 */
template <typename T> bool has_usable_range(T lo, T hi)
{
  // Written as a positive test so a NaN bound falls out here rather than
  // passing an inverted comparison.
  if (!(hi > lo)) return false;

  return lo > std::numeric_limits<T>::lowest() &&
         hi < std::numeric_limits<T>::max();
}

/// Stylesheet for a value field, following the theme and row state.
QString field_stylesheet(const Theme &theme,
                         bool         editing,
                         bool         modified,
                         bool         locked);

/** @brief Stylesheet for a slider's value field.
 *
 * At rest the value is only a number inside the rail, with no box of its own.
 * Being typed in it becomes a field, with the accent around it.
 */
QString slider_value_stylesheet(const Theme &theme,
                                bool         editing,
                                bool         modified,
                                bool         locked);

/**
 * The value field's font, a pixel smaller at a time until @p text fits in
 * @p field_width. Long readouts (engineering notation, many decimals) then
 * stay whole instead of being cut off by the fixed-width field.
 */
QFont fitted_field_font(const QString &text, int field_width);

} // namespace meta::qt::industrial
