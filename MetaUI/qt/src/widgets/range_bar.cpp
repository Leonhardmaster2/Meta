/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
   Public License. The full license is in the file LICENSE, distributed with
   this software. */
#include <algorithm>
#include <cmath>
#include <utility>

#include "meta_qt/designs/industrial/slider_chrome.hpp"
#include "meta_qt/designs/industrial/slider_highlight.hpp"
#include "meta_qt/ui/number_format.hpp"
#include "meta_qt/ui/theme.hpp"
#include <QEnterEvent>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QWheelEvent>

#include "meta_qt/widgets/range_bar.hpp"

namespace meta::qt
{

namespace
{

/// One wheel notch moves an end by this share of the domain, as one moves a
/// slider row by this share of its rail.
constexpr qreal kWheelStep = 0.01;

/// Below this the value counts as its default, as for a slider row.
constexpr float kModifiedEpsilon = 1e-4f;

/// Between the two numbers of the value, with a space either side.
constexpr char16_t kRangeDash = 0x2013;

/** @brief Bin `i` of `n` in value space: its center and its two edges.
 *
 * Uniform spacing over the domain when `x` does not match the bins. Edges sit
 * halfway to the neighbouring centers.
 */
struct BinSpan
{
  float center, left, right;
};

BinSpan bin_span(const std::vector<float> &x,
                 int                       n,
                 int                       i,
                 float                     domain_min,
                 float                     domain_max)
{
  const bool use_x = static_cast<int>(x.size()) == n;
  auto       center = [&](int k)
  {
    return use_x ? x[static_cast<size_t>(k)]
                 : domain_min +
                       (float(k) + 0.5f) / float(n) * (domain_max - domain_min);
  };

  const float cm = center(i);
  if (n == 1) return {cm, domain_min, domain_max};
  if (i == 0)
  {
    const float e1 = 0.5f * (cm + center(1));
    return {cm, cm - (e1 - cm), e1};
  }
  if (i == n - 1)
  {
    const float e0 = 0.5f * (center(i - 1) + cm);
    return {cm, e0, cm + (cm - e0)};
  }
  return {cm, 0.5f * (center(i - 1) + cm), 0.5f * (cm + center(i + 1))};
}

} // namespace

RangeBar::RangeBar(glm::vec2 &value,
                   float      domain_min,
                   float      domain_max,
                   int        decimals,
                   QWidget   *parent)
    : QWidget(parent),
      value_(value),
      domain_min_(domain_min),
      domain_max_(domain_max),
      decimals_(decimals)
{
  setFixedHeight(44);
  setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  setMouseTracking(true);
}

void RangeBar::apply_drag(const QPoint &pos, Qt::KeyboardModifiers mods)
{
  float ppu = float(track_rect().width()) / (domain_max_ - domain_min_);

  if (mods & Qt::ControlModifier)
  {
    ppu *= PPU_MULT_FINE;
  }
  else if (mods & Qt::ShiftModifier)
  {
    ppu /= PPU_MULT_FINE;
  }

  const int   dx = pos.x() - drag_anchor_px_;
  const float dv = float(dx) / ppu;
  const float span = drag_high_start_ - drag_low_start_;

  switch (drag_handle_)
  {
  case Handle::Low:
    value_.x = std::clamp(drag_low_start_ + dv, domain_min_, value_.y);
    break;

  case Handle::High:
    value_.y = std::clamp(drag_high_start_ + dv, value_.x, domain_max_);
    break;

  case Handle::Track:
  {
    // Shift the whole range, clamping at both edges while preserving span.
    float lo = drag_low_start_ + dv;
    float hi = drag_high_start_ + dv;

    if (lo < domain_min_)
    {
      lo = domain_min_;
      hi = lo + span;
    }

    if (hi > domain_max_)
    {
      hi = domain_max_;
      lo = hi - span;
    }

    value_.x = lo;
    value_.y = hi;
    break;
  }

  default: return;
  }

  update();
  Q_EMIT value_changed(value_);
}

float RangeBar::canvas_to_value(int px) const
{
  const QRect tr = track_rect();
  const float t = float(px - tr.left()) / float(tr.width());
  return domain_min_ + std::clamp(t, 0.f, 1.f) * (domain_max_ - domain_min_);
}

void RangeBar::clamp_and_order()
{
  value_.x = std::clamp(value_.x, domain_min_, domain_max_);
  value_.y = std::clamp(value_.y, domain_min_, domain_max_);
  if (value_.x > value_.y) std::swap(value_.x, value_.y);
}

RangeBar::Handle RangeBar::hit_test(const QPoint &pos) const
{
  const int lx = value_to_canvas(value_.x);
  const int hx = value_to_canvas(value_.y);
  const int ht = track_h_ + 6; // match drawn handle height
  const int cy = track_rect().center().y();

  // Check handles first (priority over track).
  if (std::abs(pos.x() - lx) <= handle_w_ + 2 &&
      std::abs(pos.y() - cy) <= ht / 2)
    return Handle::Low;

  if (std::abs(pos.x() - hx) <= handle_w_ + 2 &&
      std::abs(pos.y() - cy) <= ht / 2)
    return Handle::High;

  // Check filled track segment (drag whole range).
  if (pos.x() >= lx && pos.x() <= hx &&
      std::abs(pos.y() - cy) <= track_h_ / 2 + 2)
    return Handle::Track;

  return Handle::None;
}

void RangeBar::enterEvent(QEnterEvent *e)
{
  if (industrial_)
  {
    row_highlight_->set_hovered(true);
    if (drag_handle_ == Handle::None)
      set_hovered_end(nearer_end(press_norm(int(e->position().x()))));
  }

  QWidget::enterEvent(e);
}

void RangeBar::leaveEvent(QEvent *)
{
  if (industrial_)
  {
    row_highlight_->set_hovered(false);
    set_hovered_end(Handle::None);
    return;
  }

  hovered_handle_ = Handle::None;
  update();
}

void RangeBar::mouseMoveEvent(QMouseEvent *e)
{
  if (industrial_)
  {
    if (drag_handle_ != Handle::None)
      drag_end_to(e->pos().x(), e->modifiers());
    else
      set_hovered_end(nearer_end(press_norm(e->pos().x())));
    return;
  }

  if (drag_handle_ != Handle::None)
  {
    apply_drag(e->pos(), e->modifiers());
  }
  else
  {
    const Handle prev = hovered_handle_;
    hovered_handle_ = hit_test(e->pos());
    setCursor(hovered_handle_ != Handle::None ? Qt::SizeHorCursor
                                              : Qt::ArrowCursor);
    if (hovered_handle_ != prev) update();
  }
}

void RangeBar::mousePressEvent(QMouseEvent *e)
{
  if (e->button() != Qt::LeftButton) return;

  if (industrial_)
  {
    // First, so a number still being typed is committed before anything is
    // measured.
    setFocus(Qt::MouseFocusReason);

    // Measured before the press moves anything, and the value kept, in case
    // this press turns out to begin a double-click.
    press_number_ = number_at(e->pos());
    value_before_press_ = value_;

    // The nearer end follows the pointer from here, as a slider row's value
    // does. Without Ctrl or Shift it first jumps to where the press landed;
    // with them it holds and the drag is finer or coarser.
    const qreal t = press_norm(e->pos().x());
    set_dragged_end(nearer_end(t));
    drag_anchor_px_ = e->pos().x();

    if (!(e->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier)))
    {
      move_end(from_norm(t));
      update();
      Q_EMIT value_changed(value_);
    }

    drag_end_start_ = drag_handle_ == Handle::Low ? value_.x : value_.y;
    return;
  }

