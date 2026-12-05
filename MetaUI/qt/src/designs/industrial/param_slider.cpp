/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
   Public License. The full license is in the file LICENSE, distributed with
   this software. */
#include "meta_qt/designs/industrial/param_slider.hpp"
#include <format>

#include "meta_qt/designs/industrial/slider_highlight.hpp"
#include "meta_qt/ui/number_format.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

#include <QEnterEvent>
#include <QKeyEvent>
#include <QLineEdit>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QResizeEvent>
#include <QWheelEvent>

namespace meta::qt::industrial
{

namespace
{
constexpr qreal kLogFloor = 1e-6; ///< below this a log mapping is undefined

/// Thumb position an unbounded row rests at: the middle of the rail.
constexpr qreal kRestNorm = 0.5;

/** @brief Drag sensitivity for an unbounded row, in pixels per unit.
 *
 * Taken from stock SliderFloat's PPU_F rather than picked again, so a row that
 * used to fall through to stock feels the same now that it does not.
 */
constexpr qreal kPixelsPerUnit = 200.0;

/// Ctrl divides the step by this, Shift multiplies it. Stock's PPU_MULT_FINE.
constexpr qreal kFineMultiplier = 10.0;
} // namespace

ParamSlider::ParamSlider(Attribute<float> &attr,
                         const RowContext &ctx,
                         QWidget          *parent)
    : Control<float>(ctx, parent)
{
  key_ = attr.name();
  label_ = meta::common::label(attr);
  category_ = meta::common::category(attr);
  min_ = meta::common::min(attr);
  max_ = meta::common::max(attr);
  step_ = meta::common::try_get<float>(attr,
                                       meta::keys::constraints::step,
                                       0.f);
  log_scale_ = meta::common::try_get<bool>(attr,
                                           meta::keys::ui::log_scale,
                                           false);
  format_ = meta::common::format(attr);
  decimals_ = meta::common::try_get_format_decimals(format_);

  unbounded_ = !has_usable_range(min_, max_);

  // An inverted or empty range cannot clamp, and std::clamp with hi below lo
  // is undefined. Widening to the type's own limits keeps every clamp below
  // well formed; an attribute whose bounds contradict each other is already
  // the unbounded case as far as the rail is concerned.
  if (unbounded_ && !(max_ > min_))
  {
    min_ = std::numeric_limits<float>::lowest();
    max_ = std::numeric_limits<float>::max();
  }

  // Only an unbounded range defeats a log mapping outright, because there is
  // no span to lay one over. A minimum of zero does not: the domain is simply
  // clamped up to kLogFloor, which is what stock's SliderFloat has always
  // done. Bailing to linear here instead meant every log attribute starting at
  // zero silently drew as linear, which is nearly all of them.
  if (log_scale_ && unbounded_) log_scale_ = false;

  // The rail may deliberately stop short of what the parameter accepts. Where
  // it does, dragging is held to the rail while typing goes to the real
  // maximum. Declared per attribute rather than inferred: this used to trigger
  // on max == 64 exactly, which caught unrelated parameters whose 64 is a hard
  // cap, Islands and n_vertices among them, and let a user type any number
  // into them.
  input_max_ = max_;
  // An absent override leaves the full range; zero is a valid explicit cap.
  if (const float declared = meta::common::try_get<float>(
          attr,
          meta::keys::ui::drag_max,
          max_);
      declared > min_ && declared < max_)
  {
    max_ = declared; // the rail ends here; input_max_ keeps the real limit
  }
  value_ = std::clamp(attr.value(), min_, input_max_);
  norm_ = unbounded_ ? kRestNorm : to_norm(value_);

  setFixedHeight(theme().metrics.row_height);
  setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);

  glide_ = new Glide(theme().metrics.glide_ms, this);
  highlight_ = new SliderHighlight(*this, theme().metrics);
  connect(glide_,
          &Glide::tick,
          this,
          [this](qreal t)
          {
            norm_ = t;

            // Unbounded: the glide carries the thumb home after a drag and
            // does nothing else. Deriving the value from the thumb here would
            // drag it back towards the centre along with the thumb. Nor when
            // the rail is following a value that is already seated.
            if (!unbounded_ && !value_leads_)
            {
              value_ = from_norm(t);
              refresh_field();
            }

            update();
          });

