/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
   Public License. The full license is in the file LICENSE, distributed with
   this software. */
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "meta_qt/ui/theme.hpp"
#include <QWidget>
#include <glm/glm.hpp>

class QLineEdit;

namespace meta::qt
{

namespace industrial
{
class SliderHighlight;
}

struct HistogramData
{
  std::vector<float> x;
  std::vector<float> y;
};

// Horizontal range bar with two draggable handles.
// value.x = low handle, value.y = high handle.
// Invariant: value.x <= value.y, both clamped to [domain_min, domain_max].
//
// With a theme (set_theme(), the industrial design) the bar is drawn and
// driven like an industrial slider row: one rounded field with the label
// inside it and the value "low – high" at its right end, tinted between the
// two ends, with a level mark at each. A press anywhere moves the nearer end,
// a double-click on a number types it, a double-click elsewhere resets to the
// default. Without one it is the plain track with two handles.

class RangeBar : public QWidget
{
  Q_OBJECT

public:
  RangeBar(glm::vec2 &value,
           float      domain_min,
           float      domain_max,
           int        decimals,
           QWidget   *parent = nullptr);

  void set_value(glm::vec2 v);
  void set_theme(const Theme &theme);
  void set_histogram(const std::vector<float> &x, const std::vector<float> &y);

  /// The attribute's label, drawn inside the field with a theme.
  void set_label(const QString &label);

  /// The attribute's category, for its group accent.
  void set_category(const std::string &category);

  /// Where a double-click resets to; also tells a modified value apart.
  void set_default_value(glm::vec2 v);

  static constexpr float PPU_MULT_FINE = 10.f;

Q_SIGNALS:
  void value_changed(glm::vec2 v);
  void drag_ended(glm::vec2 v);

protected:
  void paintEvent(QPaintEvent *) override;
  void mousePressEvent(QMouseEvent *e) override;
  void mouseMoveEvent(QMouseEvent *e) override;
  void mouseReleaseEvent(QMouseEvent *e) override;
  void mouseDoubleClickEvent(QMouseEvent *e) override;
  void enterEvent(QEnterEvent *e) override;
  void leaveEvent(QEvent *) override;
  void wheelEvent(QWheelEvent *e) override;
  void resizeEvent(QResizeEvent *e) override;
  void changeEvent(QEvent *e) override;
  bool eventFilter(QObject *watched, QEvent *event) override;

private:
  Theme theme_;
  bool  industrial_ = false;
  enum class Handle
  {
    None,
    Low,
    High,
    Track
  };

  QRect  track_rect() const;
  float  canvas_to_value(int px) const;
  int    value_to_canvas(float v) const;
  Handle hit_test(const QPoint &pos) const;
  void   apply_drag(const QPoint         &pos,
                    Qt::KeyboardModifiers mods = Qt::NoModifier);
  void   clamp_and_order();

  // --- with a theme
  void    paint_row(QPainter &p);
  qreal   to_norm(float v) const;
  float   from_norm(qreal t) const;
  qreal   press_norm(int x) const;      ///< where a press at x puts an end
  Handle  nearer_end(qreal norm) const; ///< what a press at norm moves
  void    move_end(float v);            ///< the dragged end, crossing over
  void    drag_end_to(int x, Qt::KeyboardModifiers mods);
  void    commit(glm::vec2 v); ///< one whole edit: both signals
  bool    is_modified() const;
  void    refresh_value(); ///< the value field at rest: both numbers
  void    set_hovered_end(Handle end);
  void    set_dragged_end(Handle end);
  QString number_text(float v) const;
  QString value_text() const;
  QFont   value_font() const;
  Handle  number_at(const QPoint &pos) const; ///< which number is under pos
  QRect   number_rect(Handle end) const;
  void    open_editor(Handle end);
  void    close_editor();

  glm::vec2 &value_;
  float      domain_min_, domain_max_;
  int        decimals_;

  Handle drag_handle_ = Handle::None;
  Handle hovered_handle_ = Handle::None;
  int    drag_anchor_px_ = 0;    // cursor x at drag start
  float  drag_low_start_ = 0.f;  // value.x at drag start (Track drag)
  float  drag_high_start_ = 0.f; // value.y at drag start (Track drag)

  std::vector<float> hist_x_;
  std::vector<float> hist_y_;
  bool               hist_provided_ = false; // set_histogram was called

  // --- with a theme
  QString                  label_;
  std::string              category_;
  std::optional<glm::vec2> default_value_;
  float                    drag_end_start_ = 0.f; // dragged end at press
  glm::vec2                value_before_press_{0.f};
  Handle                   press_number_ = Handle::None; // press on a number
  Handle                   editing_ = Handle::None;      // number being typed
  QLineEdit               *editor_ = nullptr;

  industrial::SliderHighlight *row_highlight_ = nullptr;
  industrial::SliderHighlight *low_highlight_ = nullptr;
  industrial::SliderHighlight *high_highlight_ = nullptr;

  static constexpr int pad_h_ = 10;   // horizontal padding (handle overhang)
  static constexpr int pad_v_ = 8;    // vertical padding
  static constexpr int handle_w_ = 6; // half-width of a handle rect
  static constexpr int track_h_ = 8;  // track height
};

} // namespace meta::qt