  drag_handle_ = hit_test(e->pos());
  drag_anchor_px_ = e->pos().x();
  drag_low_start_ = value_.x;
  drag_high_start_ = value_.y;

  if (drag_handle_ != Handle::None) setCursor(Qt::SizeHorCursor);
}

void RangeBar::mouseReleaseEvent(QMouseEvent *e)
{
  if (e->button() != Qt::LeftButton || drag_handle_ == Handle::None) return;

  if (industrial_)
  {
    drag_end_to(e->pos().x(), e->modifiers());
    set_dragged_end(Handle::None);
    if (underMouse()) set_hovered_end(nearer_end(press_norm(e->pos().x())));
    Q_EMIT drag_ended(value_);
    return;
  }

  apply_drag(e->pos(), e->modifiers());
  drag_handle_ = Handle::None;
  setCursor(Qt::ArrowCursor);
  Q_EMIT drag_ended(value_);
  update();
}

void RangeBar::mouseDoubleClickEvent(QMouseEvent *e)
{
  if (!industrial_ || e->button() != Qt::LeftButton)
  {
    QWidget::mouseDoubleClickEvent(e);
    return;
  }

  set_dragged_end(Handle::None);

  if (press_number_ != Handle::None)
  {
    // Double-click on a number types it. The first click jumped an end to
    // where it landed, so put back what was there before opening the field:
    // typing starts from the number the user was looking at.
    const Handle end = press_number_;
    commit(value_before_press_);
    open_editor(end);
    e->accept();
    return;
  }

  // Elsewhere, back to the default, when the host gave one.
  if (default_value_) commit(*default_value_);
  e->accept();
}