  // The commit rides the animation's completion. Emitting it when the glide
  // starts would publish the value the control still held a frame ago.
  connect(glide_,
          &Glide::finished,
          this,
          [this](qreal t)
          {
            norm_ = t;
            update();

            // Unbounded: a thumb settling back to centre is not an edit. The
            // drag published as it went and end_edit() fired on release, so a
            // commit here would raise a second edit out of an animation the
            // user has already let go of.
            if (unbounded_) return;

            // A value seated by commit_value() was published then; the rail
            // has only caught up with it.
            if (!std::exchange(value_leads_, false))
            {
              value_ = from_norm(t);
              refresh_field();
              notify_value_changed();
            }
            end_edit();
          });
  {
    const QSignalBlocker blocker(glide_);
    glide_->jump(norm_);
  }

  field_ = new QLineEdit(this);
  field_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
  field_->setFrame(false);
  field_->setFont(mono_font(theme().metrics.value_font_size));
  field_->setFocusPolicy(Qt::ClickFocus); // Tab walks the rows, not the fields
  field_->installEventFilter(this);

  // At rest the value is part of the rail: a press on it grabs the value like
  // anywhere else, and a double-click opens it for typing. It takes the
  // pointer back while it has the focus.
  field_->setAttribute(Qt::WA_TransparentForMouseEvents, true);
  refresh_field();
  restyle_field();

  connect(field_,
          &QLineEdit::editingFinished,
          this,
          [this]()
          {
            bool        ok = false;
            const float typed = field_->text().toFloat(&ok);
            if (!ok)
            {
              refresh_field(); // reject silently, restore the real value
              return;
            }

            commit_value(typed);
          });

  connect(field_,
          &QLineEdit::textEdited,
          this,
          [this]() { restyle_field(true); });
}

bool ParamSlider::can_render(const Attribute<float> &attr)
{
  // contains_all_keys() is non-const, so probe with find() instead of taking a
  // mutable reference just to ask a question.
  const auto &metadata = attr.metadata();
  if (!metadata.find(meta::keys::constraints::min) ||
      !metadata.find(meta::keys::constraints::max))
    return false;

  // The bounds themselves are not screened: a range with no usable span is
  // rendered as a rate handle rather than handed to another design.
  return true;
}

void ParamSlider::set(const float &value)
{
  const float clamped = std::clamp(value, min_, input_max_);

  // Unbounded: the thumb encodes drag distance, not the value, so a sync from
  // the model leaves it where it rests. jump() also cancels a recentre still
  // running, which would otherwise fight the position set here.
  glide_->jump(unbounded_ ? kRestNorm : to_norm(clamped));

  // jump() emits tick(), which derives value_ back out of the normalised
  // position -- lossy under a log mapping. Seat the authoritative value after.
  value_ = clamped;

  refresh_field();
  update();
}

QSize ParamSlider::sizeHint() const
{
  return QSize(theme().metrics.label_min_width + 200,
               theme().metrics.row_height);
}

// --- value mapping

qreal ParamSlider::to_norm(float value) const
{
  if (max_ <= min_) return 0.0;

  if (log_scale_)
  {
    // Every endpoint is floored, not just the value. log(0) is negative
    // infinity, and a minimum of zero is the common case rather than the
    // exotic one, so leaving lo unfloored produced a NaN across the whole rail
    // and was why this fell back to linear instead.
    const qreal lo = std::log(std::max(qreal(min_), kLogFloor));
    const qreal hi = std::log(std::max(qreal(max_), kLogFloor));
    const qreal v = std::log(std::max(qreal(value), kLogFloor));

    if (hi <= lo) return 0.0;

    return std::clamp((v - lo) / (hi - lo), 0.0, 1.0);
  }

  return std::clamp(qreal(value - min_) / qreal(max_ - min_), 0.0, 1.0);
}

float ParamSlider::from_norm(qreal t) const
{
  t = std::clamp(t, 0.0, 1.0);

  if (log_scale_)
  {
    const qreal lo = std::log(std::max(qreal(min_), kLogFloor));
    const qreal hi = std::log(std::max(qreal(max_), kLogFloor));

    // Snap the bottom of the rail back to the real minimum. The floor is a
    // device for making the mapping well defined, and without this a rail
    // declared from zero would bottom out at 1e-6 instead of at zero.
    if (t <= 0.0) return min_;

    return float(std::exp(lo + t * (hi - lo)));
  }

  return float(min_ + t * qreal(max_ - min_));
}

// --- painting

