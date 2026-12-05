/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
   Public License. The full license is in the file LICENSE, distributed with
   this software. */
#include "meta_qt/designs/industrial/slider_chrome.hpp"

#include <algorithm>
#include <cmath>

#include <QFontMetrics>
#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>

namespace meta::qt::industrial
{

SliderGeometry SliderGeometry::compute(const Theme &theme,
                                       int          width,
                                       int          height,
                                       qreal        norm)
{
  const Metrics &m = theme.metrics;

  SliderGeometry g;

  // The narrow branch keys off this row's own width, not the window's.
  const int field_width = width < m.narrow_threshold
                              ? m.value_field_width_narrow
                              : m.value_field_width;

  g.rail = QRect(0,
                 (height - m.slider_height) / 2,
                 std::max(0, width),
                 m.slider_height);

  const int   mark_width = std::max(1, int(std::round(m.level_mark_width)));
  const int   travel = std::max(0, g.rail.width() - mark_width);
  const qreal mark_x = g.rail.x() + std::clamp(norm, 0.0, 1.0) * travel;

  g.thumb = QRect(int(std::round(mark_x)),
                  g.rail.y() + int(m.level_mark_inset),
                  mark_width,
                  std::max(0, m.slider_height - 2 * int(m.level_mark_inset)));

  g.fill_w = std::clamp(mark_x + 0.5 * mark_width - g.rail.x(),
                        0.0,
                        qreal(g.rail.width()));
  g.fill = QRect(g.rail.x(),
                 g.rail.y(),
                 int(std::round(g.fill_w)),
                 g.rail.height());

  g.field = QRect(g.rail.right() + 1 - m.slider_value_inset - field_width,
                  (height - m.slider_value_height) / 2,
                  field_width,
                  m.slider_value_height);

  // up to the right end of the value; label_room() keeps it off the digits
  g.label = QRect(m.slider_label_inset,
                  0,
                  std::max(0, g.field.right() - m.slider_label_inset),
                  height);

  return g;
}

QRect value_zone(const Theme          &theme,
                 const SliderGeometry &geometry,
                 const QFont          &value_font,
                 const QString        &value_text)
{
  const Metrics &m = theme.metrics;

  // the border and padding of slider_value_stylesheet, then the text
  const int text_left = geometry.field.right() - 1 - m.value_field_padding -
                        QFontMetrics(value_font).horizontalAdvance(value_text);

  return QRect(QPoint(text_left - m.gap, geometry.rail.top()),
               QPoint(geometry.field.right(), geometry.rail.bottom()));
}

int label_room(const Theme          &theme,
               const SliderGeometry &geometry,
               const QFont          &value_font,
               const QString        &value_text)
{
  const QRect zone = value_zone(theme, geometry, value_font, value_text);

  return std::clamp(zone.left() - geometry.label.left(),
                    0,
                    geometry.label.width());
}

namespace
{

/// The field's surface, lifting under the pointer. Returns its outline.
QPainterPath paint_field(QPainter     &painter,
                         const Theme  &theme,
                         const QRectF &field,
                         qreal         hover,
                         qreal         drag)
{
  const Metrics &m = theme.metrics;

  QPainterPath shape;
  shape.addRoundedRect(field, m.slider_radius, m.slider_radius);

  painter.setPen(Qt::NoPen);
  painter.setBrush(blend(theme.field,
                         theme.field_hover,
                         theme.slider_field_hover * std::max(hover, drag)));
  painter.drawPath(shape);

  return shape;
}

/** @brief The accent thinned into the field, between `from` and `to` (from
 * the field's left). Light enough for the label to cross it unnoticed.
 */
void paint_level_tint(QPainter           &painter,
                      const Theme        &theme,
                      const QRectF       &field,
                      const SliderVisual &visual,
                      qreal               from,
                      qreal               to,
                      qreal               hover,
                      qreal               drag)
{
  if (to <= from) return;

  const QColor tint = blend(theme.level_tint_color(visual.category),
                            theme.group_accent(visual.category),
                            theme.level_tint_hover * hover +
                                theme.level_tint_drag * drag);
  painter.fillRect(
      QRectF(field.left() + from, field.top(), to - from, field.height()),
      tint);
}

/** @brief The level mark whose fill ends at `edge` from the field's left:
 * what the eye reads down a column of sliders. It widens while dragged.
 */
void paint_level_mark(QPainter             &painter,
                      const Theme          &theme,
                      const QRectF         &field,
                      const SliderGeometry &geometry,
                      const SliderVisual   &visual,
                      qreal                 edge,
                      qreal                 hover,
                      qreal                 drag)
{
  const Metrics &m = theme.metrics;

  const qreal w = m.level_mark_width +
                  (m.level_mark_width_drag - m.level_mark_width) * drag;
  const qreal inset = m.level_mark_inset +
                      (m.level_mark_inset_drag - m.level_mark_inset) * drag;
  const qreal x = std::clamp(field.left() + edge - 0.5 * w,
                             field.left() + m.level_mark_margin,
                             field.right() - m.level_mark_margin - w);

  // A mark inside the label would strike a letter through, so at rest it
  // steps back there; the edge of the tint still shows the level.
  const qreal label_end = geometry.label.left() +
                          QFontMetricsF(row_label_font())
                              .horizontalAdvance(visual.label);
  const bool over_label = x + w > geometry.label.left() - m.level_mark_margin &&
                          x < label_end + m.level_mark_margin;
  const bool over_value = !visual.value_zone.isEmpty() &&
                          x + w > visual.value_zone.left() &&
                          x < visual.value_zone.right() + 1;
  const qreal rest = over_label || over_value ? theme.level_mark_alpha_label
                                              : theme.level_mark_alpha;
  const qreal alpha = visual.locked
                          ? theme.locked_level_mark_alpha
                          : rest +
                                (theme.level_mark_alpha_hover - rest) * hover;

  QColor mark = theme.group_accent(visual.category);
  mark.setAlphaF(float(alpha + (1.0 - alpha) * drag));
  painter.setPen(Qt::NoPen);
  painter.setBrush(mark);
  painter.drawRoundedRect(
      QRectF(x, field.top() + inset, w, field.height() - 2.0 * inset),
      0.5 * w,
      0.5 * w);
}

/// The field's outline, lifting under the pointer and leaning into the
/// accent while dragged. Last, so the fill does not cover its inner half.
void paint_field_border(QPainter           &painter,
                        const Theme        &theme,
                        const QPainterPath &shape,
                        const SliderVisual &visual,
                        qreal               hover,
                        qreal               drag)
{
  const QColor border = blend(blend(theme.slider_field_border,
                                    theme.field_border_hover,
                                    theme.slider_border_hover * hover),
                              theme.group_accent(visual.category),
                              theme.slider_border_drag * drag);
  painter.setPen(QPen(border, 1.0));
  painter.setBrush(Qt::NoBrush);
  painter.drawPath(shape);
}

/// The label, over the fill. Text is the only thing state may change.
void paint_label(QPainter             &painter,
                 const Theme          &theme,
                 const SliderGeometry &geometry,
                 const SliderVisual   &visual)
{
  painter.setFont(row_label_font());
  painter.setPen(theme.state_ink(visual.modified, visual.locked));
  painter.drawText(geometry.label,
                   Qt::AlignLeft | Qt::AlignVCenter,
                   visual.label);
}

} // namespace

void paint_slider_row(QPainter             &painter,
                      const Theme          &theme,
                      const SliderGeometry &geometry,
                      const SliderVisual   &visual,
                      int)
{
  if (geometry.rail.width() <= 0) return;

  painter.save();
  painter.setRenderHint(QPainter::Antialiasing, true);

  const Metrics &m = theme.metrics;

  // A locked row fades as a whole, apart from its label: the label already
  // has its own locked ink.
  const qreal opacity = painter.opacity();
  if (visual.locked) painter.setOpacity(opacity * theme.locked_slider_alpha);

  // A locked row does not answer the pointer.
  const qreal hover = visual.locked ? 0.0 : std::clamp(visual.hover, 0.0, 1.0);
  const qreal drag = visual.locked ? 0.0 : std::clamp(visual.drag, 0.0, 1.0);

  const QRectF field = QRectF(geometry.rail).adjusted(0.5, 0.5, -0.5, -0.5);
  const QPainterPath shape = paint_field(painter, theme, field, hover, drag);

  painter.setClipPath(shape);

  if (!visual.unbounded)
  {
    // --- fill up to the value, and the level mark where it is
    paint_level_tint(painter,
                     theme,
                     field,
                     visual,
                     0.0,
                     geometry.fill_w,
                     hover,
                     drag);
    paint_level_mark(painter,
                     theme,
                     field,
                     geometry,
                     visual,
                     geometry.fill_w,
                     hover,
                     drag);
  }
  else if (std::max(hover, drag) > 0.0)
  {
    // No proportion to show, so no fill. Under the pointer the rest point of
    // the drag shows instead, as the mark.
    const qreal w = m.level_mark_width +
                    (m.level_mark_width_drag - m.level_mark_width) * drag;
    const qreal inset = m.level_mark_inset +
                        (m.level_mark_inset_drag - m.level_mark_inset) * drag;

    QColor mark = theme.group_accent(visual.category);
    mark.setAlphaF(float(std::max(theme.level_mark_alpha_hover * hover, drag)));
    painter.setBrush(mark);
    painter.drawRoundedRect(QRectF(field.center().x() - 0.5 * w,
                                   field.top() + inset,
                                   w,
                                   field.height() - 2.0 * inset),
                            0.5 * w,
                            0.5 * w);
  }

  painter.setClipping(false);
  paint_field_border(painter, theme, shape, visual, hover, drag);
  painter.setOpacity(opacity);
  paint_label(painter, theme, geometry, visual);

  painter.restore();
}

void paint_range_row(QPainter                        &painter,
                     const Theme                     &theme,
                     const SliderGeometry            &geometry,
                     const SliderVisual              &visual,
                     const RangeMark                 &low,
                     const RangeMark                 &high,
                     const std::vector<HistogramBin> &histogram)
{
  if (geometry.rail.width() <= 0) return;

  painter.save();
  painter.setRenderHint(QPainter::Antialiasing, true);

  const Metrics &m = theme.metrics;

  // Locked, or switched off: the row fades as a whole and does not answer
  // the pointer, as a slider row does.
  const qreal opacity = painter.opacity();
  if (visual.locked) painter.setOpacity(opacity * theme.locked_slider_alpha);

  auto awake = [&](qreal t)
  { return visual.locked ? 0.0 : std::clamp(t, 0.0, 1.0); };
  const qreal hover = awake(visual.hover);
  const qreal drag = awake(visual.drag);

  const QRectF field = QRectF(geometry.rail).adjusted(0.5, 0.5, -0.5, -0.5);
  const QPainterPath shape = paint_field(painter, theme, field, hover, drag);

  painter.setClipPath(shape);

  paint_level_tint(painter,
                   theme,
                   field,
                   visual,
                   low.edge,
                   high.edge,
                   hover,
                   drag);

  // --- histogram: faint bars up from the bottom of the field, as tall as
  // the level marks at most, in the accent where they are in the range
  if (!histogram.empty())
  {
    const qreal room = field.height() - m.level_mark_inset;

    QColor outside = theme.ink_primary;
    outside.setAlphaF(float(theme.histogram_alpha));
    QColor inside = theme.group_accent(visual.category);
    inside.setAlphaF(float(theme.histogram_alpha_selected));

    // pixel-aligned, so neighbouring bars do not leave seams between them
    painter.setRenderHint(QPainter::Antialiasing, false);
    for (const HistogramBin &bin : histogram)
    {
      const qreal h = std::clamp(bin.height, 0.0, 1.0) * room;
      painter.fillRect(QRectF(field.left() + bin.left,
                              field.bottom() - h,
                              bin.right - bin.left,
                              h),
                       bin.selected ? inside : outside);
    }
    painter.setRenderHint(QPainter::Antialiasing, true);
  }

  // the end that is more awake on top, where the two meet
  const bool  low_on_top = low.hover + low.drag > high.hover + high.drag;
  const auto &under = low_on_top ? high : low;
  const auto &over = low_on_top ? low : high;
  for (const RangeMark *mark : {&under, &over})
    paint_level_mark(painter,
                     theme,
                     field,
                     geometry,
                     visual,
                     mark->edge,
                     awake(mark->hover),
                     awake(mark->drag));

  painter.setClipping(false);
  paint_field_border(painter, theme, shape, visual, hover, drag);
  painter.setOpacity(opacity);
  paint_label(painter, theme, geometry, visual);

  painter.restore();
}

QString field_stylesheet(const Theme &theme,
                         bool         editing,
                         bool         modified,
                         bool         locked)
{
  const QColor bg = editing ? theme.field_editing : theme.field;
  const QColor border = editing ? theme.accent : theme.field_border;

  return QString("QLineEdit {"
                 " background: %1;"
                 " border: 1px solid %2;"
                 " border-radius: %3px;"
                 " color: %4;"
                 " padding-right: %5px;"
                 "}")
      .arg(bg.name())
      .arg(border.name())
      .arg(theme.metrics.radius)
      .arg(theme.state_ink(modified, locked).name())
      .arg(theme.metrics.value_field_padding);
}

QString slider_value_stylesheet(const Theme &theme,
                                bool         editing,
                                bool         modified,
                                bool         locked)
{
  const Metrics &m = theme.metrics;

  if (!editing)
    return QString("QLineEdit {"
                   " background: transparent;"
                   " border: 1px solid transparent;"
                   " border-radius: %1px;"
                   " color: %2;"
                   " padding-right: %3px;"
                   "}")
        .arg(m.slider_value_radius)
        .arg(theme.state_ink(modified, locked).name())
        .arg(m.value_field_padding);

  return QString("QLineEdit {"
                 " background: %1;"
                 " border: 1px solid %2;"
                 " border-radius: %3px;"
                 " color: %4;"
                 " padding-right: %5px;"
                 "}")
      .arg(theme.field_editing.name())
      .arg(theme.accent.name())
      .arg(m.slider_value_radius)
      .arg(theme.state_ink(modified, locked).name())
      .arg(m.value_field_padding);
}

QFont fitted_field_font(const QString &text, int field_width)
{
  QFont font = mono_font(13);

  // the border and padding-right of field_stylesheet, and a pixel of air
  const int room = field_width - 7;

  while (font.pixelSize() > 9 &&
         QFontMetrics(font).horizontalAdvance(text) > room)
    font.setPixelSize(font.pixelSize() - 1);

  return font;
}

} // namespace meta::qt::industrial