void RangeBar::wheelEvent(QWheelEvent *e)
{
  // Only with the focus, as on every row: scrolling the panel must not change
  // whatever value sits under the pointer.
  if (!industrial_ || !hasFocus())
  {
    e->ignore();
    return;
  }

  const int steps = e->angleDelta().y() / 120;
  if (steps == 0)
  {
    e->ignore();
    return;
  }

  qreal scale = 1.0;
  if (e->modifiers() & Qt::ControlModifier)
    scale /= PPU_MULT_FINE;
  else if (e->modifiers() & Qt::ShiftModifier)
    scale *= PPU_MULT_FINE;

  const float dv = float(steps * kWheelStep * scale) *
                   (domain_max_ - domain_min_);

  glm::vec2 v = value_;
  if (nearer_end(press_norm(int(e->position().x()))) == Handle::Low)
    v.x = std::clamp(v.x + dv, domain_min_, v.y);
  else
    v.y = std::clamp(v.y + dv, v.x, domain_max_);

  commit(v);
  e->accept();
}

bool RangeBar::eventFilter(QObject *watched, QEvent *event)
{
  if (watched == editor_)
  {
    if (event->type() == QEvent::KeyPress &&
        static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape)
    {
      editing_ = Handle::None; // drop what was typed
      close_editor();
      return true;
    }

    // Clicked away. Queued, so a commit editingFinished() makes on the same
    // focus change still finds which number was being typed.
    if (event->type() == QEvent::FocusOut)
      QMetaObject::invokeMethod(
          this,
          [this]()
          {
            if (editor_->hasFocus()) return; // opened again meanwhile
            editing_ = Handle::None;
            close_editor();
          },
          Qt::QueuedConnection);
  }

  return QWidget::eventFilter(watched, event);
}