void ParamSlider::paintEvent(QPaintEvent *)
{
  QPainter painter(this);

  const SliderGeometry geometry = SliderGeometry::compute(theme(),
                                                          width(),
                                                          height(),
                                                          norm_);

  SliderVisual visual;
  visual.category = category_;
  visual.modified = is_modified();
  visual.locked = is_locked();
  visual.unbounded = unbounded_;
  visual.dragging = dragging_;
  visual.hover = highlight_ ? highlight_->hover() : 0.0;
  visual.drag = highlight_ ? highlight_->drag() : 0.0;

  QFont label_font = row_label_font();
  visual.label = elide_label(
      QString::fromStdString(label_),
      label_font,
      field_ ? label_room(theme(), geometry, field_->font(), field_->text())
             : geometry.label.width());

  paint_slider_row(painter, theme(), geometry, visual, height());
}

void ParamSlider::resizeEvent(QResizeEvent *event)
{
  // Nothing here derives height from width, so a pure-height resize would be a
  // wasted layout pass. Bail before touching child geometry.
  if (event->oldSize().width() == event->size().width())
  {
    QWidget::resizeEvent(event);
    return;
  }

  field_->setGeometry(
      SliderGeometry::compute(theme(), width(), height(), norm_).field);
  field_->setFont(fitted_field_font(theme(), field_->text(), field_->width()));

  QWidget::resizeEvent(event);
}

// --- interaction

void ParamSlider::mousePressEvent(QMouseEvent *event)
{
  press_on_value_ = false;

  if (is_locked() || event->button() != Qt::LeftButton)
  {
    event->ignore();
    return;
  }

  const SliderGeometry g = SliderGeometry::compute(theme(),
                                                   width(),
                                                   height(),
                                                   norm_);
  if (!g.rail.adjusted(-4, -10, 4, 10).contains(event->pos()))
  {
    event->ignore();
    return;
  }

  // Measured against the text as it reads before the press moves it, and the
  // value kept, in case this press turns out to begin a double-click.
  press_on_value_ = field_ &&
                    value_zone(theme(), g, field_->font(), field_->text())
                        .contains(event->pos());
  value_before_press_ = value_;

  setFocus(Qt::MouseFocusReason);

  dragging_ = true;
  if (highlight_) highlight_->set_dragged(true);
  begin_edit();

  drag_origin_x_ = event->pos().x();
  drag_press_x_ = drag_origin_x_;
  drag_gear_ = event->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier);
  value_at_press_ = value_;
  norm_at_press_ = norm_;

  if (unbounded_)
  {
    // Seat the thumb before the drag is measured. A recentre from the previous
    // drag may still be running, and its finished() would otherwise arrive
    // mid-drag; jump() cancels it without emitting one.
    glide_->jump(kRestNorm);
    norm_ = kRestNorm;
    update();

    // Deliberately no set_from_position(): a rate drag measures from where the
    // press landed, so pressing the rail must not move the value at all.
    return;
  }

  // Without modifiers, jump directly to the click position. With Ctrl or Shift,
  // hold the existing value and begin a fine/coarse drag from where it sits.
  if (!(event->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier)))
  {
    const int   travel = std::max(1, g.rail.width() - g.thumb.width());
    const qreal click_norm = std::clamp(
        qreal(event->pos().x() - g.rail.x() - g.thumb.width() / 2) /
            qreal(travel),
        0.0,
        1.0);
    apply_norm(click_norm);
    norm_at_press_ = norm_;
    value_at_press_ = value_;
  }
}

void ParamSlider::mouseMoveEvent(QMouseEvent *event)
{
  if (!dragging_) return;

  regear(event->pos().x(), event->modifiers());

  if (unbounded_)
  {
    drag_by(event->pos().x(), event->modifiers());
    return;
  }

  set_from_position(event->pos().x(), event->modifiers());
}

void ParamSlider::mouseReleaseEvent(QMouseEvent *event)
{
  if (!dragging_) return;

  regear(event->pos().x(), event->modifiers());
  dragging_ = false;
  if (highlight_) highlight_->set_dragged(false);

  if (unbounded_)
  {
    drag_by(event->pos().x(), event->modifiers());

    // The thumb eases back to rest rather than snapping, like everything else
    // in this design. The edit is over as soon as the button is up, though:
    // holding it open for the animation would stall the model sync behind it.
    end_edit();
    glide_->to(kRestNorm);
    return;
  }

  set_from_position(event->pos().x(), event->modifiers());
  end_edit();
}

void ParamSlider::enterEvent(QEnterEvent *event)
{
  if (highlight_) highlight_->set_hovered(true);
  Control<float>::enterEvent(event);
}

void ParamSlider::leaveEvent(QEvent *event)
{
  if (highlight_) highlight_->set_hovered(false);
  Control<float>::leaveEvent(event);
}