void RangeBar::paintEvent(QPaintEvent *)
{
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing);

  if (industrial_)
  {
    paint_row(p);
    return;
  }

  const QRect tr = track_rect();
  const float lo = isEnabled() ? value_.x : domain_min_;
  const float hi = isEnabled() ? value_.y : domain_max_;
  const int   lx = value_to_canvas(lo);
  const int   hx = value_to_canvas(hi);

  // Track background
  p.setPen(Qt::NoPen);
  p.setBrush(palette().color(QPalette::Mid));
  p.drawRoundedRect(tr, 3, 3);

  // Filled section between handles
  if (hx > lx)
  {
    QRect filled(lx, tr.top(), hx - lx, tr.height());
    p.setBrush(palette().color(QPalette::Highlight).darker(110));
    p.drawRect(filled);
  }

  // Histogram — drawn after the track so the track does not cover it. Bins go
  // through value_to_canvas() like the handles, so the bin under a handle
  // corresponds to that handle's value.
  const float ymax = hist_y_.empty()
                         ? 0.f
                         : *std::max_element(hist_y_.begin(), hist_y_.end());
  if (ymax > 0.f)
  {
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setPen(Qt::NoPen);

    const int n = static_cast<int>(hist_y_.size());

    QColor c_out = palette().color(QPalette::Text);
    c_out.setAlpha(110);
    QColor c_in = palette().color(QPalette::Highlight);
    c_in.setAlpha(180);

    for (int i = 0; i < n; ++i)
    {
      const BinSpan bin = bin_span(hist_x_, n, i, domain_min_, domain_max_);

      const int x0 = value_to_canvas(bin.left);
      const int x1 = std::max(value_to_canvas(bin.right), x0 + 1);

      const float h = (hist_y_[static_cast<size_t>(i)] / ymax) *
                      float(rect().height());
      const bool in_sel = bin.center >= value_.x && bin.center <= value_.y;
      p.setBrush(in_sel ? c_in : c_out);
      p.drawRect(QRectF(x0, rect().bottom() - h, x1 - x0, h));
    }

    p.setRenderHint(QPainter::Antialiasing, true);
  }
  else if (hist_provided_)
  {
    // A provider ran but produced nothing (empty or flat input) — say so
    // instead of being indistinguishable from a broken widget.
    QColor c = palette().color(QPalette::Text);
    c.setAlpha(120);
    QFont f = p.font();
    f.setItalic(true);
    p.setFont(f);
    p.setPen(c);
    p.drawText(QRect(tr.left(), 0, tr.width(), tr.top() - 2),
               Qt::AlignHCenter | Qt::AlignBottom,
               QObject::tr("no histogram data"));
  }

  // Track border
  p.setPen(QPen(palette().color(QPalette::Dark), 1));
  p.setBrush(Qt::NoBrush);
  p.drawRoundedRect(tr, 3, 3);

  // Draw a handle: a rounded rectangle straddling the track vertically,
  // outlined with the text color so it stays visible on the track.
  auto draw_handle = [&](int x, bool hovered, bool dragged)
  {
    const QRect hr(x - handle_w_, tr.top() - 3, handle_w_ * 2, tr.height() + 6);
    p.setPen(QPen(palette().color(QPalette::Dark), 1));
    p.setBrush(dragged   ? palette().color(QPalette::Highlight)
               : hovered ? palette().color(QPalette::Light)
                         : palette().color(QPalette::Button));
    p.drawRoundedRect(hr, 3, 3);
  };

  draw_handle(lx, hovered_handle_ == Handle::Low, drag_handle_ == Handle::Low);
  draw_handle(hx,
              hovered_handle_ == Handle::High,
              drag_handle_ == Handle::High);

  // Labels: low value left of low handle, high value right of high handle,
  // span in the center of the filled section.
  p.setFont(mono_font(12));
  p.setPen(palette().color(QPalette::Text));

  const QString lo_txt = display_float(lo);
  const QString hi_txt = display_float(hi);

  // Low label — left-aligned below the low handle
  p.drawText(QRect(tr.left(), tr.bottom() + 5, tr.width() / 2, 20),
             Qt::AlignLeft | Qt::AlignTop,
             lo_txt);

  // High label — right-aligned below the high handle
  p.drawText(QRect(tr.center().x(), tr.bottom() + 5, tr.width() / 2, 20),
             Qt::AlignRight | Qt::AlignTop,
             hi_txt);
}

void RangeBar::set_value(glm::vec2 v)
{
  value_ = v;
  if (isEnabled()) clamp_and_order();
  refresh_value();
  update();
}

void RangeBar::set_theme(const Theme &theme)
{
  theme_ = theme;
  industrial_ = true;

  // A slider row's height. The histogram, if any, goes inside the field, so
  // nothing is held free above it.
  setFixedHeight(theme_.metrics.row_height);

  // The highlights read the durations through theme_, which keeps its
  // address when the theme is set again.
  if (!row_highlight_)
  {
    row_highlight_ = new industrial::SliderHighlight(*this, theme_.metrics);
    low_highlight_ = new industrial::SliderHighlight(*this, theme_.metrics);
    high_highlight_ = new industrial::SliderHighlight(*this, theme_.metrics);
  }

  if (!editor_)
  {
    // The slider row's value field. At rest it shows both numbers and lets
    // the pointer through to the row; a double-click on a number opens it
    // over that number for typing.
    editor_ = new QLineEdit(this);
    editor_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    editor_->setFrame(false);
    editor_->setFocusPolicy(Qt::NoFocus);
    editor_->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    editor_->installEventFilter(this);

    connect(editor_,
            &QLineEdit::editingFinished,
            this,
            [this]()
            {
              const Handle end = editing_;
              if (end == Handle::None) return;

              bool        ok = false;
              const float typed = editor_->text().toFloat(&ok);
              close_editor();
              if (!ok) return; // reject silently, the value stays

              // The other end holds: a typed number does not push it.
              glm::vec2 v = value_;
              if (end == Handle::Low)
                v.x = std::clamp(typed, domain_min_, v.y);
              else
                v.y = std::clamp(typed, v.x, domain_max_);
              commit(v);
            });
  }

  refresh_value();
  update();
}