void ParamSlider::mouseDoubleClickEvent(QMouseEvent *event)
{
  if (is_locked()) return;

  if (press_on_value_ && field_)
  {
    // Double-click on the value types one. The first click of it jumped the
    // value to where it landed, so put back what was there before opening
    // the field: typing starts from the number the user was looking at.
    dragging_ = false;
    if (highlight_) highlight_->set_dragged(false);
    commit_value(value_before_press_);

    field_->setAttribute(Qt::WA_TransparentForMouseEvents, false);
    field_->setFocus(Qt::MouseFocusReason);
    field_->selectAll();
    event->accept();
    return;
  }

  const auto &provider = context().default_value;
  if (!provider) return;

  const std::any def = provider(key_);
  if (!def.has_value()) return;

  try
  {
    dragging_ = false;
    if (highlight_) highlight_->set_dragged(false);
    commit_value(std::any_cast<float>(def)); // the reset glides where it can
  }
  catch (const std::bad_any_cast &)
  {
    // A default of the wrong type is a host bug, not a reason to misbehave.
  }

  event->accept();
}

void ParamSlider::handle_wheel(QWheelEvent *event)
{
  const int steps = event->angleDelta().y() / 120;
  if (steps == 0)
  {
    event->ignore();
    return;
  }

  handle_step(steps, event->modifiers());
  event->accept();
}

bool ParamSlider::handle_step(int steps, Qt::KeyboardModifiers modifiers)
{
  // One wheel notch and one press of Left or Right are the same step.
  qreal scale = 1.0;
  if (modifiers & Qt::ControlModifier)
    scale /= kFineMultiplier;
  else if (modifiers & Qt::ShiftModifier)
    scale *= kFineMultiplier;

  if (unbounded_)
  {
    // One unit per step. A percentage of the rail is the wrong measure when
    // the rail represents no span, and it is what stock does here too.
    commit_value(value_ + float(steps * scale));
    return true;
  }

  if (step_ > 0.f)
  {
    commit_value(std::clamp(value_ + float(steps * step_ * scale), min_, max_));
    return true;
  }

  // One step moves 1% of the rail, which stays sane under a log mapping.
  value_leads_ = false;
  begin_edit();
  glide_->to(std::clamp(norm_ + steps * 0.01 * scale, 0.0, 1.0));
  return true;
}

bool ParamSlider::handle_activate()
{
  // Enter opens the value for typing, and while typing it is done with it:
  // the row takes the focus back, so Left and Right go on working.
  if (field_->hasFocus())
  {
    setFocus(Qt::OtherFocusReason);
    return true;
  }

  field_->setFocus(Qt::OtherFocusReason);
  field_->selectAll();
  return true;
}

void ParamSlider::on_state_changed()
{
  restyle_field(field_ && field_->hasFocus());
  update();
}

// --- helpers

bool ParamSlider::eventFilter(QObject *watched, QEvent *event)
{
  if (watched == field_ && event->type() == QEvent::KeyPress &&
      static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape)
  {
    // Escape drops what was typed: the row takes the focus back without the
    // field committing on its way out.
    const QSignalBlocker blocker(field_);
    setFocus(Qt::OtherFocusReason);
    return true;
  }

  if (watched == field_ &&
      (event->type() == QEvent::FocusIn || event->type() == QEvent::FocusOut))
  {
    // hasFocus() is not yet settled while the event is being delivered, so the
    // event type is the authority on which way the transition goes.
    const bool editing = event->type() == QEvent::FocusIn;
    if (!editing) refresh_field(true);
    restyle_field(editing);

    // Being typed in, the field takes the pointer for the caret and the
    // selection; at rest it lets it through to the rail.
    field_->setAttribute(Qt::WA_TransparentForMouseEvents, !editing);
  }

  return Control<float>::eventFilter(watched, event);
}

void ParamSlider::set_from_position(int x, Qt::KeyboardModifiers modifiers)
{
  const SliderGeometry g = SliderGeometry::compute(theme(),
                                                   width(),
                                                   height(),
                                                   norm_);
  const int            travel = std::max(1, g.rail.width() - g.thumb.width());

  const int dx = x - drag_origin_x_;
  qreal     scale = 1.0;
  if (modifiers & Qt::ControlModifier)
    scale /= kFineMultiplier;
  else if (modifiers & Qt::ShiftModifier)
    scale *= kFineMultiplier;

  const qreal effective_travel = (step_ > 0.f && !log_scale_ && max_ > min_)
                                     ? std::max(qreal(travel),
                                                qreal(max_ - min_) /
                                                    qreal(step_))
                                     : qreal(travel);
  const qreal d_norm = (qreal(dx) * scale) / effective_travel;
  qreal       t = std::clamp(norm_at_press_ + d_norm, 0.0, 1.0);
  if (step_ > 0.f)
  {
    const float effective_step = (modifiers & Qt::ControlModifier)
                                     ? step_ / float(kFineMultiplier)
                                     : step_;
    float       v = from_norm(t);
    v = std::round(v / effective_step) * effective_step;
    v = std::clamp(v, min_, max_);
    t = to_norm(v);
  }
  apply_norm(t);
}

void ParamSlider::regear(int x, Qt::KeyboardModifiers modifiers)
{
  const Qt::KeyboardModifiers gear = modifiers &
                                     (Qt::ShiftModifier | Qt::ControlModifier);
  if (gear == drag_gear_) return;

  // The drag changes speed here, so it is measured again from where the value
  // now stands. Otherwise the distance already dragged is re-read at the new
  // speed and the value leaps, usually to the end of the rail.
  drag_gear_ = gear;
  drag_origin_x_ = x;
  value_at_press_ = value_;
  norm_at_press_ = norm_;
}

void ParamSlider::apply_norm(qreal t)
{
  // A drag tracks the cursor directly; gliding here would lag the pointer.
  glide_->jump(t);
  norm_ = t;
  value_ = from_norm(t);
  refresh_field();
  update();
  notify_value_changed();
}

void ParamSlider::drag_by(int x, Qt::KeyboardModifiers modifiers)
{
  const int dx = x - drag_origin_x_;

  qreal ppu = kPixelsPerUnit;
  if (modifiers & Qt::ControlModifier)
    ppu *= kFineMultiplier;
  else if (modifiers & Qt::ShiftModifier)
    ppu /= kFineMultiplier;

  // The thumb follows the cursor pixel for pixel but stops at the ends of the
  // rail. Its travel is an affordance, not a measurement: the value carries on
  // changing after the thumb has run out of room, which is the whole point of
  // a rate control.
  const SliderGeometry g = SliderGeometry::compute(theme(),
                                                   width(),
                                                   height(),
                                                   norm_);
  const int            travel = std::max(1, g.rail.width() - g.thumb.width());

  norm_ = std::clamp(kRestNorm + qreal(x - drag_press_x_) / qreal(travel),
                     0.0,
                     1.0);
  glide_->jump(norm_); // no easing under the cursor, and cancels any recentre

  // Measured from the value at the press rather than accumulated per event, so
  // a drag out and back returns to exactly where it started.
  apply_value(float(qreal(value_at_press_) + qreal(dx) / ppu));
}

void ParamSlider::apply_value(float value)
{
  const float clamped = std::clamp(value, min_, input_max_);
  const bool  changed = clamped != value_;

  value_ = clamped;
  refresh_field(); // runs even unchanged, to normalise what was typed
  update();

  if (changed) notify_value_changed();
}

void ParamSlider::commit_value(float value)
{
  const float clamped = std::clamp(value, min_, input_max_);
  if (clamped == value_)
  {
    refresh_field(true);
    return;
  }

  begin_edit();

  // Typed numbers are authoritative, even where normalising a wide range
  // cannot represent all their digits. Seat the value, then bring the rail to
  // it.
  value_ = clamped;
  refresh_field(true);
  update();
  notify_value_changed();

  if (unbounded_)
  {
    end_edit();
    return;
  }

  value_leads_ = true;
  if (isVisible())
  {
    glide_->to(to_norm(clamped)); // ends the edit when it lands
    return;
  }

  glide_->jump(to_norm(clamped));
  value_leads_ = false;
  end_edit();
}

QString ParamSlider::format_value(float value) const
{
  if (!format_.empty() && format_ != META_DEFAULT_FORMAT)
  {
    try
    {
      return QString::fromStdString(
          std::vformat(format_, std::make_format_args(value)));
    }
    catch (const std::format_error &)
    {
      // a malformed spec is a host bug, fall back to display_float
    }
  }

  return display_float(value, decimals_);
}

void ParamSlider::refresh_field(bool force)
{
  if (!field_) return;
  if (!force && field_->hasFocus()) return; // never overwrite mid-typing

  const QSignalBlocker blocker(field_);
  field_->setText(format_value(value_));
  field_->setFont(fitted_field_font(theme(), field_->text(), field_->width()));
}

void ParamSlider::restyle_field(bool editing)
{
  if (!field_) return;

  field_->setReadOnly(is_locked());
  field_->setStyleSheet(
      slider_value_stylesheet(theme(), editing, is_modified(), is_locked()));
}

} // namespace meta::qt::industrial