void RangeBar::set_histogram(const std::vector<float> &x,
                             const std::vector<float> &y)
{
  this->hist_x_ = x;
  this->hist_y_ = y;
  this->hist_provided_ = true;
  this->update();
}

void RangeBar::set_label(const QString &label)
{
  label_ = label;
  update();
}

void RangeBar::set_category(const std::string &category)
{
  category_ = category;
  update();
}

void RangeBar::set_default_value(glm::vec2 v)
{
  default_value_ = v;
  refresh_value(); // the ink tells a modified value apart
  update();
}

QRect RangeBar::track_rect() const
{
  const int cy = height() / 2 -
                 4; // slight upward bias to leave room for labels
  return QRect(pad_h_, cy - track_h_ / 2, width() - 2 * pad_h_, track_h_);
}

int RangeBar::value_to_canvas(float v) const
{
  const QRect tr = track_rect();
  const float t = (v - domain_min_) / (domain_max_ - domain_min_);
  return tr.left() + int(std::clamp(t, 0.f, 1.f) * float(tr.width()));
}

// --- with a theme: the industrial slider row's field, tinted between two ends

void RangeBar::paint_row(QPainter &p)
{
  using namespace industrial;

  // Switched off, the row shows the whole domain, faded like a locked row.
  const bool      off = !isEnabled();
  const glm::vec2 shown = off ? glm::vec2(domain_min_, domain_max_) : value_;
  const SliderGeometry low_g = SliderGeometry::compute(theme_,
                                                       width(),
                                                       height(),
                                                       to_norm(shown.x));
  const SliderGeometry high_g = SliderGeometry::compute(theme_,
                                                        width(),
                                                        height(),
                                                        to_norm(shown.y));

  const QFont   font = value_font();
  const QString text = value_text();

  SliderVisual visual;
  visual.category = category_;
  visual.modified = is_modified();
  visual.locked = off;
  visual.value_zone = value_zone(theme_, low_g, font, text);
  visual.hover = row_highlight_->hover();
  visual.drag = row_highlight_->drag();

  // the label keeps off the value, as on a slider row
  const QString elided = QFontMetrics(row_label_font())
                             .elidedText(label_,
                                         Qt::ElideRight,
                                         label_room(theme_, low_g, font, text));
  if (elided != label_ && toolTip().isEmpty()) setToolTip(label_);
  visual.label = elided;

  const RangeMark low{low_g.fill_w,
                      low_highlight_->hover(),
                      low_highlight_->drag()};
  const RangeMark high{high_g.fill_w,
                       high_highlight_->hover(),
                       high_highlight_->drag()};

  // Each bin edge goes through the same mapping as the marks, so the bin
  // under a mark is that mark's value.
  std::vector<HistogramBin> bins;
  float                     ymax = 0.f;
  if (!hist_y_.empty())
    ymax = *std::max_element(hist_y_.begin(), hist_y_.end());
  if (ymax > 0.f)
  {
    auto edge = [&](float v)
    {
      return SliderGeometry::compute(theme_, width(), height(), to_norm(v))
          .fill_w;
    };

    const int n = static_cast<int>(hist_y_.size());
    bins.reserve(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i)
    {
      const BinSpan span = bin_span(hist_x_, n, i, domain_min_, domain_max_);
      bins.push_back({edge(span.left),
                      edge(span.right),
                      hist_y_[static_cast<size_t>(i)] / ymax,
                      span.center >= shown.x && span.center <= shown.y});
    }
  }

  paint_range_row(p, theme_, low_g, visual, low, high, bins);

  // The value is the field's to draw, as on a slider row: refresh_value().
}

qreal RangeBar::to_norm(float v) const
{
  if (!(domain_max_ > domain_min_)) return 0.0;
  return std::clamp(qreal(v - domain_min_) / qreal(domain_max_ - domain_min_),
                    0.0,
                    1.0);
}

float RangeBar::from_norm(qreal t) const
{
  return float(domain_min_ +
               std::clamp(t, 0.0, 1.0) * qreal(domain_max_ - domain_min_));
}

qreal RangeBar::press_norm(int x) const
{
  // the slider row's mapping: the mark's center travels the rail
  const industrial::SliderGeometry g = industrial::SliderGeometry::compute(
      theme_,
      width(),
      height(),
      0.0);
  const int travel = std::max(1, g.rail.width() - g.thumb.width());

  return std::clamp(qreal(x - g.rail.x() - g.thumb.width() / 2) / qreal(travel),
                    0.0,
                    1.0);
}

RangeBar::Handle RangeBar::nearer_end(qreal norm) const
{
  const qreal to_low = std::abs(norm - to_norm(value_.x));
  const qreal to_high = std::abs(norm - to_norm(value_.y));

  if (to_low < to_high) return Handle::Low;
  if (to_high < to_low) return Handle::High;

  // The two meet: the end on the pointer's side.
  return norm <= to_norm(value_.x) ? Handle::Low : Handle::High;
}

void RangeBar::move_end(float v)
{
  v = std::clamp(v, domain_min_, domain_max_);

  // Dragged past the other end, the dragged end becomes the other one and
  // carries on, so low <= high holds without the drag getting stuck.
  if (drag_handle_ == Handle::Low)
  {
    if (v > value_.y)
    {
      value_.x = value_.y;
      value_.y = v;
      set_dragged_end(Handle::High);
    }
    else
      value_.x = v;
  }
  else if (drag_handle_ == Handle::High)
  {
    if (v < value_.x)
    {
      value_.y = value_.x;
      value_.x = v;
      set_dragged_end(Handle::Low);
    }
    else
      value_.y = v;
  }

  refresh_value();
}

void RangeBar::drag_end_to(int x, Qt::KeyboardModifiers mods)
{
  const industrial::SliderGeometry g = industrial::SliderGeometry::compute(
      theme_,
      width(),
      height(),
      0.0);
  const int travel = std::max(1, g.rail.width() - g.thumb.width());

  qreal scale = 1.0;
  if (mods & Qt::ControlModifier)
    scale /= PPU_MULT_FINE;
  else if (mods & Qt::ShiftModifier)
    scale *= PPU_MULT_FINE;

  // Measured from the press rather than accumulated per event, so a drag out
  // and back returns to exactly where it started.
  const qreal dv = qreal(x - drag_anchor_px_) * scale / qreal(travel) *
                   qreal(domain_max_ - domain_min_);
  move_end(float(drag_end_start_ + dv));

  update();
  Q_EMIT value_changed(value_);
}

void RangeBar::commit(glm::vec2 v)
{
  v = glm::clamp(v, domain_min_, domain_max_);
  if (v.x > v.y) std::swap(v.x, v.y);
  if (v == value_) return;

  value_ = v;
  refresh_value();
  update();
  Q_EMIT value_changed(value_);
  Q_EMIT drag_ended(value_);
}

void RangeBar::set_hovered_end(Handle end)
{
  hovered_handle_ = end;
  low_highlight_->set_hovered(end == Handle::Low);
  high_highlight_->set_hovered(end == Handle::High);
}

void RangeBar::set_dragged_end(Handle end)
{
  drag_handle_ = end;
  row_highlight_->set_dragged(end != Handle::None);
  low_highlight_->set_dragged(end == Handle::Low);
  high_highlight_->set_dragged(end == Handle::High);
  if (end != Handle::None) set_hovered_end(end);
}

QString RangeBar::number_text(float v) const { return display_float(v); }

QString RangeBar::value_text() const
{
  const bool      off = !isEnabled();
  const glm::vec2 shown = off ? glm::vec2(domain_min_, domain_max_) : value_;
  return number_text(shown.x) + QLatin1String(" ") + QChar(kRangeDash) +
         QLatin1String(" ") + number_text(shown.y);
}

QFont RangeBar::value_font() const
{
  // The slider row's value font. It only gets smaller if the two numbers
  // would leave the label less than its minimum width.
  const industrial::SliderGeometry g = industrial::SliderGeometry::compute(
      theme_,
      width(),
      height(),
      0.0);
  return industrial::fitted_field_font(value_text(),
                                       g.field.right() - g.label.left() -
                                           theme_.metrics.label_min_width);
}

RangeBar::Handle RangeBar::number_at(const QPoint &pos) const
{
  const industrial::SliderGeometry g = industrial::SliderGeometry::compute(
      theme_,
      width(),
      height(),
      0.0);
  const QFont   font = value_font();
  const QString text = value_text();

  if (!industrial::value_zone(theme_, g, font, text).contains(pos))
    return Handle::None;

  // split halfway across the dash
  const QRect low = number_rect(Handle::Low);
  const QRect high = number_rect(Handle::High);
  return pos.x() < (low.right() + high.left()) / 2 ? Handle::Low : Handle::High;
}

QRect RangeBar::number_rect(Handle end) const
{
  const industrial::SliderGeometry g = industrial::SliderGeometry::compute(
      theme_,
      width(),
      height(),
      0.0);
  const QFontMetrics fm(value_font());
  const QString      text = value_text();

  // as value_zone() measures: right-aligned, clear of the field's padding
  const int right = g.field.right() - 1 - theme_.metrics.value_field_padding;
  const int left = right - fm.horizontalAdvance(text) + 1;

  const bool      off = !isEnabled();
  const glm::vec2 shown = off ? glm::vec2(domain_min_, domain_max_) : value_;
  if (end == Handle::Low)
    return QRect(left,
                 g.rail.top(),
                 fm.horizontalAdvance(number_text(shown.x)),
                 g.rail.height());

  const int w = fm.horizontalAdvance(number_text(shown.y));
  return QRect(right - w + 1, g.rail.top(), w, g.rail.height());
}

void RangeBar::open_editor(Handle end)
{
  if (!editor_ || end == Handle::None) return;

  editing_ = end;

  // The slider row's value field, its right end where the number's is, so
  // the digits stay where they were.
  const industrial::SliderGeometry g = industrial::SliderGeometry::compute(
      theme_,
      width(),
      height(),
      0.0);
  QRect rect = g.field;
  rect.moveRight(number_rect(end).right() + 1 +
                 theme_.metrics.value_field_padding);

  editor_->setStyleSheet(
      industrial::slider_value_stylesheet(theme_, true, is_modified(), false));
  editor_->setGeometry(rect);
  {
    const QSignalBlocker blocker(editor_);
    editor_->setText(number_text(end == Handle::Low ? value_.x : value_.y));
  }
  editor_->setAttribute(Qt::WA_TransparentForMouseEvents, false);
  editor_->setFocusPolicy(Qt::StrongFocus);
  editor_->setFocus(Qt::MouseFocusReason);
  editor_->selectAll();
  update();
}

void RangeBar::close_editor()
{
  if (!editor_) return;

  // Done by Return or Escape the focus comes back to the row; clicked away,
  // it stays where the click put it.
  const bool had_focus = editor_->hasFocus();
  editing_ = Handle::None;
  editor_->setAttribute(Qt::WA_TransparentForMouseEvents, true);
  editor_->setFocusPolicy(Qt::NoFocus);
  if (had_focus) setFocus(Qt::OtherFocusReason);
  editor_->clearFocus();
  refresh_value();
  update();
}

bool RangeBar::is_modified() const
{
  // Like a slider row: |value - default| > 1e-4, and unknown counts as not.
  return isEnabled() && default_value_ &&
         (std::abs(value_.x - default_value_->x) > kModifiedEpsilon ||
          std::abs(value_.y - default_value_->y) > kModifiedEpsilon);
}

void RangeBar::refresh_value()
{
  if (!editor_ || editing_ != Handle::None) return; // never mid-typing

  // Right-aligned in the slider row's value field, the field widened to the
  // left for the second number. Transparent, so the label shows through
  // whatever the digits do not cover.
  const industrial::SliderGeometry g = industrial::SliderGeometry::compute(
      theme_,
      width(),
      height(),
      0.0);
  QRect rect = g.field;
  rect.setLeft(std::min(rect.left(), g.label.left()));

  const QString style = industrial::slider_value_stylesheet(theme_,
                                                            false,
                                                            is_modified(),
                                                            !isEnabled());
  if (editor_->styleSheet() != style) editor_->setStyleSheet(style);

  const QSignalBlocker blocker(editor_);
  editor_->setGeometry(rect);
  editor_->setFont(value_font());
  editor_->setText(value_text());
  editor_->setCursorPosition(0);
}

void RangeBar::resizeEvent(QResizeEvent *e)
{
  QWidget::resizeEvent(e);
  if (editing_ == Handle::None) refresh_value();
}

void RangeBar::changeEvent(QEvent *e)
{
  // switched on or off: the numbers shown and their ink change
  if (e->type() == QEvent::EnabledChange) refresh_value();
  QWidget::changeEvent(e);
}

} // namespace meta::qt
